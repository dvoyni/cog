// The file space: mounts asked by priority, reads and stats through them, game-provided read-only file systems, and
// path checks (api.md, File systems and Files; architecture.md, Files and Errors).
//
// One lock guards the mounts, every file system and every file. A file asks one mount at a time: its request's handle
// holds the file until the backend completes it, and a not found asks the next mount after the one asked, from the
// thread that completed it. A file system holds its backend until every request it was given has completed and every
// read's data it handed over has been released, so destroying it unmounts it at once and destroys the backend last.
//
// Backends are called without the lock, since they may complete inside the call. Errors are reported without it too,
// since a log sink may reach the file space: handles are looked up under the lock with no call to fail, and a stale
// one is reported once the lock is let go.

#include "core/core.h"
#include "cog.h"

#include <string.h>

typedef enum operation { operation_read, operation_stat } operation;

static const char *const operation_names[] = {[operation_read] = "read", [operation_stat] = "stat"};

typedef struct file_system {
    cog_fs_reader reader;
    void *payload;
    uint32_t held;  // requests not yet completed, and reads' data not yet released
    bool destroyed; // its handle is retired, so the last hold let go destroys it
    // Its mount, while mounted: mounts list it.
    char *mount_path; // without a trailing slash; "" for the root
    int32_t priority;
    uint64_t order; // later mounts have higher orders
} file_system;

typedef struct file {
    operation operation;
    char *path;
    cog_file_state state;
    bool abandoned; // closed while pending, its handle retired: its completion frees it
    // The mount asked last: the next is the first after it. asked holds its data once a read is ready.
    file_system *asked;
    int32_t asked_priority;
    uint64_t asked_order;
    uint64_t request; // the request asked, which a ready read's data is released by
    cog_bytes data;
    cog_fs_entry info;
} file;

static struct {
    cog_mutex lock;
    file_system **mounts; // by priority, highest first; with equal priority, the later mount first
    uint32_t mount_count, mount_capacity;
    uint64_t orders; // the order the last mount was given
} space;

static cog_handles file_systems = {.name = "file system"};
static cog_handles files = {.name = "file"};
static cog_handles requests = {.name = "file system request"};

// Takes the lock and gives the object id holds, retiring id when asked to. For 0 and a stale id, gives NULL with the
// lock let go, failing call for a stale one.
static void *lock_object(const char *call, cog_handles *handles, uint64_t id, bool retire) {
    cog_mutex_lock(&space.lock);
    bool failed = true;
    void *object = retire ? cog_handle_retire(handles, id, nullptr) : cog_handle_get(handles, id, nullptr, &failed);
    if (object) return object;
    cog_mutex_unlock(&space.lock);
    if (id != 0) cog_handle_fail_stale(handles, id, call);
    return nullptr;
}

static char *copy(const char *text, size_t length) {
    char *c = cog_alloc(length + 1);
    memcpy(c, text, length);
    c[length] = '\0';
    return c;
}

// ---- paths

// Whether path may name a file or a mount, failing call with the reason if not.
static bool path_ok(const char *call, const char *path) {
    if (!path) {
        cog_fail_at_call(call, "path is NULL");
        return false;
    }
    if (path[0] == '/') {
        cog_fail_at_call(call, "\"%s\": paths may not start with \"/\"", path);
        return false;
    }
    if (strstr(path, "..")) {
        cog_fail_at_call(call, "\"%s\": paths may not contain \"..\"", path);
        return false;
    }
    return true;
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

// ---- mounts, under the lock

static void unmount(file_system *fs) {
    for (uint32_t i = 0; i < space.mount_count; i++) {
        if (space.mounts[i] != fs) continue;
        memmove(&space.mounts[i], &space.mounts[i + 1], (space.mount_count - i - 1) * sizeof *space.mounts);
        space.mount_count--;
        cog_free(fs->mount_path);
        fs->mount_path = nullptr;
        return;
    }
}

// Mounts fs at path, of length bytes, as the latest mount of its priority, moving it if it was mounted.
static void mount(file_system *fs, const char *path, size_t length, int32_t priority) {
    unmount(fs);
    if (space.mount_count == space.mount_capacity) {
        space.mount_capacity = space.mount_capacity ? space.mount_capacity * 2 : 8;
        space.mounts = cog_realloc(space.mounts, space.mount_capacity * sizeof *space.mounts);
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
    cog_free(fs);
}

// Frees a file nothing else reaches, releasing a ready read's data first. Without the lock.
static void discard(file *f) {
    if (f->operation == operation_read && f->state == COG_FILE_READY) {
        file_system *fs = f->asked;
        if (fs->reader.release) fs->reader.release(fs->payload, (cog_fs_request){f->request});
        cog_mutex_lock(&space.lock);
        bool finished = let_go(fs);
        cog_mutex_unlock(&space.lock);
        if (finished) finish(fs);
    }
    cog_free(f->path);
    cog_free(f);
}

// ---- asking the mounts

// Asks the first mount covering f's path after the one asked last, or settles f not found when none is left; an
// abandoned file is discarded instead. Without the lock.
static void ask_next(file *f) {
    cog_mutex_lock(&space.lock);
    if (f->abandoned) {
        cog_mutex_unlock(&space.lock);
        discard(f);
        return;
    }
    file_system *fs = nullptr;
    const char *path = nullptr;
    for (uint32_t i = 0; i < space.mount_count; i++) {
        file_system *m = space.mounts[i];
        bool after_asked = !f->asked || m->priority < f->asked_priority ||
                           (m->priority == f->asked_priority && m->order < f->asked_order);
        if (!after_asked) continue;
        path = under(m, f->path);
        if (path) {
            fs = m;
            break;
        }
    }
    if (!fs) {
        f->state = COG_FILE_NOT_FOUND;
        cog_mutex_unlock(&space.lock);
        return;
    }
    f->asked = fs;
    f->asked_priority = fs->priority;
    f->asked_order = fs->order;
    f->request = cog_handle_make(&requests, f);
    fs->held++;
    cog_fs_request request = {f->request};
    void (*fn)(void *, cog_fs_request, const char *) = f->operation == operation_read ? fs->reader.read : fs->reader.stat;
    void *payload = fs->payload;
    cog_mutex_unlock(&space.lock);
    fn(payload, request, path);
}

static cog_file start(const char *call, operation operation, const char *path) {
    if (!path_ok(call, path)) return (cog_file){};
    file *f = cog_alloc_zero(sizeof *f);
    f->operation = operation;
    f->path = copy(path, strlen(path));
    f->state = COG_FILE_PENDING;
    cog_file result = {cog_handle_make(&files, f)};
    ask_next(f);
    return result;
}

cog_file cog_file_read(const char *path) {
    return start(__func__, operation_read, path);
}

cog_file cog_file_stat(const char *path) {
    return start(__func__, operation_stat, path);
}

// A backend's answer to request, for operation. Not found asks the next mount; an error fails the file, logged with
// its path; an abandoned file is discarded, its read's data released.
static void complete(const char *call, operation operation, cog_fs_request request, cog_fs_result result,
                     cog_bytes data, cog_fs_entry info) {
    if ((unsigned)result > COG_FS_ERROR) {
        cog_fail_at_call(call, "result %d is not a cog_fs_result", (int)result);
        return;
    }
    file *f = lock_object(call, &requests, request.id, false);
    if (!f) return;
    if (f->operation != operation) {
        cog_mutex_unlock(&space.lock);
        cog_fail_at_call(call, "request 0x%016llx is a %s's", (unsigned long long)request.id,
                         operation_names[f->operation]);
        return;
    }
    cog_handle_retire(&requests, request.id, nullptr);
    file_system *fs = f->asked;
    // A ready read holds its file system until its data is released.
    bool finished = !(result == COG_FS_OK && operation == operation_read) && let_go(fs);
    char *failed_path = nullptr;
    if (result == COG_FS_ERROR) {
        f->state = COG_FILE_FAILED;
        failed_path = copy(f->path, strlen(f->path));
    } else if (result == COG_FS_OK) {
        f->state = COG_FILE_READY;
        f->data = data;
        f->info = (cog_fs_entry){.is_directory = info.is_directory, .size = info.size};
    }
    bool abandoned = f->abandoned;
    cog_mutex_unlock(&space.lock);

    if (failed_path) {
        cog_fail_later("\"%s\": a file system failed to %s it", failed_path, operation_names[operation]);
        cog_free(failed_path);
    }
    if (finished) finish(fs);
    if (result == COG_FS_NOT_FOUND) ask_next(f);
    else if (abandoned) discard(f);
}

void cog_fs_complete_read(cog_fs_request request, cog_fs_result result, cog_bytes data) {
    complete(__func__, operation_read, request, result, data, (cog_fs_entry){});
}

void cog_fs_complete_stat(cog_fs_request request, cog_fs_result result, cog_fs_entry info) {
    complete(__func__, operation_stat, request, result, (cog_bytes){}, info);
}

// ---- results

cog_file_state cog_file_poll(cog_file file) {
    struct file *f = lock_object(__func__, &files, file.id, false);
    if (!f) return COG_FILE_FAILED;
    cog_file_state state = f->state;
    cog_mutex_unlock(&space.lock);
    return state;
}

// The file file holds when it is operation's, under the lock, or NULL with the lock let go, failing call for a stale
// file or another operation's.
static file *lock_result(const char *call, cog_file file, operation operation) {
    struct file *f = lock_object(call, &files, file.id, false);
    if (!f || f->operation == operation) return f;
    cog_mutex_unlock(&space.lock);
    cog_fail_at_call(call, "file 0x%016llx is a %s, not a %s", (unsigned long long)file.id,
                     operation_names[f->operation], operation_names[operation]);
    return nullptr;
}

cog_bytes cog_file_get_data(cog_file file) {
    struct file *f = lock_result(__func__, file, operation_read);
    if (!f) return (cog_bytes){};
    cog_bytes data = f->data;
    cog_mutex_unlock(&space.lock);
    return data;
}

cog_fs_entry cog_file_get_info(cog_file file) {
    struct file *f = lock_result(__func__, file, operation_stat);
    if (!f) return (cog_fs_entry){};
    cog_fs_entry info = f->info;
    cog_mutex_unlock(&space.lock);
    return info;
}

void cog_file_close(cog_file file) {
    struct file *f = lock_object(__func__, &files, file.id, true);
    if (!f) return;
    bool pending = f->state == COG_FILE_PENDING;
    f->abandoned = pending;
    cog_mutex_unlock(&space.lock);
    if (!pending) discard(f);
}

// ---- file systems

cog_fs cog_fs_create(const cog_fs_reader *reader, void *payload) {
    const char *missing = !reader          ? "reader is NULL"
                          : !reader->read ? "reader has no read"
                          : !reader->stat ? "reader has no stat"
                          : !reader->list ? "reader has no list"
                                          : nullptr;
    if (missing) {
        cog_fail_at_call(__func__, "%s", missing);
        return (cog_fs){};
    }
    file_system *fs = cog_alloc_zero(sizeof *fs);
    fs->reader = *reader;
    fs->payload = payload;
    return (cog_fs){cog_handle_make(&file_systems, fs)};
}

void cog_fs_destroy(cog_fs fs) {
    file_system *object = lock_object(__func__, &file_systems, fs.id, true);
    if (!object) return;
    unmount(object);
    object->destroyed = true;
    bool finished = object->held == 0;
    cog_mutex_unlock(&space.lock);
    if (finished) finish(object);
}

void cog_fs_mount_read_only(cog_fs fs, const char *mount_path, int32_t priority) {
    if (fs.id == 0 || !path_ok(__func__, mount_path)) return;
    size_t length = strlen(mount_path);
    while (length > 0 && mount_path[length - 1] == '/') length--;
    file_system *object = lock_object(__func__, &file_systems, fs.id, false);
    if (!object) return;
    mount(object, mount_path, length, priority);
    cog_mutex_unlock(&space.lock);
}

void cog_fs_unmount(cog_fs fs) {
    file_system *object = lock_object(__func__, &file_systems, fs.id, false);
    if (!object) return;
    unmount(object);
    cog_mutex_unlock(&space.lock);
}
