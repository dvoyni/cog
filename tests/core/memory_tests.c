// General allocation, a wrapper of it, and running out of memory as fatal. A test that wraps core or expects the end
// runs in a child process, which composes first.

#include "allocations.h"
#include "test.h"

#include "cog.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// ---- allocating

TEST(alloc_zero_gives_zeros) {
    unsigned char *bytes = core_api->alloc_zero(4096);
    bool zeros = true;
    for (int i = 0; i < 4096; i++) zeros = zeros && bytes[i] == 0;
    core_api->free(bytes);
    CHECK(zeros);
}

TEST(realloc_keeps_the_contents) {
    char *text = core_api->alloc(6);
    memcpy(text, "hello", 6);
    text = core_api->realloc(text, 1 << 20);
    CHECK_EQ_STR("hello", text);
    text = core_api->realloc(text, 3);
    CHECK(memcmp(text, "hel", 3) == 0);
    core_api->free(text);
}

TEST(realloc_of_null_allocates) {
    int *n = core_api->realloc(nullptr, sizeof *n);
    CHECK(n != nullptr);
    *n = 7;
    CHECK_EQ_INT(7, *n);
    core_api->free(n);
}

TEST(a_size_of_0_gives_a_pointer_free_accepts) {
    void *a = core_api->alloc(0);
    void *z = core_api->alloc_zero(0);
    void *r = core_api->realloc(core_api->alloc(8), 0);
    void *n = core_api->realloc(nullptr, 0);
    CHECK(a && z && r && n);
    core_api->free(a);
    core_api->free(z);
    core_api->free(r);
    core_api->free(n);
    core_api->free(nullptr);
}

// ---- a wrapper of core's alloc, realloc and free

TEST_CHILD(allocates_through_a_counting_wrapper) {
    test_compose_counting_core();

    void *a = core_api->alloc(16);
    void *z = core_api->alloc_zero(32); // through the registered core's alloc
    void *r = core_api->realloc(nullptr, 8);
    CHECK_EQ_INT(3, test_allocations.allocs);
    r = core_api->realloc(r, 4096);
    CHECK_EQ_INT(1, test_allocations.reallocs);
    core_api->free(a);
    core_api->free(z);
    core_api->free(r);
    core_api->free(nullptr);
    CHECK_EQ_INT(3, test_allocations.frees);
    CHECK_EQ_INT(0, test_allocations_count_live());

    // An arena's blocks, an oversized one among them, and the arena itself.
    cog_arena *arena = core_api->arena_create(256);
    for (int i = 0; i < 20; i++) core_api->arena_alloc(arena, 100, 8);
    core_api->arena_alloc(arena, 10000, 16);
    core_api->arena_reset(arena);
    core_api->arena_alloc(arena, 5000, 16);
    CHECK(test_allocations_count_live() > 1);
    core_api->arena_destroy(arena);
    CHECK_EQ_INT(0, test_allocations_count_live());
}

TEST(a_wrapper_of_alloc_realloc_and_free_composed_first_sees_every_allocation_and_free) {
    struct test_child child;
    SPAWN(allocates_through_a_counting_wrapper, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

// ---- running out

TEST_CHILD(allocates_more_than_the_default_can_give) {
    cog_plugin_register_builtins();
    test_get_apis();
    core_api->alloc(SIZE_MAX - 4096);
    puts("went on after running out");
}

TEST(a_request_the_default_cannot_meet_is_fatal) {
    struct test_child child;
    SPAWN(allocates_more_than_the_default_can_give, &child);
    CHECK(child.aborted);
    // The C library may say something of its own first.
    char expected[96];
    snprintf(expected, sizeof expected, "FATAL: core_api->alloc: out of memory: %zu bytes\n", (size_t)SIZE_MAX - 4096);
    CHECK(strstr(child.output, expected) != nullptr);
    CHECK(strstr(child.output, "went on") == nullptr);
}
