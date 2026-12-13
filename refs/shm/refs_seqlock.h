/* refs_seqlock.h - single-writer sequence lock for blocks in shared memory (C and C++).
 *
 * Each DCM block in the mega struct has one writer (the sim for "toDcm", the
 * DCM for "fromDcm") and any number of readers. The writer never waits; a
 * reader copies the block and retries if the writer was in the middle of an
 * update, so a reader never sees half of one frame and half of another.
 *
 *   writer:  refs_seq_write_begin(&b->seq);  ...fill b->data...;  refs_seq_write_end(&b->seq);
 *   reader:  if (refs_seq_read(&b->seq, &local, &b->data, sizeof local, 100)) use(local);
 *
 * seq is even when the block is stable and odd while it is being written; it
 * also counts updates (seq / 2), so a reader can tell whether anything changed.
 *
 * Uses the GCC/Clang __atomic builtins, which gcc, g++ and MinGW all provide,
 * so the same header works in .c and .cpp DCMs. Lock-free on x86-64.
 */
#ifndef REFS_SEQLOCK_H
#define REFS_SEQLOCK_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#if !defined(__GNUC__) && !defined(__clang__)
#  error "refs_seqlock.h needs the GCC __atomic builtins (gcc, g++, MinGW, clang)"
#endif

typedef struct refs_seq {
    uint32_t seq;    /* odd = write in progress */
    uint32_t pad_;   /* keeps the data that follows 8-byte aligned */
} refs_seq;

static inline void refs_seq_write_begin(refs_seq* s)
{
    uint32_t v = __atomic_load_n(&s->seq, __ATOMIC_RELAXED);
    __atomic_store_n(&s->seq, v + 1u, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);   /* seq odd is visible before any data store */
}

static inline void refs_seq_write_end(refs_seq* s)
{
    uint32_t v = __atomic_load_n(&s->seq, __ATOMIC_RELAXED);
    __atomic_store_n(&s->seq, v + 1u, __ATOMIC_RELEASE);   /* data stores visible before seq even */
}

/* Current sequence value (even = stable). Use it to see whether a block changed. */
static inline uint32_t refs_seq_load(const refs_seq* s)
{
    return __atomic_load_n(&s->seq, __ATOMIC_ACQUIRE);
}

/* Copies `size` bytes from src (the shared block's data) to dst, consistently.
 * Retries while a write is in progress, up to max_tries times.
 * Returns the (even) sequence value of the copy, or 0 if the block has never
 * been written or no clean copy was obtained. */
static inline uint32_t refs_seq_read(const refs_seq* s, void* dst, const void* src, size_t size,
                                     int max_tries)
{
    int i;
    for (i = 0; i < max_tries; ++i) {
        uint32_t v1 = __atomic_load_n(&s->seq, __ATOMIC_ACQUIRE);
        uint32_t v2;
        if (v1 & 1u) {
#if defined(__x86_64__) || defined(__i386__)
            __builtin_ia32_pause();
#endif
            continue;
        }
        memcpy(dst, src, size);
        __atomic_thread_fence(__ATOMIC_ACQUIRE);   /* data loads complete before re-reading seq */
        v2 = __atomic_load_n(&s->seq, __ATOMIC_RELAXED);
        if (v1 == v2) return v1;
    }
    return 0;
}

#endif /* REFS_SEQLOCK_H */
