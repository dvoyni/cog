// Arenas: alignment, growth by chained blocks, marks and resets, and each thread's own arena.

// threads.h's nanosleep, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "test.h"

#include "cog.h"
#include "core/threads.h"

#include <string.h>

TEST(allocations_honour_alignments_from_1_to_64_and_never_overlap) {
    cog_arena *arena = core_api->arena_create(1024);
    enum { count = 200 };
    unsigned char *at[count];
    size_t sizes[count];
    for (int i = 0; i < count; i++) {
        size_t align = (size_t)1 << (i % 7);
        sizes[i] = (size_t)(i * 7 % 61) + 1;
        at[i] = core_api->arena_alloc(arena, sizes[i], align);
        CHECK((uintptr_t)at[i] % align == 0);
        memset(at[i], i, sizes[i]);
    }
    // Each allocation still holds its own bytes, so none was written over by another.
    for (int i = 0; i < count; i++)
        for (size_t j = 0; j < sizes[i]; j++) CHECK_EQ_INT(i, at[i][j]);
    core_api->arena_destroy(arena);
}

TEST(a_request_larger_than_a_block_fits) {
    cog_arena *arena = core_api->arena_create(256);
    unsigned char *small = core_api->arena_alloc(arena, 16, 16);
    unsigned char *large = core_api->arena_alloc(arena, 100000, 64);
    unsigned char *after = core_api->arena_alloc(arena, 16, 16);
    CHECK((uintptr_t)large % 64 == 0);
    memset(small, 1, 16);
    memset(large, 2, 100000);
    memset(after, 3, 16);
    CHECK_EQ_INT(1, small[15]);
    CHECK_EQ_INT(2, large[0]);
    CHECK_EQ_INT(2, large[99999]);
    CHECK_EQ_INT(3, after[0]);
    core_api->arena_destroy(arena);
}

TEST(alloc_zero_gives_zeros_where_the_arena_was_used_before) {
    cog_arena *arena = core_api->arena_create(256);
    memset(core_api->arena_alloc(arena, 200, 1), 0xff, 200);
    core_api->arena_reset(arena);
    unsigned char *bytes = core_api->arena_alloc_zero(arena, 200, 1);
    for (int i = 0; i < 200; i++) CHECK_EQ_INT(0, bytes[i]);
    core_api->arena_destroy(arena);
}

TEST(the_typed_macros_allocate_aligned_for_their_type) {
    cog_arena *arena = core_api->arena_create(256);
    core_api->arena_alloc(arena, 1, 1);
    double *one = COG_ARENA_ALLOC(arena, double);
    long long *many = COG_ARENA_ALLOC_ARRAY(arena, long long, 100);
    CHECK((uintptr_t)one % _Alignof(double) == 0);
    CHECK((uintptr_t)many % _Alignof(long long) == 0);
    many[99] = 1;
    *one = 2;
    CHECK_EQ_INT(1, many[99]);
    core_api->arena_destroy(arena);
}

TEST(after_a_reset_to_a_mark_the_next_allocation_reuses_the_address_after_it) {
    cog_arena *arena = core_api->arena_create(256);
    core_api->arena_alloc(arena, 40, 8);
    size_t mark = core_api->arena_mark(arena);
    void *first = core_api->arena_alloc(arena, 24, 8);
    core_api->arena_alloc(arena, 1000, 8); // an oversized block
    for (int i = 0; i < 10; i++) core_api->arena_alloc(arena, 200, 8); // more blocks
    core_api->arena_reset_to(arena, mark);
    CHECK_EQ_UINT(mark, core_api->arena_mark(arena));
    CHECK_EQ_PTR(first, core_api->arena_alloc(arena, 24, 8));
    core_api->arena_destroy(arena);
}

TEST(a_reset_to_a_mark_in_a_later_block_reuses_that_block) {
    cog_arena *arena = core_api->arena_create(256);
    for (int i = 0; i < 3; i++) core_api->arena_alloc(arena, 200, 8);
    size_t mark = core_api->arena_mark(arena);
    void *next = core_api->arena_alloc(arena, 200, 8); // in a fourth block
    core_api->arena_alloc(arena, 200, 8);
    core_api->arena_reset_to(arena, mark);
    CHECK_EQ_PTR(next, core_api->arena_alloc(arena, 200, 8));
    core_api->arena_destroy(arena);
}

TEST(reset_empties_the_arena) {
    cog_arena *arena = core_api->arena_create(256);
    CHECK_EQ_UINT(0, core_api->arena_mark(arena));
    void *first = core_api->arena_alloc(arena, 32, 16);
    for (int i = 0; i < 10; i++) core_api->arena_alloc(arena, 200, 8);
    core_api->arena_reset(arena);
    CHECK_EQ_UINT(0, core_api->arena_mark(arena));
    CHECK_EQ_PTR(first, core_api->arena_alloc(arena, 32, 16));
    core_api->arena_destroy(arena);
}

TEST(a_mark_past_the_end_is_refused) {
    EXPECT_ERROR("core_api->arena_reset_to: mark (1000) is past the arena's end (8)");
    cog_arena *arena = core_api->arena_create(256);
    core_api->arena_alloc(arena, 8, 8);
    core_api->arena_reset_to(arena, 1000);
    CHECK_EQ_UINT(8, core_api->arena_mark(arena));
    core_api->arena_destroy(arena);
}

TEST(an_align_not_a_power_of_two_fails_the_call_and_rounds_up) {
    EXPECT_ERROR("core_api->arena_alloc: align (24) is not a power of two");
    cog_arena *arena = core_api->arena_create(256);
    core_api->arena_alloc(arena, 1, 1);
    void *p = core_api->arena_alloc(arena, 8, 24);
    CHECK((uintptr_t)p % 32 == 0);
    core_api->arena_destroy(arena);
}

TEST(calls_on_a_null_arena_fail_and_destroy_ignores_it) {
    EXPECT_ERROR("core_api->arena_mark: arena is NULL");
    EXPECT_ERROR("core_api->arena_reset_to: arena is NULL");
    EXPECT_ERROR("core_api->arena_reset: arena is NULL");
    core_api->arena_destroy(nullptr);
    CHECK_EQ_UINT(0, core_api->arena_mark(nullptr));
    core_api->arena_reset_to(nullptr, 0);
    core_api->arena_reset(nullptr);
}

TEST_CHILD(allocates_from_a_null_arena) {
    cog_plugin_register_builtins();
    test_get_apis();
    core_api->arena_alloc(nullptr, 8, 8);
    puts("went on after a NULL arena");
}

TEST(allocating_from_a_null_arena_is_fatal) {
    struct test_child child;
    SPAWN(allocates_from_a_null_arena, &child);
    CHECK(child.aborted);
    CHECK_EQ_STR("FATAL: core_api->arena_alloc: arena is NULL\n", child.output);
}

// ---- the thread arena

TEST(the_thread_arena_is_the_same_on_every_call) {
    cog_arena *arena = core_api->get_thread_arena();
    CHECK(arena != nullptr);
    CHECK_EQ_PTR(arena, core_api->get_thread_arena());
    size_t mark = core_api->arena_mark(arena);
    CHECK(core_api->arena_alloc(arena, 64, 16) != nullptr);
    core_api->arena_reset_to(arena, mark);
}

#if !defined(__wasm__)
enum { arena_threads = 4 };
static cog_arena *arenas_seen[arena_threads];
static _Atomic int unstable;

static void take_thread_arena(int index) {
    arenas_seen[index] = core_api->get_thread_arena();
    for (int i = 0; i < 100; i++) unstable += core_api->get_thread_arena() != arenas_seen[index];
    core_api->arena_alloc(arenas_seen[index], 64, 8);
}
#endif

TEST(each_thread_has_its_own_thread_arena) {
#if defined(__wasm__)
    SKIP("no threads on the web");
#else
    unstable = 0;
    CHECK(run_threads(arena_threads, take_thread_arena));
    CHECK_EQ_INT(0, unstable);
    for (int i = 0; i < arena_threads; i++) {
        CHECK(arenas_seen[i] != nullptr);
        CHECK(arenas_seen[i] != core_api->get_thread_arena());
        for (int j = 0; j < i; j++) CHECK(arenas_seen[i] != arenas_seen[j]);
    }
#endif
}
