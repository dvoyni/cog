// The file space: mounts asked by priority, reads, stats and merged listings through them, writes and removes to
// read-write mounts, game-provided file systems, and path checks (api.md, File systems and Files; architecture.md,
// Files and Errors).
//
// One lock guards the mounts, every file system and every file. A file asks one mount at a time: its request's handle
// holds the file until the backend completes it. A read or a stat not found, and a list whatever its answer, asks the
// next mount after the one asked, from the thread that completed it; a list merges its entries once no mount is left.
// A write or a remove asks the one mount it goes to. A file system holds its backend until every request it was given
// has completed and every read's data it handed over has been released, so destroying it unmounts it at once and
// destroys the backend last. A pack file system's own read skips every pack file system and tells it once it settles.
//
// Backends are called without the lock, since they may complete inside the call. Errors are reported without it too,
// since a log sink may reach the file space: handles are looked up under the lock with no call to fail, and a stale
// one is reported once the lock is let go.
//
// The default mount is made by the first call that reaches the mounts, rather than as the library loads, since the
// game's composition must come before cog's first allocation.

#include "platform/builtin/base/base.h"
#include "core/builtin/core.h"
#include "cog.h"
#include "core/api.h"

#include <stdlib.h>
#include <string.h>

typedef enum operation { operation_read, operation_stat, operation_list, operation_write, operation_remove } operation;

static const char *const operation_names[] = {
    [operation_read] = "read",    [operation_stat] = "stat",     [operation_list] = "list",
    [operation_write] = "write", [operation_remove] = "remove",
};

typedef struct file_system {
    cog_fs_reader reader;
    // A read-write file system's; NULL for a read-only one.
    void (*write)(void *payload, cog_fs_request request, const char *path, cog_bytes data);
    void (*remove)(void *payload, cog_fs_request request, const char *path);
    cog_fs_locate_fn locate; // a native disk's, which a pack's own read asks in read's place; NULL for any other
    void *payload;
    bool pack;      // a pack file system's, which a pack's own read skips
    uint32_t held;  // requests not yet completed, and reads' data not yet released
    bool destroyed; // its handle is retired, so the last hold let go destroys it
    // Its mount, while mounted: mounts list it.
    char *mount_path; // without a trailing slash; "" for the root
    int32_t priority;
    uint64_t order; // later mounts have higher orders
} file_system;

// One of a list's entries before the merge, with its rank in the order its mounts gave them, highest mount first.
typedef struct listed_entry {
    cog_fs_entry entry;
    uint32_t rank;
} listed_entry;

typedef struct file {
    operation operation;
    char *path; // a list's without a trailing slash
    cog_file_state state;
    bool abandoned; // closed while pending, its handle retired: its completion frees it
    // A pack's own read's: called once it settles. Such a read skips pack file systems.
    cog_pack_settled_fn settled;
    void *settled_payload;
    uint64_t id;
    // The mount asked last: the next is the first after it. asked holds its data once a read is ready.
    file_system *asked;
    int32_t asked_priority;
    uint64_t asked_order;
    uint64_t request; // the request asked, which a ready read's data is released by
    cog_bytes data;   // a ready read's; a write's copy, until its file system completes it
    bool owns_data;   // a ready read's data is the file's own to free, not its file system's to release
    cog_fs_entry info;
    // A list's: what its mounts gave until it settles, then the merged entries.
    listed_entry *listed;
    uint32_t listed_count, listed_capacity;
    bool found;  // a mount listed the directory, or a mount path lies beneath it
    bool failed; // a mount failed to list it
    cog_fs_entry *entries;
    uint32_t entry_count;
} file;

static struct {
    cog_mutex lock;
    file_system **mounts; // by priority, highest first; with equal priority, the later mount first
    uint32_t mount_count, mount_capacity;
    uint64_t orders;           // the order the last mount was given
    volatile uint32_t writes_in_flight; // writes and removes started and not yet completed; woken as it reaches 0
} space;

static cog_handles file_systems = {.name = "file system"};
static cog_handles rw_file_systems = {.name = "read-write file system"};
static cog_handles files = {.name = "file"};
static cog_handles requests = {.name = "file system request"};

// Takes the lock and gives the object id holds, retiring id when asked to. For 0 and a stale id, gives NULL with the
// lock let go, failing call for a stale one.
static void *lock_object(const char *call, cog_handles *handles, uint64_t id, bool retire) {
    core_api->mutex_lock(&space.lock);
    bool failed = true;
    void *object = retire ? core_api->handle_retire(handles, id, nullptr) : cog_handle_get(handles, id, nullptr, &failed);
    if (object) return object;
    core_api->mutex_unlock(&space.lock);
    if (id != 0) core_api->handle_fail_stale(handles, id, call);
    return nullptr;
}

static char *copy(const char *text, size_t length) {
    char *c = core_api->alloc(length + 1);
    memcpy(c, text, length);
    c[length] = '\0';
    return c;
}

// The length of path without its trailing slashes.
static size_t trimmed_length(const char *path) {
    size_t length = strlen(path);
    while (length > 0 && path[length - 1] == '/') length--;
    return length;
}

// ---- paths

const char *platform_fs_get_path_problem(const char *path) {
    if (path[0] == '/') return "paths may not start with \"/\"";
    if (strstr(path, "..")) return "paths may not contain \"..\"";
    return nullptr;
}

// Whether path may name a file or a mount, failing call with the reason if not.
static bool path_ok(const char *call, const char *path) {
    if (!path) {
        core_api->fail_at_call(call, "path is NULL");
        return false;
    }
    const char *problem = platform_fs_get_path_problem(path);
    if (problem) core_api->fail_at_call(call, "\"%s\": %s", path, problem);
    return !problem;
}

// The part of path under fs's mount path, matched by whole components, or NULL when the mount does not cover it.
static const char *under(const file_system *fs, const char *path) {
    size_t n = strlen(fs->mount_path);
    if (n == 0) return path;
    if (strncmp(path, fs->mount_path, n) != 0) return nullptr;
    if (path[n] == '\0') return path + n;
    if (path[n] == '/') return path + n + 1;
    return nullptr;
}

// The directory fs's mount path shows as in directory, which lies above it: the mount path's component right under
// directory, its length in *length. NULL when the mount path does not lie beneath directory.
static const char *beneath(const file_system *fs, const char *directory, size_t *length) {
    const char *rest = fs->mount_path;
    size_t n = strlen(directory);
    if (n > 0) {
        if (strncmp(rest, directory, n) != 0 || rest[n] != '/') return nullptr;
        rest += n + 1;
    }
    if (rest[0] == '\0') return nullptr;
    const char *slash = strchr(rest, '/');
    *length = slash ? (size_t)(slash - rest) : strlen(rest);
    return rest;
}

// ---- mounts, under the lock

static void unmount(file_system *fs) {
    for (uint32_t i = 0; i < space.mount_count; i++) {
        if (space.mounts[i] != fs) continue;
        memmove(&space.mounts[i], &space.mounts[i + 1], (space.mount_count - i - 1) * sizeof *space.mounts);
        space.mount_count--;
        core_api->free(fs->mount_path);
        fs->mount_path = nullptr;
        return;
    }
}

// Mounts fs at path, of length bytes, as the latest mount of its priority, moving it if it was mounted.
static void mount(file_system *fs, const char *path, size_t length, int32_t priority) {
    unmount(fs);
    if (space.mount_count == space.mount_capacity) {
        space.mount_capacity = space.mount_capacity ? space.mount_capacity * 2 : 8;
        space.mounts = core_api->realloc(space.mounts, space.mount_capacity * sizeof *space.mounts);
    }
    fs->mount_path = copy(path, length);
    fs->priority = priority;
    fs->order = ++space.orders;
    // Before every mount of its priority or lower, since it is the latest.
    uint32_t at = 0;
    while (at < space.mount_count && space.mounts[at]->priority > priority) at++;
    memmove(&space.mounts[at + 1], &space.mounts[at], (space.mount_count - at) * sizeof *space.mounts);
    space.mounts[at] = fs;
    space.mount_count++;
}

// Lets go of one of fs's holds, and whether that leaves a destroyed file system to finish.
static bool let_go(file_system *fs) {
    return --fs->held == 0 && fs->destroyed;
}

// Destroys the backend of a file system that nothing holds, and frees it. Without the lock.
static void finish(file_system *fs) {
    if (fs->reader.destroy) fs->reader.destroy(fs->payload);
    core_api->free(fs);
}

// Frees a file nothing else reaches, releasing a ready read's data first. Without the lock.
static void discard(file *f) {
    if (f->operation == operation_read && f->state == COG_FILE_READY) {
        file_system *fs = f->asked;
        if (f->owns_data) core_api->free((void *)f->data.ptr);
        else if (fs->reader.release) fs->reader.release(fs->payload, (cog_fs_request){f->request});
        core_api->mutex_lock(&space.lock);
        bool finished = let_go(fs);
        core_api->mutex_unlock(&space.lock);
        if (finished) finish(fs);
    }
    if (f->operation == operation_write) core_api->free((void *)f->data.ptr);
    for (uint32_t i = 0; i < f->listed_count; i++) core_api->free((char *)f->listed[i].entry.name);
    for (uint32_t i = 0; i < f->entry_count; i++) core_api->free((char *)f->entries[i].name);
    core_api->free(f->listed);
    core_api->free(f->entries);
    core_api->free(f->path);
    core_api->free(f);
}

// ---- lists

// Adds an entry to a pending list, a copy of name, of length bytes. Under the lock.
static void add_entry(file *f, const char *name, size_t length, bool is_directory, uint64_t size) {
    if (f->listed_count == f->listed_capacity) {
        f->listed_capacity = f->listed_capacity ? f->listed_capacity * 2 : 16;
        f->listed = core_api->realloc(f->listed, f->listed_capacity * sizeof *f->listed);
    }
    f->listed[f->listed_count] = (listed_entry){{copy(name, length), is_directory, size}, f->listed_count};
    f->listed_count++;
}

static int by_name_then_rank(const void *a, const void *b) {
    const listed_entry *x = a, *y = b;
    int order = strcmp(x->entry.name, y->entry.name);
    return order ? order : (x->rank > y->rank) - (x->rank < y->rank);
}

// Merges a list's entries by name, the highest mount's winning, sorted by name.
static void merge(file *f) {
    if (f->listed_count == 0) return;
    qsort(f->listed, f->listed_count, sizeof *f->listed, by_name_then_rank);
    f->entries = core_api->alloc(f->listed_count * sizeof *f->entries);
    uint32_t n = 0;
    for (uint32_t i = 0; i < f->listed_count; i++) {
        cog_fs_entry entry = f->listed[i].entry;
        if (n > 0 && strcmp(f->entries[n - 1].name, entry.name) == 0) core_api->free((char *)entry.name);
        else f->entries[n++] = entry;
    }
    f->entry_count = n;
    core_api->free(f->listed);
    f->listed = nullptr;
    f->listed_count = 0;
}

// Settles a list every mount has answered: ready, its entries merged, when any mount listed the directory; not found
// when all answered so; failed otherwise, logged with its path. An abandoned list is discarded instead. Without the
// lock: nothing else reaches the file's results while it is pending.
static void settle_list(file *f) {
    cog_file_state state = f->found ? COG_FILE_READY : f->failed ? COG_FILE_FAILED : COG_FILE_NOT_FOUND;
    if (state == COG_FILE_READY) merge(f);
    if (state == COG_FILE_FAILED) core_api->fail_later("\"%s\": a file system failed to list it", f->path);
    core_api->mutex_lock(&space.lock);
    f->state = state;
    bool abandoned = f->abandoned;
    core_api->mutex_unlock(&space.lock);
    if (abandoned) discard(f);
}

// ---- the default mount

// The read-only disk cog mounts at the root, priority 0, and with it the registered folders' res, which nothing gives
// out (architecture.md, Files: Mounting), and whether they are made.
// Its lock is taken before the space's, never under it.
static struct {
    cog_mutex lock;
    bool made;
    cog_fs fs;
} default_mount;

// Whether the calling thread is making it, so a log sink that reaches the file space meanwhile goes on without it.
static thread_local bool making_default;

// Makes both before the first read, write or mount, so that every mount the game makes comes after it.
// Without the space's lock.
static void mount_default(void) {
    if (__atomic_load_n(&default_mount.made, __ATOMIC_ACQUIRE) || making_default) return;
    making_default = true;
    core_api->mutex_lock(&default_mount.lock);
    if (!default_mount.made) {
        // The first mount, of the lowest priority, so it lies below every other, whatever its own.
        platform_fs_mount_read_only(cog_fs_create_registered(), "", INT32_MIN);
        cog_fs fs = platform_fs_create_disk("");
        platform_fs_mount_read_only(fs, "", 0);
        default_mount.fs = fs;
        __atomic_store_n(&default_mount.made, true, __ATOMIC_RELEASE);
    }
    core_api->mutex_unlock(&default_mount.lock);
    making_default = false;
}

cog_fs platform_fs_get_default(void) {
    mount_default();
    return default_mount.fs;
}

// ---- asking the mounts

// Asks the first mount covering f's path after the one asked last, a list taking the mount paths beneath its
// directory on the way, or settles f when none is left: a read or a stat not found. An abandoned file is discarded
// instead. Without the lock.
static void ask_next(file *f) {
    core_api->mutex_lock(&space.lock);
    if (f->abandoned) {
        core_api->mutex_unlock(&space.lock);
        discard(f);
        return;
    }
    file_system *fs = nullptr;
    const char *path = nullptr;
    for (uint32_t i = 0; i < space.mount_count; i++) {
        file_system *m = space.mounts[i];
        bool after_asked = !f->asked || m->priority < f->asked_priority ||
                           (m->priority == f->asked_priority && m->order < f->asked_order);
        if (!after_asked || (f->settled && m->pack)) continue;
        path = under(m, f->path);
        if (path) {
            fs = m;
            break;
        }
        size_t length;
        const char *name = f->operation == operation_list ? beneath(m, f->path, &length) : nullptr;
        if (name) {
            add_entry(f, name, length, true, 0);
            f->found = true;
        }
    }
    if (!fs) {
        bool list = f->operation == operation_list;
        if (!list) f->state = COG_FILE_NOT_FOUND;
        core_api->mutex_unlock(&space.lock);
        if (list) settle_list(f);
        else if (f->settled) f->settled(f->settled_payload, (cog_file){f->id}, false);
        return;
    }
    f->asked = fs;
    f->asked_priority = fs->priority;
    f->asked_order = fs->order;
    f->request = core_api->handle_make(&requests, f);
    fs->held++;
    cog_fs_request request = {f->request};
    void (*fn)(void *, cog_fs_request, const char *) = f->settled && fs->locate         ? fs->locate
                                                       : f->operation == operation_read ? fs->reader.read
                                                       : f->operation == operation_stat ? fs->reader.stat
                                                                                        : fs->reader.list;
    void *payload = fs->payload;
    core_api->mutex_unlock(&space.lock);
    fn(payload, request, path);
}

// Starts a read, a stat or a list of path's first length bytes, a pack's own read when settled is given.
static cog_file start(operation operation, const char *path, size_t length, cog_pack_settled_fn settled,
                      void *payload) {
    mount_default();
    file *f = core_api->alloc_zero(sizeof *f);
    f->operation = operation;
    f->path = copy(path, length);
    f->state = COG_FILE_PENDING;
    f->settled = settled;
    f->settled_payload = payload;
    f->id = core_api->handle_make(&files, f);
    // A pack's read may be settled and closed inside.
    cog_file result = {f->id};
    ask_next(f);
    return result;
}

cog_file platform_fs_read(const char *path) {
    if (!path_ok("fs_api->read", path)) return (cog_file){};
    return start(operation_read, path, strlen(path), nullptr, nullptr);
}

bool platform_fs_check_path(const char *call, const char *path) {
    return path_ok(call, path);
}

cog_file cog_file_read_pack(const char *path, cog_pack_settled_fn settled, void *payload) {
    if (!path_ok(__func__, path)) return (cog_file){};
    return start(operation_read, path, strlen(path), settled, payload);
}

cog_file platform_fs_stat(const char *path) {
    if (!path_ok("fs_api->stat", path)) return (cog_file){};
    return start(operation_stat, path, strlen(path), nullptr, nullptr);
}

cog_file platform_fs_list(const char *path) {
    if (!path_ok("fs_api->list", path)) return (cog_file){};
    return start(operation_list, path, trimmed_length(path), nullptr, nullptr);
}

// Starts a write of data, or a remove, at the highest-priority read-write mount covering path. With none, it fails
// call and gives 0.
static cog_file change(const char *call, operation operation, const char *path, cog_bytes data) {
    if (!path_ok(call, path)) return (cog_file){};
    if (!data.ptr && data.size > 0) {
        core_api->fail_at_call(call, "\"%s\": data is NULL with size %zu", path, data.size);
        return (cog_file){};
    }
    file *f = core_api->alloc_zero(sizeof *f);
    f->operation = operation;
    f->path = copy(path, strlen(path));
    f->state = COG_FILE_PENDING;
    if (data.size > 0) {
        void *bytes = core_api->alloc(data.size);
        memcpy(bytes, data.ptr, data.size);
        f->data = (cog_bytes){bytes, data.size};
    }
    mount_default();
    core_api->mutex_lock(&space.lock);
    file_system *fs = nullptr;
    const char *under_path = nullptr;
    for (uint32_t i = 0; i < space.mount_count && !fs; i++) {
        if (!space.mounts[i]->write) continue;
        under_path = under(space.mounts[i], f->path);
        if (under_path) fs = space.mounts[i];
    }
    if (!fs) {
        core_api->mutex_unlock(&space.lock);
        discard(f);
        core_api->fail_at_call(call, "\"%s\": no read-write mount covers it", path);
        return (cog_file){};
    }
    f->asked = fs;
    f->request = core_api->handle_make(&requests, f);
    fs->held++;
    space.writes_in_flight++;
    cog_file result = {core_api->handle_make(&files, f)};
    cog_fs_request request = {f->request};
    void *payload = fs->payload;
    void (*write)(void *, cog_fs_request, const char *, cog_bytes) = fs->write;
    void (*remove)(void *, cog_fs_request, const char *) = fs->remove;
    cog_bytes written = f->data;
    core_api->mutex_unlock(&space.lock);
    if (operation == operation_write) write(payload, request, under_path, written);
    else remove(payload, request, under_path);
    return result;
}

cog_file platform_fs_write(const char *path, cog_bytes data) {
    return change("fs_api->write", operation_write, path, data);
}

cog_file platform_fs_remove(const char *path) {
    return change("fs_api->remove", operation_remove, path, (cog_bytes){});
}

uint32_t cog_file_writes_in_flight(void) {
    core_api->mutex_lock(&space.lock);
    uint32_t count = space.writes_in_flight;
    core_api->mutex_unlock(&space.lock);
    return count;
}

void cog_file_wait_for_writes(void) {
    for (uint32_t count; (count = cog_file_writes_in_flight());) {
        if (!cog_job_is_background_on_main()) {
            cog_wait(&space.writes_in_flight, count);
            continue;
        }
        cog_job_renew_background_budget();
        cog_job_run_background(cog_hooks.clock);
#if defined(__wasm__)
        // The browser completes the read-write disk's writes only once the game gives control back.
        uint32_t writes_left = cog_file_writes_in_flight();
        if (writes_left && writes_left <= cog_web_disk_writes_in_browser() && !cog_web_wait_for_frame_in_test()) return;
#endif
    }
}

// ---- completing

// What a backend answered.
typedef struct answer {
    cog_fs_result result;
    cog_bytes data;              // a read's
    bool owned;                  // data is the file's to free
    cog_fs_entry info;           // a stat's
    const cog_fs_entry *entries; // a list's, checked
    uint32_t entry_count;
} answer;

// A backend's answer to request, for one of the operations expected, a mask of 1 << operation. A read or a stat not
// found asks the next mount, and an error fails it, logged with its path; a list takes the entries and asks the next
// mount whatever the answer; a write or a remove settles, its error logged too. An abandoned file is discarded, its
// read's data released.
static void complete(const char *call, uint32_t expected, cog_fs_request request, answer a) {
    if ((unsigned)a.result > COG_FS_ERROR) {
        core_api->fail_at_call(call, "result %d is not a cog_fs_result", (int)a.result);
        return;
    }
    file *f = lock_object(call, &requests, request.id, false);
    if (!f) return;
    operation operation = f->operation;
    if (!(expected & 1u << operation)) {
        core_api->mutex_unlock(&space.lock);
        core_api->fail_at_call(call, "request 0x%016llx is a %s's", (unsigned long long)request.id, operation_names[operation]);
        return;
    }
    core_api->handle_retire(&requests, request.id, nullptr);
    file_system *fs = f->asked;
    // A ready read holds its file system until its data is released.
    bool finished = !(a.result == COG_FS_OK && operation == operation_read) && let_go(fs);
    bool changes = operation == operation_write || operation == operation_remove;
    bool asks_next = operation == operation_list || (!changes && a.result == COG_FS_NOT_FOUND);
    // A write's copy goes once its file system is done with it.
    void *written = changes ? (void *)f->data.ptr : nullptr;
    bool writes_done = false;
    if (changes) {
        f->data = (cog_bytes){};
        writes_done = --space.writes_in_flight == 0;
    }
    char *failed_path = nullptr;
    if (operation == operation_list) {
        for (uint32_t i = 0; a.result == COG_FS_OK && i < a.entry_count; i++) {
            cog_fs_entry e = a.entries[i];
            add_entry(f, e.name, strlen(e.name), e.is_directory, e.size);
        }
        f->found |= a.result == COG_FS_OK;
        f->failed |= a.result == COG_FS_ERROR;
    } else if (a.result == COG_FS_ERROR) {
        f->state = COG_FILE_FAILED;
        failed_path = copy(f->path, strlen(f->path));
    } else if (a.result == COG_FS_OK) {
        f->state = COG_FILE_READY;
        f->data = a.data;
        f->owns_data = a.owned;
        f->info = (cog_fs_entry){.is_directory = a.info.is_directory, .size = a.info.size};
    } else if (changes) {
        f->state = COG_FILE_NOT_FOUND;
    }
    bool abandoned = f->abandoned;
    bool settled = f->settled != nullptr, located = fs->locate != nullptr;
    core_api->mutex_unlock(&space.lock);
#ifndef COG_SINGLE_THREAD
    if (writes_done) cog_wake_all(&space.writes_in_flight);
#endif

    if (failed_path) {
        core_api->fail_later("\"%s\": a file system failed to %s it", failed_path, operation_names[operation]);
        core_api->free(failed_path);
    }
    core_api->free(written);
    if (finished) finish(fs);
    if (asks_next) ask_next(f);
    else if (abandoned) discard(f);
    else if (settled) f->settled(f->settled_payload, (cog_file){f->id}, located);
}

void platform_fs_complete_read(cog_fs_request request, cog_fs_result result, cog_bytes data) {
    complete("fs_api->complete_read", 1u << operation_read, request, (answer){.result = result, .data = data});
}

void cog_fs_complete_read_owned(cog_fs_request request, cog_bytes data) {
    complete(__func__, 1u << operation_read, request, (answer){.result = COG_FS_OK, .data = data, .owned = true});
}

void platform_fs_complete_stat(cog_fs_request request, cog_fs_result result, cog_fs_entry info) {
    complete("fs_api->complete_stat", 1u << operation_stat, request, (answer){.result = result, .info = info});
}

void platform_fs_complete_list(cog_fs_request request, cog_fs_result result, const cog_fs_entry *entries, uint32_t count) {
    if (result == COG_FS_OK && count > 0 && !entries) {
        core_api->fail_at_call("fs_api->complete_list", "entries is NULL with count %u", count);
        return;
    }
    for (uint32_t i = 0; result == COG_FS_OK && i < count; i++) {
        if (entries[i].name) continue;
        core_api->fail_at_call("fs_api->complete_list", "entry %u has no name", i);
        return;
    }
    complete("fs_api->complete_list", 1u << operation_list, request,
             (answer){.result = result, .entries = entries, .entry_count = count});
}

void platform_fs_complete(cog_fs_request request, cog_fs_result result) {
    complete("fs_api->complete", 1u << operation_write | 1u << operation_remove, request, (answer){.result = result});
}

// ---- results

cog_file_state platform_fs_poll(cog_file file) {
    struct file *f = lock_object("fs_api->poll", &files, file.id, false);
    if (!f) return COG_FILE_FAILED;
    cog_file_state state = f->state;
    core_api->mutex_unlock(&space.lock);
    return state;
}

// The file file holds when it is operation's, under the lock, or NULL with the lock let go, failing call for a stale
// file or another operation's.
static file *lock_result(const char *call, cog_file file, operation operation) {
    struct file *f = lock_object(call, &files, file.id, false);
    if (!f || f->operation == operation) return f;
    core_api->mutex_unlock(&space.lock);
    core_api->fail_at_call(call, "file 0x%016llx is a %s, not a %s", (unsigned long long)file.id,
                     operation_names[f->operation], operation_names[operation]);
    return nullptr;
}

cog_bytes platform_fs_get_data(cog_file file) {
    struct file *f = lock_result("fs_api->get_data", file, operation_read);
    if (!f) return (cog_bytes){};
    cog_bytes data = f->data;
    core_api->mutex_unlock(&space.lock);
    return data;
}

cog_fs_entry platform_fs_get_info(cog_file file) {
    struct file *f = lock_result("fs_api->get_info", file, operation_stat);
    if (!f) return (cog_fs_entry){};
    cog_fs_entry info = f->info;
    core_api->mutex_unlock(&space.lock);
    return info;
}

const cog_fs_entry *platform_fs_get_entries(cog_file file, uint32_t *count) {
    struct file *f = lock_result("fs_api->get_entries", file, operation_list);
    const cog_fs_entry *entries = nullptr;
    uint32_t n = 0;
    if (f) {
        // Merged once ready, and left as they are until closed.
        if (f->state == COG_FILE_READY) {
            entries = f->entries;
            n = f->entry_count;
        }
        core_api->mutex_unlock(&space.lock);
    }
    if (count) *count = n;
    return entries;
}

void platform_fs_close(cog_file file) {
    struct file *f = lock_object("fs_api->close", &files, file.id, true);
    if (!f) return;
    bool pending = f->state == COG_FILE_PENDING;
    f->abandoned = pending;
    core_api->mutex_unlock(&space.lock);
    if (!pending) discard(f);
}

// ---- file systems

// A new file system of reader's callbacks, and writer's when it is a read-write one, or NULL, failing call, when one
// it needs is missing. noun names what the game gave in messages.
static file_system *create(const char *call, const char *noun, const cog_fs_reader *reader,
                           const cog_fs_writer *writer, void *payload) {
    if (!reader) {
        core_api->fail_at_call(call, "%s is NULL", noun);
        return nullptr;
    }
    const char *missing = !reader->read              ? "read"
                          : !reader->stat            ? "stat"
                          : !reader->list            ? "list"
                          : writer && !writer->write  ? "write"
                          : writer && !writer->remove ? "remove"
                                                      : nullptr;
    if (missing) {
        core_api->fail_at_call(call, "%s has no %s", noun, missing);
        return nullptr;
    }
    file_system *fs = core_api->alloc_zero(sizeof *fs);
    fs->reader = *reader;
    fs->write = writer ? writer->write : nullptr;
    fs->remove = writer ? writer->remove : nullptr;
    fs->payload = payload;
    return fs;
}

cog_fs platform_fs_create(const cog_fs_reader *reader, void *payload) {
    return cog_fs_create_disk_reader(reader, nullptr, payload);
}

cog_fs cog_fs_create_pack_reader(const cog_fs_reader *reader, void *payload) {
    file_system *fs = create(__func__, "reader", reader, nullptr, payload);
    if (!fs) return (cog_fs){};
    fs->pack = true;
    return (cog_fs){core_api->handle_make(&file_systems, fs)};
}

cog_fs cog_fs_create_disk_reader(const cog_fs_reader *reader, cog_fs_locate_fn locate, void *payload) {
    file_system *fs = create("fs_api->create", "reader", reader, nullptr, payload);
    if (!fs) return (cog_fs){};
    fs->locate = locate;
    return (cog_fs){core_api->handle_make(&file_systems, fs)};
}

cog_fs_rw platform_fs_rw_create(const cog_fs_writer *writer, void *payload) {
    return cog_fs_rw_create_disk_writer(writer, nullptr, payload);
}

cog_fs_rw cog_fs_rw_create_disk_writer(const cog_fs_writer *writer, cog_fs_locate_fn locate, void *payload) {
    file_system *fs = create("fs_api->rw_create", "writer", writer ? &writer->reader : nullptr, writer, payload);
    if (!fs) return (cog_fs_rw){};
    fs->locate = locate;
    return (cog_fs_rw){core_api->handle_make(&rw_file_systems, fs)};
}

static void destroy(const char *call, cog_handles *handles, uint64_t id) {
    file_system *fs = lock_object(call, handles, id, true);
    if (!fs) return;
    unmount(fs);
    fs->destroyed = true;
    bool finished = fs->held == 0;
    core_api->mutex_unlock(&space.lock);
    if (finished) finish(fs);
}

void platform_fs_destroy(cog_fs fs) {
    destroy("fs_api->destroy", &file_systems, fs.id);
}

void platform_fs_rw_destroy(cog_fs_rw fs) {
    destroy("fs_api->rw_destroy", &rw_file_systems, fs.id);
}

static void mount_at(const char *call, cog_handles *handles, uint64_t id, const char *mount_path, int32_t priority) {
    if (id == 0 || !path_ok(call, mount_path)) return;
    mount_default();
    file_system *fs = lock_object(call, handles, id, false);
    if (!fs) return;
    mount(fs, mount_path, trimmed_length(mount_path), priority);
    core_api->mutex_unlock(&space.lock);
}

void platform_fs_mount_read_only(cog_fs fs, const char *mount_path, int32_t priority) {
    mount_at("fs_api->mount_read_only", &file_systems, fs.id, mount_path, priority);
}

void platform_fs_mount_read_write(cog_fs_rw fs, const char *mount_path, int32_t priority) {
    mount_at("fs_api->mount_read_write", &rw_file_systems, fs.id, mount_path, priority);
}

static void unmount_from(const char *call, cog_handles *handles, uint64_t id) {
    file_system *fs = lock_object(call, handles, id, false);
    if (!fs) return;
    unmount(fs);
    core_api->mutex_unlock(&space.lock);
}

void platform_fs_unmount(cog_fs fs) {
    unmount_from("fs_api->unmount", &file_systems, fs.id);
}

void platform_fs_rw_unmount(cog_fs_rw fs) {
    unmount_from("fs_api->rw_unmount", &rw_file_systems, fs.id);
}
