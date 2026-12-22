// cogtool's system file on macOS and Linux (cogtool.h), whose paths are bytes already.

// fileno, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "cogtool.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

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

char *system_make_full_path(const char *path) {
    char *current_folder = path[0] == '/' ? nullptr : getcwd(nullptr, 0);
    char *full_path = join(current_folder ? current_folder : "", path);
    free(current_folder);
    return full_path;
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

// The command, as a line naming what failed, from allocate.
static char *make_command_line(const char *const *argv) {
    size_t length = 1;
    for (const char *const *arg = argv; *arg; arg++) length += strlen(*arg) + 1;
    char *line = allocate(length);
    line[0] = '\0';
    for (const char *const *arg = argv; *arg; arg++) strcat(strcat(line, arg == argv ? "" : " "), *arg);
    return line;
}

// Runs the program at argv[0], with its arguments up to a NULL, and waits for it: its wait status. Its input and output
// are cogtool's, or /dev/null where quiet.
static int run_and_wait(const char *const *argv, bool quiet) {
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    if (quiet) {
        posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
        posix_spawn_file_actions_addopen(&actions, 1, "/dev/null", O_WRONLY, 0);
        posix_spawn_file_actions_adddup2(&actions, 1, 2);
    }
    pid_t pid;
    int error = posix_spawn(&pid, argv[0], &actions, nullptr, (char *const *)argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    if (error) fail("%s: cannot run it: %s", argv[0], strerror(error));
    int status;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR) fail("%s: cannot wait for it: %s", argv[0], strerror(errno));
    return status;
}

void system_run(const char *const *argv) {
    int status = run_and_wait(argv, false);
    if (!WIFEXITED(status)) fail("%s: ended by signal %d", make_command_line(argv), WTERMSIG(status));
    if (WEXITSTATUS(status) != 0) fail("%s: exited with %d", make_command_line(argv), WEXITSTATUS(status));
}

bool system_run_quietly(const char *const *argv) {
    int status = run_and_wait(argv, true);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

#if defined(__APPLE__)
bool system_run_reading(const char *const *argv, char **output) {
    int pipe_ends[2];
    if (pipe(pipe_ends) != 0) fail("%s: cannot run it: %s", argv[0], strerror(errno));
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&actions, pipe_ends[1], 1);
    posix_spawn_file_actions_addopen(&actions, 2, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addclose(&actions, pipe_ends[0]);
    posix_spawn_file_actions_addclose(&actions, pipe_ends[1]);
    pid_t pid;
    int error = posix_spawn(&pid, argv[0], &actions, nullptr, (char *const *)argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    close(pipe_ends[1]);
    if (error) fail("%s: cannot run it: %s", argv[0], strerror(error));
    // Its output to its end, then its exit.
    size_t length = 0, capacity = 4096;
    char *text = allocate(capacity);
    for (;;) {
        if (capacity - length < 2) text = reallocate(text, capacity *= 2);
        ssize_t got = read(pipe_ends[0], text + length, capacity - length - 1);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) break;
        length += (size_t)got;
    }
    close(pipe_ends[0]);
    text[length] = '\0';
    *output = text;
    int status;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR) fail("%s: cannot wait for it: %s", argv[0], strerror(errno));
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
#endif

char *system_find_program(const char *name) {
    const char *list = getenv("PATH");
    for (const char *at = list ? list : ""; *at;) {
        size_t length = strcspn(at, ":");
        // An empty entry is the current folder.
        char *folder = length ? allocate(length + 1) : join("", ".");
        if (length) memcpy(folder, at, length), folder[length] = '\0';
        char *path = join(folder, name);
        free(folder);
        if (system_kind(path) == entry_file && access(path, X_OK) == 0) return path;
        free(path);
        at += length + (at[length] == ':');
    }
    return nullptr;
}

const char *system_home(void) {
    const char *home = getenv("HOME");
    return home && home[0] ? home : nullptr;
}

const char *system_error(void) {
    return strerror(errno);
}
