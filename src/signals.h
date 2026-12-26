#ifndef SIGNALS_H
#define SIGNALS_H

#include "jobs.h"

#include <signal.h>
#include <sys/types.h>

int signals_init(void);
void signals_child_reset(const sigset_t *old_mask);
void signals_block(sigset_t *old_mask);
void signals_restore(const sigset_t *old_mask);
void signals_set_foreground(pid_t pgid);
void signals_logout(JobTable *jobs);

int terminal_interactive(void);
void terminal_give(pid_t pgid);
void terminal_reclaim(Job *job);
void terminal_resume(const Job *job);
void terminal_close(void);

#endif
