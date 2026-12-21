// CogActivity: cog's NativeActivity subclass, com.dvoyni.cog.CogActivity, its natives, and cog's calls into the
// activity alive (architecture.md, Platform code).
//
// At the first onCreate in the process, on the UI thread, cog finds the class through the activity's class loader,
// since FindClass on a thread of cog's own sees only the system's classes, and registers its natives on it, once per
// process, whatever rows the table has. An activity that is no CogActivity, as where the manifest names the framework's
// NativeActivity, still runs: cog logs once that typed text, safe-area changes, URLs, vibrating and low memory from
// API 34 won't work, and makes no JNI calls into it.
//
// Each onCreate makes its activity the one alive, and its onDestroy, which run.c sets, lets it go, both on the UI
// thread. Calls into it come from any thread, under the lock those take, so none reaches an activity after its
// onDestroy: through JNI into a CogActivity, or into NativeActivity's own side, such as its window flags, whatever its
// class; and so does a finish, as main() returns.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "core/api.h"

#include <pthread.h>

// CogActivity.insetsChanged, on the UI thread: the display cutout's left, top, right and bottom insets, then the
// visible system bars', then the on-screen keyboard's bottom one, in pixels, then the window's metrics they are for, 0
// by 0 at API 29, then the decor view's size laid out with them, 0 by 0 until its layout.
static void insets_changed(JNIEnv *, jclass, jint cutout_left, jint cutout_top, jint cutout_right,
                           jint cutout_bottom, jint bars_left, jint bars_top, jint bars_right, jint bars_bottom,
                           jint keyboard_bottom, jint window_width, jint window_height, jint laid_out_width,
                           jint laid_out_height) {
    cog_android_insets_told(&(cog_android_insets){
        .cutout = {cutout_left, cutout_top, cutout_right, cutout_bottom},
        .bars = {bars_left, bars_top, bars_right, bars_bottom},
        .keyboard_bottom = keyboard_bottom,
        .window_size = {window_width, window_height},
        .laid_out_size = {laid_out_width, laid_out_height},
    });
}

// ComponentCallbacks2's TRIM_MEMORY_BACKGROUND: the lowest trim level that is low memory. From API 34 onTrimMemory
// gives it and TRIM_MEMORY_UI_HIDDEN alone, below it, which the stop already covers, and onLowMemory never comes.
constexpr jint trim_memory_background = 40;

// CogActivity.trimMemory: Android asked the app to trim its memory, at level, recorded as low memory from
// TRIM_MEMORY_BACKGROUND on.
static void trim_memory(JNIEnv *, jclass, jint level) {
    if (level >= trim_memory_background) cog_android_record_low_memory(nullptr);
}

// CogActivity's natives, by Java name and signature, up to the null row: what each learns goes to C from there.
static const JNINativeMethod natives[] = {
    // The insets listener's.
    {"insetsChanged", "(IIIIIIIIIIIII)V", (void *)insets_changed},
    // The text field's (platform/android/text.c).
    {"textInputType", "()I", (void *)cog_android_native_text_input_type},
    {"textInputCaret", "()[F", (void *)cog_android_native_text_input_caret},
    {"textEdited", "(I[B[BII)V", (void *)cog_android_native_text_edited},
    {"actionKeyPressed", "()V", (void *)cog_android_native_action_key_pressed},
    // onTrimMemory's.
    {"trimMemory", "(I)V", (void *)trim_memory},
    {nullptr, nullptr, nullptr},
};

static const char cog_activity_class_name[] = "com.dvoyni.cog.CogActivity";

// Held while the activity alive changes and through each call into it. A pthread mutex, since the UI thread runs
// beside cog's thread in single-thread mode too.
static pthread_mutex_t alive_lock = PTHREAD_MUTEX_INITIALIZER;
// The activity alive and a global reference to its Java object, which calls into it take; NULL between an onDestroy
// and the next onCreate. The reference is NULL also while the activity is no CogActivity.
static ANativeActivity *alive_activity;
static jobject alive_object;

// Whether the first activity was a CogActivity, which every later one is too, since the manifest names one class: set
// on the UI thread at the first onCreate.
static bool cog_activity_bound;
static bool first_created = true;
// How often the class was bound and its natives registered: written on the UI thread, read on any.
static _Atomic uint32_t natives_registration_count;

uint32_t cog_android_natives_registration_count(void) {
    return natives_registration_count;
}

// Finds CogActivity through activity's class loader, and binds it where activity is one: registers its natives.
// Logs once where it is not.
static void bind_cog_activity(ANativeActivity *activity) {
    JNIEnv *env = activity->env;
    jclass activity_class = (*env)->GetObjectClass(env, activity->clazz);
    jmethodID get_class_loader =
        (*env)->GetMethodID(env, activity_class, "getClassLoader", "()Ljava/lang/ClassLoader;");
    jobject loader = (*env)->CallObjectMethod(env, activity->clazz, get_class_loader);
    jclass loader_class = (*env)->GetObjectClass(env, loader);
    jmethodID load_class =
        (*env)->GetMethodID(env, loader_class, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    jstring name = (*env)->NewStringUTF(env, cog_activity_class_name);
    jclass cog_activity = (*env)->CallObjectMethod(env, loader, load_class, name);
    // An APK with no dex throws ClassNotFoundException here.
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        cog_activity = nullptr;
    }
    if (cog_activity && (*env)->IsInstanceOf(env, activity->clazz, cog_activity)) {
        jint count = 0;
        while (natives[count].name) count++;
        // ART warns of a registration of no natives, so none is made while the table is empty.
        if (count > 0 && (*env)->RegisterNatives(env, cog_activity, natives, count) != JNI_OK)
            core_api->log(COG_LOG_FATAL, "Android: %s's natives cannot be registered", cog_activity_class_name);
        cog_activity_bound = true;
        natives_registration_count++;
    } else {
        core_api->log(COG_LOG_WARN,
                "Android: the activity is not %s, which the manifest should name: typed text, safe-area changes, "
                "URLs, vibrating and low memory from API 34 won't work",
                cog_activity_class_name);
    }
    if (cog_activity) (*env)->DeleteLocalRef(env, cog_activity);
    (*env)->DeleteLocalRef(env, name);
    (*env)->DeleteLocalRef(env, loader_class);
    (*env)->DeleteLocalRef(env, loader);
    (*env)->DeleteLocalRef(env, activity_class);
}

void cog_android_activity_created(ANativeActivity *activity) {
    if (first_created) {
        first_created = false;
        bind_cog_activity(activity);
    }
    JNIEnv *env = activity->env;
    jobject object = cog_activity_bound ? (*env)->NewGlobalRef(env, activity->clazz) : nullptr;
    pthread_mutex_lock(&alive_lock);
    // Android may make the next activity before the last one's onDestroy, which then finds it no longer alive.
    if (alive_object) (*env)->DeleteGlobalRef(env, alive_object);
    alive_activity = activity;
    alive_object = object;
    cog_android_device_take_activity(activity);
    pthread_mutex_unlock(&alive_lock);
}

// Written on the UI thread alone, so read there without the lock.
ANativeActivity *cog_android_activity_alive(void) {
    return alive_activity;
}

// Whether the activity's isFinishing() is true, or false, the exception cleared, where it throws.
static bool is_finishing(ANativeActivity *activity) {
    JNIEnv *env = activity->env;
    jclass activity_class = (*env)->GetObjectClass(env, activity->clazz);
    jmethodID is_finishing = (*env)->GetMethodID(env, activity_class, "isFinishing", "()Z");
    bool finishing = (*env)->CallBooleanMethod(env, activity->clazz, is_finishing);
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        finishing = false;
    }
    (*env)->DeleteLocalRef(env, activity_class);
    return finishing;
}

bool cog_android_activity_destroyed(ANativeActivity *activity) {
    pthread_mutex_lock(&alive_lock);
    bool was_alive = activity == alive_activity;
    if (was_alive) {
        if (alive_object) (*activity->env)->DeleteGlobalRef(activity->env, alive_object);
        alive_activity = nullptr;
        alive_object = nullptr;
    }
    pthread_mutex_unlock(&alive_lock);
    return was_alive && is_finishing(activity);
}

bool cog_android_finish_activity(void) {
    pthread_mutex_lock(&alive_lock);
    ANativeActivity *activity = alive_activity;
    if (activity) ANativeActivity_finish(activity);
    pthread_mutex_unlock(&alive_lock);
    return activity;
}

bool cog_android_call_activity(cog_android_activity_fn fn, void *payload) {
    pthread_mutex_lock(&alive_lock);
    if (!alive_object) {
        pthread_mutex_unlock(&alive_lock);
        return false;
    }
    JavaVM *vm = alive_activity->vm;
    JNIEnv *env;
    jint status = (*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6);
    // A thread the VM does not know, such as a job worker, is attached for the call alone.
    bool attached = status == JNI_EDETACHED;
    if (attached) status = (*vm)->AttachCurrentThread(vm, &env, nullptr);
    if (status != JNI_OK) {
        pthread_mutex_unlock(&alive_lock);
        core_api->log(COG_LOG_ERROR, "Android: a thread cannot attach to the Java VM to call %s", cog_activity_class_name);
        return false;
    }
    fn(env, alive_object, payload);
    if ((*env)->ExceptionCheck(env)) {
        // Logcat gets the exception and its stack.
        (*env)->ExceptionDescribe(env);
        (*env)->ExceptionClear(env);
        core_api->log(COG_LOG_ERROR, "Android: a call into %s threw", cog_activity_class_name);
    }
    pthread_mutex_unlock(&alive_lock);
    if (attached) (*vm)->DetachCurrentThread(vm);
    return true;
}

bool cog_android_call_native_activity(cog_android_native_activity_fn fn, void *payload) {
    pthread_mutex_lock(&alive_lock);
    bool alive = alive_activity;
    if (alive) fn(alive_activity, payload);
    pthread_mutex_unlock(&alive_lock);
    return alive;
}
