#define _POSIX_C_SOURCE 200809L

#include "jobs.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>

Job *job_new(const char *cmd_name, size_t max_procs)
{
    Job *job = calloc(1, sizeof *job);

    if (!job)
        return NULL;
    job->procs = calloc(max_procs, sizeof *job->procs);
    job->cmd_name = strdup(cmd_name);
    if (!job->procs || !job->cmd_name) {
        job_free(job);
        return NULL;
    }
    job->state = JOB_RUNNING;
    return job;
}

void job_add_process(Job *job, pid_t pid)
{
    job->procs[job->nprocs].pid = pid;
    job->procs[job->nprocs].state = PROC_RUNNING;
    job->nprocs++;
}

void job_free(Job *job)
{
    if (!job)
        return;
    free(job->procs);
    free(job->cmd_name);
    free(job);
}

static void update_state(Job *job)
{
    size_t i;
    int stopped = 0;

    for (i = 0; i < job->nprocs; i++) {
        if (job->procs[i].state == PROC_RUNNING) {
            job->state = JOB_RUNNING;
            return;
        }
        if (job->procs[i].state == PROC_STOPPED)
            stopped = 1;
    }
    if (stopped)
        job->state = JOB_STOPPED;
}

void job_record(Job *job, pid_t pid, int status)
{
    size_t i;

    for (i = 0; i < job->nprocs; i++) {
        if (job->procs[i].pid != pid || job->procs[i].state == PROC_DONE)
            continue;
        if (WIFSTOPPED(status)) {
            job->procs[i].state = PROC_STOPPED;
        } else if (WIFCONTINUED(status)) {
            job->procs[i].state = PROC_RUNNING;
        } else {
            job->procs[i].state = PROC_DONE;
            if (i + 1 == job->nprocs)
                job->last_status = status;
        }
        update_state(job);
        return;
    }
}

int job_is_done(const Job *job)
{
    size_t i;

    for (i = 0; i < job->nprocs; i++)
        if (job->procs[i].state != PROC_DONE)
            return 0;
    return 1;
}

void job_mark_running(Job *job)
{
    size_t i;

    for (i = 0; i < job->nprocs; i++)
        if (job->procs[i].state == PROC_STOPPED)
            job->procs[i].state = PROC_RUNNING;
    job->state = JOB_RUNNING;
}

int jobs_add(JobTable *table, Job *job)
{
    if (table->count == table->cap) {
        size_t cap = table->cap ? table->cap * 2 : 8;
        Job **items = realloc(table->items, cap * sizeof *items);
        if (!items)
            return -1;
        table->items = items;
        table->cap = cap;
    }
    job->job_id = ++table->last_id;
    table->items[table->count++] = job;
    return 0;
}

void jobs_remove(JobTable *table, Job *job)
{
    size_t i;

    for (i = 0; i < table->count; i++) {
        if (table->items[i] != job)
            continue;
        memmove(&table->items[i], &table->items[i + 1],
                (table->count - i - 1) * sizeof table->items[0]);
        table->count--;
        job_free(job);
        return;
    }
}

Job *jobs_find(const JobTable *table, int job_id)
{
    size_t i;

    for (i = 0; i < table->count; i++)
        if (table->items[i]->job_id == job_id)
            return table->items[i];
    return NULL;
}

Job *jobs_latest(const JobTable *table)
{
    return table->count ? table->items[table->count - 1] : NULL;
}

static Job *find_by_pid(const JobTable *table, pid_t pid)
{
    size_t i, p;

    for (i = 0; i < table->count; i++)
        for (p = 0; p < table->items[i]->nprocs; p++)
            if (table->items[i]->procs[p].pid == pid &&
                table->items[i]->procs[p].state != PROC_DONE)
                return table->items[i];
    return NULL;
}

void jobs_reap(JobTable *table)
{
    for (;;) {
        int status;
        pid_t pid = waitpid(-1, &status, WNOHANG | WUNTRACED | WCONTINUED);
        Job *job;

        if (pid < 0 && errno == EINTR)
            continue;
        if (pid <= 0)
            break;

        job = find_by_pid(table, pid);
        if (!job)
            continue;
        job_record(job, pid, status);
        if (job_is_done(job)) {
            int ok = WIFEXITED(job->last_status) &&
                     WEXITSTATUS(job->last_status) == 0;
            printf("%s with pid %ld exited %s\n", job->cmd_name,
                   (long)job->pgid, ok ? "normally" : "abnormally");
            jobs_remove(table, job);
        }
    }
    fflush(stdout);
}

static int cmp_jobs(const void *a, const void *b)
{
    const Job *x = *(Job *const *)a;
    const Job *y = *(Job *const *)b;
    int order = strcmp(x->cmd_name, y->cmd_name);

    return order ? order : x->job_id - y->job_id;
}

void jobs_print_activities(const JobTable *table)
{
    Job **list;
    size_t i;

    if (table->count == 0)
        return;
    list = malloc(table->count * sizeof *list);
    if (!list) {
        perror("activities");
        return;
    }
    memcpy(list, table->items, table->count * sizeof *list);
    qsort(list, table->count, sizeof *list, cmp_jobs);
    for (i = 0; i < table->count; i++)
        printf("[%ld] : %s - %s\n", (long)list[i]->pgid,
               list[i]->cmd_name,
               list[i]->state == JOB_STOPPED ? "Stopped" : "Running");
    free(list);
}

void jobs_kill_all(JobTable *table)
{
    size_t i, p;

    for (i = 0; i < table->count; i++)
        kill(-table->items[i]->pgid, SIGKILL);

    for (i = 0; i < table->count; i++) {
        Job *job = table->items[i];

        for (p = 0; p < job->nprocs; p++) {
            if (job->procs[p].state == PROC_DONE)
                continue;
            while (waitpid(job->procs[p].pid, NULL, 0) < 0 && errno == EINTR)
                ;
        }
        job_free(job);
    }
    free(table->items);
    table->items = NULL;
    table->count = 0;
    table->cap = 0;
}
