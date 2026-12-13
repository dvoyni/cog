// Resources: handles reserved by id for life, sub-ids, loaders registered by pattern, requests run as background job
// items, gets that load on first use, creates into handles, an id's readiness and failure, reference counts,
// dependencies between ids, the progress event, reloads, and the reads of loaders' files (api.md, Resources and Files;
// architecture.md, Resources).
//
// One lock guards the patterns, the ids, their requests and what every handle holds. Each handle of the table holds
// a holder: the resource put into it, and the id whose handle it is, or none for an unmanaged one. An id's entry,
// made with its handle on its first use, is found by name; a sub-id's entry links to its id's, its root, which
// keeps the count, the state and the request of both. A request lives from its load until its work ends: it starts
// with one piece of work open, the loader's, and each hold opens one more. Unloading the id to 0 drops its request,
// which is then no longer the id's active one: it only waits for its work to end, changing nothing of the id. The
// ids a request's work gets or loads are its id's dependencies, each holding one reference for it until it is
// unloaded; they form no cycle. An embedded "cog:" id is loaded once, for good, its request run at once by the loader
// it was embedded with, which its reloads run too; gets, loads and unloads of it do nothing. A reload is a request
// too, flagged so its work holds nothing; it marks each handle of its id holding a resource as awaiting its create,
// and the work's end fails the id if one still awaits. An id is in flight, for progress, while it is loaded and
// PENDING; unloaded, it reads FAILED. Messages are logged, and resources destroyed, once the lock is given up, since
// the game's log callback and a module's destroy may call back in.
//
// A read, of a loader's own file or one cog_resource_read asked for, starts its file through the file space and a
// background job item of its own holding one piece of its request's work open, which returns false while the file is
// pending, so it blocks no thread. Once its file settles it calls the loader or the read's callback
// as the request's work, unless the request was dropped, and closes the file; a dropped request's read closes its file
// at its next call, pending or not.

#include "core/core.h"
#include "platform/platform.h"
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
    bool read_file;    // the id's file is read for its loader
    cog_resource_loader_fn fn;
    void *payload;
} pattern;

typedef struct entry entry;

struct cog_resource_request {
    entry *entry; // a root
    cog_resource_loader_fn fn;
    void *payload;
    uint32_t open;  // work not yet returned: the loader's, its file's read first, and each hold's
    bool created;   // something was created under the id
    bool reload;    // the id is loaded already, and its loader runs again
    bool read_file; // the loader is given the id's file, read first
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
    uint32_t pending;             // resources put under it still pending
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
    pattern *patterns;
    uint32_t pattern_count, pattern_capacity;
    uint64_t registrations;
    entry **by_name; // open addressing, a power of 2 long
    uint32_t name_count, name_capacity;
    uint32_t searches; // cycle searches made, each marking the entries it passes
    // Progress: ids that went in flight since loading began, and those of them no longer in flight.
    uint32_t started, finished;
    cog_resource_progress_fn progress;
    void *progress_payload;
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

// A copy of text's first length characters, terminated.
static char *copy_string(const char *text, size_t length) {
    char *copy = memcpy(cog_alloc(length + 1), text, length);
    copy[length] = '\0';
    return copy;
}

// Registers fn for pattern_text, as cog_on_resource_request does. Under the lock.
static void put_pattern(const char *pattern_text, bool read_file, cog_resource_loader_fn fn, void *payload) {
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
            *p = (pattern){.text = copy_string(pattern_text, strlen(pattern_text)),
                           .literals = literals_of(pattern_text)};
        }
        p->order = ++registry.registrations;
        p->read_file = read_file;
        p->fn = fn;
        p->payload = payload;
    }
}

// The built-in sound loader: a sound, streamed when its file is larger than COG_SOUND_STREAM_SIZE.
static void load_sound(void *, cog_resource res, const char *, cog_bytes file, bool) {
    cog_sound_create(res, file, file.size > COG_SOUND_STREAM_SIZE);
}

// The built-in image loader: a texture, sRGB, with its full mip chain.
static void load_image(void *, cog_resource res, const char *, cog_bytes file, bool) {
    cog_gfx_texture_create_image(res, file, false);
}

// The built-in shader loader: a shader of the file's text, terminated, its relative includes resolved beside the file.
static void load_shader(void *, cog_resource res, const char *, cog_bytes file, bool) {
    char *wgsl = copy_string(file.ptr, file.size);
    cog_gfx_shader_create(res, wgsl, nullptr, 0);
    cog_free(wgsl);
}

// The built-in font loader: an SDF font, of the defaults.
static void load_font(void *, cog_resource res, const char *, cog_bytes file, bool) {
    cog_gfx_font_create(res, file, nullptr);
}

// The built-in buffer loader: a GPU buffer of every usage, holding the file's bytes.
static void load_buffer(void *, cog_resource res, const char *, cog_bytes file, bool) {
    cog_gfx_buffer_create(res, COG_GFX_BUFFER_ALL, file);
}

// Registers the built-in loaders, ordinary registrations made before the game's first: the "*" loader making CPU data,
// sounds', and gfx's images, shaders, fonts and buffers. Under the lock.
static void register_builtins(void) {
    if (registry.registrations) return;
    put_pattern("*", true, cog_data_load, nullptr);
    put_pattern("*.ogg", true, load_sound, nullptr);
    put_pattern("*.mp3", true, load_sound, nullptr);
    put_pattern("*.wav", true, load_sound, nullptr);
    put_pattern("*.png", true, load_image, nullptr);
    put_pattern("*.jpg", true, load_image, nullptr);
    put_pattern("*.wgsl", true, load_shader, nullptr);
    put_pattern("*.ttf", true, load_font, nullptr);
    put_pattern("*.otf", true, load_font, nullptr);
    put_pattern("*.bin", true, load_buffer, nullptr);
}

void cog_on_resource_request(const char *pattern_text, bool read_file, cog_resource_loader_fn fn, void *payload) {
    if (!pattern_text) {
        cog_fail_at_call(__func__, "pattern is NULL");
        return;
    }
    cog_mutex_lock(&registry.lock);
    register_builtins();
    put_pattern(pattern_text, read_file, fn, payload);
    cog_mutex_unlock(&registry.lock);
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
    registry.by_name = cog_alloc(registry.name_capacity * sizeof *registry.by_name);
    memset(registry.by_name, 0, registry.name_capacity * sizeof *registry.by_name);
    for (uint32_t i = 0; i < old_capacity; i++)
        if (old[i]) *name_slot(old[i]->id, old[i]->length, old[i]->hash) = old[i];
    cog_free(old);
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
    entry *e = cog_alloc(sizeof *e);
    *e = (entry){.id = copy_string(id, length), .length = length, .hash = hash};
    e->root = e;
    e->holder.entry = e;
    e->handle = cog_handle_make(&handles, &e->holder);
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

// Fails call for the get, use or destroy of type given handle, which holds a resource of held, the id's when id is
// given. A NULL call fails nothing.
static void fail_holds_another(const char *call, const char *id, uint64_t handle, const cog_resource_type *held,
                               const cog_resource_type *type) {
    if (!call) return;
    char name[message_size];
    name_of(id, handle, name, sizeof name);
    cog_fail_at_call(call, "%s holds a %s, not a %s", name, held->name, type->name);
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
        a->doomed = cog_realloc(a->doomed, a->doomed_capacity * sizeof *a->doomed);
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
    if (*a->tie) cog_fail_later("%s", a->tie);
    if (*a->failure) cog_fail_later("%s", a->failure);
    if (a->stale) cog_handle_fail_stale(&handles, a->stale, a->call);
    if (*a->refusal) cog_fail_at_call(a->call, "%s", a->refusal);
    for (uint32_t i = 0; i < a->doomed_count; i++) a->doomed[i].type->destroy(a->doomed[i].object);
    cog_free(a->doomed);
}

// Counts root as no longer in flight if it was, before it leaves PENDING: ready, failed or unloaded, its reload with
// it. Under the lock.
static void land(entry *root) {
    registry.finished += root->state == COG_RESOURCE_PENDING;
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

cog_resource cog_resource_id(const char *id) {
    if (!id) {
        cog_fail_at_call(__func__, "id is NULL");
        return (cog_resource){};
    }
    cog_mutex_lock(&registry.lock);
    cog_resource res = {reserve(id)->handle};
    cog_mutex_unlock(&registry.lock);
    return res;
}

cog_resource cog_new_resource_id(void) {
    return (cog_resource){cog_handle_make(&handles, cog_alloc_zero(sizeof(holder)))};
}

// ---- requests

// Starts root's request, a reload or not, its loader matched now, or an embedded id's own, and gives it to be run once
// the lock is given up; with no loader matching, or one reading its file for an id that is no path, fails root
// instead. Under the lock.
static cog_resource_request *start_request(entry *root, bool reload, after *a) {
    pattern embedded = {.fn = root->embed, .payload = root->embed_payload}, *p = &embedded;
    if (!p->fn) {
        register_builtins();
        p = match(root->id, a->tie);
    }
    if (!p) {
        fail_root(root, a, "\"%s\": no loader's pattern matches it", root->id);
        return nullptr;
    }
    const char *problem = p->read_file ? cog_file_path_problem(root->id) : nullptr;
    if (problem) {
        fail_root(root, a, "\"%s\": not a path to read: %s", root->id, problem);
        return nullptr;
    }
    cog_resource_request *r = root->active = cog_alloc(sizeof *r);
    *r = (cog_resource_request){
        .entry = root, .fn = p->fn, .payload = p->payload, .open = 1, .reload = reload, .read_file = p->read_file};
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
        registry.started++;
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

// Ends one piece of r's work; the last makes the id READY once nothing under it is pending, or fails it if nothing was
// created under it, or a reload's handle was not created into, frees r, and gives the reload owed, to be run once the
// lock is given up. Under the lock.
static cog_resource_request *work_done(cog_resource_request *r, after *a) {
    if (--r->open) return nullptr;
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
    cog_free(r);
    return owed;
}

static void run_request(cog_resource_request *r);

static void end_work(cog_resource_request *r) {
    after a = {};
    cog_mutex_lock(&registry.lock);
    cog_resource_request *owed = work_done(r, &a);
    cog_mutex_unlock(&registry.lock);
    finish(&a);
    run_request(owed);
}

// Calls r's loader with file, as r's work, unless the id was unloaded first.
static void call_loader(cog_resource_request *r, cog_bytes file) {
    cog_mutex_lock(&registry.lock);
    bool run = !dropped(r);
    // A loader starting now makes what a reload asked for before it would.
    if (run) r->entry->owed = false;
    cog_mutex_unlock(&registry.lock);
    if (!run) return;
    cog_resource_request *outer = current;
    current = r;
    entry *root = r->entry;
    r->fn(r->payload, (cog_resource){root->handle}, root->id, file, r->reload);
    current = outer;
}

// The job item running r's loader, for a loader given no file.
static bool run_loader(void *payload, uint32_t) {
    cog_resource_request *r = payload;
    call_loader(r, (cog_bytes){});
    end_work(r);
    return true;
}

// A read holding a piece of its request's work open: the loader's own file's, or one cog_resource_read asked for.
typedef struct resource_read {
    cog_resource_request *request;
    uint64_t res; // the handle fn is given
    cog_resource_read_fn fn;
    void *payload;
    cog_file file;
} resource_read;

// The read callback of the loader's own file, as its request's work: the loader gets the file, ready; otherwise the id
// fails.
static void read_loader_file(void *, cog_resource, cog_file_state state, cog_bytes data) {
    cog_resource_request *r = current;
    if (state == COG_FILE_READY) {
        call_loader(r, data);
        return;
    }
    after a = {};
    cog_mutex_lock(&registry.lock);
    if (!dropped(r))
        fail_root(r->entry, &a, "\"%s\": %s", r->entry->id,
                  state == COG_FILE_NOT_FOUND ? "file not found" : "file could not be read");
    cog_mutex_unlock(&registry.lock);
    finish(&a);
}

// The job item of a read: returns false while its file is pending and its request is not dropped. Once settled, or
// dropped, it gives the file to its callback as the request's work unless dropped, closes it and ends its piece of the
// request's work.
static bool run_read(void *payload, uint32_t) {
    resource_read *read = payload;
    cog_resource_request *r = read->request;
    cog_file_state state = cog_file_poll(read->file);
    cog_mutex_lock(&registry.lock);
    bool gone = dropped(r);
    cog_mutex_unlock(&registry.lock);
    if (state == COG_FILE_PENDING && !gone) return false;
    if (!gone) {
        cog_resource_request *outer = current;
        current = r;
        cog_bytes data = state == COG_FILE_READY ? cog_file_get_data(read->file) : (cog_bytes){};
        read->fn(read->payload, (cog_resource){read->res}, state, data);
        current = outer;
    }
    cog_file_close(read->file);
    cog_free(read);
    end_work(r);
    return true;
}

// Starts a read of path, a valid one, for r, and a background job item waiting for it, asking nothing of the job after.
// Its piece of r's work is open already.
static void start_read(cog_resource_request *r, uint64_t res, const char *path, cog_resource_read_fn fn,
                       void *payload) {
    resource_read *read = cog_alloc(sizeof *read);
    *read = (resource_read){.request = r, .res = res, .fn = fn, .payload = payload, .file = cog_file_read(path)};
    cog_job_release(cog_job_run(run_read, read, 1, COG_JOB_BACKGROUND));
}

// Runs r's loader as a background job item, after reading its id's file when its pattern asked for it; nothing for
// NULL.
static void run_request(cog_resource_request *r) {
    if (!r) return;
    if (r->read_file)
        start_read(r, r->entry->handle, r->entry->id, read_loader_file, nullptr);
    else
        cog_job_release(cog_job_run(run_loader, r, 1, COG_JOB_BACKGROUND));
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
    cog_free(root->deps);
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
// already, and gives the request to run if that loads it. When root is r's id, or depends on it, which would close a
// cycle, it fails r's id instead, naming the cycle. Under the lock.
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
    if (dependent->dep_count == dependent->dep_capacity) {
        dependent->dep_capacity = dependent->dep_capacity ? dependent->dep_capacity * 2 : 4;
        dependent->deps = cog_realloc(dependent->deps, dependent->dep_capacity * sizeof *dependent->deps);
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
    cog_mutex_unlock(&registry.lock);
    finish(&a);
    run_request(r);
}

cog_resource cog_resource_get(const char *id, const cog_resource_type *type, const char *call, void **ready) {
    if (ready) *ready = nullptr;
    if (!id) {
        cog_fail_at_call(call, "id is NULL");
        return (cog_resource){};
    }
    cog_mutex_lock(&registry.lock);
    entry *e = reserve(id);
    const cog_resource_type *held = e->holder.type;
    if (type && held && held != type) {
        cog_mutex_unlock(&registry.lock);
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
        cog_mutex_unlock(&registry.lock);
    else
        hold_and_unlock(e->root);
    return res;
}

static void load_one(const char *id) {
    if (reserved(id)) return;
    cog_mutex_lock(&registry.lock);
    entry *root = reserve(id)->root;
    if (own_sub_id(id, root))
        cog_mutex_unlock(&registry.lock);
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
    cog_mutex_lock(&registry.lock);
    entry *root = find_root(id);
    bool loaded = root && root->refs;
    if (loaded && !own_sub_id(id, root)) {
        if (current && !dropped(current)) undepend(current->entry, root);
        release(root, &a);
    }
    cog_mutex_unlock(&registry.lock);
    finish(&a);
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

void cog_resource_embed(const char *id, cog_resource_loader_fn fn, void *payload) {
    after a = {};
    cog_resource_request *r = nullptr;
    cog_mutex_lock(&registry.lock);
    entry *root = reserve(id)->root;
    if (!root->embed) {
        root->embed = fn;
        root->embed_payload = payload;
        r = add_ref(root, &a);
    }
    cog_mutex_unlock(&registry.lock);
    finish(&a);
    if (!r) return;
    call_loader(r, (cog_bytes){});
    end_work(r);
}

cog_resource_state cog_get_resource_state(const char *id) {
    if (!id) {
        cog_fail_at_call(__func__, "id is NULL");
        return COG_RESOURCE_FAILED;
    }
    if (reserved(id)) return COG_RESOURCE_READY;
    cog_mutex_lock(&registry.lock);
    entry *root = find_root(id);
    cog_resource_state state = root && root->refs ? root->state : COG_RESOURCE_FAILED;
    cog_mutex_unlock(&registry.lock);
    return state;
}

void cog_resource_fail(cog_resource res, const char *fmt, ...) {
    char reason[message_size] = "";
    if (fmt) {
        va_list args;
        va_start(args, fmt);
        vsnprintf(reason, sizeof reason, fmt, args);
        va_end(args);
    }
    after a = {};
    cog_mutex_lock(&registry.lock);
    holder *h = holder_of(res.id, &a, __func__);
    if (h && !h->entry) {
        refuse(&a, __func__, h, res.id, " is unmanaged: only an id fails");
    } else if (h) {
        // A dropped request's work and an id not loaded change nothing.
        entry *root = h->entry->root;
        if (root->refs && !(current && dropped(current))) fail_root(root, &a, "\"%s\": %s", root->id, reason);
    }
    cog_mutex_unlock(&registry.lock);
    finish(&a);
}

void cog_on_resource_progress(cog_resource_progress_fn fn, void *payload) {
    cog_mutex_lock(&registry.lock);
    registry.progress = fn;
    registry.progress_payload = payload;
    cog_mutex_unlock(&registry.lock);
}

void cog_resource_deliver_progress(void) {
    cog_mutex_lock(&registry.lock);
    uint32_t started = registry.started, finished = registry.finished;
    bool loading = finished < started;
    if (!loading) registry.started = registry.finished = 0;
    cog_resource_progress_fn fn = registry.progress;
    void *payload = registry.progress_payload;
    cog_mutex_unlock(&registry.lock);
    if (fn && started) fn(payload, loading, loading ? (float)finished / (float)started : 1.0f);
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

void cog_resource_read(cog_resource res, const char *path, cog_resource_read_fn fn, void *payload) {
    if (!res.id || !cog_file_path_ok(__func__, path)) return;
    if (!fn) {
        cog_fail_at_call(__func__, "\"%s\": fn is NULL", path);
        return;
    }
    after a = {};
    cog_mutex_lock(&registry.lock);
    holder *h = holder_of(res.id, &a, __func__);
    bool own = h && current && h->entry && h->entry->root == current->entry;
    if (h && !own) refuse(&a, __func__, h, res.id, " reads files only from its id's loader or read callbacks");
    cog_mutex_unlock(&registry.lock);
    finish(&a);
    // The caller's own piece of the work keeps its request until it returns.
    if (own) start_read(cog_resource_work_hold(), res.id, path, fn, payload);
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

uint64_t cog_resource_put(cog_resource res, const cog_resource_type *type, void *object, cog_resource_state state,
                          const char *call) {
    after a = {};
    outcome done = REFUSED;
    cog_mutex_lock(&registry.lock);
    holder *h = holder_of(res.id, &a, call);
    if (h) done = may_put(h, res.id, type, call, &a);
    if (done == KEPT) {
        h->awaiting = false;
        current->created = true;
    } else if (done == PUT) {
        // A lost resource goes, and with it its count as pending.
        if (h->type && h->entry) h->entry->root->pending--;
        empty(h, &a);
        *h = (holder){.entry = h->entry, .type = type, .object = object, .state = state};
        if (h->entry) {
            current->created = true;
            if (state == COG_RESOURCE_PENDING) h->entry->root->pending++;
        }
    }
    cog_mutex_unlock(&registry.lock);
    finish(&a);
    if (done != PUT) type->destroy(object);
    return done != REFUSED ? res.id : 0;
}

uint64_t cog_resource_put_part(cog_resource res, const cog_resource_type *type, void *object, cog_resource_state state,
                               const char *call) {
    cog_resource_request *work = current;
    current = nullptr;
    uint64_t handle = cog_resource_put(res, type, object, state, call);
    current = work;
    return handle;
}

bool cog_resource_managed(uint64_t handle) {
    cog_mutex_lock(&registry.lock);
    const holder *h = cog_handle_get(&handles, handle, nullptr, nullptr);
    bool managed = h && h->entry;
    cog_mutex_unlock(&registry.lock);
    return managed;
}

const char *cog_resource_id_of(uint64_t handle) {
    cog_mutex_lock(&registry.lock);
    const holder *h = cog_handle_get(&handles, handle, nullptr, nullptr);
    const char *id = h && h->entry ? h->entry->id : nullptr;
    cog_mutex_unlock(&registry.lock);
    return id;
}

// The holder of handle if it holds object, and object is neither FAILED nor lost. Under the lock.
static holder *holding(uint64_t handle, const void *object) {
    holder *h = cog_handle_get(&handles, handle, nullptr, nullptr);
    return h && h->type && h->object == object && h->state != COG_RESOURCE_FAILED && !h->lost ? h : nullptr;
}

void cog_resource_ready(uint64_t handle, const void *object) {
    cog_mutex_lock(&registry.lock);
    holder *h = holding(handle, object);
    if (h && h->state == COG_RESOURCE_PENDING) {
        h->state = COG_RESOURCE_READY;
        if (h->entry) {
            h->entry->root->pending--;
            maybe_ready(h->entry->root);
        }
    }
    cog_mutex_unlock(&registry.lock);
}

void cog_resource_failed(uint64_t handle, const void *object, const char *fmt, ...) {
    char reason[message_size / 2];
    va_list args;
    va_start(args, fmt);
    vsnprintf(reason, sizeof reason, fmt, args);
    va_end(args);
    after a = {};
    cog_mutex_lock(&registry.lock);
    holder *h = holding(handle, object);
    if (h && h->entry) {
        fail_root(h->entry->root, &a, "\"%s\": %s: %s", h->entry->id, h->type->name, reason);
    } else if (h) {
        h->state = COG_RESOURCE_FAILED;
        snprintf(a.failure, message_size, "%s 0x%016" PRIx64 ": %s", h->type->name, handle, reason);
    }
    cog_mutex_unlock(&registry.lock);
    finish(&a);
}

// Why h, the holder of handle, reads FAILED for type with no message logged: failed, or holding nothing while its id
// is not PENDING. Under the lock.
static void why_failed(const holder *h, uint64_t handle, const cog_resource_type *type,
                       char why[cog_resource_why_size]) {
    const entry *e = h->entry;
    if (!e && h->type) {
        snprintf(why, cog_resource_why_size, "%s 0x%016" PRIx64 " failed", type->name, handle);
        return;
    }
    int n = name_of(e ? e->id : nullptr, handle, why, cog_resource_why_size);
    if (n < 0 || (size_t)n >= cog_resource_why_size) return;
    if (e && !e->root->refs) snprintf(why + n, cog_resource_why_size - (size_t)n, " is not loaded");
    else if (!h->type && (!e || e->root->state == COG_RESOURCE_READY))
        snprintf(why + n, cog_resource_why_size - (size_t)n, " holds no %s", type->name);
    else snprintf(why + n, cog_resource_why_size - (size_t)n, " failed");
}

static void *read_object(uint64_t handle, const cog_resource_type *type, const char *call, cog_resource_state *state,
                         bool *reloading, char *why) {
    void *object = nullptr;
    cog_resource_state got = COG_RESOURCE_FAILED;
    bool stale = false, awaiting = false;
    const cog_resource_type *held = nullptr;
    const char *id = nullptr;
    if (why) *why = '\0';
    cog_mutex_lock(&registry.lock);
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
    cog_mutex_unlock(&registry.lock);
    if (stale && handle) cog_handle_fail_stale(&handles, handle, call);
    if (held) fail_holds_another(call, id, handle, held, type);
    if (state) *state = got;
    if (reloading) *reloading = awaiting;
    return object;
}

void *cog_resource_object(uint64_t handle, const cog_resource_type *type, const char *call, cog_resource_state *state,
                          bool *reloading) {
    return read_object(handle, type, call, state, reloading, nullptr);
}

void *cog_resource_object_why(uint64_t handle, const cog_resource_type *type, const char *call,
                              cog_resource_state *state, char why[cog_resource_why_size]) {
    return read_object(handle, type, call, state, nullptr, why);
}

void cog_resource_destroy(uint64_t handle, const cog_resource_type *type, const char *call) {
    after a = {};
    holder *retired = nullptr;
    const cog_resource_type *held = nullptr;
    const char *id = nullptr;
    cog_mutex_lock(&registry.lock);
    holder *h = holder_of(handle, &a, call);
    if (h && h->type && h->type != type) {
        held = h->type;
        id = h->entry ? h->entry->id : nullptr;
    } else if (h && h->entry && h->type) {
        refuse(&a, call, h, handle, " is an id's resource, destroyed only when its id is unloaded");
    } else if (h && !h->entry) {
        empty(h, &a);
        cog_handle_retire(&handles, handle, nullptr);
        retired = h;
    }
    cog_mutex_unlock(&registry.lock);
    finish(&a);
    if (held) fail_holds_another(call, id, handle, held, type);
    cog_free(retired);
}

// ---- reloads

void cog_resource_lost(uint64_t handle, const void *object) {
    cog_mutex_lock(&registry.lock);
    holder *h = holding(handle, object);
    if (h) {
        // Pending until a create puts another in its place.
        if (h->entry && h->state == COG_RESOURCE_READY) h->entry->root->pending++;
        h->state = COG_RESOURCE_PENDING;
        h->lost = true;
    }
    cog_mutex_unlock(&registry.lock);
}

void *cog_resource_awaited(uint64_t handle, const cog_resource_type *type, bool *lost) {
    *lost = false;
    // Only a reload's work finds one, so any other thread is answered without the lock.
    if (!current || !current->reload) return nullptr;
    cog_mutex_lock(&registry.lock);
    const holder *h = cog_handle_get(&handles, handle, nullptr, nullptr);
    void *object = h && h->type == type && h->awaiting ? h->object : nullptr;
    *lost = object && h->lost;
    cog_mutex_unlock(&registry.lock);
    return object;
}

bool cog_resource_keep(uint64_t handle, const void *object) {
    cog_mutex_lock(&registry.lock);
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
    cog_mutex_unlock(&registry.lock);
    return kept;
}

void cog_resource_pending(uint64_t handle, const void *object) {
    cog_mutex_lock(&registry.lock);
    holder *h = holding(handle, object);
    if (h && !h->entry) h->state = COG_RESOURCE_PENDING;
    cog_mutex_unlock(&registry.lock);
}

// Reloads root, as cog_resource_reload does.
static void reload_one(entry *root) {
    after a = {};
    cog_mutex_lock(&registry.lock);
    cog_resource_request *r = reload_root(root, &a);
    cog_mutex_unlock(&registry.lock);
    finish(&a);
    run_request(r);
}

void cog_resource_reload(const char *id) {
    if (!id || reserved(id)) return;
    cog_mutex_lock(&registry.lock);
    entry *root = find_root(id);
    cog_mutex_unlock(&registry.lock);
    // An entry stays for the life of the process.
    if (root) reload_one(root);
}

// Whether a handle of root or of its sub-ids holds a lost resource. Under the lock.
static bool holds_lost(const entry *root) {
    for (const entry *e = root; e; e = next_under(root, e))
        if (e->holder.lost) return true;
    return false;
}

void cog_resource_reload_lost(void) {
    entry **roots = nullptr;
    uint32_t count = 0, capacity = 0;
    cog_mutex_lock(&registry.lock);
    for (uint32_t i = 0; i < registry.name_capacity; i++) {
        entry *root = registry.by_name[i];
        if (!root || root->root != root || !root->refs || !holds_lost(root)) continue;
        if (count == capacity) {
            capacity = capacity ? capacity * 2 : 16;
            roots = cog_realloc(roots, capacity * sizeof *roots);
        }
        roots[count++] = root;
    }
    cog_mutex_unlock(&registry.lock);
    // One at a time, so each failure is logged.
    for (uint32_t i = 0; i < count; i++) reload_one(roots[i]);
    cog_free(roots);
}
