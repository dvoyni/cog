// cogtool's system file on Windows (cogtool.h): names go through the wide API, converted from and to UTF-8, and
// stdout and stderr write bytes as they are.

#include "cogtool.h"

#include <fcntl.h>
#include <io.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <windows.h>

#include <shellapi.h>

// text in UTF-16, from allocate.
static wchar_t *widen(const char *text) {
    int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, nullptr, 0);
    if (length == 0) fail("%s: not UTF-8", text);
    wchar_t *wide = allocate((size_t)length * sizeof *wide);
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, wide, length);
    return wide;
}

// wide in UTF-8, from allocate.
static char *narrow(const wchar_t *wide) {
    int length = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
    char *text = allocate((size_t)length);
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, text, length, nullptr, nullptr);
    return text;
}

char **system_start(int *argc, char **) {
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stderr), _O_BINARY);
    // A console shows the UTF-8 written to it.
    SetConsoleOutputCP(CP_UTF8);
    int count;
    wchar_t **wide = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!wide) fail("cannot read the command line: %s", system_error());
    *argc = count;
    char **args = allocate((size_t)(count + 1) * sizeof *args);
    for (int i = 0; i < count; i++) args[i] = narrow(wide[i]);
    args[count] = nullptr;
    LocalFree(wide);
    return args;
}

// A reparse point's find data describes the link; its target's attributes and size are the file's.
static bool follow(const wchar_t *path, WIN32_FIND_DATAW *found) {
    HANDLE file = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                              FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    BY_HANDLE_FILE_INFORMATION info;
    bool ok = GetFileInformationByHandle(file, &info);
    CloseHandle(file);
    if (!ok) return false;
    found->dwFileAttributes = info.dwFileAttributes;
    found->nFileSizeHigh = info.nFileSizeHigh;
    found->nFileSizeLow = info.nFileSizeLow;
    return true;
}

entry *system_list(const char *folder, size_t *count) {
    char *pattern = join(folder, "*");
    wchar_t *wide_pattern = widen(pattern);
    free(pattern);
    WIN32_FIND_DATAW found;
    HANDLE find = FindFirstFileExW(wide_pattern, FindExInfoBasic, &found, FindExSearchNameMatch, nullptr,
                                   FIND_FIRST_EX_LARGE_FETCH);
    free(wide_pattern);
    if (find == INVALID_HANDLE_VALUE) fail("%s: cannot list it: %s", folder, system_error());
    entry *entries = nullptr;
    size_t capacity = 0;
    *count = 0;
    do {
        if (found.cFileName[0] == L'.') continue;
        char *name = narrow(found.cFileName);
        if (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
            char *path = join(folder, name);
            wchar_t *wide_path = widen(path);
            if (!follow(wide_path, &found)) fail("%s: cannot read it: %s", path, system_error());
            free(wide_path);
            free(path);
        }
        entries = grow(entries, &capacity, *count, sizeof *entries);
        bool folder_entry = found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
        uint64_t size = (uint64_t)found.nFileSizeHigh << 32 | found.nFileSizeLow;
        entries[(*count)++] = (entry){name, folder_entry ? entry_folder : entry_file, folder_entry ? 0 : size};
    } while (FindNextFileW(find, &found));
    DWORD error = GetLastError();
    FindClose(find);
    if (error != ERROR_NO_MORE_FILES) {
        SetLastError(error);
        fail("%s: cannot list it: %s", folder, system_error());
    }
    return entries;
}

entry_kind system_kind(const char *path) {
    wchar_t *wide = widen(path);
    WIN32_FIND_DATAW found = {};
    DWORD attributes = GetFileAttributesW(wide);
    // A link's target decides what it is.
    bool ok = attributes != INVALID_FILE_ATTRIBUTES &&
              (!(attributes & FILE_ATTRIBUTE_REPARSE_POINT) || follow(wide, &found));
    // Kept for system_error.
    DWORD error = GetLastError();
    free(wide);
    SetLastError(error);
    if (!ok) return entry_missing;
    if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) attributes = found.dwFileAttributes;
    return attributes & FILE_ATTRIBUTE_DIRECTORY ? entry_folder : entry_file;
}

char *system_make_full_path(const char *path) {
    wchar_t *wide = widen(path);
    DWORD capacity = GetFullPathNameW(wide, 0, nullptr, nullptr);
    wchar_t *full_path = allocate((capacity + 1) * sizeof *full_path);
    DWORD length = GetFullPathNameW(wide, capacity, full_path, nullptr);
    char *text = length > 0 && length < capacity ? narrow(full_path) : join("", path);
    free(full_path);
    free(wide);
    return text;
}

bool system_make_folder(const char *path) {
    wchar_t *wide = widen(path);
    bool ok = CreateDirectoryW(wide, nullptr) || GetLastError() == ERROR_ALREADY_EXISTS;
    free(wide);
    return ok;
}

FILE *system_open(const char *path, const char *mode) {
    wchar_t *wide_path = widen(path), *wide_mode = widen(mode);
    FILE *file = _wfopen(wide_path, wide_mode);
    free(wide_path);
    free(wide_mode);
    return file;
}

bool system_size(FILE *file, uint64_t *size) {
    struct __stat64 info;
    if (_fstat64(_fileno(file), &info) != 0) return false;
    *size = (uint64_t)info.st_size;
    return true;
}

bool system_replace(const char *from, const char *to) {
    wchar_t *wide_from = widen(from), *wide_to = widen(to);
    bool ok = MoveFileExW(wide_from, wide_to, MOVEFILE_REPLACE_EXISTING);
    free(wide_from);
    free(wide_to);
    return ok;
}

void system_remove(const char *path) {
    wchar_t *wide = widen(path);
    DeleteFileW(wide);
    free(wide);
}

// Removes wide's tree; a link, a reparse point, is removed itself.
static bool remove_wide_tree(const wchar_t *wide) {
    DWORD attributes = GetFileAttributesW(wide);
    if (attributes == INVALID_FILE_ATTRIBUTES) return false;
    // A read-only file refuses DeleteFileW.
    if (attributes & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(wide, attributes & ~FILE_ATTRIBUTE_READONLY);
    if (!(attributes & FILE_ATTRIBUTE_DIRECTORY)) return DeleteFileW(wide);
    if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) return RemoveDirectoryW(wide);
    size_t length = wcslen(wide);
    wchar_t *pattern = allocate((length + 3) * sizeof *pattern);
    swprintf(pattern, length + 3, L"%ls\\*", wide);
    WIN32_FIND_DATAW found;
    HANDLE find = FindFirstFileW(pattern, &found);
    free(pattern);
    if (find == INVALID_HANDLE_VALUE) return false;
    bool ok = true;
    do {
        if (wcscmp(found.cFileName, L".") == 0 || wcscmp(found.cFileName, L"..") == 0) continue;
        size_t inside_length = length + 1 + wcslen(found.cFileName) + 1;
        wchar_t *inside = allocate(inside_length * sizeof *inside);
        swprintf(inside, inside_length, L"%ls\\%ls", wide, found.cFileName);
        ok = remove_wide_tree(inside);
        free(inside);
    } while (ok && FindNextFileW(find, &found));
    DWORD error = ok ? GetLastError() : 0;
    FindClose(find);
    if (ok && error != ERROR_NO_MORE_FILES) {
        SetLastError(error);
        return false;
    }
    return ok && RemoveDirectoryW(wide);
}

bool system_remove_tree(const char *path) {
    wchar_t *wide = widen(path);
    bool ok = remove_wide_tree(wide);
    DWORD error = GetLastError();
    free(wide);
    SetLastError(error);
    return ok;
}

bool system_make_executable(const char *) {
    return true;
}

// Appends arg to the command line, from allocate, at *line of *length characters, quoted as the C runtime splits it:
// backslashes doubled before a quote, the closing one included, and the quote escaped.
static void append_argument(wchar_t **line, size_t *length, const char *arg) {
    wchar_t *wide = widen(arg);
    // Each character at its longest, a space and the quotes.
    *line = reallocate(*line, (*length + 2 * wcslen(wide) + 4) * sizeof **line);
    wchar_t *at = *line + *length;
    if (*length) *at++ = L' ';
    *at++ = L'"';
    for (const wchar_t *c = wide;; c++) {
        size_t backslashes = 0;
        for (; *c == L'\\'; c++) backslashes++;
        if (*c == L'\0' || *c == L'"') backslashes = backslashes * 2 + (*c == L'"');
        for (size_t i = 0; i < backslashes; i++) *at++ = L'\\';
        if (*c == L'\0') break;
        *at++ = *c;
    }
    *at++ = L'"';
    *at = L'\0';
    *length = (size_t)(at - *line);
    free(wide);
}

// Runs the program at argv[0], with its arguments up to a NULL, and waits for it: its exit code, its command line in
// *line, from allocate. Its input and output are cogtool's, which it inherits, or NUL where quiet.
static DWORD run_and_wait(const char *const *argv, bool quiet, wchar_t **line) {
    wchar_t *program = widen(argv[0]);
    size_t length = 0;
    *line = nullptr;
    for (const char *const *arg = argv; *arg; arg++) append_argument(line, &length, *arg);
    STARTUPINFOW startup = {.cb = sizeof startup};
    HANDLE nowhere = INVALID_HANDLE_VALUE;
    if (quiet) {
        SECURITY_ATTRIBUTES inherited = {.nLength = sizeof inherited, .bInheritHandle = TRUE};
        nowhere = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherited,
                              OPEN_EXISTING, 0, nullptr);
        if (nowhere == INVALID_HANDLE_VALUE) fail("NUL: cannot open it: %s", system_error());
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdInput = startup.hStdOutput = startup.hStdError = nowhere;
    }
    fflush(stdout);
    fflush(stderr);
    PROCESS_INFORMATION process;
    if (!CreateProcessW(program, *line, nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &process))
        fail("%s: cannot run it: %s", argv[0], system_error());
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    if (nowhere != INVALID_HANDLE_VALUE) CloseHandle(nowhere);
    free(program);
    return code;
}

void system_run(const char *const *argv) {
    wchar_t *line;
    DWORD code = run_and_wait(argv, false, &line);
    if (code != 0) fail("%s: exited with %lu", narrow(line), (unsigned long)code);
    free(line);
}

bool system_run_quietly(const char *const *argv) {
    wchar_t *line;
    DWORD code = run_and_wait(argv, true, &line);
    free(line);
    return code == 0;
}

char *system_find_program(const char *name) {
    const char *list = getenv("PATH");
    char *file = allocate(strlen(name) + sizeof ".exe");
    strcat(strcpy(file, name), ".exe");
    for (const char *at = list ? list : ""; *at;) {
        size_t length = strcspn(at, ";");
        char *folder = allocate(length + 1);
        memcpy(folder, at, length);
        folder[length] = '\0';
        char *path = length ? join(folder, file) : nullptr;
        free(folder);
        if (path && system_kind(path) == entry_file) {
            free(file);
            return path;
        }
        free(path);
        at += length + (at[length] == ';');
    }
    free(file);
    return nullptr;
}

const char *system_home(void) {
    const char *home = getenv("USERPROFILE");
    return home && home[0] ? home : nullptr;
}

const char *system_error(void) {
    static char text[256];
    DWORD error = GetLastError();
    wchar_t wide[256];
    DWORD length = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, error, 0, wide,
                                  256, nullptr);
    // The system's message ends its line, which the failure's own line ends instead.
    while (length > 0 && (wide[length - 1] == L'\r' || wide[length - 1] == L'\n' || wide[length - 1] == L'.')) length--;
    if (length == 0) {
        snprintf(text, sizeof text, "error %lu", (unsigned long)error);
        return text;
    }
    wide[length] = L'\0';
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, text, sizeof text, nullptr, nullptr);
    return text;
}
