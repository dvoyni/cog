// Android's answers to platform info and the device calls (api.md, Platform info, Device; architecture.md, Platform
// info and device; platform.h): the version, the device, the SoC and the language are system properties, and the
// CPU's name, where the kernel gives one, and the RAM are read from /proc as on Linux, so a plain executable run
// through adb shell tells them too; the cores are those the system has, online or not. URLs open through an
// ACTION_VIEW intent started on the activity alive, and vibrations play as a one-shot VibrationEffect through the
// Vibrator service, both through JNI on cog's main thread, which stays attached to the Java VM. Keep-awake is the
// activity's window flag KEEP_SCREEN_ON, set through NativeActivity, which needs no JNI, and set again on each
// activity Android makes.
//
// Each call into an activity goes through activity.c, under the lock its onCreate and onDestroy take, so Android's UI
// thread destroys it not meanwhile, and logs what failed once it is let go. URLs and vibrations need a CogActivity;
// keep-awake works with any activity. Every local reference a call makes is freed with its local frame, since cog's
// main thread, attached for good, never returns to Java to free them.

#include "core/api.h"
#include "platform/builtin/platform.h"
#include "platform/builtin/posix/proc.h"
#include "cog.h"

#include <android/native_activity.h>
#include <android/window.h>
#include <jni.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/system_properties.h>
#include <unistd.h>

// ---- Platform info

// The value of the system property name into to, "" where it has none.
static void read_property(const char *name, char *to, size_t size) {
    char value[PROP_VALUE_MAX] = "";
    __system_property_get(name, value);
    snprintf(to, size, "%s", value);
}

// The SoC's maker and model, as "Mediatek MT6769V/CB", where the system names its model (API 31 and later), into to;
// "" where it does not.
static void read_soc_name(char *to, size_t size) {
    char maker[PROP_VALUE_MAX], model[PROP_VALUE_MAX];
    read_property("ro.soc.manufacturer", maker, sizeof maker);
    read_property("ro.soc.model", model, sizeof model);
    snprintf(to, size, "%s%s%s", *model ? maker : "", *maker && *model ? " " : "", model);
}

void cog_system_read_info(cog_system_info *info) {
    snprintf(info->os_name, sizeof info->os_name, "Android");
    read_property("ro.build.version.release", info->os_version, sizeof info->os_version);
    read_property("ro.product.manufacturer", info->device_vendor, sizeof info->device_vendor);
    read_property("ro.product.model", info->device_name, sizeof info->device_name);
    // arm64's kernels name no model; x86_64's, as the emulator's, do.
    if (!cog_proc_read_field("/proc/cpuinfo", "model name", info->cpu_name, sizeof info->cpu_name))
        read_soc_name(info->cpu_name, sizeof info->cpu_name);
    // Phones take cores offline and back as their load changes, so those online are a passing count.
    long cores = sysconf(_SC_NPROCESSORS_CONF);
    info->cpu_cores = cores > 0 ? (uint32_t)cores : 0;
    info->ram_total = cog_proc_read_memory_field("MemTotal");
    // The first of the user's languages, as Settings keeps it; the build's own where the user never chose one.
    read_property("persist.sys.locale", info->locale, sizeof info->locale);
    if (!*info->locale) read_property("ro.product.locale", info->locale, sizeof info->locale);
}

uint64_t cog_system_ram_available(void) {
    return cog_proc_read_memory_field("MemAvailable");
}

// ---- Calls into Java, on cog's main thread inside cog_android_call_activity

// What a call into Java could not do, logged once the activity is let go: "" where it did all.
typedef struct java_problem {
    char text[256];
} java_problem;

// How many local references a call into the activity makes at most, freed with its local frame.
constexpr jint local_reference_count = 16;

// Whether a Java exception is pending: if so, it is cleared, and kept in *thrown, a local reference.
static bool take_exception(JNIEnv *env, jthrowable *thrown) {
    if (!(*env)->ExceptionCheck(env)) return false;
    *thrown = (*env)->ExceptionOccurred(env);
    (*env)->ExceptionClear(env);
    return true;
}

// Whether thrown is an instance of the class named, as JNI names it, such as "java/lang/SecurityException".
static bool is_instance(JNIEnv *env, jthrowable thrown, const char *class_name) {
    jclass class = (*env)->FindClass(env, class_name);
    if (!class) {
        (*env)->ExceptionClear(env);
        return false;
    }
    return (*env)->IsInstanceOf(env, thrown, class);
}

// What thrown says of itself, its toString, after what into problem.
static void describe(JNIEnv *env, jthrowable thrown, const char *what, java_problem *problem) {
    jclass class = (*env)->GetObjectClass(env, thrown);
    jmethodID to_string = (*env)->GetMethodID(env, class, "toString", "()Ljava/lang/String;");
    jstring text = to_string ? (*env)->CallObjectMethod(env, thrown, to_string) : nullptr;
    const char *chars = text && !(*env)->ExceptionCheck(env) ? (*env)->GetStringUTFChars(env, text, nullptr) : nullptr;
    (*env)->ExceptionClear(env);
    snprintf(problem->text, sizeof problem->text, "%s: %s", what, chars ? chars : "an exception that says nothing");
    if (chars) (*env)->ReleaseStringUTFChars(env, text, chars);
}

// text, UTF-8, as a Java string, decoded by Java's own String(byte[], "UTF-8"), since JNI's NewStringUTF takes modified
// UTF-8 alone; NULL, with an exception pending, where it cannot be made.
static jstring make_java_string(JNIEnv *env, const char *text) {
    jsize length = (jsize)strlen(text);
    jbyteArray bytes = (*env)->NewByteArray(env, length);
    if (!bytes) return nullptr;
    (*env)->SetByteArrayRegion(env, bytes, 0, length, (const jbyte *)text);
    jclass string_class = (*env)->FindClass(env, "java/lang/String");
    jmethodID make = string_class ? (*env)->GetMethodID(env, string_class, "<init>", "([BLjava/lang/String;)V") : nullptr;
    jstring charset = make ? (*env)->NewStringUTF(env, "UTF-8") : nullptr;
    return charset ? (*env)->NewObject(env, string_class, make, bytes, charset) : nullptr;
}

// ---- URLs

// Activity.startActivity(intent), the real call cog_android_start_activity makes.
static void start_activity(JNIEnv *env, jobject activity, jobject intent) {
    jclass activity_class = (*env)->GetObjectClass(env, activity);
    jmethodID start = (*env)->GetMethodID(env, activity_class, "startActivity", "(Landroid/content/Intent;)V");
    if (start) (*env)->CallVoidMethod(env, activity, start, intent);
}

void (*cog_android_start_activity)(JNIEnv *env, jobject activity, jobject intent) = start_activity;

// Starts an ACTION_VIEW intent for url from the activity: new Intent(Intent.ACTION_VIEW, Uri.parse(url)), handed to
// cog_android_start_activity.
static void start_view_intent(JNIEnv *env, jobject activity, const char *url, java_problem *problem) {
    jstring text = make_java_string(env, url);
    jclass uri_class = text ? (*env)->FindClass(env, "android/net/Uri") : nullptr;
    jmethodID parse =
        uri_class ? (*env)->GetStaticMethodID(env, uri_class, "parse", "(Ljava/lang/String;)Landroid/net/Uri;") : nullptr;
    jobject uri = parse ? (*env)->CallStaticObjectMethod(env, uri_class, parse, text) : nullptr;
    jclass intent_class = uri ? (*env)->FindClass(env, "android/content/Intent") : nullptr;
    jmethodID make_intent =
        intent_class ? (*env)->GetMethodID(env, intent_class, "<init>", "(Ljava/lang/String;Landroid/net/Uri;)V") : nullptr;
    jstring action = make_intent ? (*env)->NewStringUTF(env, "android.intent.action.VIEW") : nullptr;
    jobject intent = action ? (*env)->NewObject(env, intent_class, make_intent, action, uri) : nullptr;
    if (intent) cog_android_start_activity(env, activity, intent);
    jthrowable thrown = nullptr;
    if (!take_exception(env, &thrown)) return;
    if (is_instance(env, thrown, "android/content/ActivityNotFoundException"))
        snprintf(problem->text, sizeof problem->text, "%s: no app opens it", url);
    else
        describe(env, thrown, url, problem);
}

// A URL to open and what opening it could not do: cog_system_open_url's payload.
typedef struct url_opening {
    const char *url;
    java_problem problem;
} url_opening;

static void open_url_from_activity(JNIEnv *env, jobject activity, void *payload) {
    url_opening *opening = payload;
    if ((*env)->PushLocalFrame(env, local_reference_count) != JNI_OK) return;
    start_view_intent(env, activity, opening->url, &opening->problem);
    (*env)->PopLocalFrame(env, nullptr);
}

void cog_system_open_url(const char *url) {
    url_opening opening = {.url = url};
    if (!cog_android_call_activity(open_url_from_activity, &opening))
        snprintf(opening.problem.text, sizeof opening.problem.text, "%s: no CogActivity is alive to open it from", url);
    if (*opening.problem.text) core_api->fail_later("%s", opening.problem.text);
}

// ---- Keep-awake

// Whether the screen is kept on, for every activity Android makes: written on the main thread before it is set on
// the activity alive, and read as Android makes one, both under the activity's lock, so the newest activity always
// ends with the newest value.
static _Atomic bool kept_awake;

static void set_keep_screen_on(ANativeActivity *activity, void *payload) {
    bool on = *(bool *)payload;
    ANativeActivity_setWindowFlags(activity, on ? AWINDOW_FLAG_KEEP_SCREEN_ON : 0, on ? 0 : AWINDOW_FLAG_KEEP_SCREEN_ON);
}

void cog_system_keep_awake(bool awake) {
    if (kept_awake == awake) return;
    kept_awake = awake;
    cog_android_call_native_activity(set_keep_screen_on, &awake);
}

void cog_android_device_take_activity(ANativeActivity *activity) {
    bool on = kept_awake;
    if (on) set_keep_screen_on(activity, &on);
}

// ---- Vibrate

// Vibrator.DEFAULT_AMPLITUDE, for a vibrator that controls no amplitude.
constexpr jint default_amplitude = -1;

// Whether Android refused a vibration, since the manifest asks no VIBRATE permission: logged once. The main thread's.
static bool vibrating_refused;

// Vibrator.vibrate(VibrationEffect.createOneShot(milliseconds, amplitude)), the real call cog_android_vibrate makes.
static void vibrate(JNIEnv *env, jobject vibrator, jlong milliseconds, jint amplitude) {
    jclass effect_class = (*env)->FindClass(env, "android/os/VibrationEffect");
    jmethodID one_shot =
        effect_class ? (*env)->GetStaticMethodID(env, effect_class, "createOneShot", "(JI)Landroid/os/VibrationEffect;")
                     : nullptr;
    jobject effect = one_shot ? (*env)->CallStaticObjectMethod(env, effect_class, one_shot, milliseconds, amplitude)
                              : nullptr;
    jclass vibrator_class = effect ? (*env)->GetObjectClass(env, vibrator) : nullptr;
    jmethodID play =
        vibrator_class ? (*env)->GetMethodID(env, vibrator_class, "vibrate", "(Landroid/os/VibrationEffect;)V") : nullptr;
    if (play) (*env)->CallVoidMethod(env, vibrator, play, effect);
}

void (*cog_android_vibrate)(JNIEnv *env, jobject vibrator, jlong milliseconds, jint amplitude) = vibrate;

// Plays a one-shot vibration of milliseconds on the activity's vibrator, where it has one, through
// cog_android_vibrate: its amplitude, from 1 to 255, the strength's where the vibrator controls amplitude, else its
// default one; nothing for an amplitude of 0.
static void play_vibration(JNIEnv *env, jobject activity, float strength, jlong milliseconds, java_problem *problem) {
    jclass activity_class = (*env)->GetObjectClass(env, activity);
    jmethodID get_service =
        (*env)->GetMethodID(env, activity_class, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;");
    jstring service_name = get_service ? (*env)->NewStringUTF(env, "vibrator") : nullptr;
    jobject vibrator = service_name ? (*env)->CallObjectMethod(env, activity, get_service, service_name) : nullptr;
    jclass vibrator_class = vibrator ? (*env)->FindClass(env, "android/os/Vibrator") : nullptr;
    jmethodID has_vibrator = vibrator_class ? (*env)->GetMethodID(env, vibrator_class, "hasVibrator", "()Z") : nullptr;
    jmethodID controls_amplitude =
        has_vibrator ? (*env)->GetMethodID(env, vibrator_class, "hasAmplitudeControl", "()Z") : nullptr;
    if (controls_amplitude && (*env)->CallBooleanMethod(env, vibrator, has_vibrator) && !(*env)->ExceptionCheck(env)) {
        jint amplitude = (*env)->CallBooleanMethod(env, vibrator, controls_amplitude) ? (jint)lroundf(strength * 255)
                                                                                     : default_amplitude;
        if (amplitude && !(*env)->ExceptionCheck(env)) cog_android_vibrate(env, vibrator, milliseconds, amplitude);
    }
    jthrowable thrown = nullptr;
    if (!take_exception(env, &thrown)) return;
    if (!is_instance(env, thrown, "java/lang/SecurityException")) {
        describe(env, thrown, "platform_api->vibrate: Android could not vibrate", problem);
    } else if (!vibrating_refused) {
        vibrating_refused = true;
        snprintf(problem->text, sizeof problem->text,
                 "platform_api->vibrate: Android refuses to vibrate, since the app's manifest asks no "
                 "android.permission.VIBRATE");
    }
}

// A vibration to play and what playing it could not do: cog_system_vibrate's payload.
typedef struct vibration {
    float strength;
    jlong milliseconds;
    java_problem problem;
} vibration;

static void vibrate_from_activity(JNIEnv *env, jobject activity, void *payload) {
    vibration *asked = payload;
    if ((*env)->PushLocalFrame(env, local_reference_count) != JNI_OK) return;
    play_vibration(env, activity, asked->strength, asked->milliseconds, &asked->problem);
    (*env)->PopLocalFrame(env, nullptr);
}

// The arguments are checked. Without a CogActivity alive, as in a plain executable, there is no vibrator to ask for.
void cog_system_vibrate(float strength, float seconds) {
    double milliseconds = round((double)seconds * 1000);
    if (milliseconds < 1) return;
    // Some 35 years stand for any longer.
    vibration asked = {.strength = strength, .milliseconds = (jlong)fmin(milliseconds, 0x1p40)};
    cog_android_call_activity(vibrate_from_activity, &asked);
    if (*asked.problem.text) core_api->fail_later("%s", asked.problem.text);
}

// cog_system_poll_low_memory is the lifecycle's, in run.c, which hands the warnings the UI thread recorded to the loop.
