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
    FILE *f = open_file(path, "rb");
    if (f) fclose(f);
    return f != nullptr;
}

void make_folder(const char *path) {
#if defined(_WIN32)
    wide_buffer w;
    CreateDirectoryW(wide(path, w), nullptr);
#else
    mkdir(path, 0755);
#endif
}

// ---- Mach-O

static void put_le32(uint8_t *at, uint32_t value) {
    at[0] = (uint8_t)value, at[1] = (uint8_t)(value >> 8), at[2] = (uint8_t)(value >> 16), at[3] = (uint8_t)(value >> 24);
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

