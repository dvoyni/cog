// What the tests of the disks and of the libraries loaded at run time share: files and folders made and removed by
// UTF-8 paths with "/" between names on every system, and a game's project in a temporary folder of its own, which its
// child process starts in to register folders of. Included after _DEFAULT_SOURCE is defined, which declares on glibc
// what it calls.

#pragma once

#include "test.h"

#include "cog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__APPLE__) || defined(__linux__) || defined(_WIN32)
#define HAS_DISKS 1
#if defined(_WIN32)
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif
#endif

#if HAS_DISKS

// The room a path is given here: more than MAX_PATH's 260 characters, which long paths pass.
constexpr size_t path_size = 4096;

// ---- files, in UTF-8 paths with "/" between names, on every system

#if defined(_WIN32)
// path for Windows' wide calls, absolute: after "\\?\", which lifts MAX_PATH's limit, with "\" between names; in out.
// Windows takes no path after "\\?\" as relative, so one that is goes after the current folder.
static inline const wchar_t *widen(const char *path, wchar_t out[path_size]) {
    wcscpy(out, L"\\\\?\\");
    size_t start = 4;
    if (path[0] != '/' && !strchr(path, ':')) {
        start += GetCurrentDirectoryW((DWORD)(path_size - start), out + start);
        out[start++] = L'\\';
    }
    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, out + start, (int)(path_size - start)) == 0) out[start] = L'\0';
    for (wchar_t *c = out + 4; *c; c++)
        if (*c == L'/') *c = L'\\';
    return out;
}

// wide's UTF-8 into out, with "/" between names.
static inline void narrow(const wchar_t *wide, char out[path_size]) {
    if (WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, (int)path_size, nullptr, nullptr) == 0) out[0] = '\0';
    for (char *c = out; *c; c++)
        if (*c == '\\') *c = '/';
}
#endif

static inline unsigned long process_id(void) {
#if defined(_WIN32)
    return GetCurrentProcessId();
#else
    return (unsigned long)getpid();
#endif
}

static inline FILE *open_file(const char *path, const char *mode) {
#if defined(_WIN32)
    wchar_t w[path_size], m[8];
    MultiByteToWideChar(CP_UTF8, 0, mode, -1, m, 8);
    return _wfopen(widen(path, w), m);
#else
    return fopen(path, mode);
#endif
}

static inline void make_folder(const char *path) {
#if defined(_WIN32)
    wchar_t w[path_size];
    CreateDirectoryW(widen(path, w), nullptr);
#else
    mkdir(path, 0755);
#endif
}

// Removes path, and all under it when it is a folder.
static inline void remove_tree(const char *path) {
    char inner[path_size];
#if defined(_WIN32)
    wchar_t w[path_size];
    DWORD attributes = GetFileAttributesW(widen(path, w));
    if (attributes == INVALID_FILE_ATTRIBUTES) return;
    if (!(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        DeleteFileW(w);
        return;
    }
    snprintf(inner, sizeof inner, "%s/*", path);
    wchar_t pattern[path_size];
    WIN32_FIND_DATAW found;
    HANDLE find = FindFirstFileW(widen(inner, pattern), &found);
    for (bool more = find != INVALID_HANDLE_VALUE; more; more = FindNextFileW(find, &found)) {
        if (wcscmp(found.cFileName, L".") == 0 || wcscmp(found.cFileName, L"..") == 0) continue;
        char name[path_size];
        narrow(found.cFileName, name);
        snprintf(inner, sizeof inner, "%s/%s", path, name);
        remove_tree(inner);
    }
    if (find != INVALID_HANDLE_VALUE) FindClose(find);
    RemoveDirectoryW(w);
#else
    DIR *folder = opendir(path);
    for (struct dirent *e; folder && (e = readdir(folder));) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        snprintf(inner, sizeof inner, "%s/%s", path, e->d_name);
        struct stat info;
        if (lstat(inner, &info) == 0 && S_ISDIR(info.st_mode)) remove_tree(inner);
        else remove(inner);
    }
    if (folder) closedir(folder);
    remove(path);
#endif
}

// Writes size bytes into the file path under folder, making the folders it lies in.
static inline void put_bytes(const char *folder, const char *path, const void *bytes, size_t size) {
    char full[path_size];
    snprintf(full, sizeof full, "%s/%s", folder, path);
    for (char *slash = strchr(full + 1, '/'); slash; slash = strchr(slash + 1, '/')) {
        *slash = '\0';
        make_folder(full);
        *slash = '/';
    }
    FILE *f = open_file(full, "wb");
    if (!f) return;
    fwrite(bytes, 1, size, f);
    fclose(f);
}

static inline void put_file(const char *folder, const char *path, const char *text) {
    put_bytes(folder, path, text, strlen(text));
}

// ---- the executable's folder, once find_exe_folder has found it

static char exe_folder[path_size];

// Finds the executable's folder once, into exe_folder.
static inline void find_exe_folder(void) {
    if (exe_folder[0]) return;
#if defined(_WIN32)
    wchar_t path[path_size];
    DWORD length = GetModuleFileNameW(nullptr, path, path_size);
    if (length == 0 || length == path_size) return;
    narrow(path, exe_folder);
#elif defined(__APPLE__)
    char path[path_size];
    uint32_t size = sizeof path;
    if (_NSGetExecutablePath(path, &size) != 0 || !realpath(path, exe_folder)) return;
#else
    ssize_t length = readlink("/proc/self/exe", exe_folder, sizeof exe_folder - 1);
    if (length <= 0) return;
    exe_folder[length] = '\0';
#endif
    *strrchr(exe_folder, '/') = '\0';
}

// ---- a game under development, a child process started from its project's root, a temporary folder of its own

#if defined(_WIN32)
#define SYSTEM "windows"
#elif defined(__ANDROID__)
#define SYSTEM "android"
#elif defined(__linux__)
#define SYSTEM "linux"
#elif TARGET_OS_IOS
#define SYSTEM "ios"
#else
#define SYSTEM "macos"
#endif

#if defined(__aarch64__)
#define CPU "aarch64"
#define OTHER_CPU "x86_64"
#else
#define CPU "x86_64"
#define OTHER_CPU "aarch64"
#endif

static char project[path_size];

static inline void go_to(const char *folder) {
#if defined(_WIN32)
    wchar_t w[path_size];
    MultiByteToWideChar(CP_UTF8, 0, folder, -1, w, path_size);
    CHECK(SetCurrentDirectoryW(w));
#else
    CHECK_EQ_INT(0, chdir(folder));
#endif
}

static inline void remove_project(void) {
    go_to(exe_folder); // Windows keeps a process's current folder from being removed
    remove_tree(project);
}

// Composes the child on headless platform and starts it in its project's root, empty.
static inline void start_in_a_project(void) {
    test_register_headless();
    test_get_apis();
    find_exe_folder();
    snprintf(project, sizeof project, "%s/cog-disk-tests-project-%lu", exe_folder, process_id());
    make_folder(project);
    atexit(remove_project);
    go_to(project);
}

#endif // HAS_DISKS
