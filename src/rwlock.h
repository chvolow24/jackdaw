/* A userspace RW lock using atomics.

   Although this is an RW lock, it should mainly by used
   for situations with 1-2 readers and 1 writer. E.g.,
   main thread updates a data structure, and the DSP thread
   reads it during playback. The writer (main) can block.
   
   Prefer lfqueue, shared arrays, shared value etc. where
   possible.
*/

#ifndef JDAW_RWLOCK_H
#define JDAW_RWLOCK_H

#include <stdatomic.h>
#include <stdbool.h>

typedef _Atomic int UsrRWLock;

bool rwlock_reader_trylock(UsrRWLock *lock);
void rwlock_reader_release(UsrRWLock *lock);

void rwlock_writer_acquire(UsrRWLock *lock);
void rwlock_writer_release(UsrRWLock *lock);

#endif
