// Android's window settings and its display (api.md, Window; architecture.md, Window and Platform code).
//
// Orientation and fullscreen are the activity's, set on the UI thread. cog's thread records the last of each asked and
// writes a byte into a pipe whose read end sits on the UI thread's looper, added at the first ANativeActivity_onCreate,
// which runs there; the looper's callback makes the JNI calls on the activity alive. Each onCreate makes them again, on
// an activity Android makes again, before it shows. Orientation is setRequestedOrientation's user landscape, user
// portrait or full user, each within the player's rotation lock. Fullscreen hides the status and navigation bars, a
// swipe showing them for a moment: through WindowInsetsController from API 30, and through the immersive-sticky flags
// at API 29, set again as the window regains focus, since Android clears them.
//
// The display's real size in pixels in its current rotation and its refresh rate are read through JNI, and the
// configuration's density through AConfiguration, on the UI thread at each onCreate and each configuration change, and
// from API 30 as the refresh rate changes, since one read as the app starts may be its launch's own, as a phone running
// at 90 Hz through the animation and at 60 Hz after it; cog's thread reports the display as its frames begin, and reads
// the scale, the density over 160, as it reports the window.

#define _GNU_SOURCE // pipe2

#include "platform/platform.h"
#include "cog.h"

#include <android/api-level.h>
#include <android/choreographer.h>
#include <android/configuration.h>
#include <android/looper.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <string.h>
#include <unistd.h>

// ActivityInfo's SCREEN_ORIENTATION_ values cog asks for.
constexpr int32_t screen_orientation_user_landscape = 11;
constexpr int32_t screen_orientation_user_portrait = 12;
constexpr int32_t screen_orientation_full_user = 13;

int32_t cog_android_screen_orientation(cog_orientation orientation) {
    switch (orientation) {
    case COG_ORIENTATION_LANDSCAPE: return screen_orientation_user_landscape;
    case COG_ORIENTATION_PORTRAIT: return screen_orientation_user_portrait;
    default: return screen_orientation_full_user;
    }
}

cog_android_fullscreen_calls cog_android_fullscreen_calls_at(int api_level) {
    return api_level >= 30 ? COG_ANDROID_FULLSCREEN_INSETS_CONTROLLER : COG_ANDROID_FULLSCREEN_IMMERSIVE_FLAGS;
}

// View's SYSTEM_UI_FLAG_ values.
constexpr int32_t system_ui_flag_hide_navigation = 0x2;
constexpr int32_t system_ui_flag_fullscreen = 0x4;
constexpr int32_t system_ui_flag_layout_stable = 0x100;
constexpr int32_t system_ui_flag_layout_hide_navigation = 0x200;
constexpr int32_t system_ui_flag_layout_fullscreen = 0x400;
constexpr int32_t system_ui_flag_immersive_sticky = 0x1000;

int32_t cog_android_system_ui_flags(bool fullscreen) {
    if (!fullscreen) return 0;
    return system_ui_flag_immersive_sticky | system_ui_flag_layout_fullscreen | system_ui_flag_layout_hide_navigation |
           system_ui_flag_layout_stable | system_ui_flag_fullscreen | system_ui_flag_hide_navigation;
}

// WindowInsetsController's BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE: hidden bars a swipe shows for a moment.
constexpr int32_t behavior_show_transient_bars_by_swipe = 2;

// The configuration's density of a scale of 1.
constexpr float density_of_scale_1 = 160;

static struct {
    // A pthread mutex, since the UI thread runs beside cog's thread in single-thread mode too.
    pthread_mutex_t lock;
    // Under the lock, written by cog's thread: what was asked, the last of each.
    bool orientation_asked;
    int32_t screen_orientation;
    bool fullscreen_asked, fullscreen;
    // Under the lock, written on the UI thread: the display and the scale read last, and how often they were read.
    cog_display_state display;
    float scale;
    uint32_t read_count;
    // The pipe's write end: set at the first onCreate, before cog's thread starts, so it reads it as set; -1 until
    // then, as in a plain executable.
    int pipe_write;
} settings = {.lock = PTHREAD_MUTEX_INITIALIZER, .scale = 1, .pipe_write = -1};

// The object name gives, called on object with signature, or NULL where object is NULL or an exception is pending.
static jobject call_object(JNIEnv *env, jobject object, const char *name, const char *signature) {
    if (!object || (*env)->ExceptionCheck(env)) return nullptr;
    jclass class = (*env)->GetObjectClass(env, object);
    jmethodID method = (*env)->GetMethodID(env, class, name, signature);
    return method ? (*env)->CallObjectMethod(env, object, method) : nullptr;
}

// Calls the method name, taking one int, on object, unless object is NULL or an exception is pending.
static void call_with_int(JNIEnv *env, jobject object, const char *name, jint value) {
    if (!object || (*env)->ExceptionCheck(env)) return;
    jclass class = (*env)->GetObjectClass(env, object);
    jmethodID method = (*env)->GetMethodID(env, class, name, "(I)V");
    if (method) (*env)->CallVoidMethod(env, object, method, value);
}

// WindowInsets.Type's types of the status and navigation bars, or 0 where an exception is pending.
static jint system_bar_types(JNIEnv *env) {
    if ((*env)->ExceptionCheck(env)) return 0;
    jclass insets_type_class = (*env)->FindClass(env, "android/view/WindowInsets$Type");
    if (!insets_type_class) return 0;
    jmethodID status_bars_method = (*env)->GetStaticMethodID(env, insets_type_class, "statusBars", "()I");
    jmethodID navigation_bars_method = (*env)->GetStaticMethodID(env, insets_type_class, "navigationBars", "()I");
    if (!status_bars_method || !navigation_bars_method) return 0;
    jint status_bar_type = (*env)->CallStaticIntMethod(env, insets_type_class, status_bars_method);
    return status_bar_type | (*env)->CallStaticIntMethod(env, insets_type_class, navigation_bars_method);
}

// Logs and clears an exception the calls left, naming what they did.
static void log_exception(JNIEnv *env, const char *what) {
    if (!(*env)->ExceptionCheck(env)) return;
    // Logcat gets the exception and its stack.
    (*env)->ExceptionDescribe(env);
    (*env)->ExceptionClear(env);
    cog_log(COG_LOG_ERROR, "Android: %s threw", what);
}

// The UI thread's: hides or shows the system bars of activity's window.
static void set_fullscreen(JNIEnv *env, jobject activity, bool fullscreen) {
    jobject window = call_object(env, activity, "getWindow", "()Landroid/view/Window;");
    if (cog_android_fullscreen_calls_at(android_get_device_api_level()) == COG_ANDROID_FULLSCREEN_INSETS_CONTROLLER) {
        jobject controller = call_object(env, window, "getInsetsController", "()Landroid/view/WindowInsetsController;");
        jint bar_types = system_bar_types(env);
        if (fullscreen) {
            call_with_int(env, controller, "setSystemBarsBehavior", behavior_show_transient_bars_by_swipe);
            call_with_int(env, controller, "hide", bar_types);
        } else {
            call_with_int(env, controller, "show", bar_types);
        }
    } else {
        jobject decor = call_object(env, window, "getDecorView", "()Landroid/view/View;");
        call_with_int(env, decor, "setSystemUiVisibility", cog_android_system_ui_flags(fullscreen));
    }
}

// The UI thread's: makes the requests asked so far on activity, fullscreen alone where told.
static void make_requests(ANativeActivity *activity, bool fullscreen_alone) {
    pthread_mutex_lock(&settings.lock);
    bool orientation_asked = settings.orientation_asked && !fullscreen_alone;
    int32_t screen_orientation = settings.screen_orientation;
    bool fullscreen_asked = settings.fullscreen_asked, fullscreen = settings.fullscreen;
    pthread_mutex_unlock(&settings.lock);
    if (!orientation_asked && !fullscreen_asked) return;
    JNIEnv *env = activity->env;
    // Frees the calls' local references, which a callback the looper calls would otherwise keep.
    if ((*env)->PushLocalFrame(env, 16) != JNI_OK) {
        log_exception(env, "making room for the window's settings");
        return;
    }
    if (orientation_asked) call_with_int(env, activity->clazz, "setRequestedOrientation", screen_orientation);
    if (fullscreen_asked) set_fullscreen(env, activity->clazz, fullscreen);
    log_exception(env, "setting the window's orientation or fullscreen");
    (*env)->PopLocalFrame(env, nullptr);
}

// The looper's callback for the pipe's read end, on the UI thread: drains it, then makes the requests on the activity
// alive, if any; the next onCreate makes them otherwise.
static int take_requests(int fd, int, void *) {
    char drained[64];
    while (read(fd, drained, sizeof drained) > 0) {}
    ANativeActivity *activity = cog_android_activity_alive();
    if (activity) make_requests(activity, false);
    return 1; // keeps the callback
}

void cog_android_window_ask(const cog_window_changes *changes) {
    if (!changes->orientation_set && !changes->fullscreen_set) return;
    pthread_mutex_lock(&settings.lock);
    if (changes->orientation_set) {
        settings.orientation_asked = true;
        settings.screen_orientation = cog_android_screen_orientation(changes->orientation);
    }
    if (changes->fullscreen_set) {
        settings.fullscreen_asked = true;
        settings.fullscreen = changes->fullscreen;
    }
    pthread_mutex_unlock(&settings.lock);
    if (settings.pipe_write < 0) return;
    // A full pipe already holds a byte the callback has yet to take, which makes these too.
    if (write(settings.pipe_write, &(char){1}, 1) < 0 && errno != EAGAIN)
        cog_log(COG_LOG_ERROR, "Android: the window's orientation and fullscreen cannot reach the UI thread: %s",
                strerror(errno));
}

// The UI thread's, at each onCreate and as the configuration changes: reads the display's real size in its current
// rotation and its refresh rate through JNI, and the configuration's density, keeping what was read last where either
// cannot be read.
static void read_display(ANativeActivity *activity) {
    JNIEnv *env = activity->env;
    if ((*env)->PushLocalFrame(env, 16) != JNI_OK) {
        log_exception(env, "making room to read the display");
        return;
    }
    jobject manager = call_object(env, activity->clazz, "getWindowManager", "()Landroid/view/WindowManager;");
    jobject display = call_object(env, manager, "getDefaultDisplay", "()Landroid/view/Display;");
    jclass point_class = display ? (*env)->FindClass(env, "android/graphics/Point") : nullptr;
    jobject point = point_class ? (*env)->AllocObject(env, point_class) : nullptr;
    jclass display_class = point ? (*env)->GetObjectClass(env, display) : nullptr;
    jmethodID get_real_size =
        display_class ? (*env)->GetMethodID(env, display_class, "getRealSize", "(Landroid/graphics/Point;)V") : nullptr;
    jmethodID get_refresh_rate =
        get_real_size ? (*env)->GetMethodID(env, display_class, "getRefreshRate", "()F") : nullptr;
    cog_display_state read = {};
    if (get_refresh_rate) {
        (*env)->CallVoidMethod(env, display, get_real_size, point);
        read.refresh_rate = (*env)->CallFloatMethod(env, display, get_refresh_rate);
        read.size.w = (*env)->GetIntField(env, point, (*env)->GetFieldID(env, point_class, "x", "I"));
        read.size.h = (*env)->GetIntField(env, point, (*env)->GetFieldID(env, point_class, "y", "I"));
    }
    bool display_read = get_refresh_rate && !(*env)->ExceptionCheck(env);
    log_exception(env, "reading the display");
    (*env)->PopLocalFrame(env, nullptr);
    AConfiguration *configuration = AConfiguration_new();
    AConfiguration_fromAssetManager(configuration, activity->assetManager);
    int32_t density = AConfiguration_getDensity(configuration);
    AConfiguration_delete(configuration);
    pthread_mutex_lock(&settings.lock);
    if (display_read) settings.display = read;
    // The default, any and none are no density: the scale stays.
    if (density > 0 && density < ACONFIGURATION_DENSITY_ANY) settings.scale = (float)density / density_of_scale_1;
    settings.read_count++;
    pthread_mutex_unlock(&settings.lock);
}

// NativeActivity's onWindowFocusChanged: API 29's immersive flags set again as the window regains focus.
static void focus_changed(ANativeActivity *activity, int focused) {
    if (focused && cog_android_fullscreen_calls_at(android_get_device_api_level()) ==
                       COG_ANDROID_FULLSCREEN_IMMERSIVE_FLAGS)
        make_requests(activity, true);
}

// The UI thread's choreographer's callback as the display's refresh rate changes: the display read again.
static void refresh_rate_changed(int64_t, void *) {
    ANativeActivity *activity = cog_android_activity_alive();
    if (activity) read_display(activity);
}

// AChoreographer_registerRefreshRateCallback, from API 30, looked up since cog runs from API 29.
typedef void (*register_refresh_rate_callback_fn)(AChoreographer *, AChoreographer_refreshRateCallback, void *);

// Follows the refresh rate's changes from API 30: on the UI thread, at the first onCreate.
static void follow_refresh_rate(void) {
    register_refresh_rate_callback_fn register_callback =
        (register_refresh_rate_callback_fn)dlsym(RTLD_DEFAULT, "AChoreographer_registerRefreshRateCallback");
    if (register_callback) register_callback(AChoreographer_getInstance(), refresh_rate_changed, nullptr);
}

// Adds the pipe's read end to the UI thread's looper: on the UI thread, at the first onCreate.
static void add_pipe(void) {
    int ends[2];
    if (pipe2(ends, O_CLOEXEC | O_NONBLOCK) != 0) {
        cog_log(COG_LOG_ERROR, "Android: the window's orientation and fullscreen have no pipe: %s", strerror(errno));
        return;
    }
    if (ALooper_addFd(ALooper_forThread(), ends[0], ALOOPER_POLL_CALLBACK, ALOOPER_EVENT_INPUT, take_requests,
                      nullptr) != 1) {
        cog_log(COG_LOG_ERROR, "Android: the window's orientation and fullscreen cannot reach the UI thread's looper");
        close(ends[0]);
        close(ends[1]);
        return;
    }
    settings.pipe_write = ends[1];
}

void cog_android_window_created(ANativeActivity *activity) {
    static bool first_created = true;
    if (first_created) {
        first_created = false;
        add_pipe();
        follow_refresh_rate();
    }
    activity->callbacks->onConfigurationChanged = read_display;
    activity->callbacks->onWindowFocusChanged = focus_changed;
    read_display(activity);
    make_requests(activity, false);
}

void cog_android_display_follow(void) {
    static uint32_t read_count_reported;
    pthread_mutex_lock(&settings.lock);
    uint32_t read_count = settings.read_count;
    cog_display_state display = settings.display;
    pthread_mutex_unlock(&settings.lock);
    if (read_count == read_count_reported) return;
    read_count_reported = read_count;
    cog_display_report(&display);
}

float cog_android_window_scale(void) {
    pthread_mutex_lock(&settings.lock);
    float scale = settings.scale;
    pthread_mutex_unlock(&settings.lock);
    return scale;
}
