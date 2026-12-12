// The disk file systems on Linux, macOS and iOS: a folder read and written with POSIX I/O, each operation a background
// job item, so no call blocks (api.md, File systems; architecture.md, Files). Each system gives its folders through
// platform.h; Android's come with its own ticket.
//
// A missing name answers not found; any other error of the system fails, logged with the path and the system's
// reason. Each name the game gave must match the one on disk exactly, or the path answers not found: Linux's disks
// see to it, and the names on Apple's, which ignore case by default, are checked (cog_disk_same_case).
//
// A read's bytes are held by its request until the file space releases them. A write goes to a hidden file beside its
// target, renamed over it once written, so a save is never left half written.

// fstatat, strerror_r's POSIX form and O_CLOEXEC, which glibc declares under -std=c23 only when asked, before the
// first header.
#define _DEFAULT_SOURCE

#include "platform/platform.h"
#include "core/core.h"
#include "cog.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef enum operation { operation_read, operation_stat, operation_list, operation_write, operation_remove } operation;

static const char *const operation_names[] = {
    [operation_read] = "read",    [operation_stat] = "stat",     [operation_list] = "list",
    [operation_write] = "write", [operation_remove] = "remove",
};

// A read's bytes, held until the file space releases them.
typedef struct held_read {
    uint64_t request;
    void *bytes;
} held_read;

typedef struct disk {
    char *folder;   // the system's folder, then the app's and the root, without a trailing slash
    size_t checked; // where in folder the names the game gave start: those the case check covers
    cog_mutex lock; // guards the reads held
    held_read *held;
    uint32_t held_count, held_capacity;
} disk;

// One operation, run as a background job item.
typedef struct task {
    disk *disk;
    cog_fs_request request;
    operation operation;
    const char *path; // valid until completed
    cog_bytes data;   // a write's, valid until completed
} task;

// ---- paths

// A copy of the first length bytes of text, from cog_alloc.
static char *copy(const char *text, size_t length) {
    char *c = cog_alloc(length + 1);
    memcpy(c, text, length);
    c[length] = '\0';
    return c;
}

// folder and name joined by a slash, or folder alone for an empty name, from cog_alloc. folder may be "", the root's.
static char *join(const char *folder, const char *name) {
    size_t f = strlen(folder), n = strlen(name);
    while (n > 0 && name[n - 1] == '/') n--;
    if (n == 0) return copy(folder, f);
    char *joined = cog_alloc(f + 1 + n + 1);
    memcpy(joined, folder, f);
    joined[f] = '/';
    memcpy(joined + f + 1, name, n);
    joined[f + 1 + n] = '\0';
    return joined;
}

// The system's reason for error.
static void describe(int error, char reason[static 256]) {
    if (strerror_r(error, reason, 256) != 0) snprintf(reason, 256, "error %d", error);
}

char *cog_disk_home_folder(const char *call, const char *under) {
    const char *home = getenv("HOME");
    char buffer[4096];
    struct passwd entry, *found = nullptr;
    if (!home || !*home) {
        int error = getpwuid_r(getuid(), &entry, buffer, sizeof buffer, &found);
        if (!found || !found->pw_dir || !*found->pw_dir) {
            char reason[256] = "it has no entry for the user";
            if (error) describe(error, reason);
            cog_fail_at_call(call, "HOME is not set, and the user database gives no home folder: %s", reason);
            return nullptr;
        }
        home = found->pw_dir;
    }
    size_t length = strlen(home);
    while (length > 0 && home[length - 1] == '/') length--;
    char *trimmed = copy(home, length), *folder = join(trimmed, under);
    cog_free(trimmed);
    return folder;
}

// ---- running an operation

// Completes request, operation's, with result and nothing more.
static void complete(cog_fs_request request, operation operation, cog_fs_result result) {
    switch (operation) {
    case operation_read: cog_fs_complete_read(request, result, (cog_bytes){}); break;
    case operation_stat: cog_fs_complete_stat(request, result, (cog_fs_entry){}); break;
    case operation_list: cog_fs_complete_list(request, result, nullptr, 0); break;
    case operation_write:
    case operation_remove: cog_fs_complete(request, result); break;
    }
}

// Completes request, operation's on full, as the system's error says: not found for a missing name, but for a write,
// which makes it; failed for any other, logged with the path and the reason.
static void fail(cog_fs_request request, operation operation, const char *full, int error) {
    if ((error == ENOENT || error == ENOTDIR) && operation != operation_write) {
        complete(request, operation, COG_FS_NOT_FOUND);
        return;
    }
    char reason[256];
    describe(error, reason);
    cog_fail_later("\"%s\": could not %s it: %s", full, operation_names[operation], reason);
    complete(request, operation, COG_FS_ERROR);
}

static void read_file(disk *d, cog_fs_request request, const char *full) {
    int fd = open(full, O_RDONLY | O_CLOEXEC);
    struct stat info;
    int error = fd < 0 || fstat(fd, &info) != 0 ? errno : S_ISDIR(info.st_mode) ? EISDIR : 0;
    size_t size = error ? 0 : (size_t)info.st_size, got = 0;
    char *bytes = size > 0 ? cog_alloc(size) : nullptr;
    while (got < size) {
        ssize_t n = read(fd, bytes + got, size - got);
        if (n > 0) got += (size_t)n;
        else if (n == 0) break; // shorter than it was
        else if (errno != EINTR) {
            error = errno;
            break;
        }
    }
    if (fd >= 0) close(fd);
    if (error) {
        cog_free(bytes);
        fail(request, operation_read, full, error);
        return;
    }
    cog_mutex_lock(&d->lock);
    if (d->held_count == d->held_capacity) {
        d->held_capacity = d->held_capacity ? d->held_capacity * 2 : 16;
        d->held = cog_realloc(d->held, d->held_capacity * sizeof *d->held);
    }
    d->held[d->held_count++] = (held_read){request.id, bytes};
    cog_mutex_unlock(&d->lock);
    cog_fs_complete_read(request, COG_FS_OK, (cog_bytes){bytes, got});
}

static void stat_file(cog_fs_request request, const char *full) {
    struct stat info;
    if (stat(full, &info) != 0) {
        fail(request, operation_stat, full, errno);
        return;
    }
    bool directory = S_ISDIR(info.st_mode);
    cog_fs_complete_stat(request, COG_FS_OK,
                         (cog_fs_entry){.is_directory = directory, .size = directory ? 0 : (uint64_t)info.st_size});
}

static void list_folder(cog_fs_request request, const char *full) {
    DIR *folder = opendir(full);
    if (!folder) {
        fail(request, operation_list, full, errno);
        return;
    }
    cog_fs_entry *entries = nullptr;
    uint32_t count = 0, capacity = 0;
    cog_arena *names = cog_get_thread_arena();
    // readdir ends with NULL, setting errno only where it fails.
    for (struct dirent *e; errno = 0, (e = readdir(folder));) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        // A link to nothing, or a name gone since, is left out.
        struct stat info;
        if (fstatat(dirfd(folder), e->d_name, &info, 0) != 0) continue;
        if (count == capacity) {
            capacity = capacity ? capacity * 2 : 32;
            entries = cog_realloc(entries, capacity * sizeof *entries);
        }
        size_t length = strlen(e->d_name);
        char *name = cog_arena_alloc(names, length + 1, 1);
        memcpy(name, e->d_name, length + 1);
        bool directory = S_ISDIR(info.st_mode);
        entries[count++] = (cog_fs_entry){name, directory, directory ? 0 : (uint64_t)info.st_size};
    }
    int error = errno;
    closedir(folder);
    if (error) fail(request, operation_list, full, error);
    else cog_fs_complete_list(request, COG_FS_OK, entries, count);
    cog_free(entries);
}

// Makes the folders full lies in, those missing. What fails to be made, the write that follows reports.
static void make_folders(char *full) {
    for (char *slash = strchr(full + 1, '/'); slash; slash = strchr(slash + 1, '/')) {
        *slash = '\0';
        mkdir(full, 0755);
        *slash = '/';
    }
}

static void write_file(cog_fs_request request, char *full, cog_bytes data) {
    // The hidden file beside it: ".<name>.cog-<process>-<count>".
    static uint32_t writes;
    uint32_t n = __atomic_add_fetch(&writes, 1, __ATOMIC_RELAXED);
    char *slash = strrchr(full, '/');
    size_t folder = slash ? (size_t)(slash - full) + 1 : 0;
    size_t size = strlen(full) + 64;
    char *hidden = cog_alloc(size);
    snprintf(hidden, size, "%.*s.%s.cog-%ld-%u", (int)folder, full, full + folder, (long)getpid(), n);
    constexpr int flags = O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC;
    int fd = open(hidden, flags, 0644);
    // Its folders are made on the first write.
    if (fd < 0 && errno == ENOENT) {
        make_folders(full);
        fd = open(hidden, flags, 0644);
    }
    int error = fd < 0 ? errno : 0;
    for (size_t put = 0; !error && put < data.size;) {
        ssize_t written = write(fd, (const char *)data.ptr + put, data.size - put);
        if (written >= 0) put += (size_t)written;
        else if (errno != EINTR) error = errno;
    }
    if (!error && fsync(fd) != 0) error = errno;
    if (fd >= 0 && close(fd) != 0 && !error) error = errno;
    if (!error && rename(hidden, full) != 0) error = errno;
    if (error && fd >= 0) unlink(hidden);
    cog_free(hidden);
    if (error) fail(request, operation_write, full, error);
    else cog_fs_complete(request, COG_FS_OK);
}

static void remove_file(cog_fs_request request, const char *full) {
    if (remove(full) == 0) cog_fs_complete(request, COG_FS_OK);
    else fail(request, operation_remove, full, errno);
}

static bool run(void *payload, uint32_t) {
    task t = *(task *)payload;
    cog_free(payload);
    char *full = join(t.disk->folder, t.path);
    if (!cog_disk_same_case(full, t.disk->checked)) {
        // A write would land on the name that differs, so it fails instead.
        bool write = t.operation == operation_write;
        if (write) cog_fail_later("\"%s\": could not write it: a name in it differs in case from the disk's", full);
        complete(t.request, t.operation, write ? COG_FS_ERROR : COG_FS_NOT_FOUND);
        cog_free(full);
        return true;
    }
    switch (t.operation) {
    case operation_read: read_file(t.disk, t.request, full); break;
    case operation_stat: stat_file(t.request, full); break;
    case operation_list: list_folder(t.request, full); break;
    case operation_write: write_file(t.request, full, t.data); break;
    case operation_remove: remove_file(t.request, full); break;
    }
    cog_free(full);
    return true;
}

// ---- the callbacks

// Starts operation as a background job, released at once: nothing asks about it.
static void start(void *payload, cog_fs_request request, operation operation, const char *path, cog_bytes data) {
    task *t = cog_alloc(sizeof *t);
    *t = (task){payload, request, operation, path, data};
    cog_job_release(cog_job_run(run, t, 1, COG_JOB_BACKGROUND));
}

static void disk_read(void *payload, cog_fs_request request, const char *path) {
    start(payload, request, operation_read, path, (cog_bytes){});
}

static void disk_stat(void *payload, cog_fs_request request, const char *path) {
    start(payload, request, operation_stat, path, (cog_bytes){});
}

static void disk_list(void *payload, cog_fs_request request, const char *path) {
    start(payload, request, operation_list, path, (cog_bytes){});
}

static void disk_write(void *payload, cog_fs_request request, const char *path, cog_bytes data) {
    start(payload, request, operation_write, path, data);
}

static void disk_remove(void *payload, cog_fs_request request, const char *path) {
    start(payload, request, operation_remove, path, (cog_bytes){});
}

static void disk_release(void *payload, cog_fs_request request) {
    disk *d = payload;
    void *bytes = nullptr;
    cog_mutex_lock(&d->lock);
    for (uint32_t i = 0; i < d->held_count; i++) {
        if (d->held[i].request != request.id) continue;
        bytes = d->held[i].bytes;
        d->held[i] = d->held[--d->held_count];
        break;
    }
    cog_mutex_unlock(&d->lock);
    cog_free(bytes);
}

// The file space calls it once every read's bytes are released, so none is held.
static void disk_destroy(void *payload) {
    disk *d = payload;
    cog_free(d->held);
    cog_free(d->folder);
    cog_free(d);
}

static const cog_fs_writer disk_writer = {
    {disk_read, disk_stat, disk_list, disk_release, disk_destroy},
    disk_write,
    disk_remove,
};

// ---- creating

// Whether name, given as what, may be one: never NULL, nor starting with "/", nor holding ".."; an app name also never
// empty nor holding "/". Fails call with the reason if not.
static bool name_ok(const char *call, const char *what, const char *name, bool app) {
    const char *wrong = !name                         ? "is NULL"
                        : app && !*name               ? "is empty"
                        : name[0] == '/'              ? "may not start with \"/\""
                        : strstr(name, "..")          ? "may not contain \"..\""
                        : app && strchr(name, '/')    ? "may not contain \"/\""
                                                      : nullptr;
    if (!wrong) return true;
    if (name) cog_fail_at_call(call, "\"%s\": the %s %s", name, what, wrong);
    else cog_fail_at_call(call, "the %s %s", what, wrong);
    return false;
}

// A disk over base, a system's folder from cog_alloc, which it takes, then app's folder unless NULL, then root.
static disk *new_disk(char *base, const char *app, const char *root) {
    disk *d = cog_alloc_zero(sizeof *d);
    d->checked = strlen(base);
    if (app) {
        char *in_app = join(base, app);
        cog_free(base);
        base = in_app;
    }
    d->folder = join(base, root);
    cog_free(base);
    return d;
}

cog_fs cog_fs_create_disk(const char *root) {
    if (!name_ok(__func__, "root", root, false)) return (cog_fs){};
    char *base = cog_disk_files_folder(__func__);
    if (!base) return (cog_fs){};
    disk *d = new_disk(base, nullptr, root);
    return cog_fs_create(&disk_writer.reader, d);
}

cog_fs_rw cog_fs_rw_create_disk(const char *app_name, const char *root) {
    if (!app_name) app_name = "cog-engine";
    if (!name_ok(__func__, "app name", app_name, true) || !name_ok(__func__, "root", root, false)) return (cog_fs_rw){};
    char *base = cog_disk_user_folder(__func__);
    if (!base) return (cog_fs_rw){};
    disk *d = new_disk(base, app_name, root);
    return cog_fs_rw_create(&disk_writer, d);
}
