// General allocation through the current allocator, malloc's family until the game replaces it, and running out of
// memory as fatal (api.md, Memory; architecture.md, Errors).

#include "core/core.h"
#include "cog.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

static void *default_alloc(void *, size_t size) {
    return malloc(size);
}

static void *default_realloc(void *, void *ptr, size_t size) {
    return realloc(ptr, size);
}

static void default_free(void *, void *ptr) {
    free(ptr);
}

static const cog_allocator default_allocator = {default_alloc, default_realloc, default_free, nullptr};

// Set only before cog allocates, from main() before any other cog call, so every thread reads it unchanged.
static cog_allocator allocator = default_allocator;

// Whether cog has allocated anything, after which the allocator stays as it is.
static atomic_bool allocated;

// Ends the process: the allocator could not give size bytes to call.
[[noreturn]] static void out_of_memory(const char *call, size_t size) {
    cog_log(COG_LOG_FATAL, "%s: out of memory: %zu bytes", call, size);
    abort(); // cog_log has aborted already; this tells the compiler so
}

// Size 0 still gives a pointer, so it asks for a byte: malloc(0) may give NULL, and realloc(ptr, 0) is undefined in
// C23.
static size_t at_least_one(size_t size) {
    return size ? size : 1;
}

static void note_allocated(void) {
    if (!atomic_load_explicit(&allocated, memory_order_relaxed))
        atomic_store_explicit(&allocated, true, memory_order_relaxed);
}

// What the allocator gave call for size bytes, ending the process where it gave nothing.
static void *checked(const char *call, void *ptr, size_t size) {
    if (!ptr) out_of_memory(call, size);
    return ptr;
}

void *cog_alloc(size_t size) {
    note_allocated();
    return checked(__func__, allocator.alloc(allocator.payload, at_least_one(size)), size);
}

void *cog_alloc_zero(size_t size) {
    note_allocated();
    return memset(checked(__func__, allocator.alloc(allocator.payload, at_least_one(size)), size), 0, size);
}

void *cog_realloc(void *ptr, size_t size) {
    note_allocated();
    return checked(__func__, allocator.realloc(allocator.payload, ptr, at_least_one(size)), size);
}

void cog_free(void *ptr) {
    if (ptr) allocator.free(allocator.payload, ptr);
}

void cog_set_allocator(const cog_allocator *replacement) {
    if (atomic_load_explicit(&allocated, memory_order_relaxed)) {
        cog_fail_at_call(__func__, "cog has allocated already, so the allocator stays as it was");
        return;
    }
    if (replacement && (!replacement->alloc || !replacement->realloc || !replacement->free)) {
        cog_fail_at_call(__func__, "allocator->%s is NULL",
                         !replacement->alloc ? "alloc" : !replacement->realloc ? "realloc" : "free");
        return;
    }
    allocator = replacement ? *replacement : default_allocator;
}
