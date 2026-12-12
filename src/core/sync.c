// Atomics and the mutex (api.md, Sync; architecture.md, Threading).

#include "core/core.h"
#include "cog.h"

// Whether p can take an atomic, logging why not under the call's name.
static bool atomic_ok(const char *call, volatile uint64_t *p) {
    if (!p) {
        cog_log(COG_LOG_ERROR, "%s: p is NULL", call);
        return false;
    }
    if ((uintptr_t)p % 8 != 0) {
        cog_log(COG_LOG_ERROR, "%s: p (%p) is not 8-byte aligned", call, (void *)p);
        return false;
    }
    return true;
}

uint64_t cog_atomic_load(volatile uint64_t *p) {
    if (!atomic_ok("cog_atomic_load", p)) return 0;
    return __atomic_load_n(p, __ATOMIC_SEQ_CST);
}

void cog_atomic_store(volatile uint64_t *p, uint64_t v) {
    if (!atomic_ok("cog_atomic_store", p)) return;
    __atomic_store_n(p, v, __ATOMIC_SEQ_CST);
}

uint64_t cog_atomic_add(volatile uint64_t *p, uint64_t v) {
    if (!atomic_ok("cog_atomic_add", p)) return 0;
    return __atomic_fetch_add(p, v, __ATOMIC_SEQ_CST);
}

bool cog_atomic_cas(volatile uint64_t *p, uint64_t expected, uint64_t desired) {
    if (!atomic_ok("cog_atomic_cas", p)) return false;
    return __atomic_compare_exchange_n(p, &expected, desired, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

// The mutex's word, as in Drepper's "Futexes Are Tricky": a locker that finds the mutex taken marks it contended
// and parks, so an unlock wakes a thread only when one may be parked. In single-thread mode the word stays unlocked.
enum { unlocked, locked, contended };

void cog_mutex_lock(cog_mutex *mutex) {
    if (!mutex) {
        cog_log(COG_LOG_ERROR, "cog_mutex_lock: mutex is NULL");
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

bool cog_mutex_try_lock(cog_mutex *mutex) {
    if (!mutex) {
        cog_log(COG_LOG_ERROR, "cog_mutex_try_lock: mutex is NULL");
        return false;
    }
#ifdef COG_SINGLE_THREAD
    return true;
#else
    uint32_t state = unlocked;
    return __atomic_compare_exchange_n(&mutex->state, &state, locked, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
#endif
}

void cog_mutex_unlock(cog_mutex *mutex) {
    if (!mutex) {
        cog_log(COG_LOG_ERROR, "cog_mutex_unlock: mutex is NULL");
        return;
    }
#ifndef COG_SINGLE_THREAD
    if (__atomic_exchange_n(&mutex->state, unlocked, __ATOMIC_RELEASE) == contended) cog_wake_one(&mutex->state);
#endif
}
