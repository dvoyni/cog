// Parking threads on an address on macOS and iOS (core.h).
//
// Apple's public wait-on-address needs macOS 14.4 and iOS 17.4, above cog's floors, so a thread parks on one of a
// small table of condition variables, chosen by its address. A waiter reads the word under its bucket's lock, and a
// waker takes the same lock after changing the word, so no wake falls between the read and the park. Addresses
// share buckets, so a wake wakes the whole bucket, and the others find their words unchanged and park again.

#include "core/builtin/core.h"

#include <pthread.h>

constexpr int bucket_bits = 6;

static struct bucket {
    pthread_mutex_t lock;
    pthread_cond_t parked;
} buckets[1 << bucket_bits] = {
    [0 ...(1 << bucket_bits) - 1] = {PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER},
};

// Fibonacci hashing, so neighbouring words land in different buckets.
static struct bucket *bucket_of(volatile uint32_t *address) {
    return &buckets[(uint64_t)(uintptr_t)address * 0x9e3779b97f4a7c15ull >> (64 - bucket_bits)];
}

void cog_wait(volatile uint32_t *address, uint32_t expected) {
    struct bucket *b = bucket_of(address);
    pthread_mutex_lock(&b->lock);
    if (__atomic_load_n(address, __ATOMIC_SEQ_CST) == expected) pthread_cond_wait(&b->parked, &b->lock);
    pthread_mutex_unlock(&b->lock);
}

void cog_wait_for(volatile uint32_t *address, uint32_t expected, uint32_t milliseconds) {
    struct bucket *b = bucket_of(address);
    struct timespec timeout = {milliseconds / 1000, (long)(milliseconds % 1000) * 1000000};
    pthread_mutex_lock(&b->lock);
    if (__atomic_load_n(address, __ATOMIC_SEQ_CST) == expected)
        pthread_cond_timedwait_relative_np(&b->parked, &b->lock, &timeout);
    pthread_mutex_unlock(&b->lock);
}

void cog_wake_all(volatile uint32_t *address) {
    struct bucket *b = bucket_of(address);
    // Taking the lock orders the wake after any waiter's read; the broadcast can follow its release.
    pthread_mutex_lock(&b->lock);
    pthread_mutex_unlock(&b->lock);
    pthread_cond_broadcast(&b->parked);
}

void cog_wake_one(volatile uint32_t *address) {
    cog_wake_all(address);
}
