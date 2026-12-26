#ifndef EXEC_H
#define EXEC_H

#include "jobs.h"
#include "parser.h"
#include "shell.h"

void execute_list(ShellState *st, const CmdList *list);

void exec_foreground(ShellState *st, Job *job, int resume);

#endif
