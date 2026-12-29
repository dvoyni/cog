// cogtool's pack and list commands, and what its commands share (cogtool.h).
//
// A pack is cog's archive, as platform.h's Packs section reads it: every number 32-bit unsigned and little-endian, the
// file count; per file its path's length, the UTF-8 path with no terminator, its data's offset from the pack's start
// and its size; then the data. cogtool writes the paths relative to the folder with forward slashes, dot names left
// out, sorted by their bytes, with no timestamps, so a folder gives the same bytes on every host; each file's data
// starts on a 16-byte boundary, padded with zeros. A resource set's versions of files take their plain names
// before that, in their originals' places where there are any. A failure prints one line and exits with 1, leaving no
// partial pack.

#include "cogtool.h"
#include "platform/builtin/base/pack_path.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

// Where each file's data starts.
constexpr uint64_t alignment = 16;

// The pack or the new file being written, which a failure closes and removes, and the folder a bundle is being made
// in, which it removes with everything in it.
static FILE *partial_file;
static const char *partial_path, *partial_folder;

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
    if (partial_folder) system_remove_tree(partial_folder);
    exit(1);
}

void warn(const char *format, ...) {
    fflush(stdout);
    fputs("cogtool: warning: ", stderr);
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
}

void remove_on_failure(const char *path) {
    partial_folder = path;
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

// ---- files

typedef struct finding {
    found_file *files;
    size_t count, capacity;
} finding;

// Adds every file under folder, path's relative to the folder first walked ("" for it), recursively.
static void collect(finding *f, const char *folder, const char *path) {
    size_t count;
    entry *entries = system_list(folder, &count);
    for (size_t i = 0; i < count; i++) {
        entry *e = &entries[i];
        char *source = join(folder, e->name);
        char *relative = join(path, e->name);
        if (e->kind == entry_folder) {
            collect(f, source, relative);
            free(source);
            free(relative);
        } else if (e->kind == entry_file) {
            const char *problem = cog_pack_path_problem(relative, strlen(relative));
            if (problem) fail("%s: cog refuses a path that %s", source, problem);
            f->files = grow(f->files, &f->capacity, f->count, sizeof *f->files);
            f->files[f->count++] = (found_file){relative, source, e->size};
        } else {
            fail("%s: is neither a file nor a folder", source);
        }
        free(e->name);
    }
    free(entries);
}

// Orders paths by their bytes, a prefix first, as cog's reader does: strcmp's order, since no path holds a NUL.
static int by_path(const void *a, const void *b) {
    return strcmp(((const found_file *)a)->path, ((const found_file *)b)->path);
}

found_file *find_files(const char *folder, size_t *count) {
    finding f = {};
    collect(&f, folder, "");
    // An empty folder's array is NULL, which qsort may not be given.
    if (f.count) qsort(f.files, f.count, sizeof *f.files, by_path);
    *count = f.count;
    return f.files;
}

static char lower_ascii(char c) {
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

bool has_path_conflict(const char *a, const char *b, bool ignore_case) {
    while (*a && (*a == *b || (ignore_case && lower_ascii(*a) == lower_ascii(*b)))) a++, b++;
    // Both stopped at the end of a name.
    return (!*a || *a == '/') && (!*b || *b == '/');
}

// ---- resource sets

// What a set's name never holds, so what ends it in a file's.
static const char set_name_ends[] = "./\\@";

void check_resource_set(const char *set) {
    if (!set) return;
    if (!set[0]) fail("--resource-set: empty");
    if (strpbrk(set, set_name_ends))
        fail("--resource-set %s: a set's name holds no dot, slash or @, as web in <name>.@web.<extension>", set);
}

// Where the set's name starts in the name f's path ends in, <name>.@<set>.<extension>, its length in *length; NULL
// where that is a plain file's, holding no ".@". Fails naming f where it holds one and is not of that form.
static const char *find_set_name(const found_file *f, size_t *length) {
    // Not base_name's, which a backslash ends too: outside Windows a file's name may hold one.
    const char *slash = strrchr(f->path, '/'), *mark = strstr(slash ? slash + 1 : f->path, ".@");
    if (!mark) return nullptr;
    const char *set = mark + 2, *dot = set + strcspn(set, set_name_ends);
    if (dot == set || dot[0] != '.' || !dot[1] || strchr(dot + 1, '.'))
        fail("%s: a file's version in a resource set is named <name>.@<set>.<extension>; rename it", f->source);
    *length = (size_t)(dot - set);
    return set;
}

found_file *find_files_to_ship(const char *folder, const char *set, bool ignore_case, size_t *count,
                               version_counts *counts) {
    size_t found_count, original_count = 0, version_count = 0, added_count = 0, length;
    found_file *files = find_files(folder, &found_count), *versions = allocate(found_count * sizeof *versions);
    for (size_t i = 0; i < found_count; i++) {
        const char *name = find_set_name(&files[i], &length);
        if (!name) {
            files[original_count++] = files[i];
        } else if (set && strlen(set) == length && memcmp(set, name, length) == 0) {
            // Its plain name: the set's leaves its path, from its dot to the extension's.
            char *dot = files[i].path + (name - files[i].path) - 2;
            memmove(dot, name + length, strlen(name + length) + 1);
            versions[version_count++] = files[i];
        } else {
            free(files[i].path);
        }
    }
    for (size_t i = 0; i < version_count; i++) {
        found_file *original = bsearch(&versions[i], files, original_count, sizeof *files, by_path);
        if (original) {
            original->source = versions[i].source, original->size = versions[i].size;
            free(versions[i].path);
            continue;
        }
        for (size_t j = 0; j < original_count + added_count; j++)
            if (has_path_conflict(files[j].path, versions[i].path, ignore_case))
                fail("%s: ships as %s, in the place of %s; rename one", versions[i].source, versions[i].path,
                     files[j].source);
        files[original_count + added_count++] = versions[i];
    }
    *count = original_count + added_count;
    if (added_count) qsort(files, *count, sizeof *files, by_path);
    free(versions);
    counts->replaced += version_count - added_count, counts->added += added_count;
    return files;
}

void print_version_counts(const char *set, version_counts counts) {
    if (set)
        printf("resource set %s: %zu %s replaced, %zu added\n", set, counts.replaced,
               counts.replaced == 1 ? "file" : "files", counts.added);
}

void put_bytes(FILE *out, const char *out_path, const void *bytes, size_t size) {
    if (fwrite(bytes, 1, size, out) != size) fail("%s: cannot write it: %s", out_path, system_error());
}

void copy_file_into(FILE *out, const char *out_path, const found_file *f) {
    FILE *in = system_open(f->source, "rb");
    if (!in) fail("%s: cannot read it: %s", f->source, system_error());
    static char buffer[1 << 16];
    for (uint64_t left = f->size; left > 0;) {
        size_t got = fread(buffer, 1, left < sizeof buffer ? (size_t)left : sizeof buffer, in);
        if (got == 0) {
            if (ferror(in)) fail("%s: cannot read it: %s", f->source, system_error());
            fail("%s: it changed while it was read", f->source);
        }
        put_bytes(out, out_path, buffer, got);
        left -= got;
    }
    if (fgetc(in) != EOF) fail("%s: it changed while it was read", f->source);
    fclose(in);
}

uint32_t read_le32(const uint8_t *at) {
    return (uint32_t)at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
}

void write_whole(const char *path, const void *bytes, size_t size) {
    FILE *out = system_open(path, "wb");
    if (!out) fail("%s: cannot write it: %s", path, system_error());
    if (fwrite(bytes, 1, size, out) != size || fclose(out) != 0) fail("%s: cannot write it: %s", path, system_error());
}

void write_new(const char *path, const void *bytes, size_t size) {
    // The x refuses a file that is there, so only this one's own is ever removed.
    FILE *out = system_open(path, "wbx");
    if (!out) fail("%s: cannot write it: %s", path, system_error());
    partial_path = path, partial_file = out;
    put_bytes(out, path, bytes, size);
    partial_file = nullptr;
    if (fclose(out) != 0) fail("%s: cannot write it: %s", path, system_error());
    partial_path = nullptr;
}

uint8_t *read_whole(const char *path, size_t *size) {
    FILE *in = system_open(path, "rb");
    uint64_t length;
    if (!in || !system_size(in, &length)) fail("%s: cannot read it: %s", path, system_error());
    uint8_t *bytes = allocate(length ? (size_t)length : 1);
    if (fread(bytes, 1, (size_t)length, in) != length) fail("%s: cannot read it: %s", path, system_error());
    fclose(in);
    *size = (size_t)length;
    return bytes;
}

const char *base_name(const char *path) {
    const char *base = path;
    for (const char *at = path; *at; at++)
        if (*at == '/' || *at == '\\') base = at + 1;
    return base;
}

void make_folders(const char *path) {
    char *prefix = join("", path);
    size_t length = strlen(prefix);
    // Each prefix that ends before a separator, then the whole path; not the root or a drive, nor a doubled separator.
    for (size_t i = 1; i <= length; i++) {
        if (i < length && prefix[i] != '/' && prefix[i] != '\\') continue;
        if (prefix[i - 1] == '/' || prefix[i - 1] == '\\' || prefix[i - 1] == ':') continue;
        char kept = prefix[i];
        prefix[i] = '\0';
        if (!system_make_folder(prefix)) fail("%s: cannot make the folder: %s", prefix, system_error());
        if (system_kind(prefix) != entry_folder) fail("%s: cannot make the folder: something else is there", prefix);
        prefix[i] = kept;
    }
    free(prefix);
}

// ---- pack

static void put_u32(FILE *out, const char *out_path, uint64_t value) {
    uint8_t bytes[4] = {(uint8_t)value, (uint8_t)(value >> 8), (uint8_t)(value >> 16), (uint8_t)(value >> 24)};
    put_bytes(out, out_path, bytes, sizeof bytes);
}

int pack_command(const char *folder, const char *out_path, const char *set) {
    check_resource_set(set);
    size_t count;
    version_counts counts = {};
    found_file *files = find_files_to_ship(folder, set, false, &count, &counts);

    // The table, then each file's data at the next boundary: all within 32-bit offsets.
    uint64_t table = 4;
    for (size_t i = 0; i < count; i++) table += 12 + strlen(files[i].path);
    uint64_t *offsets = allocate(count * sizeof *offsets);
    uint64_t at = table;
    for (size_t i = 0; i < count; i++) {
        at = (at + alignment - 1) / alignment * alignment;
        offsets[i] = at;
        at += files[i].size;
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

    put_u32(out, temporary, count);
    for (size_t i = 0; i < count; i++) {
        size_t length = strlen(files[i].path);
        put_u32(out, temporary, length);
        put_bytes(out, temporary, files[i].path, length);
        put_u32(out, temporary, offsets[i]);
        put_u32(out, temporary, files[i].size);
    }
    static const uint8_t zeros[alignment];
    at = table;
    for (size_t i = 0; i < count; i++) {
        // Padding is written even before an empty file, so every offset lies within the pack.
        put_bytes(out, temporary, zeros, (size_t)(offsets[i] - at));
        copy_file_into(out, temporary, &files[i]);
        at = offsets[i] + files[i].size;
    }

    partial_file = nullptr;
    if (fclose(out) != 0) fail("%s: cannot write it: %s", temporary, system_error());
    if (!system_replace(temporary, out_path)) fail("%s: cannot write it: %s", out_path, system_error());
    partial_path = nullptr;
    print_version_counts(set, counts);
    return 0;
}

// ---- list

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
int list_command(const char *path) {
    FILE *in = system_open(path, "rb");
    uint64_t size;
    if (!in || !system_size(in, &size)) fail("%s: cannot read it: %s", path, system_error());
    if (size < 4) fail("%s: not a pack: it is %u bytes, too short for its file count", path, (unsigned)size);
    uint8_t numbers[8];
    take(in, path, numbers, 4, 0);
    uint32_t count = read_le32(numbers);
    listed *files = nullptr;
    size_t capacity = 0;
    for (uint32_t i = 0; i < count; i++) {
        take(in, path, numbers, 4, i);
        uint32_t length = read_le32(numbers);
        if (length > size) fail("%s: not a pack: its table is cut off at file %u", path, i);
        char *name = allocate(length);
        take(in, path, name, length, i);
        take(in, path, numbers, 8, i);
        uint32_t offset = read_le32(numbers), data_size = read_le32(numbers + 4);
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

// ---- Steam's plugin

bool has_steam_register_name(const uint8_t *names, size_t size) {
    static const char name[] = "cog_storefront_steam_register";
    for (size_t at = 0; at < size;) {
        const uint8_t *end = memchr(names + at, '\0', size - at);
        if (!end) return false;
        const char *found = (const char *)names + at;
        // Mach-O's names have an underscore before C's.
        if (strcmp(found[0] == '_' ? found + 1 : found, name) == 0) return true;
        at = (size_t)(end - names) + 1;
    }
    return false;
}

// ---- ELF files

// What an ELF's headers hold, from <elf.h>, beside cogtool.h's.
enum : uint64_t {
    elf_class_64 = 2,
    elf_data_little = 1,
    elf_load = 1,
    elf_dynamic = 2,
    elf_interp = 3,
    elf_needed = 1,
    elf_strtab = 5,
    elf_strsz = 10,
    elf_rpath = 15,
    elf_runpath = 29,
    elf_flags_1 = 0x6ffffffb,
    elf_flag_1_pie = 0x08000000,
};

static uint16_t read_le16(const uint8_t *at) {
    return (uint16_t)(at[0] | at[1] << 8);
}

static uint64_t read_le64(const uint8_t *at) {
    return read_le32(at) | (uint64_t)read_le32(at + 4) << 32;
}

// Whether an rpath's list, its entries split by colons, holds $ORIGIN.
static bool has_origin(const char *list) {
    for (const char *at = list;;) {
        size_t length = strcspn(at, ":");
        if ((length == 7 && memcmp(at, "$ORIGIN", 7) == 0) || (length == 9 && memcmp(at, "${ORIGIN}", 9) == 0))
            return true;
        if (!at[length]) return false;
        at += length + 1;
    }
}

// Reads the size bytes of an ELF file into *elf; NULL, else why it cannot.
static const char *read_elf_bytes(const uint8_t *bytes, size_t size, elf_file *elf) {
    *elf = (elf_file){};
    if (size < 64 || memcmp(bytes, "\x7f" "ELF", 4) != 0) return "not an ELF file";
    if (bytes[4] != elf_class_64) return "a 32-bit ELF";
    if (bytes[5] != elf_data_little) return "a big-endian ELF";
    elf->type = read_le16(bytes + 16), elf->machine = read_le16(bytes + 18);
    uint64_t headers = read_le64(bytes + 32);
    uint16_t header_size = read_le16(bytes + 54), header_count = read_le16(bytes + 56);
    if (header_size < 56 || headers > size || (size - headers) / header_size < header_count)
        return "its program headers are cut short";

    // The segments: whether one names an interpreter, and the dynamic section.
    uint64_t dynamic = 0, dynamic_size = 0;
    for (uint16_t i = 0; i < header_count; i++) {
        const uint8_t *header = bytes + headers + (size_t)i * header_size;
        uint32_t kind = read_le32(header);
        if (kind == elf_interp) elf->interpreter = true;
        if (kind == elf_dynamic) dynamic = read_le64(header + 8), dynamic_size = read_le64(header + 32);
    }
    if (dynamic > size || dynamic_size > size - dynamic) return "its dynamic section is cut short";
    uint64_t strings = 0, strings_size = 0;
    for (uint64_t at = dynamic; at + 16 <= dynamic + dynamic_size; at += 16) {
        uint64_t tag = read_le64(bytes + at);
        if (tag == elf_strtab) strings = read_le64(bytes + at + 8);
        if (tag == elf_strsz) strings_size = read_le64(bytes + at + 8);
        if (tag == elf_flags_1) elf->position_independent = read_le64(bytes + at + 8) & elf_flag_1_pie;
    }

    // The string table's file offset: in the loaded segment holding its address.
    uint64_t table = 0;
    for (uint16_t i = 0; i < header_count && strings && !table; i++) {
        const uint8_t *header = bytes + headers + (size_t)i * header_size;
        uint64_t offset = read_le64(header + 8), address = read_le64(header + 16), length = read_le64(header + 32);
        if (read_le32(header) == elf_load && strings >= address && strings - address < length)
            table = offset + (strings - address);
    }
    if (dynamic_size && (!table || table >= size)) return "its dynamic section names no string table";
    for (uint64_t at = dynamic; at + 16 <= dynamic + dynamic_size; at += 16) {
        uint64_t tag = read_le64(bytes + at), value = read_le64(bytes + at + 8);
        if (tag != elf_needed && tag != elf_rpath && tag != elf_runpath) continue;
        if (value >= size - table || !memchr(bytes + table + value, '\0', size - table - value))
            return "its dynamic section is cut short";
        const char *text = (const char *)bytes + table + value;
        if (tag == elf_needed) elf->needs_libcog = elf->needs_libcog || strcmp(text, "libcog.so") == 0;
        else elf->origin = elf->origin || has_origin(text);
    }
    if (strings_size > size - table) strings_size = size - table;
    elf->imports_steam_plugin = elf->needs_libcog && has_steam_register_name(bytes + table, strings_size);
    return nullptr;
}

const char *read_elf(const char *path, elf_file *elf) {
    size_t size;
    uint8_t *bytes = read_whole(path, &size);
    const char *problem = read_elf_bytes(bytes, size, elf);
    free(bytes);
    return problem;
}
