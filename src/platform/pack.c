// Packs: the format's reader, memory packs, and pack file systems that load their pack on first use (api.md, File
// systems; architecture.md, Files: Pack files).
//
// Both are read-only file systems of pack callbacks. A memory pack reads its table of contents at its creation; a pack
// file system reads its pack through the file space on its first operation, past every pack file system, and keeps
// that read open as its bytes. Until the read settles its operations wait in a queue, which the read's end answers;
// from then on the table is fixed and every operation is answered at once, from it, without the lock. A pack that
// fails to load logs why once and fails every operation. The pack's own lock guards its queue and the start of its
// load, and is never held while calling into the file space.

#include "platform/platform.h"
#include "core/core.h"
#include "cog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- the format

static uint32_t read_u32(const uint8_t *at) {
    return (uint32_t)at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
}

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

// What is wrong with a path of length bytes, or NULL when it is a valid relative path.
static const char *path_problem(const char *path, uint32_t length) {
    if (length == 0) return "is empty";
    if (memchr(path, '\0', length)) return "holds a NUL byte";
    if (path[0] == '/') return "starts with \"/\"";
    if (path[length - 1] == '/') return "ends with \"/\"";
    for (uint32_t i = 0; i + 1 < length; i++) {
        if (path[i] == '.' && path[i + 1] == '.') return "contains \"..\"";
        if (path[i] == '/' && path[i + 1] == '/') return "has an empty component";
    }
    return nullptr;
}

// How much of a path of length bytes a reason shows.
static int shown(uint32_t length) {
    return length < 64 ? (int)length : 64;
}

bool cog_pack_read(cog_bytes pack, cog_pack_toc *toc, char reason[cog_pack_reason_size]) {
    *toc = (cog_pack_toc){};
    const uint8_t *bytes = pack.ptr;
    size_t size = pack.size, at = 4;
    if (size < 4 || !bytes) {
        snprintf(reason, cog_pack_reason_size, "it is %zu bytes, too short for its file count", size);
        return false;
    }
    uint32_t count = read_u32(bytes);
    // Each file takes 12 bytes of the table at least, so a count past that is truncated before allocating for it.
    if (count > (size - 4) / 12) {
        snprintf(reason, cog_pack_reason_size, "its table of %u files is cut off at %zu bytes", count, size);
        return false;
    }
    cog_pack_toc read = {cog_alloc(count * sizeof *read.files + 1), count};
    for (uint32_t i = 0; i < count; i++) {
        uint32_t length = size - at < 4 ? UINT32_MAX : read_u32(bytes + at);
        if (length == UINT32_MAX || size - at - 4 < (size_t)length + 8) {
            snprintf(reason, cog_pack_reason_size, "its table is cut off at file %u", i);
            goto malformed;
        }
        const char *path = (const char *)bytes + at + 4;
        at += 4 + (size_t)length;
        uint32_t offset = read_u32(bytes + at), data_size = read_u32(bytes + at + 4);
        at += 8;
        const char *problem = path_problem(path, length);
        if (problem) {
            snprintf(reason, cog_pack_reason_size, "file %u's path \"%.*s\" %s", i, shown(length), path, problem);
            goto malformed;
        }
        if ((uint64_t)offset + data_size > size) {
            snprintf(reason, cog_pack_reason_size, "\"%.*s\"'s %u bytes at %u run past the pack's %zu", shown(length),
                     path, data_size, offset, size);
            goto malformed;
        }
        read.files[i] = (cog_pack_file){path, length, {bytes + offset, data_size}};
    }
    qsort(read.files, count, sizeof *read.files, by_path);
    // Twice, or a file and a directory both: the one path a list or a stat would not tell apart.
    for (uint32_t i = 0; i < count; i++) {
        const cog_pack_file *f = &read.files[i];
        uint32_t first;
        const char *problem = i + 1 < count && by_path(f, f + 1) == 0                         ? "appears twice"
                              : under(&read, f->path, f->path_length, &first) > first ? "is a file and a directory"
                                                                                       : nullptr;
        if (problem) {
            snprintf(reason, cog_pack_reason_size, "\"%.*s\" %s", shown(f->path_length), f->path, problem);
            goto malformed;
        }
    }
    *toc = read;
    return true;

malformed:
    cog_free(read.files);
    return false;
}

// ---- answering from the table

typedef enum operation { operation_read, operation_stat, operation_list } operation;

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

static void answer_read(const cog_pack_toc *toc, cog_fs_request request, const char *path) {
    const cog_pack_file *f = find(toc, path, strlen(path));
    cog_fs_complete_read(request, f ? COG_FS_OK : COG_FS_NOT_FOUND, f ? f->data : (cog_bytes){});
}

static void answer_stat(const cog_pack_toc *toc, cog_fs_request request, const char *path) {
    const cog_pack_file *f = find(toc, path, strlen(path));
    if (f) {
        cog_fs_complete_stat(request, COG_FS_OK, (cog_fs_entry){.size = f->data.size});
        return;
    }
    uint32_t first;
    bool directory = path[0] == '\0' || under(toc, path, strlen(path), &first) > first;
    cog_fs_complete_stat(request, directory ? COG_FS_OK : COG_FS_NOT_FOUND,
                         (cog_fs_entry){.is_directory = directory});
}

// Lists a directory's names once each, a file's with its size and a directory's from the files under it: those
// sharing a name are neighbours, sorted by path. The root of a pack, even an empty one, always lists.
static void answer_list(const cog_pack_toc *toc, cog_fs_request request, const char *path) {
    size_t path_length = strlen(path);
    size_t prefix_length = path_length + (path_length > 0); // the path and "/"
    uint32_t first, end = under(toc, path, path_length, &first);
    if (first == end && path[0] != '\0') {
        cog_fs_complete_list(request, COG_FS_NOT_FOUND, nullptr, 0);
        return;
    }
    // Room for every name, each no longer than the rest of its path, and its terminator.
    size_t room = 0;
    for (uint32_t i = first; i < end; i++) room += toc->files[i].path_length - prefix_length + 1;
    cog_fs_entry *entries = cog_alloc((end - first) * sizeof *entries + 1);
    char *names = cog_alloc(room + 1), *next = names;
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
        entries[count++] = (cog_fs_entry){next, slash != nullptr, slash ? 0 : f->data.size};
        next += length + 1;
    }
    cog_fs_complete_list(request, COG_FS_OK, entries, count);
    cog_free(names);
    cog_free(entries);
}

static void answer(const cog_pack_toc *toc, cog_fs_request request, operation operation, const char *path) {
    if (operation == operation_read) answer_read(toc, request, path);
    else if (operation == operation_stat) answer_stat(toc, request, path);
    else answer_list(toc, request, path);
}

static void fail(cog_fs_request request, operation operation) {
    if (operation == operation_read) cog_fs_complete_read(request, COG_FS_ERROR, (cog_bytes){});
    else if (operation == operation_stat) cog_fs_complete_stat(request, COG_FS_ERROR, (cog_fs_entry){});
    else cog_fs_complete_list(request, COG_FS_ERROR, nullptr, 0);
}

// ---- memory packs and pack file systems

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
    cog_pack_toc toc;        // once loaded, fixed
    // A pack file system's.
    char *path;    // its pack's path, or NULL for a memory pack
    cog_file file; // its own read, kept open while it holds the pack's bytes
    waiting *waiting;
    uint32_t waiting_count, waiting_capacity;
} pack;

// A pack file system's read of its pack settled: it holds the table, or fails, logging why, then answers the
// operations that waited.
static void loaded(void *payload, cog_file file) {
    pack *p = payload;
    cog_file_state state = cog_file_poll(file);
    char reason[cog_pack_reason_size];
    cog_pack_toc toc = {};
    bool ok = state == COG_FILE_READY && cog_pack_read(cog_file_get_data(file), &toc, reason);
    if (state != COG_FILE_READY)
        snprintf(reason, sizeof reason, "%s", state == COG_FILE_NOT_FOUND ? "no mount has it" : "its read failed");
    if (!ok) {
        cog_file_close(file);
        file = (cog_file){};
    }
    cog_mutex_lock(&p->lock);
    p->toc = toc;
    p->file = file;
    cog_atomic_store(&p->state, ok ? pack_loaded : pack_failed);
    waiting *queue = p->waiting;
    uint32_t count = p->waiting_count;
    p->waiting = nullptr;
    p->waiting_count = p->waiting_capacity = 0;
    cog_mutex_unlock(&p->lock);

    if (!ok) cog_fail_later("\"%s\": the pack failed to load: %s", p->path, reason);
    // The last answer may let the file system go, destroying p.
    for (uint32_t i = 0; i < count; i++) {
        if (ok) answer(&toc, queue[i].request, queue[i].operation, queue[i].path);
        else fail(queue[i].request, queue[i].operation);
    }
    cog_free(queue);
}

// Answers an operation from the table once the pack has loaded; until then it waits, the first starting the load.
static void ask(pack *p, cog_fs_request request, operation operation, const char *path) {
    pack_state state = (pack_state)cog_atomic_load(&p->state);
    if (state == pack_loaded || state == pack_failed) {
        if (state == pack_loaded) answer(&p->toc, request, operation, path);
        else fail(request, operation);
        return;
    }
    cog_mutex_lock(&p->lock);
    state = (pack_state)p->state;
    if (state == pack_unloaded || state == pack_loading) {
        if (p->waiting_count == p->waiting_capacity) {
            p->waiting_capacity = p->waiting_capacity ? p->waiting_capacity * 2 : 8;
            p->waiting = cog_realloc(p->waiting, p->waiting_capacity * sizeof *p->waiting);
        }
        p->waiting[p->waiting_count++] = (waiting){request, operation, path};
        cog_atomic_store(&p->state, pack_loading);
    }
    cog_mutex_unlock(&p->lock);
    if (state == pack_unloaded) cog_file_read_pack(p->path, loaded, p);
    else if (state == pack_loaded) answer(&p->toc, request, operation, path);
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
    cog_file_close(p->file);
    cog_free(p->toc.files);
    cog_free(p->path);
    cog_free(p);
}

static const cog_fs_reader pack_reader = {pack_read, pack_stat, pack_list, nullptr, pack_destroy};

cog_fs cog_fs_create_memory(cog_bytes bytes) {
    char reason[cog_pack_reason_size];
    cog_pack_toc toc;
    if (!cog_pack_read(bytes, &toc, reason)) {
        cog_fail_at_call(__func__, "the pack is malformed: %s", reason);
        return (cog_fs){};
    }
    pack *p = cog_alloc_zero(sizeof *p);
    p->state = pack_loaded;
    p->toc = toc;
    return cog_fs_create(&pack_reader, p);
}

cog_fs cog_fs_create_pack(const char *path) {
    if (!cog_file_path_ok(__func__, path)) return (cog_fs){};
    pack *p = cog_alloc_zero(sizeof *p);
    size_t length = strlen(path);
    p->path = cog_alloc(length + 1);
    memcpy(p->path, path, length + 1);
    return cog_fs_create_pack_reader(&pack_reader, p);
}
