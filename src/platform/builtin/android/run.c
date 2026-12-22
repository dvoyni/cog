// cog_run and cog_test_run on Android, and the entry point NativeActivity calls after loading the game's library
// (api.md, Main loop, Tests; architecture.md, Main loop, Platform code, Entry points and Testing).
//
// ANativeActivity_onCreate runs on the UI thread, whose callbacks must return quickly: at its first call in the
// process it starts the engine's main thread, which calls the game's main(), and returns at once. That thread gets its
// own ALooper, which the choreographer and the input queue need, and stays attached to the Java VM until main()
// returns. cog_run runs the loop there, windowless: frames run as updates fall due, sleeping between them. Before it
// starts that thread, it gives base what the disks need of the activity (app_files.c). Each frame's step 1 also applies
// text input turned on or off and hands input what CogActivity's field typed (text.c).
//
// Android never unloads the library, so a later onCreate, as for an activity Android makes again, starts no second
// main(). Each onCreate hands its activity to activity.c, which binds CogActivity at the first and keeps the activity
// alive for calls into it from any thread.
//
// With libcog.a inside the game's library, cog links the game's main; with libcog.so beside it, it cannot, and finds
// main at run time in the library NativeActivity loaded, which must export it. These sit beside builtin platform's run,
// which its struct names, so a static link brings them along with cog_platform_builtin_register.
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
// The activity's life reaches cog's thread through state the UI thread's callbacks set under a lock, waking it, and
// which it reads at step 1, so in single-thread mode too no callback touches the loop. A stop suspends the app: onStop
// waits until cog's thread has run the last update and the writes in flight, for at most answer_timeout, and from then
// on cog's thread sleeps on its looper until something wakes it, running a frame for each wake, as to drop the native
// window. A trip to the recent apps only pauses the activity, and suspends nothing. The start after a stop resumes it,
// the time away not caught up. The window's focus follows onWindowFocusChanged, and low memory comes from
// onLowMemory, and from API 34, which never calls it, from CogActivity's onTrimMemory (activity.c), handed to the loop
// at the next frame's start. Back, which the input queue hands over, is a close request.
//
// The end: as main() returns, cog finishes the activity alive, or the next one Android makes where none lives, and its
// onDestroy ends the process, since Android keeps a finished activity's process and main() runs once in it, so a
// launch after the end runs main() again in a new process. A finish the game did not ask for, as a task removed from
// the recent apps, quits the loop at its onDestroy, waits for main() to return, for at most answer_timeout, and ends
// the process too. An activity destroyed to be made again ends nothing.
//
// cog_run reads the gamepads at step 1, windowless or not, but none while the app is suspended; cog_test_run reads
// none, since tests read no real gamepad.
//
// cog_test_run runs the body on the thread main() runs on: the process's main thread in a plain executable, as an
// offscreen test is run through adb shell, and cog's thread in an app. An offscreen test draws into gfx's offscreen
// target and touches no system UI. A windowed one needs an app, and waits for the activity's native window, with no
// time limit, before the body; its steps follow the native window as cog_run's frames do.

#include "core/builtin/core.h"
#include "platform/builtin/platform.h"
#include "cog.h"
#include "core/api.h"

#include <android/choreographer.h>
#include <android/looper.h>
#include <android/native_activity.h>
#include <android/native_window.h>
#include <dlfcn.h>
#include <jni.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

// How long onNativeWindowDestroyed waits for cog's thread to drop the surface: well under the five seconds Android
// gives a callback.
constexpr double release_timeout = 2;

// How long onStop waits for cog's thread to run the last update and the writes in flight, and onDestroy, at a finish
// the game did not ask for, for main() to return: under the five seconds Android waits for the UI thread before it
// reports the app not responding.
constexpr double answer_timeout = 4;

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
} native_window = {.lock = PTHREAD_MUTEX_INITIALIZER};

// cog's thread's looper, set as it starts, before any callback wakes it; NULL in a plain executable. It is held for the
// process's life, since the UI thread's callbacks, as a focus change, still wake it once main() has returned and the
// thread has ended, until the finished activity's onDestroy ends the process.
static ALooper *cog_looper;

// The activity's life, as the UI thread's callbacks give it, and what cog's thread made of it. A pthread mutex guards
// it, as it does the native window.
static struct {
    pthread_mutex_t lock;
    bool stopped;    // under the lock: from onStop to the next onStart
    bool focused;    // under the lock: as onWindowFocusChanged gave it last
    bool low_memory; // under the lock: onLowMemory came since step 1 last took it
    // Under the lock, written by cog's thread alone, which reads them without it: the loop runs, from cog_run's or a
    // windowed cog_test_run's start to its end; and it suspended the loop at a stop and has not resumed it.
    bool looping, suspended;
    bool main_returned; // under the lock
    // An atomic, moved under the lock and woken as cog's thread suspends the loop and as main() returns.
    uint32_t answers;
} app = {.lock = PTHREAD_MUTEX_INITIALIZER};

// Wakes cog's thread wherever it waits: on its looper, as while the choreographer paces it or while suspended, or on
// the loop's signal, as cog_loop_sleep does.
static void wake_cog_thread(void) {
    if (cog_looper) ALooper_wake(cog_looper);
    __atomic_fetch_add(&cog_loop_signal, 1, __ATOMIC_SEQ_CST);
    cog_wake_all(&cog_loop_signal);
}

// Sets *field to value under the app's lock, then wakes cog's thread to see it: the UI thread's.
static void tell_cog_thread(bool *field, bool value) {
    pthread_mutex_lock(&app.lock);
    *field = value;
    pthread_mutex_unlock(&app.lock);
    wake_cog_thread();
}

// Reads *field under the app's lock.
static bool read_app_field(const bool *field) {
    pthread_mutex_lock(&app.lock);
    bool value = *field;
    pthread_mutex_unlock(&app.lock);
    return value;
}

// cog's thread's: sets *field to value and moves the answers word under the app's lock, then wakes the UI thread to see
// it.
static void answer_ui_thread(bool *field, bool value) {
    pthread_mutex_lock(&app.lock);
    *field = value;
    __atomic_fetch_add(&app.answers, 1, __ATOMIC_SEQ_CST);
    pthread_mutex_unlock(&app.lock);
    cog_wake_all(&app.answers);
}

// What the UI thread waits for, read under the app's lock: at a stop, the loop suspended, or not running, where step 1
// suspends it as it starts, or main() returned; and at a finish, main() returned.
static bool stop_answered(void) {
    return app.suspended || !app.looping || app.main_returned;
}

static bool main_has_returned(void) {
    return app.main_returned;
}

// The UI thread's: waits until done holds, or answer_timeout has passed, when it logs that what it waited for, named by
// what, had not come.
static void wait_for_cog_thread(bool (*done)(void), const char *what) {
    double until = core_api->get_time() + answer_timeout;
    while (true) {
        pthread_mutex_lock(&app.lock);
        bool settled = done();
        uint32_t answers = app.answers;
        pthread_mutex_unlock(&app.lock);
        if (settled) return;
        double left = until - core_api->get_time();
        if (left <= 0) {
            core_api->log(COG_LOG_ERROR, "Android: %s had not come after waiting %g s for cog's thread", what,
                    answer_timeout);
            return;
        }
        cog_wait_for(&app.answers, answers, (uint32_t)ceil(left * 1000));
    }
}

// The surface's size: the size reported last.
static cog_size reported_pixels(void) {
    return cog_window_reported()->size;
}

// Fullscreen as asked last: cog's thread's.
static bool fullscreen_asked;

// cog's thread's, once the window is open: reports the held native window's size, the focus Android gave last, the
// scale and fullscreen as asked, when any differs from what was read last, or always when told, keeping the rest of
// the state reported; the first report is all of it safe. Until the first native window, nothing is reported; with
// none held, the size stays the last one's. Then, at every call, whatever changed, reports the safe area the insets
// CogActivity tells leave of it, since fullscreen hides and shows the bars without a resize.
static void report_window(bool always) {
    static bool read_once;
    static cog_window_state last_read;
    if (!native_window.held && !read_once) return;
    cog_window_state read = {
        .size = last_read.size,
        .fullscreen = fullscreen_asked,
        .focused = read_app_field(&app.focused),
        .scale = cog_android_window_scale(),
    };
    if (native_window.held)
        read.size = (cog_size){ANativeWindow_getWidth(native_window.held), ANativeWindow_getHeight(native_window.held)};
    if (always || !read_once || read.size.w != last_read.size.w || read.size.h != last_read.size.h ||
        read.focused != last_read.focused || read.fullscreen != last_read.fullscreen || read.scale != last_read.scale) {
        read_once = true;
        last_read = read;
        cog_window_state state = *cog_window_reported();
        state.size = read.size;
        state.focused = read.focused;
        state.fullscreen = read.fullscreen;
        state.scale = read.scale;
        state.safe_area = (cog_rect){0, 0, read.size.w, read.size.h};
        cog_window_report(&state);
    }
    cog_android_report_insets();
}

// cog's thread's: drops the surface and lets go of the native window it is on, waking onNativeWindowDestroyed.
static void drop_native_window(void) {
    cog_loop_drop_surface();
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
// the size and the focus.
static void follow_native_window(void) {
    if (!native_window_changed()) {
        report_window(false);
        return;
    }
    if (native_window.held) drop_native_window();
    // Taken under the lock, so Android cannot take it back meanwhile without waiting for its drop.
    pthread_mutex_lock(&native_window.lock);
    ANativeWindow *taken = native_window.held = native_window.given;
    if (taken) ANativeWindow_acquire(taken);
    pthread_mutex_unlock(&native_window.lock);
    if (!taken) {
        report_window(false);
        return;
    }
    report_window(true);
    cog_loop_open_window(&(cog_gfx_window){.android_window = taken, .pixels = reported_pixels});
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
    if (held) ALooper_wake(cog_looper);
    pthread_mutex_unlock(&native_window.lock);
    double until = core_api->get_time() + release_timeout;
    while (held) {
        double left = until - core_api->get_time();
        if (left <= 0) {
            core_api->log(COG_LOG_ERROR, "Android: the native window was taken back while the surface still held it, after "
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
    if (changes->text_input_set) cog_android_set_key_typing(changes->text_input != COG_TEXT_INPUT_OFF);
}

// Opening the window asks nothing more of Android.
static const char *open_window(const cog_window_changes *changes) {
    apply_window_changes(changes);
    return nullptr;
}

// cog's thread's: asked the loop to suspend at a stop, which the frame or step asking runs to its end.
static bool suspend_asked;

// cog's thread's, after a frame or step: tells onStop that the suspend asked has run.
static void settle_lifecycle(void) {
    if (!suspend_asked) return;
    suspend_asked = false;
    answer_ui_thread(&app.suspended, true);
}

// cog's thread's, at step 1: asks the loop to suspend at a stop, and resumes it at the start after one.
static void follow_lifecycle(void) {
    settle_lifecycle();
    pthread_mutex_lock(&app.lock);
    bool stopped = app.stopped, suspended = app.suspended;
    if (!stopped && suspended) app.suspended = false;
    pthread_mutex_unlock(&app.lock);
    if (stopped && !suspended && !suspend_asked) {
        cog_loop_suspend();
        suspend_asked = true;
    } else if (!stopped && suspended) {
        cog_loop_resume();
    }
}

void cog_system_poll_low_memory(void) {
    pthread_mutex_lock(&app.lock);
    bool low = app.low_memory;
    app.low_memory = false;
    pthread_mutex_unlock(&app.lock);
    if (low) cog_loop_low_memory();
}

void cog_android_record_low_memory(ANativeActivity *) {
    tell_cog_thread(&app.low_memory, true);
}

void cog_android_back(bool down) {
    if (!down) cog_event_record((cog_event){COG_EVENT_CLOSE});
}

// The UI thread's onStart: resumes the app after a stop; the first start finds none.
static void start(ANativeActivity *) {
    tell_cog_thread(&app.stopped, false);
}

// The UI thread's onStop: suspends the app, waiting for the last update and the writes in flight; but not at the stop
// of an activity Android has made the next one before, as a launch that clears the task does, which comes after the
// next one's start.
static void stop(ANativeActivity *activity) {
    if (activity != cog_android_activity_alive()) return;
    tell_cog_thread(&app.stopped, true);
    wait_for_cog_thread(stop_answered, "the last update before the stop");
}

// The window's focus, as Android gives it, for the window's report at step 1: the UI thread's.
static void record_window_focus(bool focused) {
    tell_cog_thread(&app.focused, focused);
}

// The UI thread's onWindowFocusChanged, which cog sets here alone, since Android keeps one per callback: it hands the
// focus to each module that follows it, the window's report and the window's settings, which set API 29's fullscreen
// flags again.
static void dispatch_window_focus(ANativeActivity *activity, int focused) {
    // The focus of an activity Android has made the next one before, as at a launch that clears the task, is stale.
    if (activity != cog_android_activity_alive()) return;
    record_window_focus(focused);
    cog_android_window_focus_changed(activity, focused);
}

// Step 1: low memory asked for, the app's lifecycle followed, the gamepads listed, if cog_run started them and the app
// is not suspended, the display reported where it was read again, the window opened if a setter asked for it, what
// CogActivity's text field typed handed to input, then the native window followed and the input queue read.
static void begin_frame(void) {
    cog_system_poll_low_memory();
    follow_lifecycle();
    if (!app.suspended) cog_android_poll_gamepads();
    cog_android_display_follow();
    cog_window_begin_frame(open_window, apply_window_changes);
    cog_android_take_text_edits();
    if (cog_window_is_open()) follow_native_window();
    cog_android_read_input();
}

// The hooks of the window and its surface, but those a test put in place.
static void use_window_hooks(void) {
    cog_hooks.begin_frame = begin_frame;
    if (!cog_hooks.acquire) cog_hooks.acquire = cog_loop_acquire_window;
    if (!cog_hooks.present) cog_hooks.present = cog_loop_present_window;
}

// Ends the loop: the last update waited for, what the engine held let go, and the surface dropped, so a native window
// taken back later waits for no one.
static void end_loop(void) {
    cog_loop_stop();
    cog_device_stop();
    if (native_window.held) drop_native_window();
    answer_ui_thread(&app.looping, false);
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
    double until = core_api->get_time() + tick_timeout;
    while (tick_posted && !native_window_changed()) {
        double left = until - core_api->get_time();
        if (left <= 0) return;
        ALooper_pollOnce((int)ceil(left * 1000), nullptr, nullptr, nullptr);
    }
}

void platform_run(void) {
    use_window_hooks();
    // onStop waits only for a running loop to suspend.
    answer_ui_thread(&app.looping, true);
    cog_android_gamepads_start();
    cog_loop_start();
    cog_device_start();
    while (cog_loop_frame()) {
        settle_lifecycle();
        if (app.suspended)
            ALooper_pollOnce(-1, nullptr, nullptr, nullptr);
        else if (native_window.held)
            wait_for_tick();
        else
            cog_loop_sleep();
    }
    end_loop();
    cog_android_gamepads_stop();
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

int platform_test_run(const cog_test_desc *given, cog_test_fn body, void *payload) {
    cog_test_desc desc;
    if (!cog_test_begin(given, body, &desc)) return 1;
    if (!desc.offscreen && !main_started) {
        core_api->fail_at_call("cog_test_run", "a window needs an app: a plain executable, as run through adb shell, runs "
                                         "offscreen tests only");
        cog_test_end();
        return 1;
    }
    if (desc.offscreen) {
        // The offscreen target and a begin_frame that opens no window, unless a test put its own in place.
        if (!cog_hooks.begin_frame) cog_hooks.begin_frame = cog_system_poll_low_memory;
        if (!cog_hooks.acquire) cog_hooks.acquire = cog_loop_acquire_offscreen;
        if (!cog_hooks.present) cog_hooks.present = cog_loop_present_offscreen;
        cog_loop_start();
        cog_device_start();
        cog_loop_open_offscreen(reported_pixels);
    } else {
        use_window_hooks();
        answer_ui_thread(&app.looping, true);
        cog_loop_start();
        cog_device_start();
        platform_set_window_size(desc.size);
        cog_window_begin_frame(open_window, apply_window_changes);
        wait_for_native_window();
    }
    int code = cog_test_body(body, payload);
    end_loop();
    return code;
}

// What the main thread is started with.
static main_fn game_main;
static char *main_arguments[2]; // the game's library's path, as argv[0], then NULL

static void *run_main(void *) {
    JavaVM *java_vm = cog_android_java_vm_get();
    JNIEnv *env;
    // The threads it starts, such as the job workers, take its name too.
    JavaVMAttachArgs attach = {.version = JNI_VERSION_1_6, .name = "cog"};
    if ((*java_vm)->AttachCurrentThread(java_vm, &env, &attach) != JNI_OK)
        core_api->log(COG_LOG_FATAL, "Android: the main thread cannot attach to the Java VM");
    cog_looper = ALooper_prepare(ALOOPER_PREPARE_ALLOW_NON_CALLBACKS);
    ALooper_acquire(cog_looper);
    game_main(1, main_arguments);
    // The activity alive finished, whose onDestroy ends the process; with none alive, the next onCreate finishes its.
    answer_ui_thread(&app.main_returned, true);
    cog_android_finish_activity();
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

// Ends the process, as Android would keep it: what stdio holds written first, and no exit handlers, since Mali's driver
// aborts at a normal exit.
[[noreturn]] static void end_process(void) {
    fflush(nullptr);
    _Exit(0);
}

// The UI thread's onDestroy: lets the activity go, then, at a finish of the activity alive, ends the process, once
// main() has returned or, at a finish the game did not ask for, once it has quit the loop and main() has returned, or
// answer_timeout has passed. An activity finished once Android has made the next one ends nothing.
static void end_activity(ANativeActivity *activity) {
    bool alive_finished = cog_android_activity_destroyed(activity);
    bool main_returned = read_app_field(&app.main_returned);
    if (!alive_finished && !main_returned) return;
    if (!main_returned) {
        platform_quit();
        wake_cog_thread();
        wait_for_cog_thread(main_has_returned, "main()'s return at a finish the game did not ask for");
    }
    end_process();
}

JNIEXPORT void ANativeActivity_onCreate(ANativeActivity *activity, void *, size_t) {
    bool made_again = main_started;
    // Set first, so that what binding CogActivity logs goes to logcat.
    main_started = true;
    cog_android_activity_created(activity);
    cog_android_window_created(activity);
    cog_android_input_created(activity);
    // Each activity's native window, which the window's frames follow, and its life; input.c hooks its input queue. A
    // callback more than one module needs is set here alone, as a dispatcher.
    activity->callbacks->onConfigurationChanged = configuration_changed;
    activity->callbacks->onNativeWindowCreated = take_native_window;
    activity->callbacks->onNativeWindowDestroyed = give_back_native_window;
    activity->callbacks->onStart = start;
    activity->callbacks->onStop = stop;
    activity->callbacks->onWindowFocusChanged = dispatch_window_focus;
    activity->callbacks->onLowMemory = cog_android_record_low_memory;
    activity->callbacks->onDestroy = end_activity;
    if (made_again) {
        if (read_app_field(&app.main_returned)) ANativeActivity_finish(activity);
        return;
    }
    game_main = find_main();
    if (!game_main)
        core_api->log(COG_LOG_FATAL, "Android: the game's library exports no main, which libcog.so calls: link it without "
                               "hiding main");
    Dl_info info;
    main_arguments[0] = (char *)(dladdr((void *)game_main, &info) && info.dli_fname ? info.dli_fname : "game");
    cog_android_java_vm_keep(activity->vm);
    cog_android_give_app_files(activity);
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
    pthread_t thread;
    if (pthread_create(&thread, &attributes, run_main, nullptr) != 0)
        core_api->log(COG_LOG_FATAL, "Android: the main thread cannot start");
    pthread_attr_destroy(&attributes);
}
