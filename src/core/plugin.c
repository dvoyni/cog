// The registry: the apis by name, each the latest an API constructor returned for it, with its version, the plugins'
// lifetimes, the folders of carried files, and the loaders by pattern (api.md, registry; architecture.md, Plugins).
//
// Its entries, the apis' and the lifetimes', are the system's malloc and realloc, never cog's allocator, which is
// itself an api the registry will hold. They are made by the first register and last the process. Registering happens
// on main()'s thread alone, before cog_run starts any other, so a get reads them with no lock.

#include "core/builtin/core.h"
#include "cog.h"
#include "core/api.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct entry {
    char *name;        // copied
    const void *api;   // NULL once dropped
    uint32_t version;  // 0 with no api
} entry;

// A plugin's lifetime, with the payload its functions are given.
typedef struct registered_lifetime {
    cog_plugin_lifetime lifetime;
    void *payload;
} registered_lifetime;

static entry *entries;
static size_t entry_count, entry_capacity;

static registered_lifetime *lifetimes;
static size_t lifetime_count, lifetime_capacity;

// Ends the process: the system's allocator could not give call size bytes.
[[noreturn]] static void out_of_memory(const char *call, size_t size) {
    core_log(COG_LOG_FATAL, "%s: out of memory: %zu bytes", call, size);
    abort(); // core_log has aborted already; this tells the compiler so
}

// A copy of text from the system's allocator, for call.
static char *copy_text(const char *call, const char *text) {
    size_t size = strlen(text) + 1;
    char *copy = malloc(size);
    if (!copy) out_of_memory(call, size);
    return memcpy(copy, text, size);
}

// Grows items, *capacity items of item_size bytes each, to twice as many, for call: where they are now.
static void *grow_items(const char *call, void *items, size_t *capacity, size_t item_size) {
    *capacity = *capacity ? *capacity * 2 : 16;
    void *grown = realloc(items, *capacity * item_size);
    if (!grown) out_of_memory(call, *capacity * item_size);
    return grown;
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
    if (entry_count == entry_capacity)
        entries = grow_items("cog_api_register", entries, &entry_capacity, sizeof *entries);
    entries[i] = (entry){.name = copy_text("cog_api_register", name)};
    entry_count++;
    return i;
}

void cog_api_register(const char *name, cog_api_constructor constructor, void *payload) {
    if (!name || !constructor) {
        core_fail_at_call(__func__, "%s is NULL", !name ? "name" : "constructor");
        return;
    }
    size_t i = find_or_add(name);
    uint32_t version = entries[i].version;
    // The constructor may register other apis, which may move the entries: its own is found again by its index.
    const void *api = constructor(payload, entries[i].api, &version);
    entries[i].api = api;
    entries[i].version = api ? version : 0;
}

const void *cog_api_get(const char *name, uint32_t version) {
    if (!name) return nullptr;
    size_t i = find(name);
    if (i == entry_count || !entries[i].api) return nullptr;
    uint32_t registered = entries[i].version;
    bool same_major = registered / 1000000 == version / 1000000;
    bool minor_at_least = registered / 1000 % 1000 >= version / 1000 % 1000;
    return same_major && minor_at_least ? entries[i].api : nullptr;
}

// ---- lifetimes

void cog_plugin_register_lifetime(const cog_plugin_lifetime *lifetime, void *payload) {
    if (!lifetime) {
        core_fail_at_call(__func__, "lifetime is NULL");
        return;
    }
    if (lifetime_count == lifetime_capacity)
        lifetimes = grow_items(__func__, lifetimes, &lifetime_capacity, sizeof *lifetimes);
    lifetimes[lifetime_count++] = (registered_lifetime){*lifetime, payload};
}

// Runs phase of one lifetime, unless its field is NULL.
static void run_phase(const registered_lifetime *registered, cog_plugin_phase phase, uint64_t updates) {
    const cog_plugin_lifetime *lifetime = &registered->lifetime;
    void (*run)(void *payload) = nullptr;
    switch (phase) {
    case COG_PLUGIN_INIT: run = lifetime->init; break;
    case COG_PLUGIN_FRAME: run = lifetime->frame; break;
    case COG_PLUGIN_BETWEEN_UPDATES:
        if (lifetime->between_updates) lifetime->between_updates(registered->payload, updates);
        return;
    case COG_PLUGIN_SUSPEND: run = lifetime->suspend; break;
    case COG_PLUGIN_RESUME: run = lifetime->resume; break;
    case COG_PLUGIN_SHUTDOWN: run = lifetime->shutdown; break;
    }
    if (run) run(registered->payload);
}

void cog_plugin_run_phase(cog_plugin_phase phase, uint64_t updates) {
    if ((uint32_t)phase > COG_PLUGIN_SHUTDOWN) {
        core_fail_at_call(__func__, "phase is %d, none of cog_plugin_phase's", (int)phase);
        return;
    }
    bool reversed = phase == COG_PLUGIN_SUSPEND || phase == COG_PLUGIN_SHUTDOWN;
    for (size_t i = 0; i < lifetime_count; i++)
        run_phase(&lifetimes[reversed ? lifetime_count - 1 - i : i], phase, updates);
}

// ---- folders of carried files
//
// Their full paths, in the order registered, under a lock of their own, since a read started in main() may look them up
// on a worker while main() registers the next. The paths are never moved or freed, so one got stays valid.

static struct {
    cog_mutex lock;
    char **paths;
    size_t count, capacity;
} folders;

// Whether path is absolute on any of the systems, a drive's included, so that a game's folder is refused on each alike.
static bool is_absolute(const char *path) {
    bool drive = ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) && path[1] == ':';
    return path[0] == '/' || path[0] == '\\' || drive;
}

void cog_plugin_register_files(const char *folder) {
    if (!folder || !*folder) {
        core_fail_at_call(__func__, "folder is %s", !folder ? "NULL" : "empty");
        return;
    }
    if (is_absolute(folder)) {
        core_fail_at_call(__func__, "\"%s\": the folder may not be absolute", folder);
        return;
    }
    char *path = cog_join_current_folder(__func__, folder);
    if (!path) return;
    size_t length = strlen(path);
    while (length > 0 && path[length - 1] == '/') path[--length] = '\0';
    core_mutex_lock(&folders.lock);
    if (folders.count == folders.capacity)
        folders.paths = grow_items(__func__, folders.paths, &folders.capacity, sizeof *folders.paths);
    folders.paths[folders.count++] = path;
    core_mutex_unlock(&folders.lock);
}

const char *cog_plugin_get_files(uint32_t index) {
    core_mutex_lock(&folders.lock);
    const char *path = index < folders.count ? folders.paths[index] : nullptr;
    core_mutex_unlock(&folders.lock);
    return path;
}

// ---- loaders
//
// The loaders by pattern, under a lock of their own, since a game registers them from any thread at any time while the
// apis freeze at cog_run. Like the entries they are the system's malloc, realloc and free.

typedef struct loader {
    char *pattern;
    uint32_t literals; // its characters but the stars, how specific it is
    uint64_t order;    // when it was last registered; the later of two equally specific ones wins
    cog_plugin_loader loader;
} loader;

static struct {
    cog_mutex lock;
    loader *items;
    uint32_t count;
    size_t capacity;
    uint64_t registrations;
} loaders;

static uint32_t literals_of(const char *pattern) {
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

// Registers fn for pattern, as cog_plugin_register_loader does. Under the lock.
static void put_loader(const char *pattern, bool read_file, cog_resource_loader_fn fn, void *payload) {
    loader *item = find_loader(pattern);
    if (!fn) {
        if (!item) return;
        free(item->pattern);
        *item = loaders.items[--loaders.count];
        return;
    }
    if (!item) {
        if (loaders.count == loaders.capacity)
            loaders.items =
                grow_items("cog_plugin_register_loader", loaders.items, &loaders.capacity, sizeof *loaders.items);
        item = &loaders.items[loaders.count++];
        *item = (loader){.pattern = copy_text("cog_plugin_register_loader", pattern), .literals = literals_of(pattern)};
    }
    item->order = ++loaders.registrations;
    item->loader = (cog_plugin_loader){.fn = fn, .payload = payload, .read_file = read_file};
}

void cog_plugin_register_loader(const char *pattern, bool read_file, cog_resource_loader_fn fn, void *payload) {
    if (!pattern) {
        core_fail_at_call(__func__, "pattern is NULL");
        return;
    }
    core_mutex_lock(&loaders.lock);
    put_loader(pattern, read_file, fn, payload);
    core_mutex_unlock(&loaders.lock);
}

// Whether a loads ids before b: more literal characters, then registered later.
static bool beats(const loader *a, const loader *b) {
    return a->literals != b->literals ? a->literals > b->literals : a->order > b->order;
}

bool cog_plugin_match_loader(const char *id, cog_plugin_loader *out, char *tie, size_t tie_size) {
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
