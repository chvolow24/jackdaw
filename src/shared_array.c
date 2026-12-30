#include <stdlib.h>
#include <string.h>

#include "error.h"
#include "log.h"
#include "session.h"
#include "shared_array.h"
#include "thread_safety.h"

#ifdef TESTBUILD
void sa_debug_guard_thread_access(SharedArray *sa)
{
    /* if (!sa->__init) { */
    /*     error_exit( */
    /*         "Shared array \"%s\" is not initialized\n", sa->__init); */
    /* } */
    enum jdaw_thread current = current_thread();
    if (current == JDAW_THREAD_MAIN) return;
    for (int i=0; i<sa->num_user_threads; i++) {
        if (sa->user_threads[i] == current) return;
    }
    /* Current thread not found in list */
    error_exit(
        "Thread %s tried unauthorized access to \"%s\"\n",
        get_thread_name(current),
        sa->__name);             
}
#else
#define sa_debug_guard_thread_access(sa)
#endif

void sa_init_real(
    SharedArray *sa,
    size_t el_size,
    const enum jdaw_thread *user_threads,
    int num_user_threads)
{
    sa->el_size = el_size;
    memcpy(sa->user_threads, user_threads, num_user_threads * sizeof(enum jdaw_thread));
    sa->num_user_threads = num_user_threads;
    sa->data = malloc(sizeof(SAPayload));
    sa->data->len = 0;
    sa->data->free_scheduled = false;
    #ifdef TESTBUILD
    sa->__init = true;
    #endif
}

static void schedule_free(SharedArray *sa, SAPayload *old_data)
{
    bool expected = false;
    if (!atomic_compare_exchange_strong(&old_data->free_scheduled, &expected, true)) {
        log_tmp(LOG_WARN, "Multiple calls to 'schedule_free' on SA payload %p; consider reviewing usage\n", old_data);
        return;
    }
    session_schedule_free(
        old_data,
        sa->user_threads,
        sa->num_user_threads,
        NULL);
}

struct sa_data sa_get_rdonly(SharedArray *sa)
{
    sa_debug_guard_thread_access(sa);
    struct sa_data ret = {0};
    ret.__payload = atomic_load_explicit(&sa->data, memory_order_acquire);
    if (!ret.__payload) {
        ret.len = 0;
    } else {
        ret.len = ret.__payload->len;
    }
    ret.__rdonly = true;
    ret.sa = sa;
    return ret;
}

struct sa_data sa_get_wr(SharedArray *sa)
{
    sa_debug_guard_thread_access(sa);
    struct sa_data ret = {0};
    #ifdef TESTBUILD
    if (sa->__thread_unclosed_write[current_thread()]) {
        error_exit("call to sa_get_wr on unclosed sa in thread %s. Prev bt: \n%s\n", get_current_thread_name(), sa->prev_wr_bt[current_thread()]);
        return ret;
    }
    snprint_backtrace(sa->prev_wr_bt[current_thread()], SHARED_ARRAY_BACKTRACE_MAX_LEN - 1);
    #endif

    ret.__payload = atomic_load_explicit(&sa->data, memory_order_acquire);
    ret.len = ret.__payload->len;
    /* ret.__array = ret.__data + sizeof(int32_t); */
    ret.__rdonly = false;
    ret.sa = sa;
    sa->__thread_unclosed_write[current_thread()] = true;
    return ret;
}

void sa_copy(const struct sa_data *sd, void *dst, int32_t len)
{
    if (sd->__rdonly) {
        log_tmp(LOG_WARN, "called sa_copy on a read-only shared array data\n");
    }
    memcpy(dst, sd->__payload->arr, len * sd->sa->el_size);
}

void sa_copy_rdonly(const struct sa_data *sd, void *dst, int32_t len)
{
    memcpy(dst, sd->__payload->arr, len * sd->sa->el_size);
}

/* If exit early after call to sa_get_wr, use this to signal that
   we no longer intend to sa_set */
void sa_discard(const struct sa_data *old_data)
{
    old_data->sa->__thread_unclosed_write[current_thread()] = false;
}

void sa_set(const struct sa_data *old_data, void *new_array, int32_t new_len)
{
    if (!old_data) {
        log_tmp(LOG_ERROR, "shared_array_set: old sa_data MUST be returned to SA\n");
        return;
    }
    if (old_data->__rdonly) {
        log_tmp(LOG_ERROR, "attempting to 'set' read-only shared array data\n");
        return;
    }
    SAPayload *new_data = malloc(sizeof(SAPayload) + old_data->sa->el_size * new_len);
    new_data->free_scheduled = false;
    new_data->len = new_len;
    if (new_len > 0) {
        memcpy(new_data->arr, new_array, old_data->sa->el_size * new_len);
    }    
    atomic_store_explicit(&old_data->sa->data, new_data, memory_order_release);
    schedule_free(old_data->sa, old_data->__payload);
    old_data->sa->__thread_unclosed_write[current_thread()] = false;
}


void sa_append(SharedArray *sa, const void *item_addr)
{
    SAPayload *old_data = atomic_load_explicit(&sa->data, memory_order_acquire);
    int32_t old_len = old_data->len;
    int32_t new_len = old_len + 1;
    uint8_t *old_array = old_data->arr;
    SAPayload *new_data = malloc(sizeof(SAPayload) + new_len * sa->el_size);
    new_data->free_scheduled = false;
    uint8_t *new_array = new_data->arr;
    if (new_len > 0) {
        memcpy(new_array, old_array, sa->el_size * old_len);
    }
    memcpy((uint8_t *)new_array + (sa->el_size * old_len), item_addr, sa->el_size);
    new_data->len = new_len;
    
    atomic_store_explicit(&sa->data, new_data, memory_order_release);

    schedule_free(sa, old_data);
}

int32_t sa_len(SharedArray *sa)
{
    SAPayload *data = atomic_load_explicit(&sa->data, memory_order_acquire);
    return data->len;
}

/* To be placed in a "while" loop */
const void *sa_iter(struct sa_data *data)
{
    if (data->__iter >= data->len) {
        data->__iter = 0;
        return NULL;
    }
    return (uint8_t *)data->__payload->arr + data->__iter++ * data->sa->el_size;
}

const void *sa_at(const struct sa_data *data, int32_t index)
{
    return (uint8_t *)data->__payload->arr + index * data->sa->el_size;
}


void sa_deinit(SharedArray *sa)
{
    MAIN_THREAD_ONLY(sa_deinit);
    for (int i=0; i<sa->num_user_threads; i++) {
        enum jdaw_thread t = sa->user_threads[i];
        if (thread_is_active(t) && t != JDAW_THREAD_MAIN) {
            log_tmp(LOG_ERROR, "Attempt to deinit shared array with active user thread (%s)\n", get_thread_name(t));
        }
    }
    free(sa->data);
}
