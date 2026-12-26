#ifndef SHELL_H
#define SHELL_H

#include "jobs.h"

#include <stddef.h>

#define LOG_MAX 15

typedef enum { REDIR_IN, REDIR_OUT, REDIR_APPEND } RedirType;

typedef struct {
    RedirType type;
    char *path;
} Redir;

typedef struct {
    char **argv;
    size_t argc;
    Redir *redirs;
    size_t nredirs;
} AtomicCmd;

typedef struct {
    AtomicCmd *atoms;
    size_t natoms;
    int is_bg;
    char *cmd_name;
} CmdGroup;

typedef struct ShellState ShellState;
typedef void (*ExecLineFn)(ShellState *st, const char *line);

struct ShellState {
    char *home_dir;
    char *prev_dir;
    char *log_path;
    char *log[LOG_MAX];
    size_t log_count;
    ExecLineFn exec_line;
    JobTable jobs;
    int is_subshell;
};

#endif
