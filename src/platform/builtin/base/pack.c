// Packs: the format's reader, memory packs, and pack file systems that read their pack on first use (api.md, File
// systems; architecture.md, Files: Pack files).
//
// Both are read-only file systems of pack callbacks. A memory pack reads its table of contents at its creation; a pack
// file system finds its pack through the file space on its first operation, past every pack file system. One on a
// native disk has its table alone read, by its path there, and each of its files read by a background job item of its
// own, which opens the pack for it; any other is read whole, and that read kept open as its bytes. Until the pack has
// loaded its operations wait in a queue, which the load's end answers; from then on the table is fixed and every
// operation is answered from it without the lock, at once but for a read from the disk. A pack that fails to load logs
// why once and fails every operation. The pack's own lock guards its queue and the start of its load, and is never held
// while calling into the file space.

#include "platform/builtin/base/base.h"
#include "platform/builtin/base/pack_format.h"
#include "cog.h"
#include "core/api.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- the format

// Orders a and b, of an and bn bytes, by their bytes, a prefix first.
static int compare(const char *a, size_t an, const char *b, size_t bn) {
    int order = memcmp(a, b, an < bn ? an : bn);
    return order ? order : (an > bn) - (an < bn);
}

static int by_path(const void *a, const void *b) {
    const cog_pack_file *x = a, *y = b;
    return compare(x->path, x->path_length, y->path, y->path_length);
}

// Where a file sorts against those under the directory dir, of length bytes: before them (-1), among them (0) or
// after them (1). Every file is under the root, "".
static int side(const cog_pack_file *f, const char *dir, size_t length) {
    if (length == 0) return 0;
    int order = memcmp(f->path, dir, f->path_length < length ? f->path_length : length);
    if (order) return order < 0 ? -1 : 1;
    if (f->path_length <= length) return -1;
    unsigned char next = (unsigned char)f->path[length];
    return next < '/' ? -1 : next > '/';
}

// The first of toc's files whose side of dir is past at_most.
static uint32_t past(const cog_pack_toc *toc, const char *dir, size_t length, int at_most) {
    uint32_t low = 0, high = toc->count;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        if (side(&toc->files[middle], dir, length) <= at_most) low = middle + 1;
        else high = middle;
    }
    return low;
}

// The range of toc's files under the directory dir, of length bytes: *first and the end, empty when it has none.
static uint32_t under(const cog_pack_toc *toc, const char *dir, size_t length, uint32_t *first) {
    *first = past(toc, dir, length, -1);
    return past(toc, dir, length, 0);
}

bool cog_pack_read(cog_bytes start, uint64_t pack_size, cog_pack_toc *toc, char reason[cog_pack_reason_size]) {
    *toc = (cog_pack_toc){};
    const uint8_t *bytes = start.ptr;
    cog_pack_header header;
    if (!cog_pack_read_header(bytes, bytes ? pack_size : 0, &header, reason)) return false;
    if (start.size - cog_pack_header_size < header.table_size) {
        snprintf(reason, cog_pack_reason_size, "its table is not whole in the %zu bytes read of it", start.size);
        return false;
    }
    uint32_t count = header.file_count;
    cog_pack_toc read = {core_api->alloc(count * sizeof *read.files + 1), count};
    if (!cog_pack_read_files(bytes + cog_pack_header_size, header, pack_size, read.files, reason)) goto malformed;
    qsort(read.files, count, sizeof *read.files, by_path);
    // Twice, or a file and a directory both: the one path a list or a stat would not tell apart.
    for (uint32_t i = 0; i < count; i++) {
        const cog_pack_file *f = &read.files[i];
        uint32_t first;
        const char *problem = i + 1 < count && by_path(f, f + 1) == 0                         ? "appears twice"
                              : under(&read, f->path, f->path_length, &first) > first ? "is a file and a directory"
                                                                                       : nullptr;
        if (problem) {
            snprintf(reason, cog_pack_reason_size, "\"%.*s\" %s", cog_pack_path_shown(f->path_length), f->path,
                     problem);
            goto malformed;
        }
    }
    *toc = read;
    return true;

malformed:
    core_api->free(read.files);
    return false;
}

// ---- memory packs and pack file systems

typedef enum operation { operation_read, operation_stat, operation_list } operation;

typedef enum pack_state { pack_unloaded, pack_loading, pack_loaded, pack_failed } pack_state;

// An operation waiting for its pack to load. The path stays valid until it is completed.
typedef struct waiting {
    cog_fs_request request;
    operation operation;
    const char *path;
} waiting;

typedef struct pack {
    cog_mutex lock;
    volatile uint64_t state; // a pack_state, read without the lock once loaded or failed
    // Once loaded, fixed.
    cog_pack_toc toc;
    const uint8_t *bytes; // the pack's, or of one on a native disk its header and table alone, from core_api->alloc
    // A pack file system's.
    char *path;             // its pack's path, or NULL for a memory pack
    cog_file file;          // its own read, kept open for its data: the pack's bytes or disk_path
    const char *disk_path;  // its pack's full path, once found on a native disk; NULL for one held whole
    cog_disk_stamp stamp;   // that pack's, when its table was read
    bool told_of_a_change;  // that the pack is no longer the one its table was read from, logged once
    waiting *waiting;
    uint32_t waiting_count, waiting_capacity;
} pack;

// ---- a pack on a native disk, read a part at a time: the web's disks give no path to one

#if !defined(__wasm__)

// Reads size bytes of the pack open as file, from its start. False with the reason in reason when it cannot, or has
// fewer.
static bool read_start(cog_disk_file file, void *bytes, size_t size, char reason[cog_pack_reason_size]) {
    size_t got;
    char why[cog_disk_reason_size];
    cog_fs_result result = cog_disk_read_open_file(file, 0, bytes, size, &got, why);
    if (result == COG_FS_OK && got == size) return true;
    snprintf(reason, cog_pack_reason_size, "%s", result == COG_FS_OK ? "it was cut short while it was read" : why);
    return false;
}

// Reads the header and the table of the pack open as file, p's, and nothing more of it. False with the reason in reason
// when it cannot, or the pack is malformed.
static bool read_open_table(pack *p, cog_disk_file file, char reason[cog_pack_reason_size]) {
    uint8_t start[cog_pack_header_size];
    size_t start_size = p->stamp.size < sizeof start ? (size_t)p->stamp.size : sizeof start;
    cog_pack_header header;
    if (!read_start(file, start, start_size, reason) ||
        !cog_pack_read_header(start, p->stamp.size, &header, reason))
        return false;
    size_t size = sizeof start + header.table_size;
    uint8_t *bytes = core_api->alloc(size);
    if (read_start(file, bytes, size, reason) &&
        cog_pack_read((cog_bytes){bytes, size}, p->stamp.size, &p->toc, reason)) {
        p->bytes = bytes;
        return true;
    }
    core_api->free(bytes);
    return false;
}

static bool read_table(pack *p, char reason[cog_pack_reason_size]) {
    cog_disk_file file;
    char why[cog_disk_reason_size];
    if (cog_disk_open_file(p->disk_path, &file, &p->stamp, why) != COG_FS_OK) {
        snprintf(reason, cog_pack_reason_size, "%s", why);
        return false;
    }
    bool ok = read_open_table(p, file, reason);
    cog_disk_close_file(file);
    return ok;
}

// A read of one of a pack's files from the disk, run as a background job item.
typedef struct part_read {
    pack *pack;
    cog_fs_request request;
    const cog_pack_file *file;
} part_read;

// Reads f's bytes into *bytes, from core_api->alloc and NULL when empty. Not found when the pack at p's disk_path is no
// longer the one its table was read from, which tells nothing of another's files.
static cog_fs_result read_file(const pack *p, const cog_pack_file *f, void **bytes, char reason[cog_disk_reason_size]) {
    cog_disk_file file;
    cog_disk_stamp stamp;
    cog_fs_result result = cog_disk_open_file(p->disk_path, &file, &stamp, reason);
    if (result != COG_FS_OK) return result;
    size_t got = 0;
    if (stamp.size != p->stamp.size || stamp.modified != p->stamp.modified) result = COG_FS_NOT_FOUND;
    else {
        *bytes = f->size > 0 ? core_api->alloc(f->size) : nullptr;
        result = cog_disk_read_open_file(file, f->offset, *bytes, f->size, &got, reason);
        if (result == COG_FS_OK && got < f->size) result = COG_FS_NOT_FOUND; // cut short since it was opened
    }
    cog_disk_close_file(file);
    if (result != COG_FS_OK) core_api->free(*bytes);
    return result;
}

static bool run_part_read(void *payload, uint32_t) {
    part_read part = *(part_read *)payload;
    core_api->free(payload);
    pack *p = part.pack;
    const cog_pack_file *f = part.file;
    void *bytes = nullptr;
    char reason[cog_disk_reason_size];
    cog_fs_result result = read_file(p, f, &bytes, reason);
    if (result == COG_FS_OK) {
        cog_fs_complete_read_owned(part.request, (cog_bytes){bytes, f->size});
        return true;
    }
    if (result == COG_FS_ERROR)
        core_api->fail_later("\"%s\": could not read \"%.*s\" from the pack: %s", p->disk_path,
                             cog_pack_path_shown(f->path_length), f->path, reason);
    else if (!__atomic_exchange_n(&p->told_of_a_change, true, __ATOMIC_RELAXED))
        core_api->fail_later("\"%s\": the pack was changed, replaced or removed since its table was read, so nothing "
                             "more is read from it: destroy its file system and create it again", p->path);
    platform_fs_complete_read(part.request, COG_FS_ERROR, (cog_bytes){});
    return true;
}

// Starts a read of f from the disk, its job released at once: nothing asks about it.
static void start_part_read(pack *p, cog_fs_request request, const cog_pack_file *f) {
    part_read *part = core_api->alloc(sizeof *part);
    *part = (part_read){p, request, f};
    core_api->job_release(core_api->job_run(run_part_read, part, 1, COG_JOB_BACKGROUND));
}

#else

static bool read_table(pack *, char[cog_pack_reason_size]) {
    return false;
}

static void start_part_read(pack *, cog_fs_request, const cog_pack_file *) {}

#endif

// ---- answering from the table

// The file at path, or NULL.
static const cog_pack_file *find(const cog_pack_toc *toc, const char *path, size_t length) {
    uint32_t low = 0, high = toc->count;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        const cog_pack_file *f = &toc->files[middle];
        int order = compare(f->path, f->path_length, path, length);
        if (order == 0) return f;
        if (order < 0) low = middle + 1;
        else high = middle;
    }
    return nullptr;
}

static void answer_read(pack *p, cog_fs_request request, const char *path) {
    const cog_pack_file *f = find(&p->toc, path, strlen(path));
    if (!f) platform_fs_complete_read(request, COG_FS_NOT_FOUND, (cog_bytes){});
    else if (p->disk_path) start_part_read(p, request, f);
    else platform_fs_complete_read(request, COG_FS_OK, (cog_bytes){p->bytes + f->offset, f->size});
}

static void answer_stat(const cog_pack_toc *toc, cog_fs_request request, const char *path) {
    const cog_pack_file *f = find(toc, path, strlen(path));
    if (f) {
        platform_fs_complete_stat(request, COG_FS_OK, (cog_fs_entry){.size = f->size});
        return;
    }
    uint32_t first;
    bool directory = path[0] == '\0' || under(toc, path, strlen(path), &first) > first;
    platform_fs_complete_stat(request, directory ? COG_FS_OK : COG_FS_NOT_FOUND,
                         (cog_fs_entry){.is_directory = directory});
}

// Lists a directory's names once each, a file's with its size and a directory's from the files under it: those
// sharing a name are neighbours, sorted by path. The root of a pack, even an empty one, always lists.
static void answer_list(const cog_pack_toc *toc, cog_fs_request request, const char *path) {
    size_t path_length = strlen(path);
    size_t prefix_length = path_length + (path_length > 0); // the path and "/"
    uint32_t first, end = under(toc, path, path_length, &first);
    if (first == end && path[0] != '\0') {
        platform_fs_complete_list(request, COG_FS_NOT_FOUND, nullptr, 0);
        return;
    }
    // Room for every name, each no longer than the rest of its path, and its terminator.
    size_t room = 0;
    for (uint32_t i = first; i < end; i++) room += toc->files[i].path_length - prefix_length + 1;
    cog_fs_entry *entries = core_api->alloc((end - first) * sizeof *entries + 1);
    char *names = core_api->alloc(room + 1), *next = names;
    uint32_t count = 0;
    size_t last_length = 0;
    for (uint32_t i = first; i < end; i++) {
        const cog_pack_file *f = &toc->files[i];
        const char *rest = f->path + prefix_length;
        size_t rest_length = f->path_length - prefix_length;
        const char *slash = memchr(rest, '/', rest_length);
        size_t length = slash ? (size_t)(slash - rest) : rest_length;
        if (count > 0 && last_length == length && memcmp(entries[count - 1].name, rest, length) == 0) continue;
        last_length = length;
        memcpy(next, rest, length);
        next[length] = '\0';
        entries[count++] = (cog_fs_entry){next, slash != nullptr, slash ? 0 : f->size};
        next += length + 1;
    }
    platform_fs_complete_list(request, COG_FS_OK, entries, count);
    core_api->free(names);
    core_api->free(entries);
}

static void answer(pack *p, cog_fs_request request, operation operation, const char *path) {
    if (operation == operation_read) answer_read(p, request, path);
    else if (operation == operation_stat) answer_stat(&p->toc, request, path);
    else answer_list(&p->toc, request, path);
}

static void fail(cog_fs_request request, operation operation) {
    if (operation == operation_read) platform_fs_complete_read(request, COG_FS_ERROR, (cog_bytes){});
    else if (operation == operation_stat) platform_fs_complete_stat(request, COG_FS_ERROR, (cog_fs_entry){});
    else platform_fs_complete_list(request, COG_FS_ERROR, nullptr, 0);
}

// ---- loading

// A pack file system's own read of its pack settled: it holds the table, or fails, logging why, then answers the
// operations that waited. Nothing else reads the table until the state says it is loaded.
static void finish_load(void *payload, cog_file file, bool located) {
    pack *p = payload;
    cog_file_state state = platform_fs_poll(file);
    char reason[cog_pack_reason_size];
    bool ok = false;
    if (state != COG_FILE_READY) {
        snprintf(reason, sizeof reason, "%s", state == COG_FILE_NOT_FOUND ? "no mount has it" : "its read failed");
    } else {
        cog_bytes data = platform_fs_get_data(file);
        if (located) p->disk_path = data.ptr;
        else p->bytes = data.ptr;
        ok = located ? read_table(p, reason) : cog_pack_read(data, data.size, &p->toc, reason);
    }
    if (ok) {
        p->file = file;
    } else {
        p->disk_path = nullptr;
        p->bytes = nullptr;
        platform_fs_close(file);
    }
    core_api->mutex_lock(&p->lock);
    core_api->atomic_store(&p->state, ok ? pack_loaded : pack_failed);
    waiting *queue = p->waiting;
    uint32_t count = p->waiting_count;
    p->waiting = nullptr;
    p->waiting_count = p->waiting_capacity = 0;
    core_api->mutex_unlock(&p->lock);

    if (!ok) core_api->fail_later("\"%s\": the pack failed to load: %s", p->path, reason);
    // The last answer may let the file system go, destroying p.
    for (uint32_t i = 0; i < count; i++) {
        if (ok) answer(p, queue[i].request, queue[i].operation, queue[i].path);
        else fail(queue[i].request, queue[i].operation);
    }
    core_api->free(queue);
}

// Answers an operation from the table once the pack has loaded; until then it waits, the first starting the load.
static void ask(pack *p, cog_fs_request request, operation operation, const char *path) {
    pack_state state = (pack_state)core_api->atomic_load(&p->state);
    if (state == pack_loaded || state == pack_failed) {
        if (state == pack_loaded) answer(p, request, operation, path);
        else fail(request, operation);
        return;
    }
    core_api->mutex_lock(&p->lock);
    state = (pack_state)p->state;
    if (state == pack_unloaded || state == pack_loading) {
        if (p->waiting_count == p->waiting_capacity) {
            p->waiting_capacity = p->waiting_capacity ? p->waiting_capacity * 2 : 8;
            p->waiting = core_api->realloc(p->waiting, p->waiting_capacity * sizeof *p->waiting);
        }
        p->waiting[p->waiting_count++] = (waiting){request, operation, path};
        core_api->atomic_store(&p->state, pack_loading);
    }
    core_api->mutex_unlock(&p->lock);
    if (state == pack_unloaded) cog_file_read_pack(p->path, finish_load, p);
    else if (state == pack_loaded) answer(p, request, operation, path);
    else if (state == pack_failed) fail(request, operation);
}

static void pack_read(void *payload, cog_fs_request request, const char *path) {
    ask(payload, request, operation_read, path);
}

static void pack_stat(void *payload, cog_fs_request request, const char *path) {
    ask(payload, request, operation_stat, path);
}

static void pack_list(void *payload, cog_fs_request request, const char *path) {
    ask(payload, request, operation_list, path);
}

// Called once no request is pending and every read's data is released: the pack's bytes can go.
static void pack_destroy(void *payload) {
    pack *p = payload;
    if (p->disk_path) core_api->free((void *)p->bytes); // its table
    platform_fs_close(p->file);
    core_api->free(p->toc.files);
    core_api->free(p->path);
    core_api->free(p);
}

static const cog_fs_reader pack_reader = {pack_read, pack_stat, pack_list, nullptr, pack_destroy};

cog_fs platform_fs_create_memory(cog_bytes bytes) {
    char reason[cog_pack_reason_size];
    cog_pack_toc toc;
    if (!cog_pack_read(bytes, bytes.size, &toc, reason)) {
        core_api->fail_at_call("fs_api->create_memory", "the pack is malformed: %s", reason);
        return (cog_fs){};
    }
    pack *p = core_api->alloc_zero(sizeof *p);
    p->state = pack_loaded;
    p->toc = toc;
    p->bytes = bytes.ptr;
    return platform_fs_create(&pack_reader, p);
}

cog_fs platform_fs_create_pack(const char *path) {
    if (!platform_fs_check_path("fs_api->create_pack", path)) return (cog_fs){};
    pack *p = core_api->alloc_zero(sizeof *p);
    size_t length = strlen(path);
    p->path = core_api->alloc(length + 1);
    memcpy(p->path, path, length + 1);
    return cog_fs_create_pack_reader(&pack_reader, p);
}
