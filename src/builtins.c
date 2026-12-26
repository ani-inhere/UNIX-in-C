#define _POSIX_C_SOURCE 200809L

#include "builtins.h"

#include "exec.h"
#include "lexer.h"
#include "prompt.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

#define NO_DIR "No such directory!"

static char *join(const char *a, const char *b)
{
    size_t la = strlen(a), lb = strlen(b);
    char *s = malloc(la + lb + 1);

    if (s) {
        memcpy(s, a, la);
        memcpy(s + la, b, lb + 1);
    }
    return s;
}

static char *resolve_path(const ShellState *st, const char *arg)
{
    if (strcmp(arg, "-") == 0)
        return st->prev_dir ? strdup(st->prev_dir) : NULL;
    if (arg[0] == '~' && (arg[1] == '\0' || arg[1] == '/'))
        return join(st->home_dir, arg + 1);
    return strdup(arg);
}

static int hop_one(ShellState *st, const char *arg)
{
    char *target, *old;

    if (strcmp(arg, "-") == 0 && !st->prev_dir)
        return 0;

    target = resolve_path(st, arg);
    if (!target) {
        perror("hop");
        return 1;
    }
    old = get_cwd_dup();
    if (chdir(target) != 0) {
        puts(NO_DIR);
        free(old);
        free(target);
        return 1;
    }
    if (old) {
        free(st->prev_dir);
        st->prev_dir = old;
    }
    free(target);
    return 0;
}

static int builtin_hop(ShellState *st, const AtomicCmd *cmd)
{
    size_t i;
    int status = 0;

    if (cmd->argc == 1)
        return hop_one(st, "~");
    for (i = 1; i < cmd->argc; i++)
        status |= hop_one(st, cmd->argv[i]);
    return status;
}

static int cmp_names(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static int list_directory(const char *path, int show_all, int long_list)
{
    DIR *dir = opendir(path);
    struct dirent *ent;
    char **names = NULL;
    size_t count = 0, cap = 0, i;
    int status = 0;

    if (!dir) {
        puts(NO_DIR);
        return 1;
    }

    while ((ent = readdir(dir)) != NULL) {
        if (!show_all && ent->d_name[0] == '.')
            continue;
        if (count == cap) {
            size_t ncap = cap ? cap * 2 : 32;
            char **tmp = realloc(names, ncap * sizeof *tmp);
            if (!tmp) {
                status = 1;
                break;
            }
            names = tmp;
            cap = ncap;
        }
        names[count] = strdup(ent->d_name);
        if (!names[count]) {
            status = 1;
            break;
        }
        count++;
    }
    closedir(dir);

    if (status != 0) {
        perror("reveal");
    } else if (count > 0) {
        qsort(names, count, sizeof *names, cmp_names);
        for (i = 0; i < count; i++) {
            fputs(names[i], stdout);
            putchar(long_list || i + 1 == count ? '\n' : ' ');
        }
    }

    for (i = 0; i < count; i++)
        free(names[i]);
    free(names);
    return status;
}

static int builtin_reveal(ShellState *st, const AtomicCmd *cmd)
{
    int show_all = 0, long_list = 0, status;
    const char *arg = NULL;
    char *path;
    size_t i, j;

    for (i = 1; i < cmd->argc; i++) {
        const char *a = cmd->argv[i];

        if (a[0] == '-' && a[1] != '\0') {
            for (j = 1; a[j]; j++) {
                if (a[j] == 'a')
                    show_all = 1;
                else if (a[j] == 'l')
                    long_list = 1;
                else
                    goto bad_syntax;
            }
        } else {
            if (arg)
                goto bad_syntax;
            arg = a;
        }
    }

    path = resolve_path(st, arg ? arg : ".");
    if (!path) {
        puts(NO_DIR);
        return 1;
    }
    status = list_directory(path, show_all, long_list);
    free(path);
    return status;

bad_syntax:
    puts("reveal: Invalid Syntax!");
    return 1;
}

static void log_save(const ShellState *st)
{
    FILE *fp = fopen(st->log_path, "w");
    size_t i;

    if (!fp) {
        perror("log");
        return;
    }
    for (i = 0; i < st->log_count; i++)
        fprintf(fp, "%s\n", st->log[i]);
    if (fclose(fp) != 0)
        perror("log");
}

static void log_clear(ShellState *st)
{
    size_t i;

    for (i = 0; i < st->log_count; i++) {
        free(st->log[i]);
        st->log[i] = NULL;
    }
    st->log_count = 0;
}

static int runs_log(const CmdList *list)
{
    size_t g, a;

    for (g = 0; g < list->ngroups; g++)
        for (a = 0; a < list->groups[g].natoms; a++)
            if (strcmp(list->groups[g].atoms[a].argv[0], "log") == 0)
                return 1;
    return 0;
}

static int log_push(ShellState *st, const char *line)
{
    char *copy;

    if (st->log_count > 0 && strcmp(st->log[st->log_count - 1], line) == 0)
        return 0;
    copy = strdup(line);
    if (!copy)
        return 0;
    if (st->log_count == LOG_MAX) {
        free(st->log[0]);
        memmove(st->log, st->log + 1, (LOG_MAX - 1) * sizeof st->log[0]);
        st->log_count--;
    }
    st->log[st->log_count++] = copy;
    return 1;
}

void log_add(ShellState *st, const char *line, const CmdList *list)
{
    if (!runs_log(list) && log_push(st, line))
        log_save(st);
}

static void load_line(ShellState *st, const char *line)
{
    TokenList tokens;
    CmdList list;

    if (lex(line, &tokens) != 0)
        return;
    if (tokens.items[0].type != TOK_END &&
        parse_tokens(&tokens, &list) == PARSE_OK) {
        if (!runs_log(&list))
            log_push(st, line);
        cmdlist_free(&list);
    }
    tokens_free(&tokens);
}

int log_init(ShellState *st)
{
    FILE *fp;
    char *line = NULL;
    size_t cap = 0;

    st->log_path = join(st->home_dir, "/.shell_log");
    if (!st->log_path)
        return -1;

    fp = fopen(st->log_path, "r");
    if (!fp)
        return 0;
    while (getline(&line, &cap, fp) != -1) {
        line[strcspn(line, "\n")] = '\0';
        load_line(st, line);
    }
    free(line);
    fclose(fp);
    return 0;
}

void log_free(ShellState *st)
{
    log_clear(st);
    free(st->log_path);
    st->log_path = NULL;
}

static int builtin_log(ShellState *st, const AtomicCmd *cmd)
{
    size_t i;

    if (cmd->argc == 1) {
        for (i = 0; i < st->log_count; i++)
            puts(st->log[i]);
        return 0;
    }

    if (cmd->argc == 2 && strcmp(cmd->argv[1], "purge") == 0) {
        log_clear(st);
        log_save(st);
        return 0;
    }

    if (cmd->argc == 3 && strcmp(cmd->argv[1], "execute") == 0) {
        char *end, *copy;
        long n;

        errno = 0;
        n = strtol(cmd->argv[2], &end, 10);
        if (errno == 0 && *end == '\0' && n >= 1 &&
            (size_t)n <= st->log_count) {
            copy = strdup(st->log[st->log_count - (size_t)n]);
            if (!copy) {
                perror("log");
                return 1;
            }
            st->exec_line(st, copy);
            free(copy);
            return 0;
        }
    }

    puts("log: Invalid Syntax!");
    return 1;
}

static int parse_number(const char *s, long *out)
{
    char *end;

    if (!isdigit((unsigned char)s[0]))
        return -1;
    errno = 0;
    *out = strtol(s, &end, 10);
    return (errno != 0 || *end != '\0') ? -1 : 0;
}

static int builtin_activities(ShellState *st, const AtomicCmd *cmd)
{
    if (cmd->argc != 1) {
        puts("activities: Invalid Syntax!");
        return 1;
    }
    jobs_print_activities(&st->jobs);
    return 0;
}

static int builtin_ping(const AtomicCmd *cmd)
{
    long pid, sig;

    if (cmd->argc != 3 || parse_number(cmd->argv[1], &pid) != 0 ||
        parse_number(cmd->argv[2], &sig) != 0 || pid < 1 || pid > INT_MAX) {
        puts("ping: Invalid Syntax!");
        return 1;
    }
    if (kill((pid_t)pid, (int)(sig % 32)) != 0) {
        if (errno == ESRCH)
            puts("No such process found");
        else
            perror("ping");
        return 1;
    }
    printf("Sent signal %ld to process with pid %ld\n", sig, pid);
    return 0;
}

static Job *select_job(ShellState *st, const AtomicCmd *cmd)
{
    Job *job = NULL;
    long id;

    if (cmd->argc > 2) {
        printf("%s: Invalid Syntax!\n", cmd->argv[0]);
        return NULL;
    }
    if (!st->is_subshell) {
        if (cmd->argc == 1)
            job = jobs_latest(&st->jobs);
        else if (parse_number(cmd->argv[1], &id) == 0 && id <= INT_MAX)
            job = jobs_find(&st->jobs, (int)id);
    }
    if (!job)
        puts("No such job");
    return job;
}

static int builtin_fg(ShellState *st, const AtomicCmd *cmd)
{
    Job *job = select_job(st, cmd);

    if (!job)
        return 1;
    puts(job->cmd_name);
    exec_foreground(st, job, 1);
    return 0;
}

static int builtin_bg(ShellState *st, const AtomicCmd *cmd)
{
    Job *job = select_job(st, cmd);

    if (!job)
        return 1;
    if (job->state == JOB_RUNNING) {
        puts("Job already running");
        return 1;
    }
    if (kill(-job->pgid, SIGCONT) != 0) {
        perror("bg");
        return 1;
    }
    job_mark_running(job);
    printf("[%d] %s &\n", job->job_id, job->cmd_name);
    return 0;
}

int is_builtin(const char *name)
{
    static const char *const names[] = {
        "hop", "reveal", "log", "activities", "ping", "fg", "bg"
    };
    size_t i;

    for (i = 0; i < sizeof names / sizeof names[0]; i++)
        if (strcmp(name, names[i]) == 0)
            return 1;
    return 0;
}

int run_builtin(ShellState *st, const AtomicCmd *cmd)
{
    const char *name = cmd->argv[0];

    if (strcmp(name, "hop") == 0)
        return builtin_hop(st, cmd);
    if (strcmp(name, "reveal") == 0)
        return builtin_reveal(st, cmd);
    if (strcmp(name, "log") == 0)
        return builtin_log(st, cmd);
    if (strcmp(name, "activities") == 0)
        return builtin_activities(st, cmd);
    if (strcmp(name, "ping") == 0)
        return builtin_ping(cmd);
    if (strcmp(name, "fg") == 0)
        return builtin_fg(st, cmd);
    return builtin_bg(st, cmd);
}
