// The bytes held through core's allocation and the allocations a frame makes (architecture.md, Profiling: Memory), by
// frames the test ends itself: blocks made and freed on any thread, blocks from before profiling was turned on, and a
// game's own allocation, composed before the call or after it. Each runs in a child, since profiling is on for a whole
// process.

// threads.h's nanosleep, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "allocations.h"
#include "metrics.h"
#include "test.h"

#include "cog.h"
#include "core/threads.h"

#define CHECK_CHILD_PASSED(name)                                                                                       \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        CHECK_EQ_STR("", child.output);                                                                                \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

// Both as the frame this ends has them.
typedef struct memory_counts {
    double allocated_bytes, allocations;
} memory_counts;

static memory_counts end_frame(void) {
    core_api->metrics_end_frame();
    return (memory_counts){find_metric("cog.core.allocated_bytes").value, find_metric("cog.core.allocations").value};
}

constexpr int thread_count = 4, blocks_per_thread = 100, block_count = thread_count * blocks_per_thread;
static void *blocks[block_count];

static void allocate_on_a_thread(int index) {
    for (int i = 0; i < blocks_per_thread; i++) blocks[index * blocks_per_thread + i] = core_api->alloc(1000);
}

static void allocate_blocks(void) {
#if defined(__wasm__) || defined(COG_SINGLE_THREAD) // where the mutex that guards the list does nothing
    for (int i = 0; i < thread_count; i++) allocate_on_a_thread(i);
#else
    CHECK(run_threads(thread_count, allocate_on_a_thread));
#endif
}

TEST_CHILD(counts_blocks) {
    cog_core_builtin_register();
    cog_core_metrics_register();
    test_get_apis();
    allocate_blocks();
    memory_counts made = end_frame();
    CHECK_EQ_FLOAT(block_count, made.allocations, 0);
    CHECK(made.allocated_bytes >= block_count * 1000 && made.allocated_bytes < block_count * 1500);
    CHECK_EQ_INT(COG_METRIC_BYTES, find_metric("cog.core.allocated_bytes").unit);
    CHECK_EQ_FLOAT(made.allocated_bytes, end_frame().allocated_bytes, 0);
    for (int i = 0; i < block_count; i++) core_api->free(blocks[i]);
    memory_counts freed = end_frame();
    CHECK_EQ_FLOAT(0, freed.allocations, 0);
    CHECK_EQ_FLOAT(0, freed.allocated_bytes, 0);

    void *block = core_api->realloc(nullptr, 1000);
    block = core_api->realloc(block, 100000);
    void *zeros = core_api->alloc_zero(1000);
    memory_counts grown = end_frame();
    CHECK_EQ_FLOAT(3, grown.allocations, 0);
    CHECK(grown.allocated_bytes >= 101000 && grown.allocated_bytes < 151500);
    core_api->free(block);
    core_api->free(zeros);
    core_api->free(nullptr);
    CHECK_EQ_FLOAT(0, end_frame().allocated_bytes, 0);
}

TEST(blocks_made_on_any_thread_count_in_their_frame_and_their_bytes_stand_until_they_are_freed) {
    CHECK_CHILD_PASSED(counts_blocks);
}

TEST_CHILD(frees_a_block_from_before) {
    cog_core_builtin_register();
    test_get_apis();
    void *early = core_api->alloc_zero(1000); // core's own file keeps the core that counts nothing
    cog_core_metrics_register();
    test_get_apis();
    core_api->free(early);
    double held = end_frame().allocated_bytes;
    CHECK(held <= -1000 && held > -1500);
    for (int i = 0; i < 3; i++) {
        void *zeros = core_api->alloc_zero(1000);
        CHECK(end_frame().allocated_bytes >= held + 1000);
        core_api->free(zeros);
        CHECK_EQ_FLOAT(held, end_frame().allocated_bytes, 0);
    }
}

TEST(a_block_from_before_profiling_leaves_the_bytes_low_by_its_own_once_and_no_further) {
    CHECK_CHILD_PASSED(frees_a_block_from_before);
}

static void use_wrapped_allocation(void) {
    core_api->free(core_api->alloc(1000));
    core_api->free(core_api->realloc(core_api->alloc_zero(1000), 2000));
    CHECK_EQ_INT(2, test_allocations.allocs);
    CHECK_EQ_INT(1, test_allocations.reallocs);
    CHECK_EQ_INT(2, test_allocations.frees);
}

TEST_CHILD(allocates_through_an_earlier_wrapper) {
    cog_core_builtin_register();
    cog_api_register(COG_CORE_API, test_allocations_core, nullptr);
    cog_core_metrics_register();
    test_get_apis();
    use_wrapped_allocation();
    end_frame();
    CHECK_EQ_PTR(nullptr, find_metric("cog.core.allocated_bytes").name);
    CHECK_EQ_PTR(nullptr, find_metric("cog.core.allocations").name);
}

TEST(allocation_a_game_replaced_before_the_call_stays_its_own_and_is_not_counted) {
    CHECK_CHILD_PASSED(allocates_through_an_earlier_wrapper);
}

TEST_CHILD(allocates_through_a_later_wrapper) {
    cog_core_builtin_register();
    cog_core_metrics_register();
    cog_api_register(COG_CORE_API, test_allocations_core, nullptr);
    test_get_apis();
    use_wrapped_allocation();
    memory_counts counts = end_frame();
    CHECK_EQ_FLOAT(3, counts.allocations, 0);
    CHECK_EQ_FLOAT(0, counts.allocated_bytes, 0);
}

TEST(a_wrapper_composed_after_the_call_has_each_block_it_passes_on_counted_once) {
    CHECK_CHILD_PASSED(allocates_through_a_later_wrapper);
}
