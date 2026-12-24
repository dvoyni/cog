// A core wrapper counting what cog allocates, for a test that composes it first in a child, as a game replaces
// allocation (architecture.md, Plugins: Outside every api): it wraps the registered core's alloc, realloc and free and
// passes every call on, so it sees each module's allocations, core's own and the vendored libraries' among them.

#pragma once

#include "test.h"

#include "cog.h"

// What the wrapper saw since the child composed it, counted atomically, since jobs allocate on workers too.
static struct test_allocations {
    int64_t allocs, reallocs, frees; // the calls, a realloc of NULL counted as an alloc, a free of NULL not at all
    int64_t live;                    // the blocks given and not yet freed
    size_t largest;                  // the most bytes an alloc asked for
    void (*on_free)(void *ptr);      // called with each block freed but NULL, when set
} test_allocations;

static const cog_core_api *test_allocations_wrapped;
static cog_core_api test_allocations_api;

static void *test_allocations_alloc(size_t size) {
    size_t largest = __atomic_load_n(&test_allocations.largest, __ATOMIC_RELAXED);
    while (size > largest && !__atomic_compare_exchange_n(&test_allocations.largest, &largest, size, true, __ATOMIC_RELAXED,
                                                          __ATOMIC_RELAXED)) {}
    __atomic_add_fetch(&test_allocations.allocs, 1, __ATOMIC_RELAXED);
    __atomic_add_fetch(&test_allocations.live, 1, __ATOMIC_RELAXED);
    return test_allocations_wrapped->alloc(size);
}

static void *test_allocations_realloc(void *ptr, size_t size) {
    __atomic_add_fetch(ptr ? &test_allocations.reallocs : &test_allocations.allocs, 1, __ATOMIC_RELAXED);
    if (!ptr) __atomic_add_fetch(&test_allocations.live, 1, __ATOMIC_RELAXED);
    return test_allocations_wrapped->realloc(ptr, size);
}

static void test_allocations_free(void *ptr) {
    if (ptr) {
        __atomic_add_fetch(&test_allocations.frees, 1, __ATOMIC_RELAXED);
        __atomic_sub_fetch(&test_allocations.live, 1, __ATOMIC_RELAXED);
        if (test_allocations.on_free) test_allocations.on_free(ptr);
    }
    test_allocations_wrapped->free(ptr);
}

// The API constructor: current with its alloc, realloc and free counted, at current's version.
static void *test_allocations_core(void *, const void *current, uint32_t *out_version) {
    (void)out_version; // current's, which the wrapper reports as it is
    test_allocations_wrapped = (const cog_core_api *)current;
    test_allocations_api = *test_allocations_wrapped;
    test_allocations_api.alloc = test_allocations_alloc;
    test_allocations_api.realloc = test_allocations_realloc;
    test_allocations_api.free = test_allocations_free;
    return &test_allocations_api;
}

// A child's composition: the builtins, then the counting core, and the apis filled.
static inline void test_compose_counting_core(void) {
    test_register_builtins();
    cog_api_register(COG_CORE_API, test_allocations_core, nullptr);
    test_get_apis();
}

// The live blocks now.
static inline int64_t test_allocations_count_live(void) {
    return __atomic_load_n(&test_allocations.live, __ATOMIC_RELAXED);
}
