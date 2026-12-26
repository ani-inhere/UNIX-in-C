#ifndef PROMPT_H
#define PROMPT_H

#include "shell.h"

char *get_cwd_dup(void);
void print_prompt(const ShellState *st);

#endif
