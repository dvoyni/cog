// General allocation: core's alloc, alloc_zero, realloc and free, malloc's family with running out of memory as fatal
// (api.md, Memory; architecture.md, Errors). A game replaces allocation by wrapping them in its composition, so
// alloc_zero allocates through the registered core's alloc, as the rest of cog does. And the system's own, for
// the tables made before a game wraps core (core.h).

#include "core/builtin/core.h"
#include "core/api.h"
#include "cog.h"

#include <stdlib.h>
#include <string.h>

// Ends the process: malloc's family could not give size bytes to call.
[[noreturn]] static void out_of_memory(const char *call, size_t size) {
    core_log(COG_LOG_FATAL, "%s: out of memory: %zu bytes", call, size);
    abort(); // core_log has aborted already; this tells the compiler so
}

// Size 0 still gives a pointer, so it asks for a byte: malloc(0) may give NULL, and realloc(ptr, 0) is undefined in
// C23.
static size_t at_least_one(size_t size) {
    return size ? size : 1;
}

// What malloc's family gave call for size bytes, ending the process where it gave nothing.
static void *checked(const char *call, void *ptr, size_t size) {
    if (!ptr) out_of_memory(call, size);
    return ptr;
}

void *core_alloc(size_t size) {
    return checked("core_api->alloc", malloc(at_least_one(size)), size);
}

void *core_alloc_zero(size_t size) {
    return memset(core_api->alloc(size), 0, size);
}

void *core_realloc(void *ptr, size_t size) {
    return checked("core_api->realloc", realloc(ptr, at_least_one(size)), size);
}

void core_free(void *ptr) {
    free(ptr);
}

char *cog_copy_system_text(const char *call, const char *text) {
    size_t size = strlen(text) + 1;
    return memcpy(checked(call, malloc(size), size), text, size);
}

void *cog_grow_system_items(const char *call, void *items, size_t *capacity, size_t item_size) {
    *capacity = *capacity ? *capacity * 2 : 16;
    size_t size = *capacity * item_size;
    return checked(call, realloc(items, size), size);
}
