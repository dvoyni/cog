// The disk file systems on Windows (architecture.md, Files: Disk roots and Rules), behind native/disk.c's backend: the
// game's files ship in the executable's folder, and the apps' folders sit in %LOCALAPPDATA%. Paths are UTF-8 to the
// game and UTF-16 to the system, through the wide-character calls, each absolute one after the "\\?\" prefix, which
// lifts MAX_PATH's limit. NTFS ignores case by default, so each name the game gave is checked against the one on disk.

#include "platform/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

// ---- paths

wchar_t *cog_windows_widen_path(const char *path, char reason[cog_disk_reason_size]) {
    int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, nullptr, 0);
    if (length == 0) {
        snprintf(reason, cog_disk_reason_size, "it is not valid UTF-8");
        return nullptr;
    }
    wchar_t *utf16 = core_api->alloc((size_t)length * sizeof *utf16);
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, utf16, length);
    const wchar_t *prefix = utf16[0] == L'/' && utf16[1] == L'/' ? L"\\\\?\\UNC"
                            : utf16[0] && utf16[1] == L':'       ? L"\\\\?\\"
                                                                 : L"";
    size_t at = wcslen(prefix);
    wchar_t *wide = core_api->alloc((at + (size_t)length + 1) * sizeof *wide);
    wmemcpy(wide, prefix, at);
    for (const wchar_t *name = utf16; *name;) {
        const wchar_t *end = name;
        while (*end && *end != L'/') end++;
        size_t n = (size_t)(end - name);
        if (n > 1 || (n == 1 && name[0] != L'.')) {
            if (at > 0 && wide[at - 1] != L'\\') wide[at++] = L'\\';
            wmemcpy(wide + at, name, n);
            at += n;
        }
        name = *end ? end + 1 : end;
    }
    wide[at] = L'\0';
    core_api->free(utf16);
    return wide;
}

// wide's UTF-8 into out, of size bytes; false when it does not fit or holds a lone surrogate, which UTF-8 cannot.
static bool narrow(const wchar_t *wide, char *out, int size) {
    return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide, -1, out, size, nullptr, nullptr) != 0;
}

// A folder the system gave as folder, as the disks keep theirs: UTF-8 without the "\\?\" prefix, with "/" between
// names and without a trailing one, from core_api->alloc; NULL when it is not UTF-16.
static char *narrow_folder(const wchar_t *folder) {
    // "\\?\UNC\server\share" is "\\server\share": its last "\" is kept, and one put before it.
    bool share = wcsncmp(folder, L"\\\\?\\UNC\\", 8) == 0;
    if (share) folder += 7;
    else if (wcsncmp(folder, L"\\\\?\\", 4) == 0) folder += 4;
    int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, folder, -1, nullptr, 0, nullptr, nullptr);
    if (size == 0) return nullptr;
    char *utf8 = core_api->alloc((size_t)size + 1);
    utf8[0] = '/';
    narrow(folder, utf8 + share, size);
    size_t length = 0;
    for (char *c = utf8; *c; c++, length++)
        if (*c == '\\') *c = '/';
    while (length > 0 && utf8[length - 1] == '/') utf8[--length] = '\0';
    return utf8;
}

// ---- errors

void cog_windows_describe_error(unsigned long error, char reason[cog_disk_reason_size]) {
    wchar_t wide[cog_disk_reason_size];
    DWORD length = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, error, 0, wide,
                                  cog_disk_reason_size, nullptr);
    // The system's message ends its sentence and its line, which the log's line ends instead.
    while (length > 0 && (wide[length - 1] == L'\r' || wide[length - 1] == L'\n' || wide[length - 1] == L'.'))
        length--;
    wide[length] = L'\0';
    if (length == 0 || !narrow(wide, reason, cog_disk_reason_size))
        snprintf(reason, cog_disk_reason_size, "error %lu", (unsigned long)error);
}

// What error comes to: not found for a missing name, a folder's or a file's, else failed, with the system's reason.
static cog_fs_result result_of_error(DWORD error, char reason[cog_disk_reason_size]) {
    cog_windows_describe_error(error, reason);
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND || error == ERROR_DIRECTORY
               ? COG_FS_NOT_FOUND
               : COG_FS_ERROR;
}

// ---- the folders

char *cog_disk_files_folder(const char *call) {
    DWORD size = MAX_PATH, length = 0;
    wchar_t *path = nullptr;
    // A path that does not fit is cut to the buffer's size.
    for (;;) {
        path = core_api->realloc(path, size * sizeof *path);
        length = GetModuleFileNameW(nullptr, path, size);
        if (length == 0 || length < size) break;
        size *= 2;
    }
    wchar_t *slash = length > 0 ? wcsrchr(path, L'\\') : nullptr;
    if (slash) *slash = L'\0';
    char *folder = slash ? narrow_folder(path) : nullptr;
    if (!folder) core_api->fail_at_call(call, "could not find the executable's folder from its path");
    core_api->free(path);
    return folder;
}

char *cog_disk_user_folder(const char *call) {
    DWORD size = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
    wchar_t *value = size > 1 ? core_api->alloc(size * sizeof *value) : nullptr;
    if (!value || GetEnvironmentVariableW(L"LOCALAPPDATA", value, size) == 0) {
        core_api->free(value);
        core_api->fail_at_call(call, "LOCALAPPDATA is not set, so the user's data folder is unknown");
        return nullptr;
    }
    // A relative one is taken from the current folder, as POSIX takes a relative HOME.
    DWORD full_size = GetFullPathNameW(value, 0, nullptr, nullptr);
    wchar_t *full = full_size ? core_api->alloc(full_size * sizeof *full) : nullptr;
    char *folder = full && GetFullPathNameW(value, full_size, full, nullptr) ? narrow_folder(full) : nullptr;
    if (!folder) core_api->fail_at_call(call, "LOCALAPPDATA names no folder the disks can use");
    core_api->free(full);
    core_api->free(value);
    return folder;
}

bool cog_disk_same_case(char *full, size_t from) {
    char reason[cog_disk_reason_size];
    char on_disk[MAX_PATH * 3 + 1]; // a name's MAX_PATH UTF-16 units of UTF-8
    for (char *at = full + from; *at;) {
        while (*at == '/') at++;
        char *end = at;
        while (*end && *end != '/') end++;
        size_t length = (size_t)(end - at);
        if (length == 0 || (length == 1 && at[0] == '.')) {
            at = end;
            continue;
        }
        // The name of the item full names up to here, as the disk keeps it; a wildcard would find another, so a name
        // holding one, which no file has, is left to the operation.
        char kept = *end;
        *end = '\0';
        bool wildcard = memchr(at, '*', length) || memchr(at, '?', length);
        wchar_t *wide = wildcard ? nullptr : cog_windows_widen_path(full, reason);
        *end = kept;
        if (!wide) return true;
        WIN32_FIND_DATAW found;
        HANDLE find = FindFirstFileExW(wide, FindExInfoBasic, &found, FindExSearchNameMatch, nullptr, 0);
        core_api->free(wide);
        if (find == INVALID_HANDLE_VALUE) return true;
        FindClose(find);
        if (!narrow(found.cFileName, on_disk, sizeof on_disk)) return false;
        if (strlen(on_disk) != length || memcmp(on_disk, at, length) != 0) return false;
        at = end;
    }
    return true;
}

// ---- the system calls

cog_fs_result cog_disk_open_file(const char *full, cog_disk_file *file, cog_disk_stamp *stamp,
                                 char reason[cog_disk_reason_size]) {
    wchar_t *wide = cog_windows_widen_path(full, reason);
    if (!wide) return COG_FS_ERROR;
    // Backup semantics opens a folder too, so that it fails as one.
    HANDLE handle = CreateFileW(wide, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    DWORD error = GetLastError();
    core_api->free(wide);
    if (handle == INVALID_HANDLE_VALUE) return result_of_error(error, reason);
    BY_HANDLE_FILE_INFORMATION info;
    if (!GetFileInformationByHandle(handle, &info)) {
        cog_fs_result result = result_of_error(GetLastError(), reason);
        CloseHandle(handle);
        return result;
    }
    if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
        CloseHandle(handle);
        snprintf(reason, cog_disk_reason_size, "it is a folder");
        return COG_FS_ERROR;
    }
    *file = (cog_disk_file){(intptr_t)handle};
    *stamp = (cog_disk_stamp){
        (uint64_t)info.nFileSizeHigh << 32 | info.nFileSizeLow,
        (uint64_t)info.ftLastWriteTime.dwHighDateTime << 32 | info.ftLastWriteTime.dwLowDateTime,
    };
    return COG_FS_OK;
}

cog_fs_result cog_disk_read_open_file(cog_disk_file file, uint64_t offset, void *bytes, size_t size, size_t *got,
                                      char reason[cog_disk_reason_size]) {
    for (*got = 0; *got < size;) {
        uint64_t at = offset + *got;
        OVERLAPPED from = {.Offset = (DWORD)at, .OffsetHigh = (DWORD)(at >> 32)};
        DWORD chunk = size - *got > 1u << 30 ? 1u << 30 : (DWORD)(size - *got), n = 0;
        if (!ReadFile((HANDLE)file.handle, (char *)bytes + *got, chunk, &n, &from)) {
            DWORD error = GetLastError();
            if (error == ERROR_HANDLE_EOF) break;
            return result_of_error(error, reason);
        }
        if (n == 0) break;
        *got += n;
    }
    return COG_FS_OK;
}

void cog_disk_close_file(cog_disk_file file) {
    CloseHandle((HANDLE)file.handle);
}

cog_fs_result cog_disk_stat_file(const char *full, cog_fs_entry *info, char reason[cog_disk_reason_size]) {
    wchar_t *wide = cog_windows_widen_path(full, reason);
    if (!wide) return COG_FS_ERROR;
    WIN32_FILE_ATTRIBUTE_DATA got;
    bool found = GetFileAttributesExW(wide, GetFileExInfoStandard, &got);
    DWORD error = GetLastError();
    core_api->free(wide);
    if (!found) return result_of_error(error, reason);
    bool directory = got.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
    *info = (cog_fs_entry){.is_directory = directory,
                           .size = directory ? 0 : (uint64_t)got.nFileSizeHigh << 32 | got.nFileSizeLow};
    return COG_FS_OK;
}

cog_fs_result cog_disk_list_folder(const char *full, cog_fs_entry **entries, uint32_t *count,
                                   char reason[cog_disk_reason_size]) {
    size_t length = strlen(full);
    char *pattern = core_api->alloc(length + 3);
    memcpy(pattern, full, length);
    memcpy(pattern + length, "/*", 3);
    wchar_t *wide = cog_windows_widen_path(pattern, reason);
    core_api->free(pattern);
    if (!wide) return COG_FS_ERROR;
    WIN32_FIND_DATAW found;
    HANDLE find = FindFirstFileExW(wide, FindExInfoBasic, &found, FindExSearchNameMatch, nullptr,
                                   FIND_FIRST_EX_LARGE_FETCH);
    DWORD error = GetLastError();
    core_api->free(wide);
    if (find == INVALID_HANDLE_VALUE) return result_of_error(error, reason);
    uint32_t capacity = 0;
    cog_arena *names = core_api->get_thread_arena();
    do {
        if (wcscmp(found.cFileName, L".") == 0 || wcscmp(found.cFileName, L"..") == 0) continue;
        // A name UTF-8 cannot hold, no path of the game's can name, so it is left out.
        int size =
            WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, found.cFileName, -1, nullptr, 0, nullptr, nullptr);
        if (size == 0) continue;
        char *name = core_api->arena_alloc(names, (size_t)size, 1);
        narrow(found.cFileName, name, size);
        if (*count == capacity) {
            capacity = capacity ? capacity * 2 : 32;
            *entries = core_api->realloc(*entries, capacity * sizeof **entries);
        }
        bool directory = found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
        uint64_t file_size = (uint64_t)found.nFileSizeHigh << 32 | found.nFileSizeLow;
        (*entries)[(*count)++] = (cog_fs_entry){name, directory, directory ? 0 : file_size};
    } while (FindNextFileW(find, &found));
    error = GetLastError();
    FindClose(find);
    return error == ERROR_NO_MORE_FILES ? COG_FS_OK : result_of_error(error, reason);
}

cog_fs_result cog_disk_write_new_file(const char *full, cog_bytes data, char reason[cog_disk_reason_size]) {
    wchar_t *wide = cog_windows_widen_path(full, reason);
    if (!wide) return COG_FS_ERROR;
    HANDLE file = CreateFileW(wide, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD error = file == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    if (error) {
        core_api->free(wide);
        return result_of_error(error, reason);
    }
    for (size_t put = 0; !error && put < data.size;) {
        DWORD chunk = data.size - put > 1u << 30 ? 1u << 30 : (DWORD)(data.size - put), written = 0;
        if (WriteFile(file, (const char *)data.ptr + put, chunk, &written, nullptr)) put += written;
        else error = GetLastError();
    }
    if (!error && !FlushFileBuffers(file)) error = GetLastError();
    if (!CloseHandle(file) && !error) error = GetLastError();
    if (error) DeleteFileW(wide);
    core_api->free(wide);
    if (!error) return COG_FS_OK;
    // A missing name now is no missing folder: it was there when the file was made.
    cog_windows_describe_error(error, reason);
    return COG_FS_ERROR;
}

cog_fs_result cog_disk_rename_file(const char *from, const char *to, char reason[cog_disk_reason_size]) {
    wchar_t *wide_from = cog_windows_widen_path(from, reason);
    wchar_t *wide_to = wide_from ? cog_windows_widen_path(to, reason) : nullptr;
    cog_fs_result result = COG_FS_ERROR;
    if (wide_to && !MoveFileExW(wide_from, wide_to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        result = result_of_error(GetLastError(), reason);
    else if (wide_to) result = COG_FS_OK;
    core_api->free(wide_from);
    core_api->free(wide_to);
    return result;
}

cog_fs_result cog_disk_remove_file(const char *full, char reason[cog_disk_reason_size]) {
    wchar_t *wide = cog_windows_widen_path(full, reason);
    if (!wide) return COG_FS_ERROR;
    DWORD attributes = GetFileAttributesW(wide);
    bool removed = attributes != INVALID_FILE_ATTRIBUTES &&
                   (attributes & FILE_ATTRIBUTE_DIRECTORY ? RemoveDirectoryW(wide) : DeleteFileW(wide));
    DWORD error = GetLastError();
    core_api->free(wide);
    return removed ? COG_FS_OK : result_of_error(error, reason);
}

void cog_disk_make_folder(const char *full) {
    char reason[cog_disk_reason_size];
    wchar_t *wide = cog_windows_widen_path(full, reason);
    if (wide) CreateDirectoryW(wide, nullptr);
    core_api->free(wide);
}

unsigned long cog_disk_process_id(void) {
    return GetCurrentProcessId();
}

const char *cog_disk_path_problem(const char *name) {
    if (strchr(name, '\\')) return "may not contain \"\\\", which Windows reads as a separator";
    if (strchr(name, ':')) return "may not contain \":\", which Windows reads as a drive or a stream";
    return nullptr;
}
