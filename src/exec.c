#define _POSIX_C_SOURCE 200809L

#include "exec.h"

#include "builtins.h"
#include "signals.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static int move_fd(int from, int to)
{
    int rc;

    if (from == to)
        return 0;
    rc = dup2(from, to);
    close(from);
    return rc < 0 ? -1 : 0;
}

static const char *apply_redirs(const AtomicCmd *cmd)
{
    size_t i;

    for (i = 0; i < cmd->nredirs; i++) {
        const Redir *r = &cmd->redirs[i];
        const char *error;
        int fd, target;

        if (r->type == REDIR_IN) {
            fd = open(r->path, O_RDONLY);
            target = STDIN_FILENO;
            error = "No such file or directory!";
        } else {
            int mode = r->type == REDIR_APPEND ? O_APPEND : O_TRUNC;
            fd = open(r->path, O_WRONLY | O_CREAT | mode, 0644);
            target = STDOUT_FILENO;
            error = "Unable to create file for writing";
        }
        if (fd < 0 || move_fd(fd, target) != 0)
            return error;
    }
    return NULL;
}

static int save_fd(int fd)
{
    int copy = dup(fd);

    if (copy >= 0)
        fcntl(copy, F_SETFD, FD_CLOEXEC);
    return copy;
}

static void run_builtin_in_parent(ShellState *st, const AtomicCmd *cmd)
{
    int saved_in, saved_out;
    const char *error;

    fflush(stdout);
    saved_in = save_fd(STDIN_FILENO);
    saved_out = save_fd(STDOUT_FILENO);
    if (saved_in < 0 || saved_out < 0) {
        perror("dup");
        if (saved_in >= 0)
            close(saved_in);
        if (saved_out >= 0)
            close(saved_out);
        return;
    }

    error = apply_redirs(cmd);
    if (!error)
        run_builtin(st, cmd);
    fflush(stdout);

    move_fd(saved_in, STDIN_FILENO);
    move_fd(saved_out, STDOUT_FILENO);
    clearerr(stdout);
    if (error)
        puts(error);
}

static void run_child(ShellState *st, const AtomicCmd *cmd)
{
    const char *error = apply_redirs(cmd);

    if (error) {
        puts(error);
        fflush(stdout);
        _exit(1);
    }
    if (is_builtin(cmd->argv[0])) {
        int status = run_builtin(st, cmd);
        fflush(stdout);
        _exit(status);
    }
    execvp(cmd->argv[0], cmd->argv);
    puts("Command not found!");
    fflush(stdout);
    _exit(127);
}

void exec_foreground(ShellState *st, Job *job, int resume)
{
    int control = !st->is_subshell;
    size_t i;

    fflush(stdout);
    if (control) {
        signals_set_foreground(job->pgid);
        terminal_give(job->pgid);
    }
    if (resume && job->state == JOB_STOPPED) {
        terminal_resume(job);
        kill(-job->pgid, SIGCONT);
        job_mark_running(job);
    }

    for (i = 0; i < job->nprocs; i++) {
        while (job->procs[i].state == PROC_RUNNING) {
            int status;
            pid_t pid = waitpid(job->procs[i].pid, &status,
                                control ? WUNTRACED : 0);
            if (pid < 0) {
                if (errno == EINTR)
                    continue;
                job->procs[i].state = PROC_DONE;
                break;
            }
            job_record(job, pid, status);
        }
    }

    if (!control) {
        job_free(job);
        return;
    }
    signals_set_foreground(0);
    terminal_reclaim(job);

    if (!job_is_done(job)) {
        job->state = JOB_STOPPED;
        if (job->job_id == 0 && jobs_add(&st->jobs, job) != 0) {
            perror("jobs");
            kill(-job->pgid, SIGKILL);
            job_mark_running(job);
            exec_foreground(st, job, 0);
            return;
        }
        if (terminal_interactive())
            putchar('\n');
        printf("[%d] Stopped %s\n", job->job_id, job->cmd_name);
        fflush(stdout);
        return;
    }

    if (terminal_interactive() && WIFSIGNALED(job->last_status) &&
        WTERMSIG(job->last_status) == SIGINT)
        putchar('\n');
    if (job->job_id != 0)
        jobs_remove(&st->jobs, job);
    else
        job_free(job);
}

static int null_stdin(void)
{
    int fd = open("/dev/null", O_RDONLY);

    return fd < 0 ? -1 : move_fd(fd, STDIN_FILENO);
}

static void launch_group(ShellState *st, const CmdGroup *group)
{
    Job *job = job_new(group->cmd_name, group->natoms);
    int control = !st->is_subshell;
    int in_fd = -1;
    sigset_t old;
    size_t i;

    if (!job) {
        perror("malloc");
        return;
    }
    signals_block(&old);

    for (i = 0; i < group->natoms; i++) {
        int fds[2] = { -1, -1 };
        pid_t pid;

        if (i + 1 < group->natoms && pipe(fds) != 0) {
            perror("pipe");
            break;
        }

        fflush(stdout);
        pid = fork();
        if (pid < 0) {
            perror("fork");
            if (fds[0] >= 0) {
                close(fds[0]);
                close(fds[1]);
            }
            break;
        }

        if (pid == 0) {
            if (control) {
                setpgid(0, job->pgid);
                if (!group->is_bg)
                    terminal_give(getpgrp());
                terminal_close();
            }
            st->is_subshell = 1;
            signals_child_reset(&old);
            job_free(job);
            if (fds[0] >= 0)
                close(fds[0]);
            if (i == 0 && group->is_bg && null_stdin() != 0)
                _exit(1);
            if (in_fd >= 0 && move_fd(in_fd, STDIN_FILENO) != 0)
                _exit(1);
            if (fds[1] >= 0 && move_fd(fds[1], STDOUT_FILENO) != 0)
                _exit(1);
            run_child(st, &group->atoms[i]);
        }

        if (job->nprocs == 0)
            job->pgid = pid;
        if (control)
            setpgid(pid, job->pgid);
        job_add_process(job, pid);

        if (in_fd >= 0)
            close(in_fd);
        if (fds[1] >= 0)
            close(fds[1]);
        in_fd = fds[0];
    }

    if (in_fd >= 0)
        close(in_fd);

    if (job->nprocs == 0) {
        job_free(job);
    } else if (!group->is_bg) {
        if (control)
            signals_set_foreground(job->pgid);
        signals_restore(&old);
        exec_foreground(st, job, 0);
        return;
    } else if (control && jobs_add(&st->jobs, job) == 0) {
        printf("[%d] %ld\n", job->job_id, (long)job->pgid);
        fflush(stdout);
    } else {
        job_free(job);
    }
    signals_restore(&old);
}

static int reads_job_table(const CmdGroup *group)
{
    size_t i;

    for (i = 0; i < group->natoms; i++) {
        const char *name = group->atoms[i].argv[0];

        if (strcmp(name, "activities") == 0 || strcmp(name, "fg") == 0 ||
            strcmp(name, "bg") == 0)
            return 1;
    }
    return 0;
}

void execute_list(ShellState *st, const CmdList *list)
{
    size_t g;

    for (g = 0; g < list->ngroups; g++) {
        const CmdGroup *group = &list->groups[g];

        if (!st->is_subshell && reads_job_table(group))
            jobs_reap(&st->jobs);

        if (group->natoms == 1 && !group->is_bg &&
            is_builtin(group->atoms[0].argv[0]))
            run_builtin_in_parent(st, &group->atoms[0]);
        else
            launch_group(st, group);
    }
}
