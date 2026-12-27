#include <schedule.h>
#include <stdio.h>
#include <stdlib.h>
#include "session.h"

int64_t usec_since(struct timespec since)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
        perror("clock_gettime\n");
        return -1;
    }
    int64_t usec_coarse = 1000000 * ((int64_t)now.tv_sec - since.tv_sec);
    return usec_coarse + ((int64_t)now.tv_nsec - since.tv_nsec) / 1000;
}

int64_t msec_since(struct timespec since)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
        perror("clock_gettime\n");
        return -1;
    }
    int64_t msec_coarse = 1000 * ((int64_t)now.tv_sec - since.tv_sec);
    return msec_coarse + ((int64_t)now.tv_nsec - since.tv_nsec) / 1000000;
}

void schedule_main_msec(
    void (*fn)(void *),
    void *arg,
    bool free_arg_when_done,
    int64_t after_msec)
{
    MAIN_THREAD_ONLY("schedule_main_msec");
    Session *session = session_get();
    if (session->queued_ops.num_scheduled_fns >= MAX_SCHEDULED_FNS) {
        log_tmp(LOG_WARN, "%d/%d fns scheduled (queue full)\n", session->queued_ops.num_scheduled_fns, MAX_SCHEDULED_FNS);
        return;
    }
    ScheduledFn *sfn = malloc(sizeof(ScheduledFn));
    sfn->fn = fn;
    sfn->arg = arg;
    sfn->free_arg_when_done = free_arg_when_done;
    sfn->after_msec = after_msec;
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
        log_tmp(LOG_ERROR, "Clock gettime failed\n");
    }
    sfn->scheduled_at = now;
    session->queued_ops.main_thread_scheduled[session->queued_ops.num_scheduled_fns++] = sfn;
}

void schedule_main_iterate()
{
    MAIN_THREAD_ONLY("schedule_main_iterate");
    Session *session = session_get();
    int i=0;
    int count_before = session->queued_ops.num_scheduled_fns;
    if (count_before == 0) return;
    while (i < session->queued_ops.num_scheduled_fns) {
        ScheduledFn *sfn = session->queued_ops.main_thread_scheduled[i];
        if (msec_since(sfn->scheduled_at) > sfn->after_msec) {
            /* Execute and remove from list */
            sfn->fn(sfn->arg);
            if (sfn->free_arg_when_done) {
                free(sfn->arg);
            }
            free(sfn);
            if (i < session->queued_ops.num_scheduled_fns - 1) {
                memmove(
                    session->queued_ops.main_thread_scheduled + i,
                    session->queued_ops.main_thread_scheduled + i + 1,
                    sizeof(ScheduledFn *) * (session->queued_ops.num_scheduled_fns - i - 1));
            }
            session->queued_ops.num_scheduled_fns--;
        } else {
            i++;
        }
    }
    log_tmp(LOG_INFO, "Executed %d/%d scheduled fns\n", count_before - session->queued_ops.num_scheduled_fns, count_before);
}


