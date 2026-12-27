#ifndef JDAW_SCHEDULE_H
#define JDAW_SCHEDULE_H

#include <time.h>
#include <stdbool.h>
#include <stdint.h>

#define MAX_SCHEDULED_FNS 128

typedef struct scheduled_fn {
    void (*fn)(void *arg);
    void *arg;
    bool free_arg_when_done;
    struct timespec scheduled_at;
    int64_t after_msec;
} ScheduledFn;

int64_t msec_since(struct timespec since);
int64_t usec_since(struct timespec since);

void schedule_main_msec(
    void (*fn)(void *),
    void *arg,
    bool free_arg_when_done,
    int64_t after_msec);

void schedule_main_iterate();

#endif
