// What the disks need of an Android app, read through JNI from its first activity and given to base: the application
// context's asset manager, the APK's path and the internal data path (architecture.md, Files: Disk roots).

#include "platform/builtin/platform.h"

#include <android/asset_manager_jni.h>
#include <android/native_activity.h>
#include <jni.h>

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

void cog_android_give_app_files(ANativeActivity *activity) {
    JNIEnv *env = activity->env;
    jobject application =
        call_object_method(env, activity->clazz, "getApplicationContext", "()Landroid/content/Context;");
    jobject assets =
        application ? call_object_method(env, application, "getAssets", "()Landroid/content/res/AssetManager;")
                    : nullptr;
    AAssetManager *asset_manager = nullptr;
    if (assets) {
        // The asset manager lives while its Java object does, which this reference holds for good.
        asset_manager = AAssetManager_fromJava(env, (*env)->NewGlobalRef(env, assets));
        (*env)->DeleteLocalRef(env, assets);
    }
    if (application) (*env)->DeleteLocalRef(env, application);
    jstring apk = call_object_method(env, activity->clazz, "getPackageCodePath", "()Ljava/lang/String;");
    const char *apk_path = apk ? (*env)->GetStringUTFChars(env, apk, nullptr) : nullptr;
    cog_android_set_app_files(asset_manager, apk_path, activity->internalDataPath);
    if (apk_path) (*env)->ReleaseStringUTFChars(env, apk, apk_path);
    if (apk) (*env)->DeleteLocalRef(env, apk);
}
