/* refs_shm.h - thin shared-memory API for REFS (C and C++).
 *
 * Hides the OS primitives (POSIX shm_open/ftruncate/mmap, Windows
 * CreateFileMapping/MapViewOfFile) behind four calls. The cost is paid once,
 * at create/attach time: after that the caller works through the plain
 * pointer h.base (cast to the generated refs_shm_t), so every access is an
 * ordinary memory access, with no call or lock in between.
 *
 *   refs_shm h;
 *   if (!refs_shm_create(&h, "/refs_mid1", sizeof(refs_shm_t))) ...  // owner (the sim)
 *   if (!refs_shm_attach(&h, "/refs_mid1", sizeof(refs_shm_t))) ...  // a DCM
 *   refs_shm_t* shm = (refs_shm_t*)h.base;
 *   ...
 *   refs_shm_close(&h);   // unmaps; the owner also removes the name
 *
 * Names: POSIX style "/name". On Windows the leading '/' is dropped and the
 * mapping is created in the session namespace as "Local\name".
 *
 * Backends: POSIX (Linux, macOS) and Win32 (MinGW / MSVC), selected by _WIN32.
 * Both are tested: Linux (gcc 13, WSL) and Windows (MinGW 8.1).
 */
#ifndef REFS_SHM_H
#define REFS_SHM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct refs_shm {
    void*     base;        /* start of the mapping, NULL when closed          */
    size_t    size;        /* bytes mapped                                     */
    int       owner;       /* 1: created by this process (removes it on close) */
    intptr_t  handle;      /* POSIX fd / Win32 HANDLE                          */
    char      name[128];   /* name as given                                    */
    char      error[256];  /* why the last call failed                         */
} refs_shm;

/* Creates (or re-creates) a zero-filled shared memory block of `size` bytes
 * and maps it read/write. A stale block with the same name (e.g. left by a
 * crashed sim) is removed first. Returns 1 on success, 0 on failure (see h->error). */
int  refs_shm_create(refs_shm* h, const char* name, size_t size);

/* Maps an existing block read/write. Fails (returns 0) if it does not exist
 * yet or is smaller than `size`, so a DCM can retry until the sim is up. */
int  refs_shm_attach(refs_shm* h, const char* name, size_t size);

/* Unmaps. If this process created the block, its name is removed too (POSIX:
 * shm_unlink; Windows: the mapping goes away with its last handle). */
void refs_shm_close(refs_shm* h);

/* 1 if a block of that name exists right now (cheap probe for DCMs). */
int  refs_shm_exists(const char* name);

#ifdef __cplusplus
}
#endif

#endif /* REFS_SHM_H */
