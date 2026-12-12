// cogtool's tests' shared helpers (scratch.h).

// getenv and getpid, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "scratch.h"

#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#else
#include <dirent.h>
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

// Removes the file or the folder at path, and everything in it.
static void remove_tree(const char *path) {
#if defined(_WIN32)
    wide_buffer w;
    if (DeleteFileW(wide(path, w))) return;
    path_buffer pattern;
    snprintf(pattern, sizeof pattern, "%s/*", path);
    WIN32_FIND_DATAW found;
    HANDLE find = FindFirstFileW(wide(pattern, w), &found);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(found.cFileName, L".") == 0 || wcscmp(found.cFileName, L"..") == 0) continue;
            char name[4 * MAX_PATH];
            WideCharToMultiByte(CP_UTF8, 0, found.cFileName, -1, name, sizeof name, nullptr, nullptr);
            path_buffer inside;
            snprintf(inside, sizeof inside, "%s/%s", path, name);
            remove_tree(inside);
        } while (FindNextFileW(find, &found));
        FindClose(find);
    }
    RemoveDirectoryW(wide(path, w));
#else
    if (unlink(path) == 0) return;
    DIR *dir = opendir(path);
    if (dir) {
        for (struct dirent *d; (d = readdir(dir));) {
            if (strcmp(d->d_name, ".") == 0 || strcmp(d->d_name, "..") == 0) continue;
            path_buffer inside;
            snprintf(inside, sizeof inside, "%s/%s", path, d->d_name);
            remove_tree(inside);
        }
        closedir(dir);
    }
    rmdir(path);
#endif
}

void remove_scratch(void) {
    remove_tree(scratch_root);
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

