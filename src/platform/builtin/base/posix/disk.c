// The disk file systems' system calls on Linux, Android, macOS and iOS (base.h's Disks): POSIX I/O, behind
// native/disk.c's backend. Each system's folders and names' case are in its own folder.

// fstatat, strerror_r's POSIX form and O_CLOEXEC, which glibc declares under -std=c23 only when asked, before the
// first header.
#define _DEFAULT_SOURCE

#include "platform/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// The system's reason for error.
static void describe(int error, char reason[static cog_disk_reason_size]) {
    if (strerror_r(error, reason, cog_disk_reason_size) != 0) snprintf(reason, cog_disk_reason_size, "error %d", error);
}

// What error comes to: not found for a missing name, else failed, with the system's reason.
static cog_fs_result result_of_error(int error, char reason[static cog_disk_reason_size]) {
    describe(error, reason);
    return error == ENOENT || error == ENOTDIR ? COG_FS_NOT_FOUND : COG_FS_ERROR;
}

char *cog_disk_home_folder(const char *call, const char *under) {
    const char *home = getenv("HOME");
    char buffer[4096];
    struct passwd entry, *found = nullptr;
    if (!home || !*home) {
        int error = getpwuid_r(getuid(), &entry, buffer, sizeof buffer, &found);
        if (!found || !found->pw_dir || !*found->pw_dir) {
            char reason[cog_disk_reason_size] = "it has no entry for the user";
            if (error) describe(error, reason);
            core_api->fail_at_call(call, "HOME is not set, and the user database gives no home folder: %s", reason);
            return nullptr;
        }
        home = found->pw_dir;
    }
    size_t length = strlen(home);
    while (length > 0 && home[length - 1] == '/') length--;
    size_t size = length + 1 + strlen(under) + 1;
    char *folder = core_api->alloc(size);
    snprintf(folder, size, "%.*s/%s", (int)length, home, under);
    return folder;
}

cog_fs_result cog_disk_open_file(const char *full, cog_disk_file *file, cog_disk_stamp *stamp,
                                 char reason[cog_disk_reason_size]) {
    int fd = open(full, O_RDONLY | O_CLOEXEC);
    struct stat info;
    int error = fd < 0 || fstat(fd, &info) != 0 ? errno : S_ISDIR(info.st_mode) ? EISDIR : 0;
    if (error) {
        if (fd >= 0) close(fd);
        return result_of_error(error, reason);
    }
#if defined(__APPLE__)
    struct timespec modified = info.st_mtimespec;
#else
    struct timespec modified = info.st_mtim;
#endif
    *file = (cog_disk_file){fd};
    *stamp = (cog_disk_stamp){(uint64_t)info.st_size,
                              (uint64_t)modified.tv_sec * 1000000000 + (uint64_t)modified.tv_nsec};
    return COG_FS_OK;
}

cog_fs_result cog_disk_read_open_file(cog_disk_file file, uint64_t offset, void *bytes, size_t size, size_t *got,
                                      char reason[cog_disk_reason_size]) {
    for (*got = 0; *got < size;) {
        ssize_t n = pread((int)file.handle, (char *)bytes + *got, size - *got, (off_t)(offset + *got));
        if (n > 0) *got += (size_t)n;
        else if (n == 0) break;
        else if (errno != EINTR) return result_of_error(errno, reason);
    }
    return COG_FS_OK;
}

void cog_disk_close_file(cog_disk_file file) {
    close((int)file.handle);
}

cog_fs_result cog_disk_stat_file(const char *full, cog_fs_entry *info, char reason[cog_disk_reason_size]) {
    struct stat got;
    if (stat(full, &got) != 0) return result_of_error(errno, reason);
    bool directory = S_ISDIR(got.st_mode);
    *info = (cog_fs_entry){.is_directory = directory, .size = directory ? 0 : (uint64_t)got.st_size};
    return COG_FS_OK;
}

cog_fs_result cog_disk_list_folder(const char *full, cog_fs_entry **entries, uint32_t *count,
                                   char reason[cog_disk_reason_size]) {
    DIR *folder = opendir(full);
    if (!folder) return result_of_error(errno, reason);
    uint32_t capacity = 0;
    cog_arena *names = core_api->get_thread_arena();
    // readdir ends with NULL, setting errno only where it fails.
    for (struct dirent *e; errno = 0, (e = readdir(folder));) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        // A link to nothing, or a name gone since, is left out.
        struct stat info;
        if (fstatat(dirfd(folder), e->d_name, &info, 0) != 0) continue;
        if (*count == capacity) {
            capacity = capacity ? capacity * 2 : 32;
            *entries = core_api->realloc(*entries, capacity * sizeof **entries);
        }
        size_t length = strlen(e->d_name);
        char *name = core_api->arena_alloc(names, length + 1, 1);
        memcpy(name, e->d_name, length + 1);
        bool directory = S_ISDIR(info.st_mode);
        (*entries)[(*count)++] = (cog_fs_entry){name, directory, directory ? 0 : (uint64_t)info.st_size};
    }
    int error = errno;
    closedir(folder);
    return error ? result_of_error(error, reason) : COG_FS_OK;
}

cog_fs_result cog_disk_write_new_file(const char *full, cog_bytes data, char reason[cog_disk_reason_size]) {
    int fd = open(full, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (fd < 0) return result_of_error(errno, reason);
    int error = 0;
    for (size_t put = 0; !error && put < data.size;) {
        ssize_t written = write(fd, (const char *)data.ptr + put, data.size - put);
        if (written >= 0) put += (size_t)written;
        else if (errno != EINTR) error = errno;
    }
    if (!error && fsync(fd) != 0) error = errno;
    if (close(fd) != 0 && !error) error = errno;
    if (!error) return COG_FS_OK;
    unlink(full);
    // A missing name now is no missing folder: it was there when the file was made.
    describe(error, reason);
    return COG_FS_ERROR;
}

cog_fs_result cog_disk_rename_file(const char *from, const char *to, char reason[cog_disk_reason_size]) {
    return rename(from, to) == 0 ? COG_FS_OK : result_of_error(errno, reason);
}

cog_fs_result cog_disk_remove_file(const char *full, char reason[cog_disk_reason_size]) {
    return remove(full) == 0 ? COG_FS_OK : result_of_error(errno, reason);
}

void cog_disk_make_folder(const char *full) {
    mkdir(full, 0755);
}

unsigned long cog_disk_process_id(void) {
    return (unsigned long)getpid();
}

const char *cog_disk_path_problem(const char *) {
    return nullptr;
}
