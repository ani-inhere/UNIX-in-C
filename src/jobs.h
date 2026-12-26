#ifndef JOBS_H
#define JOBS_H

#include <stddef.h>
#include <sys/types.h>
#include <termios.h>

typedef enum { JOB_RUNNING, JOB_STOPPED } JobState;
typedef enum { PROC_RUNNING, PROC_STOPPED, PROC_DONE } ProcState;

typedef struct {
    pid_t pid;
    ProcState state;
} Process;

typedef struct {
    int job_id;
    pid_t pgid;
    Process *procs;
    size_t nprocs;
    char *cmd_name;
    JobState state;
    int last_status;
    int has_tmodes;
    struct termios tmodes;
} Job;

typedef struct {
    Job **items;
    size_t count;
    size_t cap;
    int last_id;
} JobTable;

Job *job_new(const char *cmd_name, size_t max_procs);
void job_add_process(Job *job, pid_t pid);
void job_free(Job *job);
void job_record(Job *job, pid_t pid, int status);
int job_is_done(const Job *job);
void job_mark_running(Job *job);

int jobs_add(JobTable *table, Job *job);
void jobs_remove(JobTable *table, Job *job);
Job *jobs_find(const JobTable *table, int job_id);
Job *jobs_latest(const JobTable *table);
void jobs_reap(JobTable *table);
void jobs_print_activities(const JobTable *table);
void jobs_kill_all(JobTable *table);

#endif
