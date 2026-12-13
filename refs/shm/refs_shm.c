/* refs_shm.c - see refs_shm.h. */

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#  define _POSIX_C_SOURCE 200809L   /* shm_open, ftruncate, snprintf */
#endif

#include "refs_shm.h"

#include <stdio.h>
#include <string.h>

static void set_error(refs_shm* h, const char* what, const char* detail)
{
    snprintf(h->error, sizeof h->error, "shared memory \"%s\": %s%s%s",
             h->name, what, detail ? ": " : "", detail ? detail : "");
}

static int init_handle(refs_shm* h, const char* name)
{
    memset(h, 0, sizeof *h);
    h->handle = -1;
    if (name == NULL || name[0] == '\0' || strlen(name) >= sizeof h->name) {
        snprintf(h->error, sizeof h->error, "shared memory: invalid name");
        return 0;
    }
    strcpy(h->name, name);
    return 1;
}

/* ========================================================================== */
#if defined(_WIN32)
/* ========================================================================== */

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

/* "/refs_mid1" -> "Local\refs_mid1" */
static void win_name(const char* name, char* out, size_t cap)
{
    while (*name == '/') ++name;
    snprintf(out, cap, "Local\\%s", name);
}

static void win_error(refs_shm* h, const char* what)
{
    char msg[160];
    DWORD e = GetLastError();
    FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, e, 0,
                   msg, sizeof msg, NULL);
    msg[strcspn(msg, "\r\n")] = '\0';
    set_error(h, what, msg);
}

int refs_shm_create(refs_shm* h, const char* name, size_t size)
{
    char wname[160];
    HANDLE m;
    if (!init_handle(h, name)) return 0;
    win_name(name, wname, sizeof wname);
    m = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE,
                           (DWORD)((unsigned long long)size >> 32), (DWORD)(size & 0xffffffffu),
                           wname);
    if (m == NULL) { win_error(h, "CreateFileMapping failed"); return 0; }
    h->base = MapViewOfFile(m, FILE_MAP_ALL_ACCESS, 0, 0, size);
    if (h->base == NULL) { win_error(h, "MapViewOfFile failed"); CloseHandle(m); return 0; }
    /* An existing mapping (a DCM still holds the old one) is reused: clear it. */
    memset(h->base, 0, size);
    h->handle = (intptr_t)m;
    h->size   = size;
    h->owner  = 1;
    return 1;
}

int refs_shm_attach(refs_shm* h, const char* name, size_t size)
{
    char wname[160];
    HANDLE m;
    MEMORY_BASIC_INFORMATION info;
    if (!init_handle(h, name)) return 0;
    win_name(name, wname, sizeof wname);
    m = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, wname);
    if (m == NULL) { win_error(h, "not found (is the sim running?)"); return 0; }
    h->base = MapViewOfFile(m, FILE_MAP_ALL_ACCESS, 0, 0, 0);
    if (h->base == NULL) { win_error(h, "MapViewOfFile failed"); CloseHandle(m); return 0; }
    if (VirtualQuery(h->base, &info, sizeof info) == 0 || info.RegionSize < size) {
        set_error(h, "smaller than expected (built from another config?)", NULL);
        UnmapViewOfFile(h->base); CloseHandle(m); h->base = NULL;
        return 0;
    }
    h->handle = (intptr_t)m;
    h->size   = size;
    return 1;
}

void refs_shm_close(refs_shm* h)
{
    if (h->base != NULL) UnmapViewOfFile(h->base);
    if (h->handle != -1 && h->handle != 0) CloseHandle((HANDLE)h->handle);
    h->base   = NULL;
    h->handle = -1;
    h->owner  = 0;
}

int refs_shm_exists(const char* name)
{
    char wname[160];
    HANDLE m;
    win_name(name, wname, sizeof wname);
    m = OpenFileMappingA(FILE_MAP_READ, FALSE, wname);
    if (m == NULL) return 0;
    CloseHandle(m);
    return 1;
}

/* ========================================================================== */
#else  /* POSIX */
/* ========================================================================== */

#include <errno.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

int refs_shm_create(refs_shm* h, const char* name, size_t size)
{
    int fd;
    void* p;
    if (!init_handle(h, name)) return 0;
    shm_unlink(name);   /* drop a stale block; DCMs still on it keep their (old) copy */
    fd = shm_open(name, O_CREAT | O_EXCL | O_RDWR, 0660);
    if (fd < 0) { set_error(h, "shm_open failed", strerror(errno)); return 0; }
    if (ftruncate(fd, (off_t)size) != 0) {
        set_error(h, "ftruncate failed", strerror(errno));
        close(fd); shm_unlink(name);
        return 0;
    }
    p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) {
        set_error(h, "mmap failed", strerror(errno));
        close(fd); shm_unlink(name);
        return 0;
    }
    /* ftruncate already zero-fills a new object. */
    h->base   = p;
    h->size   = size;
    h->owner  = 1;
    h->handle = fd;
    return 1;
}

int refs_shm_attach(refs_shm* h, const char* name, size_t size)
{
    int fd;
    struct stat st;
    void* p;
    if (!init_handle(h, name)) return 0;
    fd = shm_open(name, O_RDWR, 0);
    if (fd < 0) {
        set_error(h, errno == ENOENT ? "not found (is the sim running?)" : "shm_open failed",
                  errno == ENOENT ? NULL : strerror(errno));
        return 0;
    }
    if (fstat(fd, &st) != 0 || (size_t)st.st_size < size) {
        /* Also happens for a moment while the sim is between shm_open and ftruncate. */
        set_error(h, "smaller than expected (sim starting, or built from another config?)", NULL);
        close(fd);
        return 0;
    }
    p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) {
        set_error(h, "mmap failed", strerror(errno));
        close(fd);
        return 0;
    }
    h->base   = p;
    h->size   = size;
    h->handle = fd;
    return 1;
}

void refs_shm_close(refs_shm* h)
{
    if (h->base != NULL) munmap(h->base, h->size);
    if (h->handle >= 0) close((int)h->handle);
    if (h->owner) shm_unlink(h->name);
    h->base   = NULL;
    h->handle = -1;
    h->owner  = 0;
}

int refs_shm_exists(const char* name)
{
    int fd = shm_open(name, O_RDONLY, 0);
    if (fd < 0) return 0;
    close(fd);
    return 1;
}

#endif
