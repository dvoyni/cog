// The disk file systems on the web (api.md, File systems; architecture.md, Files): the read-only disk over HTTP, its
// root relative to the page's URL, and the read-write disk in IndexedDB, a database named after the app holding each
// file as one record keyed by its path under the root. cog.js's disk.js runs each operation, a fetch or a HEAD request,
// or an IndexedDB request, and answers through the exports below once it is done, so no call blocks. Under cog_run it
// starts at the call. Under cog_test_run it is a background job's item, as the native disks' operations are, which
// waits for the answer, so it takes the steps it takes natively.
//
// A missing file answers not found; any other failure fails, logged with the path and why, but the HTTP disk's list,
// which fails at once unlogged, since HTTP cannot list: the file space logs it where no other mount lists the
// directory. A read's bytes are copied into the game's memory and held by its request until the file space releases
// them.

#include "platform/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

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

typedef struct web_disk {
    char *database; // the app's IndexedDB database; NULL for the HTTP disk
    char *root;     // the root without a trailing slash: a URL relative to the page's, or the keys' first names
    cog_mutex lock; // guards the reads held
    held_read *held_reads;
    uint32_t held_count, held_capacity;
} web_disk;

// One operation, handed to cog.js until it answers.
typedef struct disk_task {
    web_disk *disk;
    cog_fs_request request;
    operation operation;
    char *location; // the root and the path joined by a slash: the file's URL relative to the page's, or its key
    cog_bytes data; // a write's, valid until completed
} disk_task;

// cog.js's: runs operation on location, the URL of a file relative to the page's for the HTTP disk, where
// database_length is 0, else the key of a record in the IndexedDB database named by database; a write's data is copied
// at the call. Answers through one of the exports below, given task, once it is done.
[[clang::import_module("cog"), clang::import_name("disk_start")]] void cog_web_disk_start(
    disk_task *task, operation operation, const char *database, size_t database_length, const char *location,
    size_t location_length, const void *data, size_t data_size);

// cog.js's, through JSPI: suspends the game until the operation started last has answered.
[[clang::import_module("cog"), clang::import_name("disk_wait")]] void cog_web_disk_wait(void);

// The operations handed to cog.js and not yet answered, and the writes and removes among them, which the browser
// completes on its own.
static uint32_t operations_in_browser, writes_in_browser;

static bool is_write_or_remove(operation operation) {
    return operation == operation_write || operation == operation_remove;
}

// Whether operations run as background jobs' items.
static bool uses_jobs;

void cog_web_disk_use_jobs(bool use) {
    uses_jobs = use;
}

uint32_t cog_web_disk_operations_in_browser(void) {
    return operations_in_browser;
}

uint32_t cog_web_disk_writes_in_browser(void) {
    return writes_in_browser;
}

// root and path joined by a slash, or either alone where the other is empty, without a trailing slash, from core_api->alloc.
static char *join(const char *root, const char *path) {
    size_t root_length = strlen(root), path_length = strlen(path);
    while (path_length > 0 && path[path_length - 1] == '/') path_length--;
    char *joined = core_api->alloc(root_length + 1 + path_length + 1);
    memcpy(joined, root, root_length);
    if (root_length > 0 && path_length > 0) joined[root_length++] = '/';
    memcpy(joined + root_length, path, path_length);
    joined[root_length + path_length] = '\0';
    return joined;
}

// Frees task, which cog.js has answered.
static void free_task(disk_task *task) {
    operations_in_browser--;
    if (is_write_or_remove(task->operation)) writes_in_browser--;
    core_api->free(task->location);
    core_api->free(task);
}

// Ends task: its request completed with result and nothing more, and task freed.
static void end_task(disk_task *task, cog_fs_result result) {
    switch (task->operation) {
    case operation_read: platform_fs_complete_read(task->request, result, (cog_bytes){}); break;
    case operation_stat: platform_fs_complete_stat(task->request, result, (cog_fs_entry){}); break;
    case operation_list: platform_fs_complete_list(task->request, result, nullptr, 0); break;
    case operation_write:
    case operation_remove: platform_fs_complete(task->request, result); break;
    }
    free_task(task);
}

// ---- cog.js's answers

// Memory for what cog.js hands over: a read's bytes, a list's entries or why an operation failed.
[[clang::export_name("cog_web_disk_alloc")]] void *cog_web_disk_alloc(size_t size) {
    return core_api->alloc(size);
}

// A read done: its bytes, from cog_web_disk_alloc, held until released; NULL when empty.
[[clang::export_name("cog_web_disk_read")]] void cog_web_disk_read(disk_task *task, void *bytes, size_t size) {
    web_disk *disk = task->disk;
    core_api->mutex_lock(&disk->lock);
    if (disk->held_count == disk->held_capacity) {
        disk->held_capacity = disk->held_capacity ? disk->held_capacity * 2 : 16;
        disk->held_reads = core_api->realloc(disk->held_reads, disk->held_capacity * sizeof *disk->held_reads);
    }
    disk->held_reads[disk->held_count++] = (held_read){task->request.id, bytes};
    core_api->mutex_unlock(&disk->lock);
    platform_fs_complete_read(task->request, COG_FS_OK, (cog_bytes){bytes, size});
    free_task(task);
}

// A stat done. The size is a double, since a file's may pass 32 bits.
[[clang::export_name("cog_web_disk_stat")]] void cog_web_disk_stat(disk_task *task, bool is_directory, double size) {
    cog_fs_entry info = {.is_directory = is_directory, .size = (uint64_t)size};
    platform_fs_complete_stat(task->request, COG_FS_OK, info);
    free_task(task);
}

// A list done: count entries at entries, from cog_web_disk_alloc, one after another, each a byte that is 1 for a
// directory, its size as 8 bytes little-endian, then its name in UTF-8 and a zero byte.
[[clang::export_name("cog_web_disk_list")]] void cog_web_disk_list(disk_task *task, uint8_t *entries, uint32_t count) {
    cog_fs_entry *listed = core_api->alloc(count * sizeof *listed);
    const uint8_t *at = entries;
    for (uint32_t i = 0; i < count; i++) {
        uint64_t size;
        memcpy(&size, at + 1, sizeof size);
        listed[i] = (cog_fs_entry){(const char *)at + 9, at[0] == 1, size};
        at += 9 + strlen((const char *)at + 9) + 1;
    }
    platform_fs_complete_list(task->request, COG_FS_OK, listed, count);
    core_api->free(listed);
    core_api->free(entries);
    free_task(task);
}

// A write or remove done, or any operation finding nothing: found is false for not found.
[[clang::export_name("cog_web_disk_done")]] void cog_web_disk_done(disk_task *task, bool found) {
    end_task(task, found ? COG_FS_OK : COG_FS_NOT_FOUND);
}

// Any operation failed, logged with the path and the reason, length bytes of UTF-8 from cog_web_disk_alloc.
[[clang::export_name("cog_web_disk_fail")]] void cog_web_disk_fail(disk_task *task, char *reason, size_t length) {
    const char *database = task->disk->database;
    core_api->fail_later("\"%s%s%s\": could not %s it: %.*s", database ? database : "", database ? "/" : "", task->location,
                   operation_names[task->operation], (int)length, reason);
    core_api->free(reason);
    end_task(task, COG_FS_ERROR);
}

// ---- the callbacks

// Hands task to cog.js.
static void hand_to_browser(disk_task *task) {
    const char *database = task->disk->database;
    operations_in_browser++;
    if (is_write_or_remove(task->operation)) writes_in_browser++;
    cog_web_disk_start(task, task->operation, database, database ? strlen(database) : 0, task->location,
                       strlen(task->location), task->data.ptr, task->data.size);
}

// A background job's item, a test's: hands the task over and waits for its answer, which frees it, where items may.
static bool run_operation(void *payload, uint32_t) {
    disk_task *task = payload;
    hand_to_browser(task);
    if (cog_web_may_items_wait()) cog_web_disk_wait();
    return true;
}

static void start_operation(void *payload, cog_fs_request request, operation operation, const char *path,
                            cog_bytes data) {
    web_disk *disk = payload;
    disk_task *task = core_api->alloc(sizeof *task);
    *task = (disk_task){disk, request, operation, join(disk->root, path), data};
    if (uses_jobs) core_api->job_release(core_api->job_run(run_operation, task, 1, COG_JOB_BACKGROUND));
    else hand_to_browser(task);
}

static void disk_read(void *payload, cog_fs_request request, const char *path) {
    start_operation(payload, request, operation_read, path, (cog_bytes){});
}

static void disk_stat(void *payload, cog_fs_request request, const char *path) {
    start_operation(payload, request, operation_stat, path, (cog_bytes){});
}

static void disk_list(void *payload, cog_fs_request request, const char *path) {
    web_disk *disk = payload;
    if (!disk->database) platform_fs_complete_list(request, COG_FS_ERROR, nullptr, 0);
    else start_operation(payload, request, operation_list, path, (cog_bytes){});
}

static void disk_write(void *payload, cog_fs_request request, const char *path, cog_bytes data) {
    start_operation(payload, request, operation_write, path, data);
}

static void disk_remove(void *payload, cog_fs_request request, const char *path) {
    start_operation(payload, request, operation_remove, path, (cog_bytes){});
}

static void disk_release(void *payload, cog_fs_request request) {
    web_disk *disk = payload;
    void *bytes = nullptr;
    core_api->mutex_lock(&disk->lock);
    for (uint32_t i = 0; i < disk->held_count; i++) {
        if (disk->held_reads[i].request != request.id) continue;
        bytes = disk->held_reads[i].bytes;
        disk->held_reads[i] = disk->held_reads[--disk->held_count];
        break;
    }
    core_api->mutex_unlock(&disk->lock);
    core_api->free(bytes);
}

// The file space calls it once every read's bytes are released, so none is held.
static void disk_destroy(void *payload) {
    web_disk *disk = payload;
    core_api->free(disk->held_reads);
    core_api->free(disk->database);
    core_api->free(disk->root);
    core_api->free(disk);
}

static const cog_fs_writer disk_writer = {
    {disk_read, disk_stat, disk_list, disk_release, disk_destroy},
    disk_write,
    disk_remove,
};

// ---- creating

// A disk over root, in the IndexedDB database named database, or over HTTP for NULL.
static web_disk *make_disk(const char *database, const char *root) {
    web_disk *disk = core_api->alloc_zero(sizeof *disk);
    disk->database = database ? join("", database) : nullptr;
    disk->root = join("", root);
    return disk;
}

// Whether name, given as what, may be one: never NULL, nor starting with "/", nor holding ".."; an app name also never
// empty nor holding "/". Fails call with the reason if not.
static bool check_name(const char *call, const char *what, const char *name, bool app) {
    const char *wrong = !name                      ? "is NULL"
                        : app && !*name            ? "is empty"
                        : name[0] == '/'           ? "may not start with \"/\""
                        : strstr(name, "..")       ? "may not contain \"..\""
                        : app && strchr(name, '/') ? "may not contain \"/\""
                                                   : nullptr;
    if (!wrong) return true;
    if (name) core_api->fail_at_call(call, "\"%s\": the %s %s", name, what, wrong);
    else core_api->fail_at_call(call, "the %s %s", what, wrong);
    return false;
}

cog_fs platform_fs_create_disk(const char *root) {
    if (!check_name("fs_api->create_disk", "root", root, false)) return (cog_fs){};
    return platform_fs_create(&disk_writer.reader, make_disk(nullptr, root));
}

cog_fs cog_fs_create_registered(void) {
    return (cog_fs){};
}

cog_fs_rw platform_fs_rw_create_disk(const char *app_name, const char *root) {
    if (!app_name) app_name = "cog-engine";
    if (!check_name("fs_api->rw_create_disk", "app name", app_name, true) ||
        !check_name("fs_api->rw_create_disk", "root", root, false))
        return (cog_fs_rw){};
    return platform_fs_rw_create(&disk_writer, make_disk(app_name, root));
}
