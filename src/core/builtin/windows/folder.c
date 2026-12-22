// The current folder on Windows (core.h), for the registry's folders of carried files.

#include "core/builtin/core.h"
#include "cog.h"

#include <stdlib.h>
#include <wchar.h>
#include <windows.h>

// text in UTF-16, from malloc; NULL where it is not UTF-8.
static wchar_t *widen(const char *text) {
    int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, nullptr, 0);
    wchar_t *wide = length > 0 ? malloc((size_t)length * sizeof *wide) : nullptr;
    if (wide) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, wide, length);
    return wide;
}

// wide in UTF-8 with "/" between names and without the "\\?\" prefix a current folder may carry, from malloc; NULL
// where it is not UTF-16.
static char *narrow(wchar_t *wide) {
    if (wcsncmp(wide, L"\\\\?\\UNC\\", 8) == 0) {
        wide += 6; // "\\?\UNC\server\share" is "\\server\share"
        wide[0] = L'\\';
    } else if (wcsncmp(wide, L"\\\\?\\", 4) == 0) {
        wide += 4;
    }
    int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide, -1, nullptr, 0, nullptr, nullptr);
    char *text = size > 0 ? malloc((size_t)size) : nullptr;
    if (!text) return nullptr;
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide, -1, text, size, nullptr, nullptr);
    for (char *c = text; *c; c++)
        if (*c == '\\') *c = '/';
    return text;
}

char *cog_join_current_folder(const char *call, const char *folder) {
    // GetFullPathNameW joins them, and takes out "." and "..", which the disks' "\\?\" paths keep as names.
    wchar_t *wide = widen(folder);
    DWORD size = wide ? GetFullPathNameW(wide, 0, nullptr, nullptr) : 0;
    wchar_t *full = size > 0 ? malloc(size * sizeof *full) : nullptr;
    DWORD length = full ? GetFullPathNameW(wide, size, full, nullptr) : 0;
    char *joined = length > 0 && length < size ? narrow(full) : nullptr;
    if (!joined) core_fail_at_call(call, "\"%s\": could not join it with the current folder", folder);
    free(full);
    free(wide);
    return joined;
}
