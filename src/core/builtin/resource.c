// Resources: handles reserved by id for life, sub-ids, loaders matched by pattern, requests run as
// background job items, gets that load on first use, creates into handles, an id's readiness and failure, reference
// counts, dependencies between ids, the progress event, reloads, the reads of loaders' files, their waits for other
// resources and their work in pieces (api.md, Resources and Files; architecture.md, Resources).
//
// One lock guards the ids, their requests and what every handle holds; the loaders are loader.c's, under its own.
// Each handle of the table holds a holder: the resource put into it, and the id whose handle it is, or none for an
// unmanaged one. An id's entry, made with its handle on its first use, is found by name; a sub-id's entry links to its
// id's, its root, which keeps the count, the state and the request of both. A request lives from its load until its
// work ends: it starts with one piece of work open, the loader's, and each hold opens one more. Unloading the id to 0
// drops its request, which is then no longer the id's active one: it only waits for its work to end, changing nothing
// of the id. The ids a request's work gets or loads are its id's dependencies, each holding one reference for it until
// it is unloaded; they form no cycle. An embedded "cog:" id is loaded once, for good, its request run at once by the
// loader it was embedded with, which its reloads run too; gets, loads and unloads of it do nothing. A reload is a
// request too, flagged so its work holds nothing; it marks each handle of its id holding a resource as awaiting its
// create, and the work's end fails the id if one still awaits. An id is in flight, for progress, while it is loaded and
// PENDING; unloaded, it reads FAILED. What it waits for, its pieces and its resources still pending, counts beside it
// while it is in flight, and all of it as finished once it no longer is. Messages are logged, and resources destroyed, once the lock is given up, since
// the game's log callback and a module's destroy may call back in.
//
// A request starts its loader's own files, the id's and its traits', through the file space, both at once, and a
// background job item, which returns false while either is pending, so it blocks no thread. Once they settle it calls
// the loader, or fails the id. A read fs_api->resource_read asked for is such an item too, of one file, which holds one
// piece of its request's work open and calls the read's callback as the request's work. Once the request is dropped,
// each ends at its next call, its files pending or not, calling nothing. A wait,
// core_api->resources_wait's, is an item of the same kind that looks at its ids' handles instead of a file, all under
// one lock, so nothing need tell it that one of them was made, failed or unloaded.
//
// core_api->resource_run's pieces are one background job, which holds one piece of its request's work open for them all
// and calls nothing once the request is dropped or its id failed. The files a call was given, and what
// core_api->resource_alloc gave, outlast it: the loader's files and the memory are the request's, freed as its work
// ends, and a read's file is freed once its callback and all the work begun there, which holds the read too, have ended.

#include "core/builtin/core.h"
#include "platform/api.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

// The longest message logged, terminator included; a longer one is cut to fit.
constexpr size_t message_size = 1024;

typedef struct entry entry;

// Memory of core_api->resource_alloc's, before the bytes it gave.
typedef struct shared_block {
    alignas(max_align_t) struct shared_block *next;
} shared_block;

struct cog_resource_request {
    entry *entry; // a root
    cog_resource_loader_fn fn;
    void *payload;
    uint32_t open;  // work not yet returned: the loader's, its files' reads first, and each hold's
    uint32_t flags; // COG_LOADER_READ_*, the files the loader is given
    cog_file file;  // the id's, and its traits', being read for the loader; 0 for one it is not given
    cog_file traits;
    shared_block *shared; // what its work was given by core_api->resource_alloc
    bool created; // something was created under the id
    bool reload;  // the id is loaded already, and its loader runs again
};

// What a handle holds.
typedef struct holder {
    entry *entry;                  // the id whose handle it is, or NULL for an unmanaged one
    const cog_resource_type *type; // NULL while it holds nothing
    void *object;
    cog_resource_state state; // the object's; PENDING while lost
    bool lost;                // its module marked the object lost, to be put in its place by the next create
    bool awaiting;            // its id is reloading, and the reload has not created into it yet
} holder;

struct entry {
    char *id;
    size_t length;
    uint64_t hash;
    uint64_t handle;
    holder holder;
    entry *root;     // the id it is a sub-id of, or itself
    entry *next_sub; // the root's next sub-id
    // A root's own, for it and its sub-ids.
    entry *subs;
    uint32_t refs;
    cog_resource_state state;     // while loaded
    cog_resource_request *active; // the request in flight, or NULL
    uint32_t pending;             // resources put under it still pending, and pieces of its request's not yet ended
    entry **deps;                 // the ids it depends on, each holding a reference for it
    uint32_t dep_count, dep_capacity;
    uint32_t visit;               // the last cycle search that passed it
    entry *toward;                // the dependency it found the searched id through
    bool reloading;               // it is PENDING with a reload, until it leaves PENDING
    bool owed;                    // a reload was asked for while its request was active, to start once its work ends,
                                  // unless its loader starts after
    cog_resource_loader_fn embed; // an embedded id's own loader, which no pattern replaces, or NULL
    void *embed_payload;
};

// A resource to destroy.
typedef struct doomed {
    const cog_resource_type *type;
    void *object;
} doomed;

// What to do once the lock is given up: log a tie between patterns and a failure found later, fail call for a stale
// handle or with a refusal, and destroy resources. Each message is "" and stale 0 for none.
typedef struct after {
    char tie[message_size];
    char failure[message_size];
    const char *call;
    uint64_t stale;
    char refusal[message_size];
    doomed *doomed;
    uint32_t doomed_count, doomed_capacity;
} after;

static struct {
    cog_mutex lock;
    entry **by_name; // open addressing, a power of 2 long
    uint32_t name_count, name_capacity;
    uint32_t searches; // cycle searches made, each marking the entries it passes
    // Progress: ids that went in flight since loading began, the pieces and the resources of those in flight, and those
    // of them all that are done.
    uint32_t started, finished;
    cog_resource_progress_fn progress;
    void *progress_payload;
} registry;

static cog_handles handles = {.name = "resource"};

// The request whose work this thread runs, or NULL.
static thread_local cog_resource_request *current;

typedef struct resource_read resource_read;

// The read whose callback began the work this thread runs, or NULL for the loader's own.
static thread_local resource_read *current_read;

// What a piece of a request's work holds until it ends: the request, and the read whose callback began it, or NULL.
typedef struct work {
    cog_resource_request *request;
    resource_read *read;
} work;

// Makes w the work this thread runs, and gives the one it ran.
static work swap_work(work w) {
    work outer = {current, current_read};
    current = w.request;
    current_read = w.read;
    return outer;
}

// Whether r's id was unloaded to 0 since r started, so r changes nothing. Under the lock.
static bool dropped(const cog_resource_request *r) {
    return r->entry->active != r;
}

// Whether r's pieces are dropped: r is, or its id failed. Under the lock.
static bool is_over(const cog_resource_request *r) {
    return dropped(r) || r->entry->state == COG_RESOURCE_FAILED;
}

// dropped, taking the lock.
static bool is_dropped(const cog_resource_request *r) {
    core_mutex_lock(&registry.lock);
    bool gone = dropped(r);
    core_mutex_unlock(&registry.lock);
    return gone;
}

// A copy of text's first length characters, terminated.
static char *copy_string(const char *text, size_t length) {
    char *copy = memcpy(core_api->alloc(length + 1), text, length);
    copy[length] = '\0';
    return copy;
}

// ---- ids

// FNV-1a over id's first length characters.
static uint64_t hash_of(const char *id, size_t length) {
    uint64_t hash = 14695981039346656037ull;
    for (size_t i = 0; i < length; i++) hash = (hash ^ (unsigned char)id[i]) * 1099511628211ull;
    return hash;
}

// The slot of by_name where the id made of id's first length characters is, or where it would go. Under the lock,
// by_name not full.
static entry **name_slot(const char *id, size_t length, uint64_t hash) {
    uint32_t mask = registry.name_capacity - 1;
    for (uint32_t i = (uint32_t)hash & mask;; i = (i + 1) & mask) {
        entry *e = registry.by_name[i];
        if (!e || (e->hash == hash && e->length == length && memcmp(e->id, id, length) == 0))
            return &registry.by_name[i];
    }
}

// The length of the id that id, length characters long, is a sub-id of: up to its first '#', or all of it for an id
// of its own.
static size_t root_length(const char *id, size_t length) {
    const char *hash = memchr(id, '#', length);
    return hash && hash != id ? (size_t)(hash - id) : length;
}

// The root of id's entry, or NULL if it was never used: a sub-id's is its id's, though the sub-id was never used.
// Under the lock.
static entry *find_root(const char *id) {
    size_t length = root_length(id, strlen(id));
    return registry.name_capacity ? *name_slot(id, length, hash_of(id, length)) : nullptr;
}

// Keeps by_name at most three quarters full. Under the lock.
static void grow_names(void) {
    if ((registry.name_count + 1) * 4 <= registry.name_capacity * 3) return;
    entry **old = registry.by_name;
    uint32_t old_capacity = registry.name_capacity;
    registry.name_capacity = old_capacity ? old_capacity * 2 : 64;
    registry.by_name = core_api->alloc(registry.name_capacity * sizeof *registry.by_name);
    memset(registry.by_name, 0, registry.name_capacity * sizeof *registry.by_name);
    for (uint32_t i = 0; i < old_capacity; i++)
        if (old[i]) *name_slot(old[i]->id, old[i]->length, old[i]->hash) = old[i];
    core_api->free(old);
}

// The entry of the id made of id's first length characters, made with its handle on its first use, as its own root.
// Under the lock.
static entry *reserve_one(const char *id, size_t length) {
    uint64_t hash = hash_of(id, length);
    if (registry.name_capacity) {
        entry *e = *name_slot(id, length, hash);
        if (e) return e;
    }
    grow_names();
    entry *e = core_api->alloc(sizeof *e);
    *e = (entry){.id = copy_string(id, length), .length = length, .hash = hash};
    e->root = e;
    e->holder.entry = e;
    e->handle = core_handle_make(&handles, &e->holder);
    *name_slot(e->id, length, hash) = e;
    registry.name_count++;
    return e;
}

// id's entry, made on its first use, and a sub-id's root with it. Under the lock.
static entry *reserve(const char *id) {
    size_t length = strlen(id), root = root_length(id, length);
    entry *e = reserve_one(id, length);
    if (root < length && e->root == e) {
        e->root = reserve_one(id, root);
        e->next_sub = e->root->subs;
        e->root->subs = e;
    }
    return e;
}

// Embedded resources' ids, always loaded, their sub-ids' included.
static bool reserved(const char *id) {
    return strncmp(id, "cog:", 4) == 0;
}

// Writes what a message calls the resource of id, an id or NULL for an unmanaged one, in handle: its id, quoted, or
// its handle. Gives the characters written.
static int name_of(const char *id, uint64_t handle, char *buffer, size_t size) {
    return id ? snprintf(buffer, size, "\"%s\"", id) : snprintf(buffer, size, "resource 0x%016" PRIx64, handle);
}

// Whether id, which holds a resource of held, was loaded as CPU data by the built-in "*" loader, since no other's
// pattern matches it.
static bool is_loaded_as_data(const char *id, const cog_resource_type *held) {
    cog_loader loader;
    return held == &cog_data_type && cog_match_loader(id, &loader, nullptr, 0) && loader.fn == cog_data_load;
}

static bool ends_with(const char *text, const char *ending) {
    size_t size = strlen(text), ending_size = strlen(ending);
    return size >= ending_size && strcmp(text + size - ending_size, ending) == 0;
}

// Fails call for the use as another resource of id, a file no loader of its own is registered for.
static void fail_loaded_as_data(const char *call, const char *id) {
    const char *extension = strrchr(id, '.');
    if (!extension || strchr(extension, '/')) {
        core_fail_at_call(call, "%s: no loader is registered for it, so it was loaded as plain data", id);
        return;
    }
    // Those of the loaders that cog_plugin_register_builtins leaves out, and what registers each.
    static const struct {
        const char *ending, *hint;
    } left_out[] = {
        {".glb", ": call cog_plugin_register_builtins_3d"},
        {".gltf", ": call cog_plugin_register_builtins_3d"},
        {".material.json", ": call cog_plugin_register_builtins_3d"},
        {".terrain.json", ": call cog_terrain_builtin_register"},
    };
    const char *hint = "";
    for (size_t i = 0; i < sizeof left_out / sizeof *left_out; i++)
        if (ends_with(id, left_out[i].ending)) extension = left_out[i].ending, hint = left_out[i].hint;
    core_fail_at_call(call, "%s: no loader is registered for *%s, so it was loaded as plain data%s", id, extension,
                      hint);
}

// Fails call for the get, use or destroy of type given handle, which holds a resource of held, the id's when id is
// given. A NULL call fails nothing.
static void fail_holds_another(const char *call, const char *id, uint64_t handle, const cog_resource_type *held,
                               const cog_resource_type *type) {
    if (!call) return;
    if (id && is_loaded_as_data(id, held)) {
        fail_loaded_as_data(call, id);
        return;
    }
    char name[message_size];
    name_of(id, handle, name, sizeof name);
    core_fail_at_call(call, "%s holds a %s, not a %s", name, held->name, type->name);
}

// The holder of the live handle, or NULL for 0, silently, and for a stale handle, noting it in a for call. Under the
// lock.
static holder *holder_of(uint64_t handle, after *a, const char *call) {
    bool stale = false;
    holder *h = cog_handle_get(&handles, handle, nullptr, &stale);
    if (stale && handle) {
        a->stale = handle;
        a->call = call;
    }
    return h;
}

// Notes in a to fail call with a message about h, the handle given, which starts with its name.
[[gnu::format(printf, 5, 6)]] static void refuse(after *a, const char *call, const holder *h, uint64_t handle,
                                                 const char *fmt, ...) {
    a->call = call;
    int n = name_of(h->entry ? h->entry->id : nullptr, handle, a->refusal, message_size);
    if (n < 0 || (size_t)n >= message_size) return;
    va_list args;
    va_start(args, fmt);
    vsnprintf(a->refusal + n, message_size - (size_t)n, fmt, args);
    va_end(args);
}

// Empties h, noting what it held in a to destroy. Under the lock.
static void empty(holder *h, after *a) {
    if (!h->type) return;
    if (a->doomed_count == a->doomed_capacity) {
        a->doomed_capacity = a->doomed_capacity ? a->doomed_capacity * 2 : 8;
        a->doomed = core_api->realloc(a->doomed, a->doomed_capacity * sizeof *a->doomed);
    }
    a->doomed[a->doomed_count++] = (doomed){h->type, h->object};
    *h = (holder){.entry = h->entry};
}

// The entry after e among root's and its sub-ids', root first, or NULL after the last.
static entry *next_under(const entry *root, const entry *e) {
    return e == root ? root->subs : e->next_sub;
}

// Empties root's handle and its sub-ids'. Under the lock.
static void empty_all(entry *root, after *a) {
    for (entry *e = root; e; e = next_under(root, e)) empty(&e->holder, a);
    root->pending = 0;
}

// Logs, fails calls and destroys what a holds, once the lock is given up.
static void finish(after *a) {
    if (*a->tie) core_fail_later("%s", a->tie);
    if (*a->failure) core_fail_later("%s", a->failure);
    if (a->stale) core_handle_fail_stale(&handles, a->stale, a->call);
    if (*a->refusal) core_fail_at_call(a->call, "%s", a->refusal);
    for (uint32_t i = 0; i < a->doomed_count; i++) a->doomed[i].type->destroy(a->doomed[i].object);
    core_api->free(a->doomed);
}

// Adds count resources or pieces root waits for, for progress too while it is in flight. Under the lock.
static void add_pending(entry *root, uint32_t count) {
    root->pending += count;
    if (root->state == COG_RESOURCE_PENDING) registry.started += count;
}

// One of what root waits for is done. Under the lock.
static void end_pending(entry *root) {
    root->pending--;
    registry.finished += root->state == COG_RESOURCE_PENDING;
}

// Counts root, and what it still waits for, as no longer in flight if it was, before it leaves PENDING: ready, failed
// or unloaded, its reload with it. Under the lock.
static void land(entry *root) {
    if (root->state == COG_RESOURCE_PENDING) registry.finished += 1 + root->pending;
    root->reloading = false;
}

// Fails root unless it failed already, noting in a what to log and to destroy: every resource under it. Under the
// lock.
[[gnu::format(printf, 3, 4)]] static void fail_root(entry *root, after *a, const char *fmt, ...) {
    if (root->state == COG_RESOURCE_FAILED) return;
    land(root);
    root->state = COG_RESOURCE_FAILED;
    va_list args;
    va_start(args, fmt);
    vsnprintf(a->failure, message_size, fmt, args);
    va_end(args);
    empty_all(root, a);
}

// Makes root READY once its work is done and nothing under it is pending. Under the lock.
static void maybe_ready(entry *root) {
    if (root->refs && !root->active && root->state == COG_RESOURCE_PENDING && !root->pending) {
        land(root);
        root->state = COG_RESOURCE_READY;
    }
}

cog_resource core_resource_id(const char *id) {
    if (!id) {
        core_fail_at_call("core_api->resource_id", "id is NULL");
        return (cog_resource){};
    }
    core_mutex_lock(&registry.lock);
    cog_resource res = {reserve(id)->handle};
    core_mutex_unlock(&registry.lock);
    return res;
}

cog_resource core_new_resource_id(void) {
    return (cog_resource){core_handle_make(&handles, core_api->alloc_zero(sizeof(holder)))};
}

// ---- requests

// Starts root's request, a reload or not, its loader matched now, or an embedded id's own, and gives it to be run once
// the lock is given up; with no loader matching, or one reading files for an id that is no path, fails root
// instead. Under the lock.
static cog_resource_request *start_request(entry *root, bool reload, after *a) {
    cog_loader loader = {.fn = root->embed, .payload = root->embed_payload}, *p = &loader;
    if (!p->fn && !cog_match_loader(root->id, p, a->tie, sizeof a->tie)) {
        fail_root(root, a, "\"%s\": no loader's pattern matches it", root->id);
        return nullptr;
    }
    const char *problem = p->flags ? fs_api->get_path_problem(root->id) : nullptr;
    if (problem) {
        fail_root(root, a, "\"%s\": not a path to read: %s", root->id, problem);
        return nullptr;
    }
    cog_resource_request *r = root->active = core_api->alloc(sizeof *r);
    *r = (cog_resource_request){
        .entry = root, .fn = p->fn, .payload = p->payload, .open = 1, .flags = p->flags, .reload = reload};
    return r;
}

// Starts root's reload, marking each of its handles holding a resource as awaiting its create, and gives it to be run
// once the lock is given up. Nothing for root not loaded or failed; while its request is active, the reload is owed to
// its work's end, unless its loader has yet to start. Under the lock.
static cog_resource_request *reload_root(entry *root, after *a) {
    if (!root->refs || root->state == COG_RESOURCE_FAILED) return nullptr;
    if (root->active) {
        root->owed = true;
        return nullptr;
    }
    if (root->state == COG_RESOURCE_READY) {
        root->state = COG_RESOURCE_PENDING;
        registry.started += 1 + root->pending;
    }
    root->reloading = true;
    for (entry *e = root; e; e = next_under(root, e)) e->holder.awaiting = e->holder.type != nullptr;
    return start_request(root, true, a);
}

// Fails root if one of its handles still awaits its reload's create, naming the first. Under the lock.
static void check_reloaded(entry *root, after *a) {
    for (entry *e = root; e; e = next_under(root, e)) {
        if (!e->holder.awaiting) continue;
        fail_root(root, a, "\"%s\": its reload did not create its %s again", e->id, e->holder.type->name);
        return;
    }
}

// Ends r, whose work has all ended: makes the id READY once nothing under it is pending, or fails it if nothing was
// created under it, or a reload's handle was not created into, frees r, and gives the reload owed, to be run once the
// lock is given up. Under the lock.
static cog_resource_request *end_request(cog_resource_request *r, after *a) {
    entry *root = r->entry;
    cog_resource_request *owed = nullptr;
    if (!dropped(r)) {
        root->active = nullptr;
        if (r->reload) check_reloaded(root, a);
        if (!r->created)
            fail_root(root, a, "\"%s\": its loader created nothing", root->id);
        else
            maybe_ready(root);
        if (root->owed) {
            root->owed = false;
            owed = reload_root(root, a);
        }
    }
    core_api->free(r);
    return owed;
}

static void run_request(cog_resource_request *r);

// Takes one from open, and tells whether it was the last.
static bool take_last(uint32_t *open) {
    core_mutex_lock(&registry.lock);
    bool last = --*open == 0;
    core_mutex_unlock(&registry.lock);
    return last;
}

// A read fs_api->resource_read asked for, holding a piece of its request's work open until its callback has returned,
// and its file until all the work begun there has ended.
struct resource_read {
    work work;     // begun by
    uint64_t res;  // the handle fn is given
    cog_resource_read_fn fn;
    void *payload;
    cog_file file;
    uint32_t open; // its own, until its callback has returned, and one for each piece of work begun there
};

// Ends one of what holds read open; the last closes its file, then lets go of the read it was begun by, in turn.
static void release_read(resource_read *read) {
    while (read && take_last(&read->open)) {
        resource_read *begun_by = read->work.read;
        fs_api->close(read->file);
        core_api->free(read);
        read = begun_by;
    }
}

// Closes the files r's loader was given and frees what its work was given by core_api->resource_alloc.
static void free_holdings(cog_resource_request *r) {
    if (r->file.id) fs_api->close(r->file);
    if (r->traits.id) fs_api->close(r->traits);
    for (shared_block *b = r->shared, *next; b; b = next) {
        next = b->next;
        core_api->free(b);
    }
}

// Ends a piece of work, w. What the last piece held is let go before the id is done.
static void end_work(work w) {
    release_read(w.read);
    cog_resource_request *r = w.request;
    if (!take_last(&r->open)) return;
    free_holdings(r);
    after a = {};
    core_mutex_lock(&registry.lock);
    cog_resource_request *owed = end_request(r, &a);
    core_mutex_unlock(&registry.lock);
    finish(&a);
    run_request(owed);
}

// Holds a new piece of the work this thread runs open, until end_work is called with it.
static work hold_work(void) {
    core_mutex_lock(&registry.lock);
    current->open++;
    if (current_read) current_read->open++;
    core_mutex_unlock(&registry.lock);
    return (work){current, current_read};
}

// Calls r's loader with file and traits, as r's work, unless the id was unloaded first.
static void call_loader(cog_resource_request *r, cog_bytes file, cog_bytes traits) {
    core_mutex_lock(&registry.lock);
    bool run = !dropped(r);
    // A loader starting now makes what a reload asked for before it would.
    if (run) r->entry->owed = false;
    core_mutex_unlock(&registry.lock);
    if (!run) return;
    work outer = swap_work((work){r});
    entry *root = r->entry;
    r->fn(r->payload, (cog_resource){root->handle}, root->id, file, traits, r->reload);
    swap_work(outer);
}

// Fails the id of r, whose loader's files settled in file and traits, if one of them keeps the loader from being
// called: false where none does. Traits not found are none.
static bool fail_unread(cog_resource_request *r, cog_file_state file, cog_file_state traits) {
    const bool is_unread = (r->flags & COG_LOADER_READ_FILE) && file != COG_FILE_READY;
    if (!is_unread && traits != COG_FILE_FAILED) return false;
    entry *root = r->entry;
    after a = {};
    core_mutex_lock(&registry.lock);
    if (!dropped(r)) {
        if (is_unread)
            fail_root(root, &a, "\"%s\": %s", root->id,
                      file == COG_FILE_NOT_FOUND ? "file not found" : "file could not be read");
        else
            fail_root(root, &a, "\"%s\": its traits, \"%s.traits\", could not be read", root->id, root->id);
    }
    core_mutex_unlock(&registry.lock);
    finish(&a);
    return true;
}

// How far a loader's file is; one the loader is not given is not found.
static cog_file_state poll_file(cog_file file) {
    return file.id ? fs_api->poll(file) : COG_FILE_NOT_FOUND;
}

// The bytes of a loader's file, whose ptr is NULL only where there is none, an empty file's too.
static cog_bytes get_file_data(cog_file file, cog_file_state state) {
    if (state != COG_FILE_READY) return (cog_bytes){};
    cog_bytes data = fs_api->get_data(file);
    return data.ptr ? data : (cog_bytes){"", 0};
}

// The job item running r's loader: returns false while a file it is given is pending and r is not dropped. Once they
// have settled it calls the loader with them, or fails the id. They close as r's work ends.
static bool run_loader(void *payload, uint32_t) {
    cog_resource_request *r = payload;
    cog_file_state file = poll_file(r->file), traits = poll_file(r->traits);
    const bool is_pending = file == COG_FILE_PENDING || traits == COG_FILE_PENDING;
    if (is_pending && !is_dropped(r)) return false;
    if (!is_pending && !fail_unread(r, file, traits))
        call_loader(r, get_file_data(r->file, file), get_file_data(r->traits, traits));
    end_work((work){r});
    return true;
}

// The job item of a read: returns false while its file is pending and its request is not dropped. Once settled, or
// dropped, it gives the file to its callback as the request's work unless dropped, and ends its piece of the request's
// work.
static bool run_read(void *payload, uint32_t) {
    resource_read *read = payload;
    cog_resource_request *r = read->work.request;
    cog_file_state state = fs_api->poll(read->file);
    bool gone = is_dropped(r);
    if (state == COG_FILE_PENDING && !gone) return false;
    if (!gone) {
        work outer = swap_work((work){r, read});
        cog_bytes data = state == COG_FILE_READY ? fs_api->get_data(read->file) : (cog_bytes){};
        read->fn(read->payload, (cog_resource){read->res}, state, data);
        swap_work(outer);
    }
    end_work((work){r, read});
    return true;
}

// Starts a read of path, a valid one, for w, a piece of work held open for it, and a background job item waiting for it,
// asking nothing of the job after.
static void start_read(work w, uint64_t res, const char *path, cog_resource_read_fn fn, void *payload) {
    resource_read *read = core_api->alloc(sizeof *read);
    *read = (resource_read){
        .work = w, .res = res, .fn = fn, .payload = payload, .file = fs_api->read(path), .open = 1};
    core_job_release(core_job_run(run_read, read, 1, COG_JOB_BACKGROUND));
}

// Starts reading "<id>.traits", id a valid path.
static cog_file read_traits(const char *id) {
    const size_t size = strlen(id) + sizeof ".traits";
    char *path = core_api->alloc(size);
    snprintf(path, size, "%s.traits", id);
    cog_file file = fs_api->read(path);
    core_api->free(path);
    return file;
}

// Runs r's loader as a background job item, after reading the files its pattern asked for; nothing for NULL.
static void run_request(cog_resource_request *r) {
    if (!r) return;
    if (r->flags & COG_LOADER_READ_FILE) r->file = fs_api->read(r->entry->id);
    if (r->flags & COG_LOADER_READ_TRAITS) r->traits = read_traits(r->entry->id);
    core_job_release(core_job_run(run_loader, r, 1, COG_JOB_BACKGROUND));
}

// Adds a reference to root, starting its request on its load from 0 references, which it gives to be run once the lock
// is given up. Under the lock.
static cog_resource_request *add_ref(entry *root, after *a) {
    if (root->refs++) return nullptr;
    root->state = COG_RESOURCE_PENDING;
    registry.started++;
    return start_request(root, false, a);
}

// Drops a reference to root; at 0, drops its request and any reload owed, destroys every resource under it and
// releases its dependencies. Under the lock.
static void release(entry *root, after *a) {
    if (--root->refs) return;
    root->active = nullptr;
    root->owed = false;
    land(root);
    root->state = COG_RESOURCE_FAILED;
    empty_all(root, a);
    // No cycle leads back here.
    for (uint32_t i = 0; i < root->dep_count; i++) release(root->deps[i], a);
    core_api->free(root->deps);
    root->deps = nullptr;
    root->dep_count = root->dep_capacity = 0;
}

// Whether from is to, or depends on it through its dependencies, passing each id once per search, marked with search.
// Each id on the path found notes the next in toward. Under the lock.
static bool reaches(entry *from, const entry *to, uint32_t search) {
    if (from == to) return true;
    from->visit = search;
    for (uint32_t i = 0; i < from->dep_count; i++) {
        entry *dep = from->deps[i];
        if (dep->visit != search && reaches(dep, to, search)) {
            from->toward = dep;
            return true;
        }
    }
    return false;
}

// Makes root a dependency of the id whose request r is, holding a reference to it for that id, unless it is one
// already, and gives the request to run if that loads it; a reload holds nothing. When root is r's id, or depends on
// it, which would close a cycle, it fails r's id instead, naming the cycle. Under the lock.
static cog_resource_request *depend(cog_resource_request *r, entry *root, after *a) {
    entry *dependent = r->entry;
    for (uint32_t i = 0; i < dependent->dep_count; i++)
        if (dependent->deps[i] == root) return nullptr;
    if (reaches(root, dependent, ++registry.searches)) {
        char cycle[message_size];
        int n = snprintf(cycle, sizeof cycle, "\"%s\"", dependent->id);
        for (const entry *e = root; n >= 0 && (size_t)n < sizeof cycle; e = e->toward) {
            n += snprintf(cycle + n, sizeof cycle - (size_t)n, " -> \"%s\"", e->id);
            if (e == dependent) break;
        }
        fail_root(dependent, a, "\"%s\": depending on \"%s\" would close a cycle: %s", dependent->id, root->id, cycle);
        return nullptr;
    }
    if (r->reload) return nullptr;
    if (dependent->dep_count == dependent->dep_capacity) {
        dependent->dep_capacity = dependent->dep_capacity ? dependent->dep_capacity * 2 : 4;
        dependent->deps = core_api->realloc(dependent->deps, dependent->dep_capacity * sizeof *dependent->deps);
    }
    dependent->deps[dependent->dep_count++] = root;
    return add_ref(root, a);
}

// Whether id, whose root is root, is a sub-id of the id whose request's work this thread runs: gets, loads and unloads
// of it there change nothing, as it loads, unloads and fails with that id anyway.
static bool own_sub_id(const char *id, const entry *root) {
    size_t length = strlen(id);
    return current && root == current->entry && root_length(id, length) < length;
}

// Holds root, then gives up the lock, logs and runs root's loader if that loads it. Inside a request's work, root
// becomes a dependency of its id, unless the request is a reload, was dropped or its id failed, when nothing is held;
// outside any, the reference is the game's. Under the lock, which it gives up.
static void hold_and_unlock(entry *root) {
    after a = {};
    cog_resource_request *r = nullptr;
    if (!current)
        r = add_ref(root, &a);
    else if (!current->reload && !dropped(current) && current->entry->state != COG_RESOURCE_FAILED)
        r = depend(current, root, &a);
    core_mutex_unlock(&registry.lock);
    finish(&a);
    run_request(r);
}

cog_resource core_resource_get(const char *id, const cog_resource_type *type, const char *call, void **ready) {
    if (ready) *ready = nullptr;
    if (!id) {
        core_fail_at_call(call, "id is NULL");
        return (cog_resource){};
    }
    core_mutex_lock(&registry.lock);
    entry *e = reserve(id);
    const cog_resource_type *held = e->holder.type;
    if (type && held && held != type) {
        core_mutex_unlock(&registry.lock);
        fail_holds_another(call, id, e->handle, held, type);
        return (cog_resource){};
    }
    cog_resource res = {e->handle};
    // A reload keeps what it does not make again, which stays usable.
    if (ready && e->root->refs && e->holder.state == COG_RESOURCE_READY &&
        (e->root->state == COG_RESOURCE_READY || e->root->reloading))
        *ready = e->holder.object;
    // Gets come every frame, so the game's get of an id loaded already, or always, goes no further. A loader's get is a
    // dependency, whether the id is loaded or not, unless it is a sub-id of its own.
    if (reserved(id) || (!current && e->root->refs) || own_sub_id(id, e->root))
        core_mutex_unlock(&registry.lock);
    else
        hold_and_unlock(e->root);
    return res;
}

static void load_one(const char *id) {
    if (reserved(id)) return;
    core_mutex_lock(&registry.lock);
    entry *root = reserve(id)->root;
    if (own_sub_id(id, root))
        core_mutex_unlock(&registry.lock);
    else
        hold_and_unlock(root);
}

// Removes root from dependent's dependencies, if it is one. Under the lock.
static void undepend(entry *dependent, const entry *root) {
    for (uint32_t i = 0; i < dependent->dep_count; i++) {
        if (dependent->deps[i] != root) continue;
        dependent->deps[i] = dependent->deps[--dependent->dep_count];
        return;
    }
}

// Releases the id: inside a reload's work, nothing; inside another request's work, one of its id's dependencies stops
// being one, its reference going with it, and a sub-id of its own changes nothing; anything else is the game's unload.
static void unload_one(const char *id) {
    if (reserved(id) || (current && current->reload)) return;
    after a = {};
    core_mutex_lock(&registry.lock);
    entry *root = find_root(id);
    bool loaded = root && root->refs;
    if (loaded && !own_sub_id(id, root)) {
        if (current && !dropped(current)) undepend(current->entry, root);
        release(root, &a);
    }
    core_mutex_unlock(&registry.lock);
    finish(&a);
    if (!loaded) core_fail_at_call("core_api->resources_unload", "\"%s\" is not loaded", id);
}

// Calls one with each of ids, failing call for NULL ones.
static void each_id(const char *const *ids, uint32_t count, const char *call, void (*one)(const char *id)) {
    if (!ids && count) {
        core_fail_at_call(call, "ids is NULL with a count of %" PRIu32, count);
        return;
    }
    for (uint32_t i = 0; i < count; i++) {
        if (ids[i])
            one(ids[i]);
        else
            core_fail_at_call(call, "ids[%" PRIu32 "] is NULL", i);
    }
}

void core_resources_load(const char *const *ids, uint32_t count) {
    each_id(ids, count, "core_api->resources_load", load_one);
}

void core_resources_unload(const char *const *ids, uint32_t count) {
    each_id(ids, count, "core_api->resources_unload", unload_one);
}

void core_resource_embed(const char *id, cog_resource_loader_fn fn, void *payload) {
    after a = {};
    cog_resource_request *r = nullptr;
    core_mutex_lock(&registry.lock);
    entry *root = reserve(id)->root;
    if (!root->embed) {
        root->embed = fn;
        root->embed_payload = payload;
        r = add_ref(root, &a);
    }
    core_mutex_unlock(&registry.lock);
    finish(&a);
    if (!r) return;
    call_loader(r, (cog_bytes){}, (cog_bytes){});
    end_work((work){r});
}

cog_resource_state core_get_resource_state(const char *id) {
    if (!id) {
        core_fail_at_call("core_api->get_resource_state", "id is NULL");
        return COG_RESOURCE_FAILED;
    }
    if (reserved(id)) return COG_RESOURCE_READY;
    core_mutex_lock(&registry.lock);
    entry *root = find_root(id);
    cog_resource_state state = root && root->refs ? root->state : COG_RESOURCE_FAILED;
    core_mutex_unlock(&registry.lock);
    return state;
}

void core_resource_fail(cog_resource res, const char *fmt, ...) {
    char reason[message_size] = "";
    if (fmt) {
        va_list args;
        va_start(args, fmt);
        vsnprintf(reason, sizeof reason, fmt, args);
        va_end(args);
    }
    after a = {};
    core_mutex_lock(&registry.lock);
    holder *h = holder_of(res.id, &a, "core_api->resource_fail");
    if (h && !h->entry) {
        refuse(&a, "core_api->resource_fail", h, res.id, " is unmanaged: only an id fails");
    } else if (h) {
        // A dropped request's work and an id not loaded change nothing.
        entry *root = h->entry->root;
        if (root->refs && !(current && dropped(current))) fail_root(root, &a, "\"%s\": %s", root->id, reason);
    }
    core_mutex_unlock(&registry.lock);
    finish(&a);
}

void core_on_resource_progress(cog_resource_progress_fn fn, void *payload) {
    core_mutex_lock(&registry.lock);
    registry.progress = fn;
    registry.progress_payload = payload;
    core_mutex_unlock(&registry.lock);
}

void cog_resource_deliver_progress(void) {
    core_mutex_lock(&registry.lock);
    uint32_t started = registry.started, finished = registry.finished;
    bool loading = finished < started;
    if (!loading) registry.started = registry.finished = 0;
    cog_resource_progress_fn fn = registry.progress;
    void *payload = registry.progress_payload;
    core_mutex_unlock(&registry.lock);
    if (fn && started) fn(payload, loading, loading ? (float)finished / (float)started : 1.0f);
}

cog_resource_request *cog_resource_work_hold(void) {
    if (!current) return nullptr;
    core_mutex_lock(&registry.lock);
    current->open++;
    core_mutex_unlock(&registry.lock);
    return current;
}

void cog_resource_work_done(cog_resource_request *request) {
    if (request) end_work((work){request});
}

// Whether this thread runs the work of res's id, as call needs, which fails otherwise, saying that only there it does
// what. A stale handle fails call too.
static bool is_inside_work(cog_resource res, const char *call, const char *what) {
    after a = {};
    core_mutex_lock(&registry.lock);
    holder *h = holder_of(res.id, &a, call);
    bool own = h && current && h->entry && h->entry->root == current->entry;
    if (h && !own) refuse(&a, call, h, res.id, " %s only from its id's loader, its callbacks or its pieces", what);
    core_mutex_unlock(&registry.lock);
    finish(&a);
    return own;
}

void core_resource_read(cog_resource res, const char *path, cog_resource_read_fn fn, void *payload) {
    if (!res.id || !fs_api->check_path("fs_api->resource_read", path)) return;
    if (!fn) {
        core_fail_at_call("fs_api->resource_read", "\"%s\": fn is NULL", path);
        return;
    }
    // The caller's own piece of the work keeps its request until it returns.
    if (is_inside_work(res, "fs_api->resource_read", "reads files"))
        start_read(hold_work(), res.id, path, fn, payload);
}

// ---- waits for other resources

// A wait core_api->resources_wait asked for, holding a piece of its request's work open.
typedef struct resources_wait {
    work work;
    cog_resource res; // the handle fn is given
    cog_resources_wait_fn fn;
    void *payload;
    bool *failed; // of each entry, as it was last looked at
    uint32_t count;
    bool is_put_off; // to the next round, before it first looks
    entry *entries[];
} resources_wait;

// Whether this thread runs a wait's callback. A wait begun there is put off, so that waiting again and again for what
// a made resource has only later ends the round each time, and other work goes on.
static thread_local bool in_wait_callback;

// Whether e's own handle holds a resource, or no work is left that would put one there. Under the lock.
static bool is_made_or_failed(const entry *e) {
    return e->holder.type || !e->root->active || e->root->state == COG_RESOURCE_FAILED;
}

// Whether every resource waited for is made or failed, noting which failed: all at one moment, since one made earlier
// may have failed since. Under the lock.
static bool is_wait_over(resources_wait *wait) {
    for (uint32_t i = 0; i < wait->count; i++) {
        if (!is_made_or_failed(wait->entries[i])) return false;
        wait->failed[i] = !wait->entries[i]->holder.type;
    }
    return true;
}

// The job item of a wait: returns false until every resource it waits for is made or failed, unless its request is
// dropped. Then it calls its callback as the request's work, unless dropped, and ends its piece of the request's work.
static bool run_wait(void *payload, uint32_t) {
    resources_wait *wait = payload;
    if (wait->is_put_off) {
        wait->is_put_off = false;
        return false;
    }
    cog_resource_request *r = wait->work.request;
    core_mutex_lock(&registry.lock);
    bool gone = dropped(r);
    bool waiting = !gone && !is_wait_over(wait);
    core_mutex_unlock(&registry.lock);
    if (waiting) return false;
    if (!gone) {
        work outer = swap_work(wait->work);
        const bool was_in_callback = in_wait_callback;
        in_wait_callback = true;
        wait->fn(wait->payload, wait->res, wait->failed, wait->count);
        in_wait_callback = was_in_callback;
        swap_work(outer);
    }
    work ended = wait->work;
    core_api->free(wait->failed);
    core_api->free(wait);
    end_work(ended);
    return true;
}

// Makes id a dependency of the id whose work this thread runs, loading it if it is not, and gives its entry. One
// always loaded is none, and nothing is held for a request dropped or whose id failed.
static entry *hold_waited(const char *id) {
    after a = {};
    cog_resource_request *r = nullptr;
    core_mutex_lock(&registry.lock);
    entry *e = reserve(id);
    if (!reserved(id) && !dropped(current) && current->entry->state != COG_RESOURCE_FAILED)
        r = depend(current, e->root, &a);
    core_mutex_unlock(&registry.lock);
    finish(&a);
    run_request(r);
    return e;
}

// Whether a wait can be made with ids and fn, failing the call otherwise.
static bool check_wait(const char *const *ids, uint32_t count, cog_resources_wait_fn fn) {
    static const char call[] = "core_api->resources_wait";
    if (!fn) {
        core_fail_at_call(call, "fn is NULL");
        return false;
    }
    if (!ids && count) {
        core_fail_at_call(call, "ids is NULL with a count of %" PRIu32, count);
        return false;
    }
    for (uint32_t i = 0; i < count; i++) {
        if (ids[i]) continue;
        core_fail_at_call(call, "ids[%" PRIu32 "] is NULL", i);
        return false;
    }
    return true;
}

void core_resources_wait(cog_resource res, const char *const *ids, uint32_t count, cog_resources_wait_fn fn,
                         void *payload) {
    if (!res.id || !check_wait(ids, count, fn)) return;
    if (!is_inside_work(res, "core_api->resources_wait", "waits for resources")) return;
    resources_wait *wait = core_api->alloc(sizeof *wait + count * sizeof *wait->entries);
    *wait = (resources_wait){.work = hold_work(),
                             .res = res,
                             .fn = fn,
                             .payload = payload,
                             .failed = core_api->alloc_zero(count * sizeof *wait->failed),
                             .count = count,
                             .is_put_off = in_wait_callback};
    for (uint32_t i = 0; i < count; i++) wait->entries[i] = hold_waited(ids[i]);
    core_job_release(core_job_run(run_wait, wait, 1, COG_JOB_BACKGROUND));
}

// ---- a loader's work in pieces

// The pieces core_api->resource_run asked for, holding one piece of their request's work open between them.
typedef struct piece_batch {
    work work;
    cog_resource res; // the handle fn is given
    cog_resource_run_fn fn;
    void *payload;
    uint32_t open; // pieces not yet ended
} piece_batch;

// The job item of one piece: calls fn as the request's work, unless the request is dropped or its id failed. The last
// to end ends their work.
static bool run_piece(void *payload, uint32_t index) {
    piece_batch *p = payload;
    cog_resource_request *r = p->work.request;
    core_mutex_lock(&registry.lock);
    bool runs = !is_over(r);
    core_mutex_unlock(&registry.lock);
    if (runs) {
        work outer = swap_work(p->work);
        p->fn(p->payload, p->res, index);
        swap_work(outer);
    }
    core_mutex_lock(&registry.lock);
    // Failed or unloaded, the id counts nothing it waited for any more.
    if (!is_over(r)) end_pending(r->entry);
    bool last = --p->open == 0;
    core_mutex_unlock(&registry.lock);
    if (!last) return true;
    work ended = p->work;
    core_api->free(p);
    end_work(ended);
    return true;
}

void core_resource_run(cog_resource res, cog_resource_run_fn fn, void *payload, uint32_t count) {
    static const char call[] = "core_api->resource_run";
    if (!res.id) return;
    if (!fn) {
        core_fail_at_call(call, "fn is NULL");
        return;
    }
    if (!is_inside_work(res, call, "splits its work") || !count) return;
    core_mutex_lock(&registry.lock);
    bool runs = !is_over(current);
    if (runs) add_pending(current->entry, count);
    core_mutex_unlock(&registry.lock);
    if (!runs) return;
    piece_batch *p = core_api->alloc(sizeof *p);
    *p = (piece_batch){.work = hold_work(), .res = res, .fn = fn, .payload = payload, .open = count};
    core_job_release(core_job_run(run_piece, p, count, COG_JOB_BACKGROUND));
}

void *core_resource_alloc(cog_resource res, size_t size) {
    if (!res.id || !is_inside_work(res, "core_api->resource_alloc", "allocates")) return nullptr;
    // A size too large to add to asks for the most there is, which runs out of memory, fatal as in any allocation.
    shared_block *b = core_api->alloc_zero(size > SIZE_MAX - sizeof *b ? SIZE_MAX : sizeof *b + size);
    core_mutex_lock(&registry.lock);
    b->next = current->shared;
    current->shared = b;
    core_mutex_unlock(&registry.lock);
    return b + 1;
}

// ---- creates

// What a create does with its resource: puts it, keeps the live one its reload finds in its place, or neither.
typedef enum outcome { PUT, KEPT, REFUSED, DROPPED } outcome;

// What the create of type into h, the handle res, does, noting in a why it is refused, or failing the reloading id
// it holds another type of. Under the lock.
static outcome may_put(const holder *h, uint64_t res, const cog_resource_type *type, const char *call, after *a) {
    if (current) {
        entry *root = current->entry;
        if (!h->entry) {
            refuse(a, call, h, res,
                   " is unmanaged, and \"%s\"'s loader creates only into its id's handle and its sub-ids'", root->id);
            return REFUSED;
        }
        if (h->entry->root != root) {
            refuse(a, call, h, res, " is not \"%s\" or one of its sub-ids, whose loader is running", root->id);
            return REFUSED;
        }
        if (dropped(current) || root->state == COG_RESOURCE_FAILED) return DROPPED;
        if (h->awaiting) {
            if (h->type != type) {
                fail_root(root, a, "\"%s\": its reload created a %s where its %s was", h->entry->id, type->name,
                          h->type->name);
                return DROPPED;
            }
            if (!h->lost) return KEPT;
        }
    } else if (h->entry) {
        refuse(a, call, h, res, " is an id's handle, which only its loader creates into");
        return REFUSED;
    }
    if (h->type && !h->lost) {
        refuse(a, call, h, res, " holds a %s already", h->type->name);
        return REFUSED;
    }
    return PUT;
}

uint64_t core_resource_put(cog_resource res, const cog_resource_type *type, void *object, cog_resource_state state,
                          const char *call) {
    after a = {};
    outcome done = REFUSED;
    core_mutex_lock(&registry.lock);
    holder *h = holder_of(res.id, &a, call);
    if (h) done = may_put(h, res.id, type, call, &a);
    if (done == KEPT) {
        h->awaiting = false;
        current->created = true;
    } else if (done == PUT) {
        // A lost resource was counted as pending, and is no more: the one in its place takes its count.
        bool counted = h->type;
        empty(h, &a);
        *h = (holder){.entry = h->entry, .type = type, .object = object, .state = state};
        if (h->entry) {
            current->created = true;
            entry *root = h->entry->root;
            if (!counted) add_pending(root, 1);
            if (state == COG_RESOURCE_READY) end_pending(root);
        }
    }
    core_mutex_unlock(&registry.lock);
    finish(&a);
    if (done != PUT) type->destroy(object);
    return done != REFUSED ? res.id : 0;
}

uint64_t core_resource_put_part(cog_resource res, const cog_resource_type *type, void *object, cog_resource_state state,
                               const char *call) {
    cog_resource_request *work = current;
    current = nullptr;
    uint64_t handle = core_resource_put(res, type, object, state, call);
    current = work;
    return handle;
}

bool core_resource_managed(uint64_t handle) {
    core_mutex_lock(&registry.lock);
    const holder *h = cog_handle_get(&handles, handle, nullptr, nullptr);
    bool managed = h && h->entry;
    core_mutex_unlock(&registry.lock);
    return managed;
}

const char *core_resource_id_of(uint64_t handle) {
    core_mutex_lock(&registry.lock);
    const holder *h = cog_handle_get(&handles, handle, nullptr, nullptr);
    const char *id = h && h->entry ? h->entry->id : nullptr;
    core_mutex_unlock(&registry.lock);
    return id;
}

// The holder of handle if it holds object, and object is neither FAILED nor lost. Under the lock.
static holder *holding(uint64_t handle, const void *object) {
    holder *h = cog_handle_get(&handles, handle, nullptr, nullptr);
    return h && h->type && h->object == object && h->state != COG_RESOURCE_FAILED && !h->lost ? h : nullptr;
}

void core_resource_ready(uint64_t handle, const void *object) {
    core_mutex_lock(&registry.lock);
    holder *h = holding(handle, object);
    if (h && h->state == COG_RESOURCE_PENDING) {
        h->state = COG_RESOURCE_READY;
        if (h->entry) {
            end_pending(h->entry->root);
            maybe_ready(h->entry->root);
        }
    }
    core_mutex_unlock(&registry.lock);
}

void core_resource_failed(uint64_t handle, const void *object, const char *fmt, ...) {
    char reason[message_size / 2];
    va_list args;
    va_start(args, fmt);
    vsnprintf(reason, sizeof reason, fmt, args);
    va_end(args);
    after a = {};
    core_mutex_lock(&registry.lock);
    holder *h = holding(handle, object);
    if (h && h->entry) {
        fail_root(h->entry->root, &a, "\"%s\": %s: %s", h->entry->id, h->type->name, reason);
    } else if (h) {
        h->state = COG_RESOURCE_FAILED;
        snprintf(a.failure, message_size, "%s 0x%016" PRIx64 ": %s", h->type->name, handle, reason);
    }
    core_mutex_unlock(&registry.lock);
    finish(&a);
}

// Why h, the holder of handle, reads FAILED for type with no message logged: failed, or holding nothing while its id
// is not PENDING. Under the lock.
static void why_failed(const holder *h, uint64_t handle, const cog_resource_type *type,
                       char why[COG_RESOURCE_WHY_SIZE]) {
    const entry *e = h->entry;
    if (!e && h->type) {
        snprintf(why, COG_RESOURCE_WHY_SIZE, "%s 0x%016" PRIx64 " failed", type->name, handle);
        return;
    }
    int n = name_of(e ? e->id : nullptr, handle, why, COG_RESOURCE_WHY_SIZE);
    if (n < 0 || (size_t)n >= COG_RESOURCE_WHY_SIZE) return;
    if (e && !e->root->refs) snprintf(why + n, COG_RESOURCE_WHY_SIZE - (size_t)n, " is not loaded");
    else if (!h->type && (!e || e->root->state == COG_RESOURCE_READY))
        snprintf(why + n, COG_RESOURCE_WHY_SIZE - (size_t)n, " holds no %s", type->name);
    else snprintf(why + n, COG_RESOURCE_WHY_SIZE - (size_t)n, " failed");
}

static void *read_object(uint64_t handle, const cog_resource_type *type, const char *call, cog_resource_state *state,
                         bool *reloading, char *why) {
    void *object = nullptr;
    cog_resource_state got = COG_RESOURCE_FAILED;
    bool stale = false, awaiting = false;
    const cog_resource_type *held = nullptr;
    const char *id = nullptr;
    if (why) *why = '\0';
    core_mutex_lock(&registry.lock);
    holder *h = cog_handle_get(&handles, handle, nullptr, &stale);
    if (h && h->type == type) {
        object = h->object;
        got = h->state;
        awaiting = h->awaiting;
    } else if (h && h->type) {
        held = h->type;
        id = h->entry ? h->entry->id : nullptr;
    } else if (h && h->entry && h->entry->root->refs && h->entry->root->state == COG_RESOURCE_PENDING) {
        got = COG_RESOURCE_PENDING;
    }
    if (why && h && !held && got == COG_RESOURCE_FAILED) why_failed(h, handle, type, why);
    core_mutex_unlock(&registry.lock);
    if (stale && handle) core_handle_fail_stale(&handles, handle, call);
    if (held) fail_holds_another(call, id, handle, held, type);
    if (state) *state = got;
    if (reloading) *reloading = awaiting;
    return object;
}

void *core_resource_object(uint64_t handle, const cog_resource_type *type, const char *call, cog_resource_state *state,
                          bool *reloading) {
    return read_object(handle, type, call, state, reloading, nullptr);
}

void *core_resource_object_why(uint64_t handle, const cog_resource_type *type, const char *call,
                              cog_resource_state *state, char why[COG_RESOURCE_WHY_SIZE]) {
    return read_object(handle, type, call, state, nullptr, why);
}

void core_resource_destroy(uint64_t handle, const cog_resource_type *type, const char *call) {
    after a = {};
    holder *retired = nullptr;
    const cog_resource_type *held = nullptr;
    const char *id = nullptr;
    core_mutex_lock(&registry.lock);
    holder *h = holder_of(handle, &a, call);
    if (h && type && h->type && h->type != type) {
        held = h->type;
        id = h->entry ? h->entry->id : nullptr;
    } else if (h && h->entry && h->type) {
        refuse(&a, call, h, handle, " is an id's resource, destroyed only when its id is unloaded");
    } else if (h && !h->entry) {
        empty(h, &a);
        core_handle_retire(&handles, handle, nullptr);
        retired = h;
    }
    core_mutex_unlock(&registry.lock);
    finish(&a);
    if (held) fail_holds_another(call, id, handle, held, type);
    core_api->free(retired);
}

// ---- reloads

void core_resource_lost(uint64_t handle, const void *object) {
    core_mutex_lock(&registry.lock);
    holder *h = holding(handle, object);
    if (h) {
        // Pending until a create puts another in its place.
        if (h->entry && h->state == COG_RESOURCE_READY) add_pending(h->entry->root, 1);
        h->state = COG_RESOURCE_PENDING;
        h->lost = true;
    }
    core_mutex_unlock(&registry.lock);
}

void *core_resource_awaited(uint64_t handle, const cog_resource_type *type, bool *lost) {
    *lost = false;
    // Only a reload's work finds one, so any other thread is answered without the lock.
    if (!current || !current->reload) return nullptr;
    core_mutex_lock(&registry.lock);
    const holder *h = cog_handle_get(&handles, handle, nullptr, nullptr);
    void *object = h && h->type == type && h->awaiting ? h->object : nullptr;
    *lost = object && h->lost;
    core_mutex_unlock(&registry.lock);
    return object;
}

bool core_resource_keep(uint64_t handle, const void *object) {
    core_mutex_lock(&registry.lock);
    holder *h = cog_handle_get(&handles, handle, nullptr, nullptr);
    const entry *root = h && h->entry ? h->entry->root : nullptr;
    bool kept = root && h->type && h->object == object && h->awaiting && current && current->entry == root &&
                !dropped(current) && root->state != COG_RESOURCE_FAILED;
    if (kept) {
        h->awaiting = false;
        current->created = true;
        // Still counted as pending, as it was while lost.
        h->lost = false;
    }
    core_mutex_unlock(&registry.lock);
    return kept;
}

void core_resource_pending(uint64_t handle, const void *object) {
    core_mutex_lock(&registry.lock);
    holder *h = holding(handle, object);
    if (h && !h->entry) h->state = COG_RESOURCE_PENDING;
    core_mutex_unlock(&registry.lock);
}

// Reloads root, as core_resource_reload does.
static void reload_one(entry *root) {
    after a = {};
    core_mutex_lock(&registry.lock);
    cog_resource_request *r = reload_root(root, &a);
    core_mutex_unlock(&registry.lock);
    finish(&a);
    run_request(r);
}

void core_resource_reload(const char *id) {
    if (!id || reserved(id)) return;
    core_mutex_lock(&registry.lock);
    entry *root = find_root(id);
    core_mutex_unlock(&registry.lock);
    // An entry stays for the life of the process.
    if (root) reload_one(root);
}

// Whether a handle of root or of its sub-ids holds a lost resource. Under the lock.
static bool holds_lost(const entry *root) {
    for (const entry *e = root; e; e = next_under(root, e))
        if (e->holder.lost) return true;
    return false;
}

void core_resource_reload_lost(void) {
    entry **roots = nullptr;
    uint32_t count = 0, capacity = 0;
    core_mutex_lock(&registry.lock);
    for (uint32_t i = 0; i < registry.name_capacity; i++) {
        entry *root = registry.by_name[i];
        if (!root || root->root != root || !root->refs || !holds_lost(root)) continue;
        if (count == capacity) {
            capacity = capacity ? capacity * 2 : 16;
            roots = core_api->realloc(roots, capacity * sizeof *roots);
        }
        roots[count++] = root;
    }
    core_mutex_unlock(&registry.lock);
    // One at a time, so each failure is logged.
    for (uint32_t i = 0; i < count; i++) reload_one(roots[i]);
    core_api->free(roots);
}
