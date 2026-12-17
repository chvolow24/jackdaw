#include "error.h"
#include "rwlock.h"
#include "log.h"

/* Note: reader does wait for a successful increment;
   reader could block if multiple reader concurrent access */
bool rwlock_reader_trylock(UsrRWLock *lock)
{
    int expected = atomic_load_explicit(lock, memory_order_relaxed);
    do {
        if (expected < 0) return false;
    } while (!atomic_compare_exchange_strong_explicit(
                lock,
                &expected,
                expected + 1,
                memory_order_acquire,
                memory_order_relaxed));
    return true;
}

void rwlock_reader_release(UsrRWLock *lock)
{
    int old = atomic_fetch_sub_explicit(lock, 1, memory_order_release);
    if (old <= 0) {
        error_exit("Reader attempted decrement on lock of value %d\n", old);
    }

}

/* Blocks */
void rwlock_writer_acquire(UsrRWLock *lock)
{
    int expected;
    do {
        expected = 0;
    } while (!atomic_compare_exchange_weak_explicit(
                 lock,
                 &expected,
                 -1,
                 memory_order_acquire,
                 memory_order_relaxed));
}

void rwlock_writer_release(UsrRWLock *lock)
{
    int expected = -1;
    if (!atomic_compare_exchange_strong_explicit(
            lock,
            &expected,
            0,
            memory_order_release,
            memory_order_relaxed)) {
        log_tmp(LOG_ERROR, "Writer released a lock that was not acquired\n");
    }
}

