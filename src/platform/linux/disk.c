// The disk file systems on Linux (architecture.md, Files: Disk roots and Rules): the game's files ship in the
// executable's folder, and the apps' folders sit in $XDG_DATA_HOME, or ~/.local/share where it is not set. Its disks
// keep case, so names need no check.

// readlink and PATH_MAX, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "platform/platform.h"
#include "core/core.h"
#include "cog.h"
#include "core/api.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

char *cog_disk_files_folder(const char *call) {
    char path[PATH_MAX];
    ssize_t length = readlink("/proc/self/exe", path, sizeof path);
    if (length <= 0 || length == sizeof path) {
        cog_fail_at_call(call, "could not find the executable's folder from /proc/self/exe");
        return nullptr;
    }
    while (length > 0 && path[length - 1] != '/') length--;
    while (length > 0 && path[length - 1] == '/') length--;
    char *folder = core_api->alloc((size_t)length + 1);
    memcpy(folder, path, (size_t)length);
    folder[length] = '\0';
    return folder;
}

char *cog_disk_user_folder(const char *call) {
    // The XDG Base Directory spec ignores a relative path.
    const char *data_home = getenv("XDG_DATA_HOME");
    if (data_home && data_home[0] == '/') {
        size_t length = strlen(data_home);
        while (length > 1 && data_home[length - 1] == '/') length--;
        char *folder = core_api->alloc(length + 1);
        memcpy(folder, data_home, length);
        folder[length] = '\0';
        return folder;
    }
    return cog_disk_home_folder(call, ".local/share");
}

bool cog_disk_same_case(char *, size_t) {
    return true;
}
