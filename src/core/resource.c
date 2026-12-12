// Resources: loaders registered by pattern, requests run as background job items, gets that load on first use, failing
// an id, and reference counts (api.md, Resources; architecture.md, Resources).
//
// One lock guards the patterns, the ids and their requests. An id's entry, made on its first use, is found by name,
// and its handle, kept for good, holds it. A request lives from its load until its work ends: it starts with one piece
// of work open, the loader's, and each hold opens one more. Unloading the id to 0 drops its request, which is then no
// longer the id's active one: it only waits for its work to end, changing nothing of the id. Messages are logged once
// the lock is given up, since the game's log callback may call back in.

#include "core/core.h"
#include "cog.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// The longest message logged, terminator included; a longer one is cut to fit.
constexpr size_t message_size = 1024;

typedef struct pattern {
    char *text;
    uint32_t literals; // its characters but the stars, how specific it is
    uint64_t order;    // when it was last registered; the later of two equally specific ones wins
    cog_resource_loader_fn fn;
    void *payload;
} pattern;

typedef struct entry entry;

struct cog_resource_request {
    entry *entry;
    cog_resource_loader_fn fn;
    void *payload;
    uint32_t open; // work not yet returned: the loader's, and each hold's
    bool created;  // something was created under the id
};

struct entry {
    char *id;
    uint64_t hash;
    uint64_t handle;
    uint32_t refs;
    cog_resource_state state;     // while loaded
    cog_resource_request *active; // the request in flight, or NULL
};

// What to log once the lock is given up: a tie between patterns and a failure, each "" for none.
typedef struct to_log {
    char tie[message_size];
    char failure[message_size];
} to_log;

static struct {
    cog_mutex lock;
    pattern *patterns;
    uint32_t pattern_count, pattern_capacity;
    uint64_t registrations;
    entry **by_name; // open addressing, a power of 2 long
    uint32_t name_count, name_capacity;
} registry;

static cog_handles handles = {.name = "resource"};

// The request whose work this thread runs, or NULL.
static thread_local cog_resource_request *current;

// Whether r's id was unloaded to 0 since r started, so r changes nothing. Under the lock.
static bool dropped(const cog_resource_request *r) {
    return r->entry->active != r;
}

// ---- patterns

static uint32_t literals_of(const char *text) {
    uint32_t n = 0;
    for (const char *c = text; *c; c++) n += *c != '*';
    return n;
}

// Whether id matches text, where * matches any characters, '/' included: on a mismatch, the last star takes one
// more character.
static bool matches(const char *text, const char *id) {
    const char *star = nullptr, *resume = nullptr;
    while (*id) {
        if (*text == '*') {
            star = text++;
            resume = id;
        } else if (*text == *id) {
            text++;
            id++;
        } else if (star) {
            text = star + 1;
            id = ++resume;
        } else {
            return false;
        }
    }
    while (*text == '*') text++;
    return !*text;
}

static pattern *find_pattern(const char *text) {
    for (uint32_t i = 0; i < registry.pattern_count; i++)
        if (strcmp(registry.patterns[i].text, text) == 0) return &registry.patterns[i];
    return nullptr;
}

// Whether a loads ids before b: more literal characters, then registered later.
static bool beats(const pattern *a, const pattern *b) {
    return a->literals != b->literals ? a->literals > b->literals : a->order > b->order;
}

// The pattern that loads id, or NULL, writing into tie what to log when two match it equally well. Under the lock.
static pattern *match(const char *id, char *tie) {
    pattern *best = nullptr, *tied = nullptr; // tied: the best of those as specific as best, best aside
    for (uint32_t i = 0; i < registry.pattern_count; i++) {
        pattern *p = &registry.patterns[i];
        if (!matches(p->text, id)) continue;
        if (!best || beats(p, best)) {
            tied = best && best->literals == p->literals ? best : nullptr;
            best = p;
        } else if (p->literals == best->literals && (!tied || p->order > tied->order)) {
            tied = p;
        }
    }
    if (tied)
        snprintf(tie, message_size,
                 "\"%s\": loader patterns \"%s\" and \"%s\" match it equally well; \"%s\", registered later, loads it",
                 id, tied->text, best->text, best->text);
    return best;
}

static char *copy_string(const char *text) {
    size_t size = strlen(text) + 1;
    return memcpy(cog_alloc(size), text, size);
}

void cog_on_resource_request(const char *pattern_text, bool, cog_resource_loader_fn fn, void *payload) {
    if (!pattern_text) {
        cog_fail_at_call(__func__, "pattern is NULL");
        return;
    }
    cog_mutex_lock(&registry.lock);
    pattern *p = find_pattern(pattern_text);
    if (!fn && p) {
        cog_free(p->text);
        *p = registry.patterns[--registry.pattern_count];
    } else if (fn) {
        if (!p) {
            if (registry.pattern_count == registry.pattern_capacity) {
                registry.pattern_capacity = registry.pattern_capacity ? registry.pattern_capacity * 2 : 16;
                registry.patterns =
                    cog_realloc(registry.patterns, registry.pattern_capacity * sizeof *registry.patterns);
            }
            p = &registry.patterns[registry.pattern_count++];
            *p = (pattern){.text = copy_string(pattern_text), .literals = literals_of(pattern_text)};
        }
        p->order = ++registry.registrations;
        p->fn = fn;
        p->payload = payload;
    }
    cog_mutex_unlock(&registry.lock);
}

// ---- ids

// FNV-1a.
static uint64_t hash_of(const char *id) {
    uint64_t hash = 14695981039346656037ull;
    for (const char *c = id; *c; c++) hash = (hash ^ (unsigned char)*c) * 1099511628211ull;
    return hash;
}

// The slot of by_name where the id is, or where it would go. Under the lock, by_name not full.
static entry **name_slot(const char *id, uint64_t hash) {
    uint32_t mask = registry.name_capacity - 1;
    for (uint32_t i = (uint32_t)hash & mask;; i = (i + 1) & mask) {
        entry **slot = &registry.by_name[i];
        if (!*slot || ((*slot)->hash == hash && strcmp((*slot)->id, id) == 0)) return slot;
    }
}

// id's entry, or NULL if it was never used. Under the lock.
static entry *find(const char *id) {
    return registry.name_capacity ? *name_slot(id, hash_of(id)) : nullptr;
}

// Keeps by_name at most three quarters full. Under the lock.
static void grow_names(void) {
    if ((registry.name_count + 1) * 4 <= registry.name_capacity * 3) return;
    entry **old = registry.by_name;
    uint32_t old_capacity = registry.name_capacity;
    registry.name_capacity = old_capacity ? old_capacity * 2 : 64;
    registry.by_name = cog_alloc(registry.name_capacity * sizeof *registry.by_name);
    memset(registry.by_name, 0, registry.name_capacity * sizeof *registry.by_name);
    for (uint32_t i = 0; i < old_capacity; i++)
        if (old[i]) *name_slot(old[i]->id, old[i]->hash) = old[i];
    cog_free(old);
}

// id's entry, made with its handle on its first use. Under the lock.
static entry *reserve(const char *id) {
    if (registry.name_capacity) {
        entry *e = *name_slot(id, hash_of(id));
        if (e) return e;
    }
    grow_names();
    entry *e = cog_alloc(sizeof *e);
    *e = (entry){.id = copy_string(id), .hash = hash_of(id)};
    e->handle = cog_handle_make(&handles, e);
    *name_slot(e->id, e->hash) = e;
    registry.name_count++;
    return e;
}

// Embedded resources' ids, always loaded.
static bool reserved(const char *id) {
    return strncmp(id, "cog:", 4) == 0;
}

static void log_all(const to_log *l) {
    if (*l->tie) cog_fail_later("%s", l->tie);
    if (*l->failure) cog_fail_later("%s", l->failure);
}

// Fails e unless it failed already, writing into failure what to log. Under the lock.
[[gnu::format(printf, 3, 4)]] static void fail_entry(entry *e, char *failure, const char *fmt, ...) {
    if (e->state == COG_RESOURCE_FAILED) return;
    e->state = COG_RESOURCE_FAILED;
    va_list args;
    va_start(args, fmt);
    vsnprintf(failure, message_size, fmt, args);
    va_end(args);
}

// ---- requests

// Ends one piece of r's work; the last makes the id READY, or fails it if nothing was created under it, and frees r.
// Under the lock.
static void work_done(cog_resource_request *r, char *failure) {
    if (--r->open) return;
    entry *e = r->entry;
    if (!dropped(r)) {
        e->active = nullptr;
        if (!r->created)
            fail_entry(e, failure, "\"%s\": its loader created nothing", e->id);
        else if (e->state == COG_RESOURCE_PENDING)
            e->state = COG_RESOURCE_READY;
    }
    cog_free(r);
}

static void end_work(cog_resource_request *r) {
    char failure[message_size] = "";
    cog_mutex_lock(&registry.lock);
    work_done(r, failure);
    cog_mutex_unlock(&registry.lock);
    if (*failure) cog_fail_later("%s", failure);
}

// The job item running r's loader, unless the id was unloaded first.
static bool run_loader(void *payload, uint32_t) {
    cog_resource_request *r = payload;
    cog_mutex_lock(&registry.lock);
    bool run = !dropped(r);
    cog_mutex_unlock(&registry.lock);
    if (run) {
        cog_resource_request *outer = current;
        current = r;
        entry *e = r->entry;
        r->fn(r->payload, (cog_resource){e->handle}, e->id, (cog_bytes){}, false);
        current = outer;
    }
    end_work(r);
    return true;
}

// Adds a reference to e, starting its request on its load from 0 references, then gives up the lock, logs and runs
// the request's loader as a background job item, asking nothing of the job after. Under the lock, which it gives up.
static void load_and_unlock(entry *e) {
    to_log l = {};
    cog_resource_request *r = nullptr;
    if (!reserved(e->id) && !e->refs++) {
        e->state = COG_RESOURCE_PENDING;
        pattern *p = match(e->id, l.tie);
        if (p) {
            r = e->active = cog_alloc(sizeof *r);
            *r = (cog_resource_request){.entry = e, .fn = p->fn, .payload = p->payload, .open = 1};
        } else {
            fail_entry(e, l.failure, "\"%s\": no loader's pattern matches it", e->id);
        }
    }
    cog_mutex_unlock(&registry.lock);
    log_all(&l);
    if (r) cog_job_release(cog_job_run(run_loader, r, 1, COG_JOB_BACKGROUND));
}

cog_resource cog_resource_get(const char *id, const char *call) {
    if (!id) {
        cog_fail_at_call(call, "id is NULL");
        return (cog_resource){};
    }
    cog_mutex_lock(&registry.lock);
    entry *e = reserve(id);
    cog_resource res = {e->handle};
    // Gets come every frame, so one of an id loaded already, or always, goes no further.
    if (e->refs || reserved(id))
        cog_mutex_unlock(&registry.lock);
    else
        load_and_unlock(e);
    return res;
}

static void load_one(const char *id) {
    cog_mutex_lock(&registry.lock);
    load_and_unlock(reserve(id));
}

static void unload_one(const char *id) {
    if (reserved(id)) return;
    cog_mutex_lock(&registry.lock);
    entry *e = find(id);
    bool loaded = e && e->refs;
    if (loaded && --e->refs == 0) e->active = nullptr;
    cog_mutex_unlock(&registry.lock);
    if (!loaded) cog_fail_at_call("cog_resources_unload", "\"%s\" is not loaded", id);
}

// Calls one with each of ids, failing call for NULL ones.
static void each_id(const char *const *ids, uint32_t count, const char *call, void (*one)(const char *id)) {
    if (!ids && count) {
        cog_fail_at_call(call, "ids is NULL with a count of %" PRIu32, count);
        return;
    }
    for (uint32_t i = 0; i < count; i++) {
        if (ids[i])
            one(ids[i]);
        else
            cog_fail_at_call(call, "ids[%" PRIu32 "] is NULL", i);
    }
}

void cog_resources_load(const char *const *ids, uint32_t count) {
    each_id(ids, count, __func__, load_one);
}

void cog_resources_unload(const char *const *ids, uint32_t count) {
    each_id(ids, count, __func__, unload_one);
}

cog_resource_state cog_get_resource_state(const char *id) {
    if (!id) {
        cog_fail_at_call(__func__, "id is NULL");
        return COG_RESOURCE_FAILED;
    }
    if (reserved(id)) return COG_RESOURCE_READY;
    cog_mutex_lock(&registry.lock);
    entry *e = find(id);
    cog_resource_state state = e && e->refs ? e->state : COG_RESOURCE_FAILED;
    cog_mutex_unlock(&registry.lock);
    return state;
}

void cog_resource_fail(cog_resource res, const char *fmt, ...) {
    entry *e = cog_handle_get(&handles, res.id, __func__, nullptr);
    if (!e) return;
    char reason[message_size] = "";
    if (fmt) {
        va_list args;
        va_start(args, fmt);
        vsnprintf(reason, sizeof reason, fmt, args);
        va_end(args);
    }
    char failure[message_size] = "";
    cog_mutex_lock(&registry.lock);
    // A dropped request's work and an id not loaded change nothing.
    if (e->refs && !(current && dropped(current))) fail_entry(e, failure, "\"%s\": %s", e->id, reason);
    cog_mutex_unlock(&registry.lock);
    if (*failure) cog_fail_later("%s", failure);
}

bool cog_resource_created(cog_resource res) {
    if (!current) return true;
    cog_mutex_lock(&registry.lock);
    bool kept = !dropped(current);
    if (kept && res.id == current->entry->handle) current->created = true;
    cog_mutex_unlock(&registry.lock);
    return kept;
}

cog_resource_request *cog_resource_work_hold(void) {
    if (!current) return nullptr;
    cog_mutex_lock(&registry.lock);
    current->open++;
    cog_mutex_unlock(&registry.lock);
    return current;
}

void cog_resource_work_done(cog_resource_request *request) {
    if (request) end_work(request);
}
