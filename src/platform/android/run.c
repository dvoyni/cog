// cog_run and cog_test_run on Android, and the entry point NativeActivity calls after loading the game's library
// (api.md, Main loop, Tests; architecture.md, Main loop, Platform code, Entry points and Testing).
//
// ANativeActivity_onCreate runs on the UI thread, whose callbacks must return quickly: at its first call in the
// process it starts the engine's main thread, which calls the game's main(), and returns at once. That thread gets its
// own ALooper, which the choreographer and the input queue need, and stays attached to the Java VM until main()
// returns. cog_run runs the loop there, windowless: frames run as updates fall due, sleeping between them. Before it
// starts that thread, it records what the disks need from the activity (disk.c). Each frame's step 1 also applies
// text input turned on or off and hands input what CogActivity's field typed (text.c).
//
// Android never unloads the library, so a later onCreate, as for an activity Android makes again, starts no second
// main(). Each onCreate hands its activity to activity.c, which binds CogActivity at the first and keeps the activity
// alive for calls into it from any thread.
//
// With libcog.a inside the game's library, cog links the game's main; with libcog.so beside it, it cannot, and finds
// main at run time in the library NativeActivity loaded, which must export it. These sit in cog_run's object file, so
// a static link brings them along.
//
// The window is the activity's, so the first window setter asks nothing of Android but the orientation and fullscreen
// asked, which window.c makes on the UI thread: from that frame on, the surface follows the activity's native window,
// which the UI thread's callbacks give and take back. The first native window cog's thread takes makes gfx's device and
// its Vulkan surface; a later one makes only a new surface, on the same device. Android frees a native window once
// onNativeWindowDestroyed returns, so that callback wakes cog's thread and waits until it has dropped the surface, for
// at most release_timeout. With no native window, frames render nothing, sleeping between them as windowless ones do;
// with one, the choreographer paces them, its frame callbacks posted on cog's thread's looper. The window's size is the
// native window's, read each frame: a change, as at a turn the manifest handles in place, is a resize, and the surface
// is configured again at it. Size, minimum size and resizability do nothing more on a phone, and the size stays the
// last native window's while there is none, so the game sees at most a resize as the native window comes back. The
// scale is the configuration's density over 160, and fullscreen reads as asked, both reported with the size; the
// display is reported as each frame begins.
//
// cog_test_run runs the body on the thread main() runs on: the process's main thread in a plain executable, as an
// offscreen test is run through adb shell, and cog's thread in an app. An offscreen test draws into gfx's offscreen
// target and touches no system UI. A windowed one needs an app, and waits for the activity's native window, with no
// time limit, before the body; its steps follow the native window as cog_run's frames do.

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "cog.h"
#include "cog_test.h"

#include <android/choreographer.h>
#include <android/looper.h>
#include <android/native_activity.h>
#include <android/native_window.h>
#include <dlfcn.h>
#include <jni.h>
#include <math.h>
#include <pthread.h>

// How long onNativeWindowDestroyed waits for cog's thread to drop the surface: well under the five seconds Android
// gives a callback.
constexpr double release_timeout = 2;

// How long cog's thread waits for the choreographer's frame callback before running a frame anyway, so updates go on
// where the callbacks stop.
constexpr double tick_timeout = 0.1;

// The activity's native window, given and taken back on the UI thread, and the one cog's thread holds its surface on.
// A pthread mutex guards them, since cog_mutex does nothing in single-thread mode, where the UI thread still runs
// beside cog's.
static struct {
    pthread_mutex_t lock;
    ANativeWindow *given; // under the lock: Android's, with a reference of its own; NULL once taken back
    ANativeWindow *held;  // under the lock, written by cog's thread alone: with a reference of its own; NULL for none
    // Atomics, each moved under the lock and woken: as Android gives a native window, and as cog's thread drops one.
    uint32_t gives, drops;
    ALooper *looper; // cog's thread's, woken to drop a native window, set before it holds one
} native_window = {.lock = PTHREAD_MUTEX_INITIALIZER};

// The surface's size: the size reported last.
static cog_size reported_pixels(void) {
    return cog_window_reported()->size;
}

// Fullscreen as asked last: cog's thread's.
static bool fullscreen_asked;

// cog's thread's: reports the held native window's size, the scale and fullscreen as asked when one differs from what
// was read last, or always when told, keeping the rest of the state reported; the first report is focused, all of it
// safe. Then, at every call, whatever changed, reports the safe area the insets CogActivity tells leave of it, since
// fullscreen hides and shows the bars without a resize.
static void report_window(bool always) {
    static cog_window_state last_read;
    cog_window_state read = {
        .size = {ANativeWindow_getWidth(native_window.held), ANativeWindow_getHeight(native_window.held)},
        .fullscreen = fullscreen_asked,
        .scale = cog_android_window_scale(),
    };
    if (always || read.size.w != last_read.size.w || read.size.h != last_read.size.h ||
        read.fullscreen != last_read.fullscreen || read.scale != last_read.scale) {
        last_read = read;
        cog_window_state state = *cog_window_reported();
        if (state.scale == 0) state.focused = true; // none reported yet
        state.size = read.size;
        state.fullscreen = read.fullscreen;
        state.scale = read.scale;
        state.safe_area = (cog_rect){0, 0, read.size.w, read.size.h};
        cog_window_report(&state);
    }
    cog_android_report_safe_area();
}

// cog's thread's: drops the surface and lets go of the native window it is on, waking onNativeWindowDestroyed.
static void drop_native_window(void) {
    cog_gfx_drop_surface();
    pthread_mutex_lock(&native_window.lock);
    ANativeWindow *dropped = native_window.held;
    native_window.held = nullptr;
    __atomic_fetch_add(&native_window.drops, 1, __ATOMIC_SEQ_CST);
    pthread_mutex_unlock(&native_window.lock);
    cog_wake_all(&native_window.drops);
    ANativeWindow_release(dropped);
}

// Whether Android took back the native window held, or gave another: cog's thread's.
static bool native_window_changed(void) {
    pthread_mutex_lock(&native_window.lock);
    bool changed = native_window.given != native_window.held;
    pthread_mutex_unlock(&native_window.lock);
    return changed;
}

// cog's thread's, once the window is open: drops the surface on a native window Android took back, and makes one on a
// native window it gave, with gfx's device the first time unless a test put its own surface in place; then reports
// the size.
static void follow_native_window(void) {
    if (!native_window_changed()) {
        if (native_window.held) report_window(false);
        return;
    }
    if (native_window.held) drop_native_window();
    // Taken under the lock, so Android cannot take it back meanwhile without waiting for its drop.
    pthread_mutex_lock(&native_window.lock);
    ANativeWindow *taken = native_window.held = native_window.given;
    if (taken) ANativeWindow_acquire(taken);
    pthread_mutex_unlock(&native_window.lock);
    if (!taken) return;
    report_window(true);
    if (cog_hooks.acquire == cog_gfx_acquire_window)
        cog_gfx_open_window(&(cog_gfx_window){.android_window = taken, .pixels = reported_pixels});
}

// The UI thread's onNativeWindowCreated.
static void take_native_window(ANativeActivity *, ANativeWindow *window) {
    ANativeWindow_acquire(window);
    pthread_mutex_lock(&native_window.lock);
    native_window.given = window;
    __atomic_fetch_add(&native_window.gives, 1, __ATOMIC_SEQ_CST);
    pthread_mutex_unlock(&native_window.lock);
    cog_wake_all(&native_window.gives);
}

// The UI thread's onNativeWindowDestroyed: once it returns, Android frees the window, so it waits until cog's thread
// has dropped the surface on it, or release_timeout has passed, when it logs that the surface still held it.
static void give_back_native_window(ANativeActivity *, ANativeWindow *window) {
    pthread_mutex_lock(&native_window.lock);
    if (native_window.given == window) native_window.given = nullptr;
    bool held = native_window.held == window;
    uint32_t drops = native_window.drops;
    if (held) ALooper_wake(native_window.looper);
    pthread_mutex_unlock(&native_window.lock);
    double until = cog_get_time() + release_timeout;
    while (held) {
        double left = until - cog_get_time();
        if (left <= 0) {
            cog_log(COG_LOG_ERROR, "Android: the native window was taken back while the surface still held it, after "
                                   "waiting %g s for cog's thread",
                    release_timeout);
            break;
        }
        cog_wait_for(&native_window.drops, drops, (uint32_t)ceil(left * 1000));
        pthread_mutex_lock(&native_window.lock);
        held = native_window.held == window;
        drops = native_window.drops;
        pthread_mutex_unlock(&native_window.lock);
    }
    ANativeWindow_release(window);
}

// cog's thread's, in an app: waits until Android gives a native window, with no time limit, then follows it.
static void wait_for_native_window(void) {
    while (true) {
        pthread_mutex_lock(&native_window.lock);
        bool given = native_window.given;
        uint32_t gives = native_window.gives;
        pthread_mutex_unlock(&native_window.lock);
        if (given) break;
        cog_wait(&native_window.gives, gives);
    }
    follow_native_window();
}

// The window is the activity's: of its settings, the orientation and fullscreen asked reach Android, made on the UI
// thread, fullscreen reading as asked from the next report; and text input: CogActivity's field and its keyboard follow
// it, and hardware keys type text while it is on.
static void apply_window_changes(const cog_window_changes *changes) {
    cog_android_window_ask(changes);
    if (changes->fullscreen_set) fullscreen_asked = changes->fullscreen;
    cog_android_apply_text_input(changes);
    if (changes->text_input_set) cog_android_set_key_typing(changes->text_input);
}

// Opening the window asks nothing more of Android.
static const char *open_window(const cog_window_changes *changes) {
    apply_window_changes(changes);
    return nullptr;
}

// Step 1: the display reported where it was read again, the window opened if a setter asked for it, what
// CogActivity's text field typed handed to input, then the native window followed and the input queue read.
static void begin_frame(void) {
    cog_android_display_follow();
    cog_window_begin_frame(open_window, apply_window_changes);
    cog_android_take_text_edits();
    if (cog_window_is_open()) follow_native_window();
    cog_android_read_input();
}

// The hooks of the window and its surface, but those a test put in place.
static void use_window_hooks(void) {
    cog_hooks.begin_frame = begin_frame;
    if (!cog_hooks.acquire) cog_hooks.acquire = cog_gfx_acquire_window;
    if (!cog_hooks.present) cog_hooks.present = cog_gfx_present_window;
}

// Ends the loop: the last update waited for, what the engine held let go, and the surface dropped, so a native window
// taken back later waits for no one.
static void end_loop(void) {
    cog_loop_stop();
    if (native_window.held) drop_native_window();
}

// The choreographer's frame callback, posted and not yet called: cog's thread's.
static bool tick_posted;

static void clear_tick_posted(int64_t, void *) {
    tick_posted = false;
}

// Waits on cog's thread's looper for the choreographer's next frame callback, posting it unless posted already, or
// until the native window changes, or tick_timeout has passed.
static void wait_for_tick(void) {
    if (!tick_posted) {
        AChoreographer_postFrameCallback64(AChoreographer_getInstance(), clear_tick_posted, nullptr);
        tick_posted = true;
    }
    double until = cog_get_time() + tick_timeout;
    while (tick_posted && !native_window_changed()) {
        double left = until - cog_get_time();
        if (left <= 0) return;
        ALooper_pollOnce((int)ceil(left * 1000), nullptr, nullptr, nullptr);
    }
}

void cog_run(void) {
    use_window_hooks();
    cog_loop_start();
    while (cog_loop_frame()) {
        if (native_window.held)
            wait_for_tick();
        else
            cog_loop_sleep();
    }
    end_loop();
}

typedef int (*main_fn)(int argc, char **argv);

#if !defined(COG_EXPORTS)
int main(int argc, char **argv);
#endif

// The game's main: linked with libcog.a, looked up in the loaded libraries with libcog.so; NULL when none exports it.
static main_fn find_main(void) {
#if defined(COG_EXPORTS)
    return (main_fn)dlsym(RTLD_DEFAULT, "main");
#else
    return main;
#endif
}

// Set as main() starts, once per process, by the UI thread, before cog's thread starts: so every thread of cog's reads
// it as set.
static bool main_started;

bool cog_android_is_app(void) {
    return main_started;
}

int cog_test_run(const cog_test_desc *given, cog_test_fn body, void *payload) {
    cog_test_desc desc;
    if (!cog_test_begin(given, body, &desc)) return 1;
    if (!desc.offscreen && !main_started) {
        cog_fail_at_call("cog_test_run", "a window needs an app: a plain executable, as run through adb shell, runs "
                                         "offscreen tests only");
        return 1;
    }
    if (desc.offscreen) {
        // The offscreen target, unless a test put its own in place; no begin_frame, so no window opens.
        if (!cog_hooks.acquire) cog_hooks.acquire = cog_gfx_acquire_offscreen;
        if (!cog_hooks.present) cog_hooks.present = cog_gfx_present_offscreen;
        cog_loop_start();
        if (cog_hooks.acquire == cog_gfx_acquire_offscreen) cog_gfx_open_offscreen(reported_pixels);
    } else {
        use_window_hooks();
        cog_loop_start();
        cog_set_window_size(desc.size);
        cog_window_begin_frame(open_window, apply_window_changes);
        wait_for_native_window();
    }
    int code = cog_test_body(body, payload);
    end_loop();
    return code;
}

// What the main thread is started with.
static JavaVM *java_vm;
static main_fn game_main;
static char *main_arguments[2]; // the game's library's path, as argv[0], then NULL

static void *run_main(void *) {
    JNIEnv *env;
    // The threads it starts, such as the job workers, take its name too.
    JavaVMAttachArgs attach = {.version = JNI_VERSION_1_6, .name = "cog"};
    if ((*java_vm)->AttachCurrentThread(java_vm, &env, &attach) != JNI_OK)
        cog_log(COG_LOG_FATAL, "Android: the main thread cannot attach to the Java VM");
    native_window.looper = ALooper_prepare(ALOOPER_PREPARE_ALLOW_NON_CALLBACKS);
    game_main(1, main_arguments);
    // A thread attached to the VM must detach before it ends.
    (*java_vm)->DetachCurrentThread(java_vm);
    return nullptr;
}

// The UI thread's onConfigurationChanged, which several modules hear: input reads the keys' labels again, and the
// window the display.
static void configuration_changed(ANativeActivity *activity) {
    cog_android_input_configuration_changed();
    cog_android_window_configuration_changed(activity);
}

// The UI thread's onWindowFocusChanged, which several modules hear: the window sets API 29's fullscreen flags again.
static void window_focus_changed(ANativeActivity *activity, int focused) {
    cog_android_window_focus_changed(activity, focused);
}

JNIEXPORT void ANativeActivity_onCreate(ANativeActivity *activity, void *, size_t) {
    bool made_again = main_started;
    // Set first, so that what binding CogActivity logs goes to logcat.
    main_started = true;
    cog_android_activity_created(activity);
    cog_android_window_created(activity);
    cog_android_input_created(activity);
    // Each activity's native window, which the window's frames follow; activity.c hooks its onDestroy, input.c its
    // input queue. The callbacks several modules hear are this file's, each calling theirs.
    activity->callbacks->onConfigurationChanged = configuration_changed;
    activity->callbacks->onWindowFocusChanged = window_focus_changed;
    activity->callbacks->onNativeWindowCreated = take_native_window;
    activity->callbacks->onNativeWindowDestroyed = give_back_native_window;
    if (made_again) return;
    game_main = find_main();
    if (!game_main)
        cog_log(COG_LOG_FATAL, "Android: the game's library exports no main, which libcog.so calls: link it without "
                               "hiding main");
    Dl_info info;
    main_arguments[0] = (char *)(dladdr((void *)game_main, &info) && info.dli_fname ? info.dli_fname : "game");
    java_vm = activity->vm;
    cog_android_disks_record(activity);
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
    pthread_t thread;
    if (pthread_create(&thread, &attributes, run_main, nullptr) != 0)
        cog_log(COG_LOG_FATAL, "Android: the main thread cannot start");
    pthread_attr_destroy(&attributes);
}
