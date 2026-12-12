// cogtool, cog's command-line program (architecture.md, Files: Pack files; Repository):
//
//     cogtool pack <folder> <out.pack>   packs every file under the folder
//     cogtool list <pack>                prints each path in the pack and its size
//
// A pack is cog's archive, as platform.h's Packs section reads it: every number 32-bit unsigned and little-endian, the
// file count; per file its path's length, the UTF-8 path with no terminator, its data's offset from the pack's start
// and its size; then the data. cogtool writes the paths relative to the folder with forward slashes, dot names left
// out, sorted by their bytes, with no timestamps, so a folder gives the same bytes on every host; each file's data
// starts on a 16-byte boundary, padded with zeros. A failure prints one line and exits with 1, leaving no partial
// pack; wrong arguments exit with 2.

#include "cogtool.h"
#include "platform/pack_path.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

// Where each file's data starts.
constexpr uint64_t alignment = 16;

// The pack being written, which a failure closes and removes.
static FILE *partial_file;
static const char *partial_path;

void fail(const char *format, ...) {
    fflush(stdout);
    fputs("cogtool: ", stderr);
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
    if (partial_file) fclose(partial_file);
    if (partial_path) system_remove(partial_path);
    exit(1);
}

void *allocate(size_t size) {
    return reallocate(nullptr, size);
}

void *reallocate(void *block, size_t size) {
    void *moved = realloc(block, size ? size : 1);
    if (!moved) fail("out of memory");
    return moved;
}

void *grow(void *items, size_t *capacity, size_t count, size_t item_size) {
    if (count < *capacity) return items;
    *capacity = *capacity ? *capacity * 2 : 16;
    return reallocate(items, *capacity * item_size);
}

char *join(const char *base, const char *name) {
    size_t base_length = strlen(base), name_length = strlen(name);
    bool separated = base_length == 0 || base[base_length - 1] == '/' || base[base_length - 1] == '\\';
    char *joined = allocate(base_length + !separated + name_length + 1);
    memcpy(joined, base, base_length);
    if (!separated) joined[base_length] = '/';
    memcpy(joined + base_length + !separated, name, name_length + 1);
    return joined;
}

// ---- pack

// A file to pack.
typedef struct packed {
    char *path;   // relative to the folder, with forward slashes
    char *source; // where it is read from
    uint64_t size;
    uint64_t offset;
} packed;

typedef struct packing {
    packed *files;
    size_t count, capacity;
} packing;

// Adds every file under folder, path's relative to the pack's folder ("" for it), recursively.
static void collect(packing *p, const char *folder, const char *path) {
    size_t count;
    entry *entries = system_list(folder, &count);
    for (size_t i = 0; i < count; i++) {
        entry *e = &entries[i];
        char *source = join(folder, e->name);
        char *relative = join(path, e->name);
        if (e->kind == entry_folder) {
            collect(p, source, relative);
            free(source);
            free(relative);
        } else if (e->kind == entry_file) {
            const char *problem = cog_pack_path_problem(relative, strlen(relative));
            if (problem) fail("%s: cog refuses a path that %s", source, problem);
            p->files = grow(p->files, &p->capacity, p->count, sizeof *p->files);
            p->files[p->count++] = (packed){relative, source, e->size, 0};
        } else {
            fail("%s: is neither a file nor a folder", source);
        }
        free(e->name);
    }
    free(entries);
}

// Orders paths by their bytes, a prefix first, as cog's reader does: strcmp's order, since no path holds a NUL.
static int by_path(const void *a, const void *b) {
    return strcmp(((const packed *)a)->path, ((const packed *)b)->path);
}

static void put(FILE *out, const char *out_path, const void *bytes, size_t size) {
    if (fwrite(bytes, 1, size, out) != size) fail("%s: cannot write it: %s", out_path, system_error());
}

static void put_u32(FILE *out, const char *out_path, uint64_t value) {
    uint8_t bytes[4] = {(uint8_t)value, (uint8_t)(value >> 8), (uint8_t)(value >> 16), (uint8_t)(value >> 24)};
    put(out, out_path, bytes, sizeof bytes);
}

// Copies f's data to out, failing where the file cannot be read or no longer has the size it was listed with.
static void copy(FILE *out, const char *out_path, const packed *f) {
    FILE *in = system_open(f->source, "rb");
    if (!in) fail("%s: cannot read it: %s", f->source, system_error());
    static char buffer[1 << 16];
    for (uint64_t left = f->size; left > 0;) {
        size_t got = fread(buffer, 1, left < sizeof buffer ? (size_t)left : sizeof buffer, in);
        if (got == 0) {
            if (ferror(in)) fail("%s: cannot read it: %s", f->source, system_error());
            fail("%s: it changed while it was packed", f->source);
        }
        put(out, out_path, buffer, got);
        left -= got;
    }
    if (fgetc(in) != EOF) fail("%s: it changed while it was packed", f->source);
    fclose(in);
}

static int pack(const char *folder, const char *out_path) {
    packing p = {};
    collect(&p, folder, "");
    qsort(p.files, p.count, sizeof *p.files, by_path);

    // The table, then each file's data at the next boundary: all within 32-bit offsets.
    uint64_t table = 4;
    for (size_t i = 0; i < p.count; i++) table += 12 + strlen(p.files[i].path);
    uint64_t at = table;
    for (size_t i = 0; i < p.count; i++) {
        at = (at + alignment - 1) / alignment * alignment;
        p.files[i].offset = at;
        at += p.files[i].size;
        if (at > UINT32_MAX)
            fail("%s: its files come to more than a pack's 4 GB; split them into several packs", folder);
    }

    // Written beside the pack, then moved over it, so a failure leaves no partial pack.
    char *temporary = allocate(strlen(out_path) + sizeof ".tmp");
    strcpy(temporary, out_path);
    strcat(temporary, ".tmp");
    partial_path = temporary;
    FILE *out = partial_file = system_open(temporary, "wb");
    if (!out) fail("%s: cannot write it: %s", temporary, system_error());

    put_u32(out, temporary, p.count);
    for (size_t i = 0; i < p.count; i++) {
        size_t length = strlen(p.files[i].path);
        put_u32(out, temporary, length);
        put(out, temporary, p.files[i].path, length);
        put_u32(out, temporary, p.files[i].offset);
        put_u32(out, temporary, p.files[i].size);
    }
    static const uint8_t zeros[alignment];
    at = table;
    for (size_t i = 0; i < p.count; i++) {
        // Padding is written even before an empty file, so every offset lies within the pack.
        put(out, temporary, zeros, (size_t)(p.files[i].offset - at));
        copy(out, temporary, &p.files[i]);
        at = p.files[i].offset + p.files[i].size;
    }

    partial_file = nullptr;
    if (fclose(out) != 0) fail("%s: cannot write it: %s", temporary, system_error());
    if (!system_replace(temporary, out_path)) fail("%s: cannot write it: %s", out_path, system_error());
    partial_path = nullptr;
    return 0;
}

// ---- list

static uint32_t read_u32(const uint8_t *at) {
    return (uint32_t)at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
}

// Reads size bytes of the table of the pack at path, failing where the pack ends first.
static void take(FILE *in, const char *path, void *bytes, size_t size, uint32_t file) {
    if (fread(bytes, 1, size, in) == size) return;
    if (ferror(in)) fail("%s: cannot read it: %s", path, system_error());
    fail("%s: not a pack: its table is cut off at file %u", path, file);
}

// A file of a pack's table.
typedef struct listed {
    char *path;
    uint32_t length, size;
} listed;

// Reads the pack's table alone, checks it as cog's reader does each file, then prints each path and its size,
// tab-separated, one per line.
static int list(const char *path) {
    FILE *in = system_open(path, "rb");
    uint64_t size;
    if (!in || !system_size(in, &size)) fail("%s: cannot read it: %s", path, system_error());
    if (size < 4) fail("%s: not a pack: it is %u bytes, too short for its file count", path, (unsigned)size);
    uint8_t numbers[8];
    take(in, path, numbers, 4, 0);
    uint32_t count = read_u32(numbers);
    listed *files = nullptr;
    size_t capacity = 0;
    for (uint32_t i = 0; i < count; i++) {
        take(in, path, numbers, 4, i);
        uint32_t length = read_u32(numbers);
        if (length > size) fail("%s: not a pack: its table is cut off at file %u", path, i);
        char *name = allocate(length);
        take(in, path, name, length, i);
        take(in, path, numbers, 8, i);
        uint32_t offset = read_u32(numbers), data_size = read_u32(numbers + 4);
        const char *problem = cog_pack_path_problem(name, length);
        int shown = cog_pack_path_shown(length);
        if (problem) fail("%s: not a pack: file %u's path \"%.*s\" %s", path, i, shown, name, problem);
        if ((uint64_t)offset + data_size > size)
            fail("%s: not a pack: \"%.*s\"'s %u bytes at %u run past its %llu", path, shown, name, data_size, offset,
                 (unsigned long long)size);
        files = grow(files, &capacity, i, sizeof *files);
        files[i] = (listed){name, length, data_size};
    }
    fclose(in);
    for (uint32_t i = 0; i < count; i++) printf("%.*s\t%u\n", (int)files[i].length, files[i].path, files[i].size);
    return 0;
}

// ---- the command line

static const char usage[] = "usage: cogtool pack <folder> <out.pack>, or cogtool list <pack>";

int main(int argc, char **argv) {
    char **args = system_start(&argc, argv);
    if (argc == 4 && strcmp(args[1], "pack") == 0) return pack(args[2], args[3]);
    if (argc == 3 && strcmp(args[1], "list") == 0) return list(args[2]);
    fprintf(stderr, "cogtool: %s\n", usage);
    return 2;
}
