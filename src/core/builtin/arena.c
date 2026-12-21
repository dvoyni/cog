// Arenas: bump allocation in chained blocks, freed all at once, and each thread's own arena (api.md, Memory).
//
// A mark is a position counted across the chain: each block starts where the one before it ends, so positions in
// later blocks are always greater, and a reset frees back to the block that holds the mark. Blocks of the arena's
// size that a reset leaves are kept as spares for the next ones the arena needs; an oversized block, made for one
// request larger than a block, is freed.

#include "core/builtin/core.h"
#include "cog.h"
#include "core/api.h"

#include <stdlib.h>
#include <string.h>

// The thread arena's block size.
constexpr size_t thread_block_size = 64 * 1024;

// A block's header; its bytes follow it.
struct block {
    struct block *prev;
    size_t start; // the position of its first byte
    size_t size;  // its bytes' count
    size_t used;  // how many of them are taken, alignment padding included
};

struct cog_arena {
    struct block *current; // the block allocations bump in, last in the chain; NULL until the first
    struct block *spares;  // blocks of block_size a reset left, chained by prev
    size_t block_size;
};

static char *bytes_of(struct block *block) {
    return (char *)(block + 1);
}

cog_arena *core_arena_create(size_t block_size) {
    cog_arena *arena = core_api->alloc(sizeof *arena);
    *arena = (cog_arena){.block_size = block_size};
    return arena;
}

static void free_chain(struct block *block) {
    while (block) {
        struct block *prev = block->prev;
        core_api->free(block);
        block = prev;
    }
}

void core_arena_destroy(cog_arena *arena) {
    if (!arena) return;
    free_chain(arena->current);
    free_chain(arena->spares);
    core_api->free(arena);
}

// size bytes at align in block, or NULL where they do not fit.
static void *bump(struct block *block, size_t size, size_t align) {
    uintptr_t base = (uintptr_t)bytes_of(block);
    size_t at = (size_t)((base + block->used + align - 1) & ~(uintptr_t)(align - 1)) - base;
    if (at > block->size || size > block->size - at) return nullptr;
    block->used = at + size;
    return bytes_of(block) + at;
}

// Chains a block that fits size bytes at align after the current one: a spare where one fits, else a new block of
// the arena's size, or of its own size where the request is larger.
static struct block *chain(cog_arena *arena, size_t size, size_t align) {
    // A request too large to count asks core_api->alloc for everything, which ends the process.
    size_t room = SIZE_MAX - sizeof(struct block);
    size_t needed = size <= room && align - 1 <= room - size ? size + align - 1 : room;
    struct block *block;
    if (needed <= arena->block_size && arena->spares) {
        block = arena->spares;
        arena->spares = block->prev;
    } else {
        size_t block_size = needed > arena->block_size ? needed : arena->block_size;
        block = core_api->alloc(sizeof *block + block_size);
        block->size = block_size;
    }
    struct block *prev = arena->current;
    block->prev = prev;
    block->start = prev ? prev->start + prev->size : 0;
    block->used = 0;
    arena->current = block;
    return block;
}

// The next power of two from align, failing the call where align is not one.
static size_t checked_align(const char *call, size_t align) {
    if (align && (align & (align - 1)) == 0) return align;
    core_fail_at_call(call, "align (%zu) is not a power of two", align);
    size_t power = 1;
    while (power < align && power <= SIZE_MAX / 2) power <<= 1;
    return power;
}

static void *arena_alloc(const char *call, cog_arena *arena, size_t size, size_t align) {
    if (!arena) {
        // A NULL arena has nothing to give, and the call may not return NULL.
        core_log(COG_LOG_FATAL, "%s: arena is NULL", call);
        abort();
    }
    align = checked_align(call, align);
    void *ptr = arena->current ? bump(arena->current, size, align) : nullptr;
    return ptr ? ptr : bump(chain(arena, size, align), size, align);
}

void *core_arena_alloc(cog_arena *arena, size_t size, size_t align) {
    return arena_alloc("core_api->arena_alloc", arena, size, align);
}

void *core_arena_alloc_zero(cog_arena *arena, size_t size, size_t align) {
    return memset(arena_alloc("core_api->arena_alloc_zero", arena, size, align), 0, size);
}

size_t core_arena_mark(const cog_arena *arena) {
    if (!arena) {
        core_fail_at_call("core_api->arena_mark", "arena is NULL");
        return 0;
    }
    return arena->current ? arena->current->start + arena->current->used : 0;
}

static void reset_to(const char *call, cog_arena *arena, size_t mark) {
    if (!arena) {
        core_fail_at_call(call, "arena is NULL");
        return;
    }
    size_t end = core_arena_mark(arena);
    if (mark > end) {
        core_fail_at_call(call, "mark (%zu) is past the arena's end (%zu)", mark, end);
        return;
    }
    struct block *block = arena->current;
    while (block && block->start > mark) {
        struct block *prev = block->prev;
        if (block->size != arena->block_size) {
            core_api->free(block); // oversized
        } else {
            block->prev = arena->spares;
            arena->spares = block;
        }
        block = prev;
    }
    arena->current = block;
    if (block) block->used = mark - block->start;
}

void core_arena_reset_to(cog_arena *arena, size_t mark) {
    reset_to("core_api->arena_reset_to", arena, mark);
}

void core_arena_reset(cog_arena *arena) {
    reset_to("core_api->arena_reset", arena, 0);
}

static thread_local cog_arena *thread_arena;

cog_arena *core_get_thread_arena(void) {
    if (!thread_arena) thread_arena = core_arena_create(thread_block_size);
    return thread_arena;
}
