// Loaders registered by pattern, and the one that loads an id, the most specific (api.md, Resources; architecture.md,
// Resources).
//
// Their table is under a lock of its own, since any thread registers them at any time and Resources matches them under
// its own lock. It is the system's malloc, realloc and free, never core_api's, since a game may wrap core's allocation
// after the builtins have registered their loaders.

#include "core/builtin/core.h"
#include "cog.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct loader {
    char *pattern;
    uint32_t literals; // its characters but the stars, how specific it is
    uint64_t order;    // when it was last registered; the later of two equally specific ones wins
    cog_loader loader;
} loader;

static struct {
    cog_mutex lock;
    loader *items;
    uint32_t count;
    size_t capacity;
    uint64_t registrations;
} loaders;

static uint32_t count_literals(const char *pattern) {
    uint32_t n = 0;
    for (const char *c = pattern; *c; c++) n += *c != '*';
    return n;
}

// Whether id matches pattern, where * matches any characters, '/' included: on a mismatch, the last star takes one
// more character.
static bool matches(const char *pattern, const char *id) {
    const char *star = nullptr, *resume = nullptr;
    while (*id) {
        if (*pattern == '*') {
            star = pattern++;
            resume = id;
        } else if (*pattern == *id) {
            pattern++;
            id++;
        } else if (star) {
            pattern = star + 1;
            id = ++resume;
        } else {
            return false;
        }
    }
    while (*pattern == '*') pattern++;
    return !*pattern;
}

static loader *find_loader(const char *pattern) {
    for (uint32_t i = 0; i < loaders.count; i++)
        if (strcmp(loaders.items[i].pattern, pattern) == 0) return &loaders.items[i];
    return nullptr;
}

// Registers fn for pattern, as core_api->loader_register does. Under the lock.
static void put_loader(const char *pattern, uint32_t flags, cog_resource_loader_fn fn, void *payload) {
    loader *item = find_loader(pattern);
    if (!fn) {
        if (!item) return;
        free(item->pattern);
        *item = loaders.items[--loaders.count];
        return;
    }
    if (!item) {
        if (loaders.count == loaders.capacity)
            loaders.items = cog_grow_system_items("core_api->loader_register", loaders.items, &loaders.capacity,
                                                  sizeof *loaders.items);
        item = &loaders.items[loaders.count++];
        *item = (loader){.pattern = cog_copy_system_text("core_api->loader_register", pattern),
                         .literals = count_literals(pattern)};
    }
    item->order = ++loaders.registrations;
    item->loader = (cog_loader){.fn = fn, .payload = payload, .flags = flags};
}

void core_loader_register(const char *pattern, uint32_t flags, cog_resource_loader_fn fn, void *payload) {
    if (!pattern) {
        core_fail_at_call("core_api->loader_register", "pattern is NULL");
        return;
    }
    if (flags & ~(COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS)) {
        core_fail_at_call("core_api->loader_register", "\"%s\": flags are 0x%" PRIx32 ", more than COG_LOADER_READ_*",
                          pattern, flags);
        return;
    }
    core_mutex_lock(&loaders.lock);
    put_loader(pattern, flags, fn, payload);
    core_mutex_unlock(&loaders.lock);
}

// Whether a loads ids before b: more literal characters, then registered later.
static bool beats(const loader *a, const loader *b) {
    return a->literals != b->literals ? a->literals > b->literals : a->order > b->order;
}

bool cog_match_loader(const char *id, cog_loader *out, char *tie, size_t tie_size) {
    core_mutex_lock(&loaders.lock);
    const loader *best = nullptr, *tied = nullptr; // tied: the best of those as specific as best, best aside
    for (uint32_t i = 0; i < loaders.count; i++) {
        const loader *item = &loaders.items[i];
        if (!matches(item->pattern, id)) continue;
        if (!best || beats(item, best)) {
            tied = best && best->literals == item->literals ? best : nullptr;
            best = item;
        } else if (item->literals == best->literals && (!tied || item->order > tied->order)) {
            tied = item;
        }
    }
    if (tied)
        snprintf(tie, tie_size,
                 "\"%s\": loader patterns \"%s\" and \"%s\" match it equally well; \"%s\", registered later, loads it",
                 id, tied->pattern, best->pattern, best->pattern);
    if (best) *out = best->loader;
    core_mutex_unlock(&loaders.lock);
    return best != nullptr;
}
