// Parking threads on an address on Linux and Android: a private futex (core.h). Apple's way is in apple/wait.c.

// syscall, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "core/builtin/core.h"

#if defined(__linux__)

#include <limits.h>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

void cog_wait(volatile uint32_t *address, uint32_t expected) {
    syscall(SYS_futex, address, FUTEX_WAIT_PRIVATE, expected, nullptr, nullptr, 0);
}

void cog_wait_for(volatile uint32_t *address, uint32_t expected, uint32_t milliseconds) {
    // FUTEX_WAIT's timeout is relative.
    struct timespec timeout = {milliseconds / 1000, (long)(milliseconds % 1000) * 1000000};
    syscall(SYS_futex, address, FUTEX_WAIT_PRIVATE, expected, &timeout, nullptr, 0);
}

static void wake(volatile uint32_t *address, int count) {
    syscall(SYS_futex, address, FUTEX_WAKE_PRIVATE, count, nullptr, nullptr, 0);
}

void cog_wake_one(volatile uint32_t *address) {
    wake(address, 1);
}

void cog_wake_all(volatile uint32_t *address) {
    wake(address, INT_MAX);
}

#endif
