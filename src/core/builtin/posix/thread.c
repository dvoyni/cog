// Threads on Linux, Android, macOS and iOS (core.h). Windows' are in windows/thread.c.

// sysconf's _SC_NPROCESSORS_ONLN, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "core/builtin/core.h"
#include "cog.h"
#include "core/api.h"

#include <pthread.h>
#include <unistd.h>

uint32_t cog_cpu_count(void) {
    long count = sysconf(_SC_NPROCESSORS_ONLN);
    return count > 0 ? (uint32_t)count : 1;
}

// What a new thread runs, handed to it and freed there.
struct start {
    void (*fn)(void *arg);
    void *arg;
};

static void *thread_main(void *start) {
    struct start s = *(struct start *)start;
    core_api->free(start);
    s.fn(s.arg);
    return nullptr;
}

bool cog_thread_start(void (*fn)(void *arg), void *arg) {
    struct start *start = core_api->alloc(sizeof *start);
    *start = (struct start){fn, arg};
    pthread_t thread;
    if (pthread_create(&thread, nullptr, thread_main, start) != 0) {
        core_api->free(start);
        return false;
    }
    pthread_detach(thread);
    return true;
}
