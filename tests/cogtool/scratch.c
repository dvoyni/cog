// cogtool's tests' shared helpers (scratch.h).

// getenv and getpid, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "scratch.h"

#include "cogtool.h"

#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

// ---- files, in UTF-8 paths

#if defined(_WIN32)
const wchar_t *wide(const char *path, wide_buffer out) {
    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, out, 1024) == 0) out[0] = L'\0';
    return out;
}
#endif

FILE *open_file(const char *path, const char *mode) {
#if defined(_WIN32)
    wide_buffer w, m;
    return _wfopen(wide(path, w), wide(mode, m));
#else
    return fopen(path, mode);
#endif
}

// The whole file at path, from malloc, its size in *size; NULL if it cannot be read.
uint8_t *read_file(const char *path, size_t *size) {
    FILE *f = open_file(path, "rb");
    if (!f) return nullptr;
    size_t capacity = 4096, length = 0;
    uint8_t *bytes = malloc(capacity);
    for (size_t got; (got = fread(bytes + length, 1, capacity - length, f)) > 0;)
        if ((length += got) == capacity) bytes = realloc(bytes, capacity *= 2);
    fclose(f);
    *size = length;
    return bytes;
}

bool write_file(const char *path, const void *bytes, size_t size) {
    FILE *f = open_file(path, "wb");
    if (!f) return false;
    bool ok = fwrite(bytes, 1, size, f) == size;
    return fclose(f) == 0 && ok;
}

bool exists(const char *path) {
#if defined(_WIN32)
    // A folder too, which fopen cannot open there.
    wide_buffer w;
    return GetFileAttributesW(wide(path, w)) != INVALID_FILE_ATTRIBUTES;
#else
    FILE *f = open_file(path, "rb");
    if (f) fclose(f);
    return f != nullptr;
#endif
}

void make_folder(const char *path) {
#if defined(_WIN32)
    wide_buffer w;
    CreateDirectoryW(wide(path, w), nullptr);
#else
    mkdir(path, 0755);
#endif
}

bool holds(const char *path, const void *bytes, size_t size) {
    size_t got;
    uint8_t *read = read_file(path, &got);
    bool same = read && got == size && memcmp(read, bytes, size) == 0;
    if (!same) printf("    %s does not hold what it should\n", path);
    free(read);
    return same;
}

bool same_file(const char *a, const char *b) {
    size_t size;
    uint8_t *bytes = read_file(a, &size);
    bool same = bytes && holds(b, bytes, size);
    free(bytes);
    return same;
}

uint32_t read_be32(const uint8_t *at) {
    return (uint32_t)at[0] << 24 | (uint32_t)at[1] << 16 | (uint32_t)at[2] << 8 | (uint32_t)at[3];
}

bool png_of_size(const uint8_t *png, size_t size, uint32_t pixels) {
    bool ok = size >= 24 && memcmp(png, "\x89PNG\r\n\x1a\n", 8) == 0 && memcmp(png + 12, "IHDR", 4) == 0 &&
              read_be32(png + 16) == pixels && read_be32(png + 20) == pixels;
    if (!ok) printf("    not a PNG of %u px\n", pixels);
    return ok;
}

// ---- Mach-O, PE and ELF

static void put_le16(uint8_t *at, uint16_t value) {
    at[0] = (uint8_t)value, at[1] = (uint8_t)(value >> 8);
}

static void put_le32(uint8_t *at, uint32_t value) {
    put_le16(at, (uint16_t)value), put_le16(at + 2, (uint16_t)(value >> 16));
}

static void put_le64(uint8_t *at, uint64_t value) {
    put_le32(at, (uint32_t)value), put_le32(at + 4, (uint32_t)(value >> 32));
}

bool write_macho(const char *path, uint32_t cpu, uint32_t file_type, const char *library) {
    uint8_t bytes[512] = {};
    put_le32(bytes, 0xfeedfacf);
    put_le32(bytes + 4, cpu);
    put_le32(bytes + 12, file_type);
    size_t size = 32;
    if (library) {
        // LC_LOAD_DYLIB: its kind and size, its name's offset, a timestamp and two versions, then the name, padded
        // to 8 bytes.
        size_t command_size = (24 + strlen(library) + 1 + 7) / 8 * 8;
        put_le32(bytes + 16, 1);
        put_le32(bytes + 20, (uint32_t)command_size);
        put_le32(bytes + 32, 0x0c);
        put_le32(bytes + 36, (uint32_t)command_size);
        put_le32(bytes + 40, 24);
        memcpy(bytes + 56, library, strlen(library));
        size += command_size;
    }
    return write_file(path, bytes, size);
}

bool write_pe(const char *path, uint16_t machine, bool dll, const char *import) {
    uint8_t bytes[0x400] = {'M', 'Z'};
    put_le32(bytes + 0x3c, 0x40);
    // The PE header: its machine, one section, a 240-byte optional header, and executable, large address aware, and
    // a DLL where dll.
    memcpy(bytes + 0x40, "PE\0\0", 4);
    put_le16(bytes + 0x44, machine);
    put_le16(bytes + 0x46, 1);
    put_le16(bytes + 0x54, 240);
    put_le16(bytes + 0x56, 0x0022 | (dll ? 0x2000 : 0));
    // The optional header, PE32+, with 16 data directories, the import table's the second.
    uint8_t *optional = bytes + 0x58;
    put_le16(optional, 0x20b);
    put_le32(optional + 108, 16);
    // .idata: 0x200 bytes at address 0x1000, from offset 0x200 in the file.
    uint8_t *section = optional + 240;
    memcpy(section, ".idata", 6);
    put_le32(section + 8, 0x200);
    put_le32(section + 12, 0x1000);
    put_le32(section + 16, 0x200);
    put_le32(section + 20, 0x200);
    if (import) {
        put_le32(optional + 120, 0x1000);
        put_le32(optional + 124, 40);
        // A descriptor naming the DLL at 0x1040, then one of zeros.
        put_le32(bytes + 0x200 + 12, 0x1040);
        memcpy(bytes + 0x240, import, strlen(import));
    }
    return write_file(path, bytes, sizeof bytes);
}

bool write_elf(const char *path, int elf_class, uint16_t machine, uint16_t type, bool interpreter, const char *needed,
               const char *runpath) {
    uint8_t bytes[0x400] = {0x7f, 'E', 'L', 'F', (uint8_t)elf_class, 1, 1};
    put_le16(bytes + 16, type);
    put_le16(bytes + 18, machine);
    put_le32(bytes + 20, 1);
    // Three program headers, of 56 bytes, after the 64 of the header.
    put_le64(bytes + 32, 64);
    put_le16(bytes + 52, 64);
    put_le16(bytes + 54, 56);
    put_le16(bytes + 56, 3);
    // The whole file loaded at 0x400000.
    uint8_t *load = bytes + 64;
    put_le32(load, 1);
    put_le64(load + 16, 0x400000);
    put_le64(load + 32, sizeof bytes);
    put_le64(load + 40, sizeof bytes);
    // The dynamic section at 0x200, its strings at 0x300, and the interpreter's path at 0x380.
    uint8_t *dynamic = bytes + 0x200, *strings = bytes + 0x300;
    size_t entries = 0, string_size = 1;
    const char *named[] = {needed, runpath};
    const uint64_t tags[] = {1, 29};
    for (int i = 0; i < 2; i++) {
        if (!named[i]) continue;
        put_le64(dynamic + 16 * entries, tags[i]);
        put_le64(dynamic + 16 * entries++ + 8, string_size);
        memcpy(strings + string_size, named[i], strlen(named[i]));
        string_size += strlen(named[i]) + 1;
    }
    if (entries) {
        put_le64(dynamic + 16 * entries, 5);
        put_le64(dynamic + 16 * entries++ + 8, 0x400300);
        uint8_t *header = bytes + 64 + 56;
        put_le32(header, 2);
        put_le64(header + 8, 0x200);
        put_le64(header + 16, 0x400200);
        put_le64(header + 32, 16 * (entries + 1));
    }
    if (interpreter) {
        static const char interpreter_path[] = "/lib64/ld-linux-x86-64.so.2";
        uint8_t *header = bytes + 64 + 2 * 56;
        put_le32(header, 3);
        put_le64(header + 8, 0x380);
        put_le64(header + 32, sizeof interpreter_path);
        memcpy(bytes + 0x380, interpreter_path, sizeof interpreter_path);
    }
    return write_file(path, bytes, sizeof bytes);
}

// ---- a scratch folder per test, removed at its end

path_buffer scratch_root;
static path_buffer made[64];
static int made_count;

// Makes a new folder for the test, with a space in its name for the command line to quote.
void scratch(void) {
#if defined(_WIN32)
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    char root[4 * MAX_PATH];
    WideCharToMultiByte(CP_UTF8, 0, temp, -1, root, sizeof root, nullptr, nullptr);
    unsigned long id = GetCurrentProcessId();
#else
    const char *root = getenv("TMPDIR");
    if (!root || !root[0]) root = "/tmp";
    unsigned long id = (unsigned long)getpid();
#endif
    size_t length = strlen(root);
    const char *separator = root[length - 1] == '/' || root[length - 1] == '\\' ? "" : "/";
    static int count;
    snprintf(scratch_root, sizeof scratch_root, "%s%scogtool test %lu-%d", root, separator, id, count++);
    make_folder(scratch_root);
    made_count = 0;
}

// The path of name in the scratch folder; a name ending in "/" is a folder, made here.
const char *in_scratch(const char *name) {
    char *path = made[made_count++ % (sizeof made / sizeof *made)];
    snprintf(path, sizeof(path_buffer), "%s/%s", scratch_root, name);
    size_t length = strlen(path);
    if (path[length - 1] == '/') {
        path[length - 1] = '\0';
        make_folder(path);
    }
    return path;
}

void remove_scratch(void) {
    // cogtool's own, which bundles replace an app with.
    system_remove_tree(scratch_root);
}

// ---- running cogtool

// Whether a run failed with exit code 1 or 2 and one line of output, "cogtool: " and the message.
bool failed_in_one_line(const struct test_child *child, int exit_code) {
    const char *newline = strchr(child->output, '\n');
    bool ok = child->exit_code == exit_code && strncmp(child->output, "cogtool: ", 9) == 0 && newline &&
              newline[1] == '\0';
    if (!ok) printf("    exit %d, output \"%s\"\n", child->exit_code, child->output);
    return ok;
}

// The fixture folder's path, given by the build.
const char *fixture(void) {
    return test_arg(1);
}

