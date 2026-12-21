// Parking threads on an address on the web (core.h), which is single-threaded (architecture.md, Threads on web): no
// other thread could ever move the word, so a wait returns at once, as cog_wait may for no reason, and a wake has no one
// to wake. The browser's main thread cannot block in any case.

#include "core/builtin/core.h"

void cog_wait(volatile uint32_t *, uint32_t) {}

void cog_wait_for(volatile uint32_t *, uint32_t, uint32_t) {}

void cog_wake_one(volatile uint32_t *) {}

void cog_wake_all(volatile uint32_t *) {}
