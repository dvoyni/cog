// The disk file systems on Windows, Linux, macOS, iOS and Android: a folder read and written through each system's
// calls (base.h's Disks), each operation a background job item, so no call blocks (api.md, File systems;
// architecture.md, Files). Each system gives its folders and its calls. An Android app's files ship in its APK's
// assets, which are no folder, so its read-only disk is base/android/assets.c's.
//
// A missing name answers not found; any other error of the system fails, logged with the path and the system's
// reason. Each name the game gave must match the one on disk exactly, or the path answers not found: Linux's disks
// see to it, and the names on Apple's and Windows', which ignore case by default, are checked (cog_disk_same_case).
//
// The registered folders' res, the files the game and its plugins carry (architecture.md, Files a plugin carries), are
// a disk too, whose operations look each path up in every folder.
//
// A read's bytes are held by its request until the file space releases them. A write goes to a hidden file beside its
// target, renamed over it once written, so a save is never left half written.

#include "platform/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <stdio.h>
#include <string.h>

typedef enum operation { operation_read, operation_stat, operation_list, operation_write, operation_remove } operation;

static const char *const operation_names[] = {
    [operation_read] = "read",    [operation_stat] = "stat",     [operation_list] = "list",
    [operation_write] = "write", [operation_remove] = "remove",
};

// A read's bytes, held until the file space releases them.
typedef struct held_read {
    uint64_t request;
    void *bytes;
} held_read;

typedef struct disk {
    char *folder;   // the system's folder, then the app's and the root, without a trailing slash; NULL for the
                    // registered folders' disk, which looks them up
    size_t checked; // where in folder the names the game gave start: those the case check covers
    cog_mutex lock; // guards the reads held
    held_read *held;
    uint32_t held_count, held_capacity;
} disk;

// One operation, run as a background job item.
typedef struct task {
    disk *disk;
    cog_fs_request request;
    operation operation;
    const char *path; // valid until completed
    cog_bytes data;   // a write's, valid until completed
} task;

// ---- paths

// folder and name joined by a slash, or folder alone for an empty name, from core_api->alloc.
static char *join(const char *folder, const char *name) {
    size_t f = strlen(folder), n = strlen(name);
    while (n > 0 && name[n - 1] == '/') n--;
    char *joined = core_api->alloc(f + 1 + n + 1);
    memcpy(joined, folder, f);
    if (n > 0) joined[f++] = '/';
    memcpy(joined + f, name, n);
    joined[f + n] = '\0';
    return joined;
}

// ---- running an operation

// Completes request, operation's, with result and nothing more.
static void complete(cog_fs_request request, operation operation, cog_fs_result result) {
    switch (operation) {
    case operation_read: platform_fs_complete_read(request, result, (cog_bytes){}); break;
    case operation_stat: platform_fs_complete_stat(request, result, (cog_fs_entry){}); break;
    case operation_list: platform_fs_complete_list(request, result, nullptr, 0); break;
    case operation_write:
    case operation_remove: platform_fs_complete(request, result); break;
    }
}

// Completes request, operation's on full, as the system's result says: not found for a missing name, but for a write,
// which makes it; failed for any other, logged with the path and the reason.
static void fail(cog_fs_request request, operation operation, const char *full, cog_fs_result result,
                 const char *reason) {
    if (result == COG_FS_NOT_FOUND && operation != operation_write) {
        complete(request, operation, COG_FS_NOT_FOUND);
        return;
    }
    core_api->fail_later("\"%s\": could not %s it: %s", full, operation_names[operation], reason);
    complete(request, operation, COG_FS_ERROR);
}

static void read_file(disk *d, cog_fs_request request, const char *full) {
    void *bytes = nullptr;
    size_t size = 0;
    char reason[cog_disk_reason_size];
    cog_fs_result result = cog_disk_read_file(full, &bytes, &size, reason);
    if (result != COG_FS_OK) {
        fail(request, operation_read, full, result, reason);
        return;
    }
    core_api->mutex_lock(&d->lock);
    if (d->held_count == d->held_capacity) {
        d->held_capacity = d->held_capacity ? d->held_capacity * 2 : 16;
        d->held = core_api->realloc(d->held, d->held_capacity * sizeof *d->held);
    }
    d->held[d->held_count++] = (held_read){request.id, bytes};
    core_api->mutex_unlock(&d->lock);
    platform_fs_complete_read(request, COG_FS_OK, (cog_bytes){bytes, size});
}

static void stat_file(cog_fs_request request, const char *full) {
    cog_fs_entry info = {};
    char reason[cog_disk_reason_size];
    cog_fs_result result = cog_disk_stat_file(full, &info, reason);
    if (result == COG_FS_OK) platform_fs_complete_stat(request, COG_FS_OK, info);
    else fail(request, operation_stat, full, result, reason);
}

static void list_folder(cog_fs_request request, const char *full) {
    cog_fs_entry *entries = nullptr;
    uint32_t count = 0;
    char reason[cog_disk_reason_size];
    cog_fs_result result = cog_disk_list_folder(full, &entries, &count, reason);
    if (result == COG_FS_OK) platform_fs_complete_list(request, COG_FS_OK, entries, count);
    else fail(request, operation_list, full, result, reason);
    core_api->free(entries);
}

// Makes the folders full lies in, those missing. What fails to be made, the write that follows reports.
static void make_folders(char *full) {
    for (char *slash = strchr(full + 1, '/'); slash; slash = strchr(slash + 1, '/')) {
        *slash = '\0';
        cog_disk_make_folder(full);
        *slash = '/';
    }
}

static void write_file(cog_fs_request request, char *full, cog_bytes data) {
    // The hidden file beside it: ".<name>.cog-<process>-<count>".
    static uint32_t writes;
    uint32_t n = __atomic_add_fetch(&writes, 1, __ATOMIC_RELAXED);
    char *slash = strrchr(full, '/');
    size_t folder = slash ? (size_t)(slash - full) + 1 : 0;
    size_t size = strlen(full) + 64;
    char *hidden = core_api->alloc(size);
    snprintf(hidden, size, "%.*s.%s.cog-%lu-%u", (int)folder, full, full + folder, cog_disk_process_id(), n);
    char reason[cog_disk_reason_size];
    cog_fs_result result = cog_disk_write_new_file(hidden, data, reason);
    // Its folders are made on the first write.
    if (result == COG_FS_NOT_FOUND) {
        make_folders(full);
        result = cog_disk_write_new_file(hidden, data, reason);
    }
    if (result == COG_FS_OK) {
        result = cog_disk_rename_file(hidden, full, reason);
        char ignored[cog_disk_reason_size];
        if (result != COG_FS_OK) cog_disk_remove_file(hidden, ignored);
    }
    core_api->free(hidden);
    if (result != COG_FS_OK) fail(request, operation_write, full, result, reason);
    else platform_fs_complete(request, COG_FS_OK);
}

static void remove_file(cog_fs_request request, const char *full) {
    char reason[cog_disk_reason_size];
    cog_fs_result result = cog_disk_remove_file(full, reason);
    if (result == COG_FS_OK) platform_fs_complete(request, COG_FS_OK);
    else fail(request, operation_remove, full, result, reason);
}

// ---- the registered folders

#if defined(_WIN32)
#define SYSTEM "windows"
#elif defined(__ANDROID__)
#define SYSTEM "android"
#elif defined(__linux__)
#define SYSTEM "linux"
#elif TARGET_OS_IOS
#define SYSTEM "ios"
#else
#define SYSTEM "macos"
#endif

#if defined(__aarch64__)
#define CPU "aarch64"
#else
#define CPU "x86_64"
#endif

// The res folders of a registered folder's parts this system takes, as one.
static const char *const registered_parts[] = {"all/res", SYSTEM "/res", SYSTEM "-" CPU "/res"};
constexpr uint32_t registered_part_count = sizeof registered_parts / sizeof *registered_parts;

// path in the index-th part, every folder's in turn, from core_api->alloc; NULL past the last. *checked is
// where the names the case check covers start in it, the folder's own parts' included.
static char *join_registered(uint32_t index, const char *path, size_t *checked) {
    const char *folder = cog_plugin_get_files(index / registered_part_count);
    if (!folder) return nullptr;
    *checked = strlen(folder);
    char *part = join(folder, registered_parts[index % registered_part_count]);
    char *full = join(part, path);
    core_api->free(part);
    return full;
}

// Finds the one part of the registered folders that has t's path, and its file's info: its full path in *found, from
// core_api->alloc. A path that is a file in one part may be in no other, so there it fails, logged naming both.
static cog_fs_result find_registered(const task *t, char **found, cog_fs_entry *info) {
    char *full;
    size_t checked;
    for (uint32_t i = 0; (full = join_registered(i, t->path, &checked)); i++) {
        cog_fs_entry here = {};
        char reason[cog_disk_reason_size];
        cog_fs_result result =
            cog_disk_same_case(full, checked) ? cog_disk_stat_file(full, &here, reason) : COG_FS_NOT_FOUND;
        if (result == COG_FS_OK && !*found) {
            *found = full;
            *info = here;
            continue;
        }
        const char *operation = operation_names[t->operation];
        bool twice = result == COG_FS_OK && !(here.is_directory && info->is_directory);
        if (result == COG_FS_ERROR) core_api->fail_later("\"%s\": could not %s it: %s", full, operation, reason);
        if (twice)
            core_api->fail_later("\"%s\": could not %s it: it is in two places, \"%s\" and \"%s\"", t->path, operation,
                                 *found, full);
        core_api->free(full);
        if (twice || result == COG_FS_ERROR) return COG_FS_ERROR;
    }
    return *found ? COG_FS_OK : COG_FS_NOT_FOUND;
}

// Lists t's path in every part that has it, one after another: the file space merges a name in several. A part that
// fails is logged, and left out where another lists it.
static void list_registered(const task *t) {
    cog_fs_entry *all = nullptr;
    uint32_t all_count = 0;
    cog_fs_result listed = COG_FS_NOT_FOUND;
    char *full;
    size_t checked;
    for (uint32_t i = 0; (full = join_registered(i, t->path, &checked)); i++) {
        cog_fs_entry *entries = nullptr;
        uint32_t count = 0;
        char reason[cog_disk_reason_size];
        cog_fs_result result = cog_disk_same_case(full, checked) ? cog_disk_list_folder(full, &entries, &count, reason)
                                                                 : COG_FS_NOT_FOUND;
        if (result == COG_FS_ERROR) core_api->fail_later("\"%s\": could not list it: %s", full, reason);
        if (result == COG_FS_OK && count > 0) {
            all = core_api->realloc(all, (all_count + count) * sizeof *all);
            memcpy(all + all_count, entries, count * sizeof *all);
            all_count += count;
        }
        if (result == COG_FS_OK || listed == COG_FS_NOT_FOUND) listed = result;
        core_api->free(entries);
        core_api->free(full);
    }
    platform_fs_complete_list(t->request, listed, all, listed == COG_FS_OK ? all_count : 0);
    core_api->free(all);
}

static void run_registered(const task *t) {
    const char *problem = cog_disk_path_problem(t->path);
    if (problem) {
        core_api->fail_later("\"%s\": could not %s it: the path %s", t->path, operation_names[t->operation], problem);
        complete(t->request, t->operation, COG_FS_ERROR);
        return;
    }
    if (t->operation == operation_list) {
        list_registered(t);
        return;
    }
    char *found = nullptr;
    cog_fs_entry info = {};
    cog_fs_result result = find_registered(t, &found, &info);
    if (result != COG_FS_OK) complete(t->request, t->operation, result);
    else if (t->operation == operation_read) read_file(t->disk, t->request, found);
    else platform_fs_complete_stat(t->request, COG_FS_OK, info);
    core_api->free(found);
}

// ---- the callbacks

static bool run(void *payload, uint32_t) {
    task t = *(task *)payload;
    core_api->free(payload);
    if (!t.disk->folder) {
        run_registered(&t);
        return true;
    }
    char *full = join(t.disk->folder, t.path);
    // A name the system would read as a separator or a drive could lead out of the folder, so nothing is looked up.
    const char *problem = cog_disk_path_problem(t.path);
    if (problem) {
        core_api->fail_later("\"%s\": could not %s it: the path %s", full, operation_names[t.operation], problem);
        complete(t.request, t.operation, COG_FS_ERROR);
    } else if (!cog_disk_same_case(full, t.disk->checked)) {
        // A write would land on the name that differs, so it fails instead.
        bool write = t.operation == operation_write;
        if (write) core_api->fail_later("\"%s\": could not write it: a name in it differs in case from the disk's", full);
        complete(t.request, t.operation, write ? COG_FS_ERROR : COG_FS_NOT_FOUND);
    } else {
        switch (t.operation) {
        case operation_read: read_file(t.disk, t.request, full); break;
        case operation_stat: stat_file(t.request, full); break;
        case operation_list: list_folder(t.request, full); break;
        case operation_write: write_file(t.request, full, t.data); break;
        case operation_remove: remove_file(t.request, full); break;
        }
    }
    core_api->free(full);
    return true;
}

// Starts operation as a background job, released at once: nothing asks about it.
static void start(void *payload, cog_fs_request request, operation operation, const char *path, cog_bytes data) {
    // With no folder registered there is nothing to look in, so a missing file costs no job.
    if (!((disk *)payload)->folder && !cog_plugin_get_files(0)) {
        complete(request, operation, COG_FS_NOT_FOUND);
        return;
    }
    task *t = core_api->alloc(sizeof *t);
    *t = (task){payload, request, operation, path, data};
    core_api->job_release(core_api->job_run(run, t, 1, COG_JOB_BACKGROUND));
}

static void disk_read(void *payload, cog_fs_request request, const char *path) {
    start(payload, request, operation_read, path, (cog_bytes){});
}

static void disk_stat(void *payload, cog_fs_request request, const char *path) {
    start(payload, request, operation_stat, path, (cog_bytes){});
}

static void disk_list(void *payload, cog_fs_request request, const char *path) {
    start(payload, request, operation_list, path, (cog_bytes){});
}

static void disk_write(void *payload, cog_fs_request request, const char *path, cog_bytes data) {
    start(payload, request, operation_write, path, data);
}

static void disk_remove(void *payload, cog_fs_request request, const char *path) {
    start(payload, request, operation_remove, path, (cog_bytes){});
}

static void disk_release(void *payload, cog_fs_request request) {
    disk *d = payload;
    void *bytes = nullptr;
    core_api->mutex_lock(&d->lock);
    for (uint32_t i = 0; i < d->held_count; i++) {
        if (d->held[i].request != request.id) continue;
        bytes = d->held[i].bytes;
        d->held[i] = d->held[--d->held_count];
        break;
    }
    core_api->mutex_unlock(&d->lock);
    core_api->free(bytes);
}

// The file space calls it once every read's bytes are released, so none is held.
static void disk_destroy(void *payload) {
    disk *d = payload;
    core_api->free(d->held);
    core_api->free(d->folder);
    core_api->free(d);
}

static const cog_fs_writer disk_writer = {
    {disk_read, disk_stat, disk_list, disk_release, disk_destroy},
    disk_write,
    disk_remove,
};

// ---- creating

// Whether name, given as what, may be one: never NULL, nor starting with "/", nor holding "..", nor what the system
// refuses; an app name also never empty nor holding "/". Fails call with the reason if not.
static bool name_ok(const char *call, const char *what, const char *name, bool app) {
    const char *wrong = !name                      ? "is NULL"
                        : app && !*name            ? "is empty"
                        : name[0] == '/'           ? "may not start with \"/\""
                        : strstr(name, "..")       ? "may not contain \"..\""
                        : app && strchr(name, '/') ? "may not contain \"/\""
                                                   : cog_disk_path_problem(name);
    if (!wrong) return true;
    if (name) core_api->fail_at_call(call, "\"%s\": the %s %s", name, what, wrong);
    else core_api->fail_at_call(call, "the %s %s", what, wrong);
    return false;
}

// A disk over base, a system's folder from core_api->alloc, which it takes, then app's folder unless NULL, then root.
static disk *new_disk(char *base, const char *app, const char *root) {
    disk *d = core_api->alloc_zero(sizeof *d);
    d->checked = strlen(base);
    if (app) {
        char *in_app = join(base, app);
        core_api->free(base);
        base = in_app;
    }
    d->folder = join(base, root);
    core_api->free(base);
    return d;
}

cog_fs platform_fs_create_disk(const char *root) {
    if (!name_ok("fs_api->create_disk", "root", root, false)) return (cog_fs){};
#if defined(__ANDROID__)
    if (cog_android_has_app_files()) return cog_android_assets_create(root);
#endif
    char *base = cog_disk_files_folder("fs_api->create_disk");
    if (!base) return (cog_fs){};
    disk *d = new_disk(base, nullptr, root);
    return platform_fs_create(&disk_writer.reader, d);
}

cog_fs cog_fs_create_registered(void) {
    return platform_fs_create(&disk_writer.reader, core_api->alloc_zero(sizeof(disk)));
}

cog_fs_rw platform_fs_rw_create_disk(const char *app_name, const char *root) {
    if (!app_name) app_name = "cog-engine";
    if (!name_ok("fs_api->rw_create_disk", "app name", app_name, true) ||
        !name_ok("fs_api->rw_create_disk", "root", root, false))
        return (cog_fs_rw){};
    char *base = cog_disk_user_folder("fs_api->rw_create_disk");
    if (!base) return (cog_fs_rw){};
    disk *d = new_disk(base, app_name, root);
    return platform_fs_rw_create(&disk_writer, d);
}
