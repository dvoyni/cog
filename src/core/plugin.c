// The registry: the apis by name, each the latest an API constructor returned for it, with its version, the plugins'
// lifetimes, the hooks with their subscribers, and the folders of carried files (api.md, registry; architecture.md,
// Plugins).
//
// Its entries, the apis', the lifetimes' and the hooks', are the system's malloc and realloc, never cog's allocator,
// which is itself an api the registry will hold. They are made by the first register and last the process. Registering
// happens on main()'s thread alone, before cog_run starts any other, so a get reads them with no lock.

#include "core/builtin/core.h"
#include "cog.h"
#include "core/api.h"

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
        entries = cog_grow_system_items("cog_api_register", entries, &entry_capacity, sizeof *entries);
    entries[i] = (entry){.name = cog_copy_system_text("cog_api_register", name)};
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
        lifetimes = cog_grow_system_items(__func__, lifetimes, &lifetime_capacity, sizeof *lifetimes);
    lifetimes[lifetime_count++] = (registered_lifetime){*lifetime, payload};
}

static bool loop_started;

bool cog_plugin_has_loop_started(void) {
    return loop_started;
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
    if (phase == COG_PLUGIN_INIT) loop_started = true;
    bool reversed = phase == COG_PLUGIN_SUSPEND || phase == COG_PLUGIN_SHUTDOWN;
    for (size_t i = 0; i < lifetime_count; i++)
        run_phase(&lifetimes[reversed ? lifetime_count - 1 - i : i], phase, updates);
}

// ---- hooks
//
// Made by the first subscription to a name or the first get of it, while main() composes the game, and never once the
// loop has started, so from then on they are read with no lock. A cog_hook's id is its hook's index plus 1.

typedef struct subscriber {
    cog_hook_fn fn;
    void *payload;
} subscriber;

typedef struct named_hook {
    char *name;               // copied
    subscriber *subscribers;  // in the order they subscribed
    size_t subscriber_count, subscriber_capacity;
} named_hook;

static named_hook *hooks;
static size_t hook_count, hook_capacity;

// The index of the hook named name, or hook_count if there is none.
static size_t find_hook(const char *name) {
    size_t i = 0;
    while (i < hook_count && strcmp(hooks[i].name, name) != 0) i++;
    return i;
}

// The index of the hook named name, made for call with no subscribers if there was none.
static size_t find_or_add_hook(const char *call, const char *name) {
    size_t i = find_hook(name);
    if (i < hook_count) return i;
    if (hook_count == hook_capacity) hooks = cog_grow_system_items(call, hooks, &hook_capacity, sizeof *hooks);
    hooks[i] = (named_hook){.name = cog_copy_system_text(call, name)};
    hook_count++;
    return i;
}

void cog_hook_subscribe(const char *name, cog_hook_fn fn, void *payload) {
    if (!name || !fn) {
        core_fail_at_call(__func__, "%s is NULL", !name ? "name" : "fn");
        return;
    }
    if (loop_started) {
        core_fail_at_call(__func__, "\"%s\": called once the loop has started: call it in main(), before cog_run",
                          name);
        return;
    }
    size_t i = find_or_add_hook(__func__, name);  // which may move the hooks
    named_hook *hook = &hooks[i];
    if (hook->subscriber_count == hook->subscriber_capacity)
        hook->subscribers = cog_grow_system_items(__func__, hook->subscribers, &hook->subscriber_capacity,
                                                  sizeof *hook->subscribers);
    hook->subscribers[hook->subscriber_count++] = (subscriber){fn, payload};
}

cog_hook cog_hook_get(const char *name) {
    if (!name) {
        core_fail_at_call(__func__, "name is NULL");
        return (cog_hook){};
    }
    if (!loop_started) return (cog_hook){find_or_add_hook(__func__, name) + 1};
    size_t i = find_hook(name);
    return i < hook_count && hooks[i].subscriber_count ? (cog_hook){i + 1} : (cog_hook){};
}

void cog_hook_trigger(cog_hook hook, void *data) {
    if (!hook.id) return;
    // A subscriber called before the loop starts may subscribe or get a hook, which may move both lists: each is found
    // again by its index.
    size_t i = hook.id - 1;
    for (size_t j = 0; j < hooks[i].subscriber_count; j++) {
        const subscriber *called = &hooks[i].subscribers[j];
        called->fn(called->payload, data);
    }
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
        folders.paths = cog_grow_system_items(__func__, folders.paths, &folders.capacity, sizeof *folders.paths);
    folders.paths[folders.count++] = path;
    core_mutex_unlock(&folders.lock);
}

const char *cog_plugin_get_files(uint32_t index) {
    core_mutex_lock(&folders.lock);
    const char *path = index < folders.count ? folders.paths[index] : nullptr;
    core_mutex_unlock(&folders.lock);
    return path;
}
