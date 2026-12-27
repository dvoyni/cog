// Threads on Windows (core.h). The others' are in posix/thread.c.

#include "core/builtin/core.h"
#include "cog.h"
#include "core/api.h"

#include <stdio.h>
#include <windows.h>

uint32_t cog_cpu_count(void) {
    DWORD count = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    return count ? (uint32_t)count : 1;
}

// What a new thread runs, handed to it and freed there.
struct start {
    void (*fn)(void *arg);
    void *arg;
    char name[16];
};

static DWORD WINAPI thread_main(void *start) {
    struct start s = *(struct start *)start;
    core_api->free(start);
    wchar_t name[sizeof s.name];
    MultiByteToWideChar(CP_UTF8, 0, s.name, -1, name, sizeof s.name);
    SetThreadDescription(GetCurrentThread(), name);
    s.fn(s.arg);
    return 0;
}

bool cog_thread_start(const char *name, void (*fn)(void *arg), void *arg) {
    struct start *start = core_api->alloc(sizeof *start);
    *start = (struct start){.fn = fn, .arg = arg};
    snprintf(start->name, sizeof start->name, "%s", name);
    HANDLE thread = CreateThread(nullptr, 0, thread_main, start, 0, nullptr);
    if (!thread) {
        core_api->free(start);
        return false;
    }
    CloseHandle(thread);
    return true;
}
