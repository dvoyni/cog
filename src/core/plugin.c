// The registry: the apis by name, each the latest a plugin constructor returned for it, with its version (api.md,
// registry; architecture.md, Plugins).
//
// Its entries are the system's malloc and realloc, never cog's allocator, which is itself an api the registry will
// hold. They are made by the first register and last the process. Registering happens on main()'s thread alone,
// before cog_run starts any other, so a get reads them with no lock.

#include "core/core.h"
#include "cog.h"

#include <stdlib.h>
#include <string.h>

typedef struct entry {
    char *name;        // copied
    const void *api;   // NULL once dropped
    uint32_t version;  // 0 with no api
} entry;

static entry *entries;
static size_t entry_count, entry_capacity;

// Ends the process: the system's allocator could not give size bytes.
[[noreturn]] static void out_of_memory(size_t size) {
    cog_log(COG_LOG_FATAL, "cog_plugin_register: out of memory: %zu bytes", size);
    abort(); // cog_log has aborted already; this tells the compiler so
}

// The index of name's entry, or entry_count if it has none.
static size_t find(const char *name) {
    size_t i = 0;
    while (i < entry_count && strcmp(entries[i].name, name) != 0) i++;
    return i;
}

// The index of name's entry, made empty if it had none.
static size_t find_or_add(const char *name) {
    size_t i = find(name);
    if (i < entry_count) return i;
    if (entry_count == entry_capacity) {
        size_t capacity = entry_capacity ? entry_capacity * 2 : 16;
        entry *grown = realloc(entries, capacity * sizeof *grown);
        if (!grown) out_of_memory(capacity * sizeof *grown);
        entries = grown;
        entry_capacity = capacity;
    }
    size_t size = strlen(name) + 1;
    char *copy = malloc(size);
    if (!copy) out_of_memory(size);
    memcpy(copy, name, size);
    entries[i] = (entry){.name = copy};
    entry_count++;
    return i;
}

void cog_plugin_register(const char *name, cog_plugin_constructor constructor) {
    if (!name || !constructor) {
        cog_fail_at_call(__func__, "%s is NULL", !name ? "name" : "constructor");
        return;
    }
    size_t i = find_or_add(name);
    uint32_t version = entries[i].version;
    // The constructor may register other apis, which may move the entries: its own is found again by its index.
    const void *api = constructor(entries[i].api, &version);
    entries[i].api = api;
    entries[i].version = api ? version : 0;
}

const void *cog_plugin_get(const char *name, uint32_t version) {
    if (!name) return nullptr;
    size_t i = find(name);
    if (i == entry_count || !entries[i].api) return nullptr;
    uint32_t registered = entries[i].version;
    bool same_major = registered / 1000000 == version / 1000000;
    bool minor_at_least = registered / 1000 % 1000 >= version / 1000 % 1000;
    return same_major && minor_at_least ? entries[i].api : nullptr;
}

void cog_plugin_register_builtins(void) {
    // No module is a builtin yet: each registers its plugin constructor here as it becomes an api.
}
