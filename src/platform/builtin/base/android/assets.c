// The read-only disk over an Android app's assets, where cogtool bundle android puts the game's files (api.md, File
// systems; architecture.md, Files: Disk roots and Rules).
//
// Reads go through the application context's AAssetManager, which serves any thread: a read hands over the asset's
// buffer with no copy, keeping the asset open until the file space releases the read. The NDK lists files only, never
// folders, so stats and lists come from a folder index of the APK's zip directory instead, made on the first operation
// of any assets disk, as the Go engine read it, and kept for the process; its sizes are the files' exact ones.
//
// As on the other disks, each operation is a background job item, so no call blocks; a missing name answers not
// found, and any other error fails, logged with the path and the reason.

#include "platform/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <android/asset_manager.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

// ---- the folder index

struct cog_android_asset_index {
    cog_fs_entry *entries; // every file and folder, sorted by path, each one's name its whole path under assets/
    uint32_t count;
    char *paths; // the names' bytes
};

static uint16_t read16(const uint8_t *bytes) {
    return (uint16_t)(bytes[0] | bytes[1] << 8);
}

static uint32_t read32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

// The zip format's records: the end of the central directory, which a comment of up to 65535 bytes may follow, and
// each entry of the central directory, a header then its name, extra field and comment.
constexpr uint32_t end_record_signature = 0x06054b50;
constexpr size_t end_record_size = 22;
constexpr uint32_t entry_signature = 0x02014b50;
constexpr size_t entry_header_size = 46;

// The zip's end of central directory record, the last one: NULL where there is none.
static const uint8_t *find_end_record(const uint8_t *zip, size_t size) {
    if (size < end_record_size) return nullptr;
    size_t last = size - end_record_size;
    size_t lowest = last > 65535 ? last - 65535 : 0;
    for (size_t at = last + 1; at-- > lowest;)
        if (read32(zip + at) == end_record_signature && at + end_record_size + read16(zip + at + 20) <= size)
            return zip + at;
    return nullptr;
}

// A walk through the central directory's entries.
typedef struct directory_walk {
    const uint8_t *at, *end;
    uint32_t entries_left;
} directory_walk;

// The walk's next entry's name, its length and its file's size; false at the directory's end, or at an entry cut short
// or broken, which leaves entries_left above 0.
static bool next_entry(directory_walk *walk, const char **name, size_t *length, uint64_t *size) {
    size_t left = (size_t)(walk->end - walk->at);
    if (walk->entries_left == 0 || left < entry_header_size || read32(walk->at) != entry_signature) return false;
    size_t name_length = read16(walk->at + 28);
    size_t whole = entry_header_size + name_length + read16(walk->at + 30) + read16(walk->at + 32);
    if (left < whole) return false;
    *name = (const char *)walk->at + entry_header_size;
    *length = name_length;
    *size = read32(walk->at + 24);
    walk->at += whole;
    walk->entries_left--;
    return true;
}

// The path under assets/ of the entry name, length bytes long, into *path and *path_length, where the index takes
// it: a file's, neither empty nor absolute, holding no ".." and no empty name.
static bool asset_path(const char *name, size_t length, const char **path, size_t *path_length) {
    static const char folder[] = "assets/";
    constexpr size_t folder_length = sizeof folder - 1;
    if (length <= folder_length || memcmp(name, folder, folder_length) != 0) return false;
    const char *under = name + folder_length;
    size_t under_length = length - folder_length;
    if (under[0] == '/' || under[under_length - 1] == '/' || memchr(under, '\0', under_length)) return false;
    for (size_t i = 0; i + 1 < under_length; i++)
        if ((under[i] == '/' && under[i + 1] == '/') || (under[i] == '.' && under[i + 1] == '.')) return false;
    *path = under;
    *path_length = under_length;
    return true;
}

// An entry while the index is made, with the order of the zip entry that gave it, so that the first of a path wins.
typedef struct ordered_entry {
    cog_fs_entry entry;
    uint32_t order;
} ordered_entry;

static int compare_ordered(const void *first, const void *second) {
    const ordered_entry *one = first, *other = second;
    int by_path = strcmp(one->entry.name, other->entry.name);
    return by_path ? by_path : (one->order > other->order) - (one->order < other->order);
}

cog_android_asset_index *cog_android_asset_index_make(const void *zip, size_t size,
                                                      char reason[cog_disk_reason_size]) {
    const uint8_t *end_record = find_end_record(zip, size);
    if (!end_record) {
        snprintf(reason, cog_disk_reason_size, "it holds no zip directory");
        return nullptr;
    }
    size_t directory_size = read32(end_record + 12), directory_offset = read32(end_record + 16);
    if (directory_offset > size || size - directory_offset < directory_size) {
        snprintf(reason, cog_disk_reason_size, "its zip directory runs past its end");
        return nullptr;
    }
    const uint8_t *directory = (const uint8_t *)zip + directory_offset;
    const directory_walk start = {directory, directory + directory_size, read16(end_record + 10)};

    // The first walk counts the entries and their names' bytes, each file's folders included; the second fills them.
    size_t entry_count = 0, path_bytes = 0;
    directory_walk walk = start;
    const char *name, *path;
    size_t length, path_length;
    uint64_t file_size;
    while (next_entry(&walk, &name, &length, &file_size)) {
        if (!asset_path(name, length, &path, &path_length)) continue;
        entry_count++;
        path_bytes += path_length + 1;
        for (size_t i = 0; i < path_length; i++) {
            if (path[i] != '/') continue;
            entry_count++;
            path_bytes += i + 1;
        }
    }
    if (walk.entries_left > 0) {
        snprintf(reason, cog_disk_reason_size, "its zip directory is broken");
        return nullptr;
    }
    if (entry_count > UINT32_MAX) {
        snprintf(reason, cog_disk_reason_size, "it holds more assets than an index takes");
        return nullptr;
    }

    cog_android_asset_index *index = core_api->alloc_zero(sizeof *index);
    index->paths = core_api->alloc(path_bytes);
    ordered_entry *ordered = core_api->alloc(entry_count * sizeof *ordered);
    char *next_path = index->paths;
    uint32_t count = 0, order = 0;
    walk = start;
    while (next_entry(&walk, &name, &length, &file_size)) {
        if (!asset_path(name, length, &path, &path_length)) continue;
        for (size_t i = 0; i <= path_length; i++) {
            if (i < path_length && path[i] != '/') continue;
            // The folder path's first i bytes name, or the file itself at its end.
            memcpy(next_path, path, i);
            next_path[i] = '\0';
            bool file = i == path_length;
            ordered[count++] = (ordered_entry){{next_path, !file, file ? file_size : 0}, order};
            next_path += i + 1;
        }
        order++;
    }
    qsort(ordered, count, sizeof *ordered, compare_ordered);
    index->entries = core_api->alloc(count * sizeof *index->entries);
    for (uint32_t i = 0; i < count; i++)
        if (i == 0 || strcmp(ordered[i].entry.name, ordered[i - 1].entry.name) != 0)
            index->entries[index->count++] = ordered[i].entry;
    core_api->free(ordered);
    return index;
}

void cog_android_asset_index_free(cog_android_asset_index *index) {
    if (!index) return;
    core_api->free(index->entries);
    core_api->free(index->paths);
    core_api->free(index);
}

// The first of the index's entries whose path sorts at or after key's first length bytes.
static uint32_t first_at_or_after(const cog_android_asset_index *index, const char *key, size_t length) {
    uint32_t low = 0, high = index->count;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        const char *path = index->entries[middle].name;
        int by_path = strncmp(path, key, length);
        if (by_path < 0) low = middle + 1;
        else high = middle;
    }
    return low;
}

cog_fs_result cog_android_asset_index_stat(const cog_android_asset_index *index, const char *path,
                                           cog_fs_entry *info) {
    if (!*path) {
        *info = (cog_fs_entry){.is_directory = true};
        return COG_FS_OK;
    }
    size_t length = strlen(path);
    uint32_t at = first_at_or_after(index, path, length + 1);
    if (at == index->count || strcmp(index->entries[at].name, path) != 0) return COG_FS_NOT_FOUND;
    *info = index->entries[at];
    info->name = nullptr;
    return COG_FS_OK;
}

cog_fs_result cog_android_asset_index_list(const cog_android_asset_index *index, const char *path,
                                           cog_fs_entry **entries, uint32_t *count) {
    cog_fs_entry info;
    if (cog_android_asset_index_stat(index, path, &info) != COG_FS_OK || !info.is_directory) return COG_FS_NOT_FOUND;
    // The folder's entries are among the paths starting with its own, which sort together: those that go on with a "/"
    // and hold no other past it. The root's are those that hold none.
    size_t length = strlen(path), name_start = length ? length + 1 : 0;
    uint32_t first = first_at_or_after(index, path, length), last = first;
    while (last < index->count && strncmp(index->entries[last].name, path, length) == 0) last++;
    *count = 0;
    *entries = core_api->alloc((last - first) * sizeof **entries);
    for (uint32_t i = first; i < last; i++) {
        const char *whole = index->entries[i].name;
        if ((length && whole[length] != '/') || strchr(whole + name_start, '/')) continue;
        (*entries)[*count] = index->entries[i];
        (*entries)[(*count)++].name = whole + name_start;
    }
    return COG_FS_OK;
}

// ---- the index the assets' disks share

// Made on the first operation of any assets disk, or why it could not be, once, and kept for the process.
static cog_mutex shared_index_lock;
static bool shared_index_tried;
static cog_android_asset_index *shared_index;
static char shared_index_problem[cog_disk_reason_size];

// The index of the APK's assets, its zip directory read through a mapping of the APK: NULL where it could not be
// made, with why in reason.
static cog_android_asset_index *make_shared_index(char reason[cog_disk_reason_size]) {
    const char *apk = cog_android_apk_path();
    if (!cog_android_asset_manager() || !apk) {
        snprintf(reason, cog_disk_reason_size, "the activity gave no asset manager or APK path");
        return nullptr;
    }
    int fd = open(apk, O_RDONLY | O_CLOEXEC);
    struct stat info;
    void *mapped = MAP_FAILED;
    if (fd >= 0 && fstat(fd, &info) == 0 && info.st_size > 0)
        mapped = mmap(nullptr, (size_t)info.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    int error = mapped == MAP_FAILED ? errno : 0;
    if (fd >= 0) close(fd);
    if (mapped == MAP_FAILED) {
        snprintf(reason, cog_disk_reason_size, "%s could not be read: %s", apk, strerror(error ? error : EINVAL));
        return nullptr;
    }
    char why[cog_disk_reason_size];
    cog_android_asset_index *index = cog_android_asset_index_make(mapped, (size_t)info.st_size, why);
    munmap(mapped, (size_t)info.st_size);
    if (!index) snprintf(reason, cog_disk_reason_size, "%s: %s", apk, why);
    return index;
}

// The shared index, made on the first call; NULL where it could not be, with why in shared_index_problem.
static const cog_android_asset_index *get_shared_index(void) {
    core_api->mutex_lock(&shared_index_lock);
    if (!shared_index_tried) {
        shared_index = make_shared_index(shared_index_problem);
        shared_index_tried = true;
    }
    core_api->mutex_unlock(&shared_index_lock);
    return shared_index;
}

// ---- the disk

typedef enum operation { operation_read, operation_stat, operation_list } operation;

static const char *const operation_names[] = {
    [operation_read] = "read",
    [operation_stat] = "stat",
    [operation_list] = "list",
};

// A read's asset, held open until the file space releases it.
typedef struct held_asset {
    uint64_t request;
    AAsset *asset;
} held_asset;

typedef struct assets_disk {
    char *root;     // under assets/, without a trailing slash
    cog_mutex lock; // guards the assets held
    held_asset *held;
    uint32_t held_count, held_capacity;
} assets_disk;

// One operation, run as a background job item.
typedef struct task {
    assets_disk *disk;
    cog_fs_request request;
    operation operation;
    const char *path; // valid until completed
} task;

// folder and name joined by a slash, or either alone where the other is empty, without a trailing slash, from
// core_api->alloc.
static char *join(const char *folder, const char *name) {
    size_t f = strlen(folder), n = strlen(name);
    while (f > 0 && folder[f - 1] == '/') f--;
    while (n > 0 && name[n - 1] == '/') n--;
    char *joined = core_api->alloc(f + 1 + n + 1);
    memcpy(joined, folder, f);
    if (f > 0 && n > 0) joined[f++] = '/';
    memcpy(joined + f, name, n);
    joined[f + n] = '\0';
    return joined;
}

// Completes request, operation's, with result and nothing more.
static void complete(cog_fs_request request, operation operation, cog_fs_result result) {
    switch (operation) {
    case operation_read: platform_fs_complete_read(request, result, (cog_bytes){}); break;
    case operation_stat: platform_fs_complete_stat(request, result, (cog_fs_entry){}); break;
    case operation_list: platform_fs_complete_list(request, result, nullptr, 0); break;
    }
}

// Fails request, operation's on full, logged with the path and the reason.
static void fail(cog_fs_request request, operation operation, const char *full, const char *reason) {
    core_api->fail_later("\"assets/%s\": could not %s it: %s", full, operation_names[operation], reason);
    complete(request, operation, COG_FS_ERROR);
}

static void read_asset(assets_disk *disk, cog_fs_request request, const char *full, cog_fs_entry info) {
    if (info.is_directory) {
        fail(request, operation_read, full, "it is a folder");
        return;
    }
    if (info.size == 0) {
        platform_fs_complete_read(request, COG_FS_OK, (cog_bytes){});
        return;
    }
    AAsset *asset = AAssetManager_open(cog_android_asset_manager(), full, AASSET_MODE_BUFFER);
    const void *buffer = asset ? AAsset_getBuffer(asset) : nullptr;
    if (!buffer) {
        if (asset) AAsset_close(asset);
        fail(request, operation_read, full, "the asset manager could not open it");
        return;
    }
    core_api->mutex_lock(&disk->lock);
    if (disk->held_count == disk->held_capacity) {
        disk->held_capacity = disk->held_capacity ? disk->held_capacity * 2 : 16;
        disk->held = core_api->realloc(disk->held, disk->held_capacity * sizeof *disk->held);
    }
    disk->held[disk->held_count++] = (held_asset){request.id, asset};
    core_api->mutex_unlock(&disk->lock);
    platform_fs_complete_read(request, COG_FS_OK, (cog_bytes){buffer, (size_t)AAsset_getLength64(asset)});
}

static void list_folder(cog_fs_request request, const cog_android_asset_index *index, const char *full) {
    cog_fs_entry *entries = nullptr;
    uint32_t count = 0;
    cog_fs_result result = cog_android_asset_index_list(index, full, &entries, &count);
    platform_fs_complete_list(request, result, entries, count);
    core_api->free(entries);
}

static bool run(void *payload, uint32_t) {
    task t = *(task *)payload;
    core_api->free(payload);
    char *full = join(t.disk->root, t.path);
    const cog_android_asset_index *index = get_shared_index();
    cog_fs_entry info;
    if (!index) fail(t.request, t.operation, full, shared_index_problem);
    else if (t.operation == operation_list) list_folder(t.request, index, full);
    else if (cog_android_asset_index_stat(index, full, &info) != COG_FS_OK)
        complete(t.request, t.operation, COG_FS_NOT_FOUND);
    else if (t.operation == operation_stat) platform_fs_complete_stat(t.request, COG_FS_OK, info);
    else read_asset(t.disk, t.request, full, info);
    core_api->free(full);
    return true;
}

// ---- the callbacks

// Starts operation as a background job, released at once: nothing asks about it.
static void start(void *payload, cog_fs_request request, operation operation, const char *path) {
    task *t = core_api->alloc(sizeof *t);
    *t = (task){payload, request, operation, path};
    core_api->job_release(core_api->job_run(run, t, 1, COG_JOB_BACKGROUND));
}

static void assets_read(void *payload, cog_fs_request request, const char *path) {
    start(payload, request, operation_read, path);
}

static void assets_stat(void *payload, cog_fs_request request, const char *path) {
    start(payload, request, operation_stat, path);
}

static void assets_list(void *payload, cog_fs_request request, const char *path) {
    start(payload, request, operation_list, path);
}

static void assets_release(void *payload, cog_fs_request request) {
    assets_disk *disk = payload;
    AAsset *asset = nullptr;
    core_api->mutex_lock(&disk->lock);
    for (uint32_t i = 0; i < disk->held_count; i++) {
        if (disk->held[i].request != request.id) continue;
        asset = disk->held[i].asset;
        disk->held[i] = disk->held[--disk->held_count];
        break;
    }
    core_api->mutex_unlock(&disk->lock);
    if (asset) AAsset_close(asset);
}

// The file space calls it once every read is released, so no asset is held.
static void assets_destroy(void *payload) {
    assets_disk *disk = payload;
    core_api->free(disk->held);
    core_api->free(disk->root);
    core_api->free(disk);
}

static const cog_fs_reader assets_reader = {assets_read, assets_stat, assets_list, assets_release, assets_destroy};

cog_fs cog_android_assets_create(const char *root) {
    assets_disk *disk = core_api->alloc_zero(sizeof *disk);
    disk->root = join(root, "");
    return platform_fs_create(&assets_reader, disk);
}
