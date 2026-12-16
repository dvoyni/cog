// Threads, the core count and sleeping for core's tests, on POSIX and Windows. The web has none of them: its tests
// skip first. On Linux, a test including it defines _DEFAULT_SOURCE before its first header, for nanosleep and sysconf.

#pragma once

#if !defined(__wasm__)

#if defined(_WIN32)
#include <windows.h>
#else
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#endif

typedef void (*thread_fn)(int index);

// What each thread runs: fn with the thread's index.
struct thread_start {
    thread_fn fn;
    int index;
};

#if defined(_WIN32)
static DWORD WINAPI thread_main(void *start) {
    struct thread_start *s = start;
    s->fn(s->index);
    return 0;
}
#else
static void *thread_main(void *start) {
    struct thread_start *s = start;
    s->fn(s->index);
    return nullptr;
}
#endif

constexpr int max_threads = 8;

// Runs fn(0) to fn(count - 1) on count threads at once, up to max_threads, and waits for them all. False if a thread
// could not start; those that did are still waited for.
static bool run_threads(int count, thread_fn fn) {
    struct thread_start starts[max_threads];
    int n = 0;
#if defined(_WIN32)
    HANDLE handles[max_threads];
    for (; n < count && n < max_threads; n++) {
        starts[n] = (struct thread_start){fn, n};
        handles[n] = CreateThread(nullptr, 0, thread_main, &starts[n], 0, nullptr);
        if (!handles[n]) break;
    }
    WaitForMultipleObjects((DWORD)n, handles, TRUE, INFINITE);
    for (int i = 0; i < n; i++) CloseHandle(handles[i]);
#else
    pthread_t handles[max_threads];
    for (; n < count && n < max_threads; n++) {
        starts[n] = (struct thread_start){fn, n};
        if (pthread_create(&handles[n], nullptr, thread_main, &starts[n]) != 0) break;
    }
    for (int i = 0; i < n; i++) pthread_join(handles[i], nullptr);
#endif
    return n == count;
}

// The CPU cores the system has online, as the system reports them.
static int core_count(void) {
#if defined(_WIN32)
    return (int)GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
#else
    return (int)sysconf(_SC_NPROCESSORS_ONLN);
#endif
}

static void sleep_ms(int ms) {
#if defined(_WIN32)
    Sleep((DWORD)ms);
#else
    struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000000};
    while (nanosleep(&t, &t) != 0) {}
#endif
}

#endif
