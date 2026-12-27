// Counting what is allocated through core, cog.core.allocated_bytes and cog.core.allocations (architecture.md,
// Profiling: Memory): core's alloc, alloc_zero, realloc and free, each with the count beside it. metrics.c alone names
// this file, so a static game that does not turn profiling on links none of it.

#include "core/builtin/core.h"
#include "core/api.h"
#include "cog.h"

#include <string.h>
#if defined(__APPLE__)
#include <malloc/malloc.h>
#else
#include <malloc.h>
#endif

static cog_kept_metric allocated_bytes = {"cog.core.allocated_bytes", COG_METRIC_BYTES, true};
static cog_kept_metric allocations = {"cog.core.allocations", COG_METRIC_COUNT, false};

// The bytes the system's allocator gave block, which may be more than were asked for; 0 for NULL.
static double get_block_size(void *block) {
    if (!block) return 0; // which Windows refuses
#if defined(_WIN32)
    return (double)_msize(block);
#elif defined(__APPLE__)
    return (double)malloc_size(block);
#else
    return (double)malloc_usable_size(block);
#endif
}

static void *alloc_counted(size_t size) {
    void *block = core_alloc(size);
    metric_count(&allocated_bytes, get_block_size(block));
    metric_count(&allocations, 1);
    return block;
}

// As core_alloc_zero, but through the core this file keeps: memory.c may keep one from before profiling was turned on,
// whose blocks would not be added when made, and taken off when freed.
static void *alloc_zero_counted(size_t size) {
    return memset(core_api->alloc(size), 0, size);
}

static void *realloc_counted(void *block, size_t size) {
    double size_before = get_block_size(block);
    block = core_realloc(block, size);
    metric_count(&allocated_bytes, get_block_size(block) - size_before);
    metric_count(&allocations, 1);
    return block;
}

static void free_counted(void *block) {
    if (!block) return;
    metric_count(&allocated_bytes, -get_block_size(block));
    core_free(block);
}

void core_metrics_count_memory(cog_core_api *counting) {
    // A game's own allocator alone knows the sizes of its blocks.
    if (counting->alloc != core_alloc || counting->alloc_zero != core_alloc_zero || counting->realloc != core_realloc ||
        counting->free != core_free)
        return;
    counting->alloc = alloc_counted;
    counting->alloc_zero = alloc_zero_counted;
    counting->realloc = realloc_counted;
    counting->free = free_counted;
}
