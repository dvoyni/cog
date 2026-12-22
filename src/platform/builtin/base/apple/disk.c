// The disk file systems on macOS and iOS (architecture.md, Files: Disk roots and Rules). The game's files ship in a
// macOS bundle's Contents/Resources, or the executable's folder when it is not bundled, which in an iOS bundle is the
// bundle; the apps' folders sit in Library/Application Support in the user's home, the sandbox's where there is one.
// A macOS bundle's libraries ship in its Contents/Frameworks, which is found here too. Apple's disks ignore case by
// default, so each name the game gave is checked against the one on disk.

#include "platform/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <limits.h>
#include <mach-o/dyld.h>
#include <stdlib.h>
#include <string.h>
#include <sys/attr.h>
#include <unistd.h>

char *cog_apple_get_shipped_folder(const char *executable, const char *in_contents) {
    const char *slash = strrchr(executable, '/');
    size_t length = slash ? (size_t)(slash - executable) : 0;
    static const char bundled[] = ".app/Contents/MacOS";
    constexpr size_t bundled_length = sizeof bundled - 1;
    bool in_bundle =
        length >= bundled_length && memcmp(executable + length - bundled_length, bundled, bundled_length) == 0;
    // In a bundle, Contents/MacOS becomes Contents/<in_contents>.
    size_t kept = in_bundle ? length - (sizeof "MacOS" - 1) : length;
    const char *last = in_bundle ? in_contents : "";
    char *folder = core_api->alloc(kept + strlen(last) + 1);
    memcpy(folder, executable, kept);
    strcpy(folder + kept, last);
    return folder;
}

// The folder this process's executable ships in_contents in, as cog_apple_get_shipped_folder gives it; NULL where the
// system cannot tell, failing call.
static char *find_own_shipped_folder(const char *call, const char *in_contents) {
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    char *path = core_api->alloc(size);
    char resolved[PATH_MAX];
    bool found = _NSGetExecutablePath(path, &size) == 0 && realpath(path, resolved);
    if (!found) core_api->fail_at_call(call, "could not find the executable's folder from \"%s\"", path);
    core_api->free(path);
    return found ? cog_apple_get_shipped_folder(resolved, in_contents) : nullptr;
}

char *cog_disk_files_folder(const char *call) {
    return find_own_shipped_folder(call, "Resources");
}

char *cog_apple_find_library_folder(const char *call) {
    return find_own_shipped_folder(call, "Frameworks");
}

char *cog_disk_user_folder(const char *call) {
    return cog_disk_home_folder(call, "Library/Application Support");
}

bool cog_disk_same_case(char *full, size_t from) {
    struct attrlist wanted = {.bitmapcount = ATTR_BIT_MAP_COUNT, .commonattr = ATTR_CMN_NAME};
    struct [[gnu::packed, gnu::aligned(4)]] {
        uint32_t length;
        attrreference_t name;
        char text[1024]; // NAME_MAX UTF-16 units of UTF-8
    } got;
    for (char *at = full + from; *at;) {
        while (*at == '/') at++;
        char *end = at;
        while (*end && *end != '/') end++;
        size_t length = (size_t)(end - at);
        if (length == 0 || (length == 1 && at[0] == '.')) {
            at = end;
            continue;
        }
        // The name of the item full names up to here, as the disk keeps it.
        char kept = *end;
        *end = '\0';
        int looked_up = getattrlist(full, &wanted, &got, sizeof got, FSOPT_NOFOLLOW);
        *end = kept;
        if (looked_up != 0) return true;
        const char *on_disk = (const char *)&got.name + got.name.attr_dataoffset;
        if (strlen(on_disk) != length || memcmp(on_disk, at, length) != 0) return false;
        at = end;
    }
    return true;
}
