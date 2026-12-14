// General allocation, the replaceable allocator, and running out of memory as fatal. A test that replaces the
// allocator or expects the end runs in a child process: a replacement is set only before cog allocates.

#include "test.h"

#include "cog.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// ---- allocating

TEST(alloc_zero_gives_zeros) {
    unsigned char *bytes = cog_alloc_zero(4096);
    bool zeros = true;
    for (int i = 0; i < 4096; i++) zeros = zeros && bytes[i] == 0;
    cog_free(bytes);
    CHECK(zeros);
}

TEST(realloc_keeps_the_contents) {
    char *text = cog_alloc(6);
    memcpy(text, "hello", 6);
    text = cog_realloc(text, 1 << 20);
    CHECK_EQ_STR("hello", text);
    text = cog_realloc(text, 3);
    CHECK(memcmp(text, "hel", 3) == 0);
    cog_free(text);
}

TEST(realloc_of_null_allocates) {
    int *n = cog_realloc(nullptr, sizeof *n);
    CHECK(n != nullptr);
    *n = 7;
    CHECK_EQ_INT(7, *n);
    cog_free(n);
}

TEST(a_size_of_0_gives_a_pointer_free_accepts) {
    void *a = cog_alloc(0);
    void *z = cog_alloc_zero(0);
    void *r = cog_realloc(cog_alloc(8), 0);
    void *n = cog_realloc(nullptr, 0);
    CHECK(a && z && r && n);
    cog_free(a);
    cog_free(z);
    cog_free(r);
    cog_free(n);
    cog_free(nullptr);
}

// ---- a replacement allocator

// What a counting replacement saw: every allocation and free, the pointers live, and any call without its payload.
static struct counts {
    int allocs, reallocs, frees;
    int wrong_payload;
    int unknown_frees; // frees and reallocs of pointers it did not give
    void *live[256];
    int live_count;
} counts;

static void add_live(void *ptr) {
    if (counts.live_count < 256) counts.live[counts.live_count++] = ptr;
}

// Forgets ptr, false if it was not live.
static bool remove_live(void *ptr) {
    for (int i = 0; i < counts.live_count; i++) {
        if (counts.live[i] == ptr) {
            counts.live[i] = counts.live[--counts.live_count];
            return true;
        }
    }
    return false;
}

static void *counting_alloc(void *payload, size_t size) {
    counts.wrong_payload += payload != &counts;
    counts.allocs++;
    void *ptr = malloc(size);
    add_live(ptr);
    return ptr;
}

static void *counting_realloc(void *payload, void *ptr, size_t size) {
    counts.wrong_payload += payload != &counts;
    counts.reallocs++;
    if (ptr && !remove_live(ptr)) counts.unknown_frees++;
    void *moved = realloc(ptr, size);
    add_live(moved);
    return moved;
}

static void counting_free(void *payload, void *ptr) {
    counts.wrong_payload += payload != &counts;
    counts.frees++;
    if (!remove_live(ptr)) counts.unknown_frees++;
    free(ptr);
}

static const cog_allocator counting = {counting_alloc, counting_realloc, counting_free, &counts};

// A replacement with no memory to give.
static void *no_memory(void *, size_t) {
    return nullptr;
}

static void *no_memory_to_move(void *, void *, size_t) {
    return nullptr;
}

static void no_free(void *, void *) {}

TEST_CHILD(allocates_through_a_counting_replacement) {
    cog_set_allocator(&counting);

    void *a = cog_alloc(16);
    void *z = cog_alloc_zero(32);
    void *r = cog_realloc(nullptr, 8);
    CHECK_EQ_INT(2, counts.allocs);
    r = cog_realloc(r, 4096);
    CHECK_EQ_INT(2, counts.reallocs);
    cog_free(a);
    cog_free(z);
    cog_free(r);
    cog_free(nullptr);
    CHECK_EQ_INT(3, counts.frees);

    // An arena's blocks, an oversized one among them, and the arena itself.
    cog_arena *arena = cog_arena_create(256);
    for (int i = 0; i < 20; i++) cog_arena_alloc(arena, 100, 8);
    cog_arena_alloc(arena, 10000, 16);
    cog_arena_reset(arena);
    cog_arena_alloc(arena, 5000, 16);
    CHECK(counts.live_count > 1);
    cog_arena_destroy(arena);

    CHECK_EQ_INT(0, counts.live_count);
    CHECK_EQ_INT(0, counts.unknown_frees);
    CHECK_EQ_INT(0, counts.wrong_payload);
}

TEST(a_replacement_set_first_gets_every_allocation_and_free_with_its_payload) {
    struct test_child child;
    SPAWN(allocates_through_a_counting_replacement, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST_CHILD(restores_the_default_for_null) {
    cog_allocator incomplete = counting;
    incomplete.free = nullptr;
    cog_set_allocator(&incomplete);
    CHECK_EQ_STR("cog_set_allocator: allocator->free is NULL", cog_get_last_error());

    cog_set_allocator(&counting);
    cog_set_allocator(nullptr);
    cog_free(cog_alloc(8));
    CHECK_EQ_INT(0, counts.allocs + counts.frees);
}

TEST(null_restores_the_default_and_an_incomplete_replacement_is_refused) {
    struct test_child child;
    SPAWN(restores_the_default_for_null, &child);
    CHECK_EQ_STR(CONSOLE_OUTPUT("ERROR: cog_set_allocator: allocator->free is NULL\n"), child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST_CHILD(copies_the_replacement) {
    cog_allocator replacement = counting;
    cog_set_allocator(&replacement);
    replacement = (cog_allocator){no_memory, no_memory_to_move, no_free, nullptr};
    cog_free(cog_alloc(8));
    CHECK_EQ_INT(1, counts.allocs);
    CHECK_EQ_INT(1, counts.frees);
    CHECK_EQ_INT(0, counts.wrong_payload);
}

TEST(the_replacement_is_copied) {
    struct test_child child;
    SPAWN(copies_the_replacement, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

// What a test's own sink heard of cog_set_allocator.
static int refusals_heard;

static void hear_refusals(void *, cog_log_level level, const char *message) {
    if (level == COG_LOG_ERROR && strncmp(message, "cog_set_allocator: ", 19) == 0) refusals_heard++;
}

TEST(after_cog_has_allocated_a_replacement_is_refused_with_an_error) {
    cog_free(cog_alloc(1));
    refusals_heard = 0;
    cog_on_log(hear_refusals, nullptr);
    counts = (struct counts){};

    cog_set_allocator(&counting);

    CHECK_EQ_INT(1, refusals_heard);
    CHECK(strncmp(cog_get_last_error(), "cog_set_allocator: ", 19) == 0);
    cog_free(cog_alloc(8));
    CHECK_EQ_INT(0, counts.allocs + counts.frees);
}

// ---- running out

TEST_CHILD(allocates_from_a_replacement_that_returns_null) {
    cog_set_allocator(&(cog_allocator){no_memory, no_memory_to_move, no_free, nullptr});
    cog_alloc(24);
    puts("went on after running out");
}

TEST(a_replacement_returning_null_is_fatal) {
    struct test_child child;
    SPAWN(allocates_from_a_replacement_that_returns_null, &child);
    CHECK(child.aborted);
    CHECK_EQ_STR(CONSOLE_OUTPUT("FATAL: cog_alloc: out of memory: 24 bytes\n"), child.output);
}

TEST_CHILD(reallocates_with_a_replacement_that_returns_null) {
    cog_set_allocator(&(cog_allocator){counting_alloc, no_memory_to_move, counting_free, &counts});
    cog_realloc(cog_alloc(8), 64);
    puts("went on after running out");
}

TEST(a_replacement_realloc_returning_null_is_fatal) {
    struct test_child child;
    SPAWN(reallocates_with_a_replacement_that_returns_null, &child);
    CHECK(child.aborted);
    CHECK_EQ_STR(CONSOLE_OUTPUT("FATAL: cog_realloc: out of memory: 64 bytes\n"), child.output);
}

TEST_CHILD(allocates_more_than_the_default_can_give) {
    cog_alloc(SIZE_MAX - 4096);
    puts("went on after running out");
}

TEST(a_request_the_default_cannot_meet_is_fatal) {
    struct test_child child;
    SPAWN(allocates_more_than_the_default_can_give, &child);
    CHECK(child.aborted);
    // The C library may say something of its own first.
    char expected[96];
    snprintf(expected, sizeof expected, "FATAL: cog_alloc: out of memory: %zu bytes\n", (size_t)SIZE_MAX - 4096);
    CHECK(strstr(child.output, CONSOLE_OUTPUT(expected)) != nullptr);
    CHECK(strstr(child.output, "went on") == nullptr);
}
