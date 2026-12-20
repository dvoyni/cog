// The disk file systems' roots on Android (architecture.md, Files: Disk roots). In an app, the game's files ship in the
// APK's assets, which assets.c reads, and the apps' folders sit in the app's internal storage, the activity's internal
// data path. A plain executable, as a test run through adb shell is, has neither, so both roots are its own folder, as
// on macOS when it is not bundled. The folders are posix/disk.c's, through native/disk.c's backend. Android's disks
// keep case, so names need no check.

#include "platform/platform.h"
#include "core/core.h"
#include "cog.h"
#include "core/api.h"

#include <android/asset_manager_jni.h>
#include <android/native_activity.h>
#include <jni.h>
#include <limits.h>
#include <string.h>
#include <unistd.h>

// What cog_android_disks_record took, held in place, since cog allocates nothing before main() composes.
// Empty where it could not be read.
static AAssetManager *asset_manager;
static char apk_path[PATH_MAX];
static char internal_data_path[PATH_MAX];

// What object's method name, which takes nothing, returns; NULL, the exception cleared, where it is missing or throws.
static jobject call_object_method(JNIEnv *env, jobject object, const char *name, const char *signature) {
    jclass type = (*env)->GetObjectClass(env, object);
    jmethodID method = (*env)->GetMethodID(env, type, name, signature);
    (*env)->DeleteLocalRef(env, type);
    jobject result = method ? (*env)->CallObjectMethod(env, object, method) : nullptr;
    if (!(*env)->ExceptionCheck(env)) return result;
    (*env)->ExceptionClear(env);
    return nullptr;
}

// Copies the Java string into out, where it fits, and lets go of it.
static void copy_java_string(JNIEnv *env, jstring string, char out[PATH_MAX]) {
    if (!string) return;
    const char *chars = (*env)->GetStringUTFChars(env, string, nullptr);
    if (chars && strlen(chars) < PATH_MAX) strcpy(out, chars);
    if (chars) (*env)->ReleaseStringUTFChars(env, string, chars);
    (*env)->DeleteLocalRef(env, string);
}

void cog_android_disks_record(ANativeActivity *activity) {
    JNIEnv *env = activity->env;
    jobject application =
        call_object_method(env, activity->clazz, "getApplicationContext", "()Landroid/content/Context;");
    jobject assets =
        application ? call_object_method(env, application, "getAssets", "()Landroid/content/res/AssetManager;")
                    : nullptr;
    if (assets) {
        // The asset manager lives while its Java object does, which this reference holds for good.
        asset_manager = AAssetManager_fromJava(env, (*env)->NewGlobalRef(env, assets));
        (*env)->DeleteLocalRef(env, assets);
    }
    if (application) (*env)->DeleteLocalRef(env, application);
    copy_java_string(env, call_object_method(env, activity->clazz, "getPackageCodePath", "()Ljava/lang/String;"),
                     apk_path);
    if (activity->internalDataPath && strlen(activity->internalDataPath) < PATH_MAX)
        strcpy(internal_data_path, activity->internalDataPath);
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
    if (!cog_android_is_app()) return cog_disk_files_folder(call);
    size_t length = strlen(internal_data_path);
    if (length == 0) {
        cog_fail_at_call(call, "the activity gave no internal data path");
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
