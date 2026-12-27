// Threads on Linux, Android, macOS and iOS (core.h). Windows' are in windows/thread.c.

// sysconf's _SC_NPROCESSORS_ONLN and pthread_setname_np, which glibc declares under -std=c23 only when asked, before
// the first header.
#define _GNU_SOURCE

#include "core/builtin/core.h"
#include "cog.h"
#include "core/api.h"

#include <pthread.h>
#include <stdio.h>
#include <unistd.h>

uint32_t cog_cpu_count(void) {
    long count = sysconf(_SC_NPROCESSORS_ONLN);
    return count > 0 ? (uint32_t)count : 1;
}

// What a new thread runs, handed to it and freed there.
struct start {
    void (*fn)(void *arg);
    void *arg;
    char name[16];
};

static void *thread_main(void *start) {
    struct start s = *(struct start *)start;
    core_api->free(start);
#ifdef __APPLE__
    pthread_setname_np(s.name);
#else
    pthread_setname_np(pthread_self(), s.name);
#endif
    s.fn(s.arg);
    return nullptr;
}

bool cog_thread_start(const char *name, void (*fn)(void *arg), void *arg) {
    struct start *start = core_api->alloc(sizeof *start);
    *start = (struct start){.fn = fn, .arg = arg};
    snprintf(start->name, sizeof start->name, "%s", name);
    pthread_t thread;
    if (pthread_create(&thread, nullptr, thread_main, start) != 0) {
        core_api->free(start);
        return false;
    }
    pthread_detach(thread);
    return true;
}
