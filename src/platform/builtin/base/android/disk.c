// The disk file systems' roots on Android (architecture.md, Files: Disk roots). In an app, the game's files ship in the
// APK's assets, which assets.c reads, and the apps' folders sit in the app's internal storage, the activity's internal
// data path. A plain executable, as a test run through adb shell is, has neither, so both roots are its own folder, as
// on macOS when it is not bundled. The folders are posix/disk.c's, through native/disk.c's backend. Android's disks
// keep case, so names need no check.

#include "platform/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <android/asset_manager.h>
#include <limits.h>
#include <string.h>
#include <unistd.h>

// What cog_android_set_app_files gave, held in place, since cog allocates nothing before main() composes. Empty where
// it was not given, or is too long.
static bool app_files_set;
static AAssetManager *asset_manager;
static char apk_path[PATH_MAX];
static char internal_data_path[PATH_MAX];

// Copies path into out, where it is given and fits.
static void copy_path(const char *path, char out[PATH_MAX]) {
    if (path && strlen(path) < PATH_MAX) strcpy(out, path);
}

void cog_android_set_app_files(AAssetManager *assets, const char *apk, const char *internal_data) {
    asset_manager = assets;
    copy_path(apk, apk_path);
    copy_path(internal_data, internal_data_path);
    app_files_set = true;
}

bool cog_android_has_app_files(void) {
    return app_files_set;
}

AAssetManager *cog_android_asset_manager(void) {
    return asset_manager;
}

const char *cog_android_apk_path(void) {
    return apk_path[0] ? apk_path : nullptr;
}

// A plain executable's: the folder it is in, from /proc/self/exe.
char *cog_disk_files_folder(const char *call) {
    char path[PATH_MAX];
    ssize_t length = readlink("/proc/self/exe", path, sizeof path);
    if (length <= 0 || length == sizeof path) {
        core_api->fail_at_call(call, "could not find the executable's folder from /proc/self/exe");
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
    if (!cog_android_has_app_files()) return cog_disk_files_folder(call);
    size_t length = strlen(internal_data_path);
    if (length == 0) {
        core_api->fail_at_call(call, "the activity gave no internal data path");
        return nullptr;
    }
    char *folder = core_api->alloc(length + 1);
    memcpy(folder, internal_data_path, length);
    folder[length] = '\0';
    return folder;
}

bool cog_disk_same_case(char *, size_t) {
    return true;
}
