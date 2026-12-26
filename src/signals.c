#define _POSIX_C_SOURCE 200809L

#include "signals.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

static volatile sig_atomic_t fg_pgid = 0;

static int tty_fd = -1;
static pid_t shell_pgid;
static struct termios shell_modes;

static void forward_signal(int sig)
{
    int saved_errno = errno;
    pid_t pgid = (pid_t)fg_pgid;

    if (pgid > 0)
        kill(-pgid, sig);
    errno = saved_errno;
}

static int set_handler(int sig, void (*handler)(int))
{
    struct sigaction sa;

    memset(&sa, 0, sizeof sa);
    sigemptyset(&sa.sa_mask);
    sa.sa_handler = handler;
    sa.sa_flags = 0;
    return sigaction(sig, &sa, NULL);
}

int signals_init(void)
{
    if (set_handler(SIGINT, forward_signal) != 0 ||
        set_handler(SIGTSTP, forward_signal) != 0 ||
        set_handler(SIGTTOU, SIG_IGN) != 0)
        return -1;

    shell_pgid = getpgrp();
    if (isatty(STDIN_FILENO) && tcgetpgrp(STDIN_FILENO) == shell_pgid) {
        tty_fd = fcntl(STDIN_FILENO, F_DUPFD, 10);
        if (tty_fd >= 0 && (fcntl(tty_fd, F_SETFD, FD_CLOEXEC) != 0 ||
                            tcgetattr(tty_fd, &shell_modes) != 0))
            terminal_close();
    }
    return 0;
}

void signals_child_reset(const sigset_t *old_mask)
{
    set_handler(SIGINT, SIG_DFL);
    set_handler(SIGTSTP, SIG_DFL);
    set_handler(SIGTTOU, SIG_DFL);
    signals_restore(old_mask);
}

void signals_block(sigset_t *old_mask)
{
    sigset_t block;

    sigemptyset(&block);
    sigaddset(&block, SIGINT);
    sigaddset(&block, SIGTSTP);
    sigprocmask(SIG_BLOCK, &block, old_mask);
}

void signals_restore(const sigset_t *old_mask)
{
    sigprocmask(SIG_SETMASK, old_mask, NULL);
}

void signals_set_foreground(pid_t pgid)
{
    fg_pgid = (sig_atomic_t)pgid;
}

void signals_logout(JobTable *jobs)
{
    signals_set_foreground(0);
    jobs_kill_all(jobs);
}

int terminal_interactive(void)
{
    return tty_fd >= 0;
}

void terminal_give(pid_t pgid)
{
    if (tty_fd >= 0)
        tcsetpgrp(tty_fd, pgid);
}

void terminal_reclaim(Job *job)
{
    if (tty_fd < 0)
        return;
    tcsetpgrp(tty_fd, shell_pgid);

    if (job->state == JOB_STOPPED && !job_is_done(job)) {
        job->has_tmodes = tcgetattr(tty_fd, &job->tmodes) == 0;
        tcsetattr(tty_fd, TCSADRAIN, &shell_modes);
    } else if (WIFSIGNALED(job->last_status)) {
        tcsetattr(tty_fd, TCSADRAIN, &shell_modes);
    } else {
        tcgetattr(tty_fd, &shell_modes);
    }
}

void terminal_resume(const Job *job)
{
    if (tty_fd >= 0 && job->has_tmodes)
        tcsetattr(tty_fd, TCSADRAIN, &job->tmodes);
}

void terminal_close(void)
{
    if (tty_fd >= 0)
        close(tty_fd);
    tty_fd = -1;
}
