// Threads on Windows (core.h). The others' are in posix/thread.c.

#include "core/builtin/core.h"
#include "cog.h"
#include "core/api.h"

#include <windows.h>

uint32_t cog_cpu_count(void) {
    DWORD count = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    return count ? (uint32_t)count : 1;
}

// What a new thread runs, handed to it and freed there.
struct start {
    void (*fn)(void *arg);
    void *arg;
};

static DWORD WINAPI thread_main(void *start) {
    struct start s = *(struct start *)start;
    core_api->free(start);
    s.fn(s.arg);
    return 0;
}

bool cog_thread_start(void (*fn)(void *arg), void *arg) {
    struct start *start = core_api->alloc(sizeof *start);
    *start = (struct start){fn, arg};
    HANDLE thread = CreateThread(nullptr, 0, thread_main, start, 0, nullptr);
    if (!thread) {
        core_api->free(start);
        return false;
    }
    CloseHandle(thread);
    return true;
}
