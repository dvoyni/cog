// Loading a library on Windows (base.h's Libraries), by its full path, its own libraries found beside it, then where
// the system looks, and never in the current folder.

#include "platform/builtin/base/base.h"
#include "core/api.h"

#include <wchar.h>
#include <windows.h>

void *cog_library_open(const char *path, char reason[cog_library_reason_size]) {
    wchar_t *wide = cog_windows_widen_path(path, reason);
    if (!wide) return nullptr;
    // The library may read its own path, as one that looks for files beside it does, so it is given the usual form, a
    // drive's without the prefix, unless the path is too long for that.
    bool has_drive = wcslen(wide) > 5 && wide[5] == L':';
    const wchar_t *shown = has_drive && wcslen(wide + 4) < MAX_PATH ? wide + 4 : wide;
    // Without this, the system shows a dialog for a file that is no library, and waits for the player.
    DWORD mode;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, &mode);
    HMODULE library =
        LoadLibraryExW(shown, nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    DWORD error = GetLastError();
    SetThreadErrorMode(mode, nullptr);
    core_api->free(wide);
    if (!library) cog_windows_describe_error(error, reason);
    return library;
}

void *cog_library_get_symbol(void *library, const char *name) {
    return (void *)GetProcAddress(library, name);
}
