// cogtool's system file on macOS and Linux (cogtool.h), whose paths are bytes already.

// fileno, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "cogtool.h"

#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

char **system_start(int *, char **argv) {
    return argv;
}

entry *system_list(const char *folder, size_t *count) {
    DIR *dir = opendir(folder);
    if (!dir) fail("%s: cannot list it: %s", folder, system_error());
    entry *entries = nullptr;
    size_t capacity = 0;
    *count = 0;
    for (;;) {
        errno = 0;
        struct dirent *d = readdir(dir);
        if (!d) break;
        if (d->d_name[0] == '.') continue;
        char *path = join(folder, d->d_name);
        struct stat info;
        if (stat(path, &info) != 0) fail("%s: cannot read it: %s", path, system_error());
        free(path);
        entries = grow(entries, &capacity, *count, sizeof *entries);
        char *name = join("", d->d_name);
        entry_kind kind = S_ISREG(info.st_mode) ? entry_file : S_ISDIR(info.st_mode) ? entry_folder : entry_other;
        entries[(*count)++] = (entry){name, kind, kind == entry_file ? (uint64_t)info.st_size : 0};
    }
    if (errno) fail("%s: cannot list it: %s", folder, system_error());
    closedir(dir);
    return entries;
}

entry_kind system_kind(const char *path) {
    struct stat info;
    if (stat(path, &info) != 0) return entry_missing;
    return S_ISREG(info.st_mode) ? entry_file : S_ISDIR(info.st_mode) ? entry_folder : entry_other;
}

bool system_make_folder(const char *path) {
    return mkdir(path, 0755) == 0 || errno == EEXIST;
}

FILE *system_open(const char *path, const char *mode) {
    return fopen(path, mode);
}

bool system_size(FILE *file, uint64_t *size) {
    struct stat info;
    if (fstat(fileno(file), &info) != 0) return false;
    *size = (uint64_t)info.st_size;
    return true;
}

bool system_replace(const char *from, const char *to) {
    return rename(from, to) == 0;
}

void system_remove(const char *path) {
    remove(path);
}

bool system_remove_tree(const char *path) {
    struct stat info;
    if (lstat(path, &info) != 0) return false;
    if (!S_ISDIR(info.st_mode)) return unlink(path) == 0;
    DIR *dir = opendir(path);
    if (!dir) return false;
    bool ok = true;
    for (;;) {
        errno = 0;
        struct dirent *d = readdir(dir);
        if (!d) {
            ok = ok && errno == 0;
            break;
        }
        if (strcmp(d->d_name, ".") == 0 || strcmp(d->d_name, "..") == 0) continue;
        char *inside = join(path, d->d_name);
        ok = system_remove_tree(inside);
        free(inside);
        if (!ok) break;
    }
    int error = errno;
    closedir(dir);
    errno = error;
    return ok && rmdir(path) == 0;
}

bool system_make_executable(const char *path) {
    return chmod(path, 0755) == 0;
}

const char *system_error(void) {
    return strerror(errno);
}
