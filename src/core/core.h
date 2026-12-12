// core's private header: what core offers the other modules. Every cog source includes it, so it checks the build's promises too.

#ifndef COG_CORE_H
#define COG_CORE_H

// What build.zig promises every cog source, checked where they compile.

static_assert(__STDC_VERSION__ >= 202311L, "cog's sources are C23");

#if defined(__wasm__) && !defined(COG_SINGLE_THREAD)
#error "the web build is always single-threaded"
#endif

#include <stdint.h>

// Parking threads on a 32-bit word, for the mutex and idle workers: a futex on Linux and Android, WaitOnAddress on
// Windows, a table of condition variables keyed by address on Apple. Native only: the web has no threads to park.
//
// cog_wait parks the calling thread while *address holds expected. It may also return for no reason, so the caller
// reads the word again. cog_wake_one and cog_wake_all wake one, or every, thread parked on address.

void cog_wait(volatile uint32_t *address, uint32_t expected);
void cog_wake_one(volatile uint32_t *address);
void cog_wake_all(volatile uint32_t *address);

#endif // COG_CORE_H
