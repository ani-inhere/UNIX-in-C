#ifndef BUILTINS_H
#define BUILTINS_H

#include "parser.h"
#include "shell.h"

int is_builtin(const char *name);
int run_builtin(ShellState *st, const AtomicCmd *cmd);

int log_init(ShellState *st);
void log_add(ShellState *st, const char *line, const CmdList *list);
void log_free(ShellState *st);

#endif
