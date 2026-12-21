// Atomics and the mutex (api.md, Sync; architecture.md, Threading).

#include "core/builtin/core.h"
#include "cog.h"

// Whether p can take an atomic, failing the call if not.
static bool atomic_ok(const char *call, volatile uint64_t *p) {
    if (!p) {
        core_fail_at_call(call, "p is NULL");
        return false;
    }
    if ((uintptr_t)p % 8 != 0) {
        core_fail_at_call(call, "p (%p) is not 8-byte aligned", (void *)p);
        return false;
    }
    return true;
}

uint64_t core_atomic_load(volatile uint64_t *p) {
    if (!atomic_ok("core_api->atomic_load", p)) return 0;
    return __atomic_load_n(p, __ATOMIC_SEQ_CST);
}

void core_atomic_store(volatile uint64_t *p, uint64_t v) {
    if (!atomic_ok("core_api->atomic_store", p)) return;
    __atomic_store_n(p, v, __ATOMIC_SEQ_CST);
}

uint64_t core_atomic_add(volatile uint64_t *p, uint64_t v) {
    if (!atomic_ok("core_api->atomic_add", p)) return 0;
    return __atomic_fetch_add(p, v, __ATOMIC_SEQ_CST);
}

bool core_atomic_cas(volatile uint64_t *p, uint64_t expected, uint64_t desired) {
    if (!atomic_ok("core_api->atomic_cas", p)) return false;
    return __atomic_compare_exchange_n(p, &expected, desired, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

// The mutex's word, as in Drepper's "Futexes Are Tricky": a locker that finds the mutex taken marks it contended
// and parks, so an unlock wakes a thread only when one may be parked. In single-thread mode the word stays unlocked.
enum { unlocked, locked, contended };

void core_mutex_lock(cog_mutex *mutex) {
    if (!mutex) {
        core_fail_at_call("core_api->mutex_lock", "mutex is NULL");
        return;
    }
#ifndef COG_SINGLE_THREAD
    uint32_t state = unlocked;
    if (__atomic_compare_exchange_n(&mutex->state, &state, locked, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
        return;
    if (state != contended) state = __atomic_exchange_n(&mutex->state, contended, __ATOMIC_ACQUIRE);
    while (state != unlocked) {
        cog_wait(&mutex->state, contended);
        state = __atomic_exchange_n(&mutex->state, contended, __ATOMIC_ACQUIRE);
    }
#endif
}

bool core_mutex_try_lock(cog_mutex *mutex) {
    if (!mutex) {
        core_fail_at_call("core_api->mutex_try_lock", "mutex is NULL");
        return false;
    }
#ifdef COG_SINGLE_THREAD
    return true;
#else
    uint32_t state = unlocked;
    return __atomic_compare_exchange_n(&mutex->state, &state, locked, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
#endif
}

void core_mutex_unlock(cog_mutex *mutex) {
    if (!mutex) {
        core_fail_at_call("core_api->mutex_unlock", "mutex is NULL");
        return;
    }
#ifndef COG_SINGLE_THREAD
    if (__atomic_exchange_n(&mutex->state, unlocked, __ATOMIC_RELEASE) == contended) cog_wake_one(&mutex->state);
#endif
}
