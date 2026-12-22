// The lock between the game's threads and a client's own (base.h), a word to park on as core's mutex is.

#include "core/builtin/core.h"
#include "network/builtin/base/base.h"

// One that finds the lock taken marks it contended and parks, so an unlock wakes a thread only when one may be parked.
enum { unlocked, locked, contended };

void cog_network_lock(uint32_t *lock) {
    uint32_t state = unlocked;
    if (__atomic_compare_exchange_n(lock, &state, locked, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return;
    while (__atomic_exchange_n(lock, contended, __ATOMIC_ACQUIRE) != unlocked) cog_wait(lock, contended);
}

void cog_network_unlock(uint32_t *lock) {
    if (__atomic_exchange_n(lock, unlocked, __ATOMIC_RELEASE) == contended) cog_wake_one(lock);
}
