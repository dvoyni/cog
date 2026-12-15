// cog_run and cog_test_run on Android, and the entry point NativeActivity calls after loading the game's library
// (api.md, Main loop, Tests; architecture.md, Main loop, Platform code, Entry points and Testing).
//
// ANativeActivity_onCreate runs on the UI thread, whose callbacks must return quickly: at its first call in the
// process it starts the engine's main thread, which calls the game's main(), and returns at once. That thread gets its
// own ALooper, which the choreographer and the input queue need, and stays attached to the Java VM until main()
// returns. cog_run runs the loop there, windowless: frames run as updates fall due, sleeping between them. Each
// frame's step 1 opens the window, the activity's, once a setter asks for it, applies text input turned on or off, and
// hands input what CogActivity's field typed (text.c).
//
// Android never unloads the library, so a later onCreate, as for an activity Android makes again, starts no second
// main(). Each onCreate hands its activity to activity.c, which binds CogActivity at the first and keeps the activity
// alive for calls into it from any thread.
//
// With libcog.a inside the game's library, cog links the game's main; with libcog.so beside it, it cannot, and finds
// main at run time in the library NativeActivity loaded, which must export it. These sit in cog_run's object file, so
// a static link brings them along.
//
// cog_test_run runs the body on the thread main() runs on: the process's main thread in a plain executable, as an
// offscreen test is run through adb shell, and cog's thread in an app. An offscreen test draws into gfx's offscreen
// target and touches no system UI. A windowed one needs an app, and steps its frames windowless, step 1 as cog_run's,
// until the window's surface comes with #1653.

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "cog.h"
#include "cog_test.h"

#include <android/looper.h>
#include <android/native_activity.h>
#include <dlfcn.h>
#include <jni.h>
#include <pthread.h>

// The window is the activity's: opening it asks nothing of Android, and of its changes only text input's do anything
// here so far.
static const char *open_window(const cog_window_changes *changes) {
    cog_android_apply_text_input(changes);
    return nullptr;
}

static void apply_window_changes(const cog_window_changes *changes) {
    cog_android_apply_text_input(changes);
}

// Step 1: the window opened if a setter asked for it, its changes applied, then what the text field typed since.
static void begin_frame(void) {
    cog_window_begin_frame(open_window, apply_window_changes);
    cog_android_take_text_edits();
}

void cog_run(void) {
    cog_hooks.begin_frame = begin_frame;
    cog_loop_start();
    while (cog_loop_frame()) cog_loop_sleep();
    cog_loop_stop();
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

// The offscreen target's size: the size reported last.
static cog_size reported_pixels(void) {
    return cog_window_reported()->size;
}

int cog_test_run(const cog_test_desc *given, cog_test_fn body, void *payload) {
    cog_test_desc desc;
    if (!cog_test_begin(given, body, &desc)) return 1;
    if (desc.offscreen) {
        // The offscreen target, unless a test put its own in place.
        if (!cog_hooks.acquire) cog_hooks.acquire = cog_gfx_acquire_offscreen;
        if (!cog_hooks.present) cog_hooks.present = cog_gfx_present_offscreen;
    } else if (!main_started) {
        cog_fail_at_call("cog_test_run", "a window needs an app: a plain executable, as run through adb shell, runs "
                                         "offscreen tests only");
        return 1;
    } else {
        cog_hooks.begin_frame = begin_frame;
    }
    cog_loop_start();
    if (cog_hooks.acquire == cog_gfx_acquire_offscreen) cog_gfx_open_offscreen(reported_pixels);
    int code = cog_test_body(body, payload);
    cog_loop_stop();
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
    ALooper_prepare(ALOOPER_PREPARE_ALLOW_NON_CALLBACKS);
    game_main(1, main_arguments);
    // A thread attached to the VM must detach before it ends.
    (*java_vm)->DetachCurrentThread(java_vm);
    return nullptr;
}

JNIEXPORT void ANativeActivity_onCreate(ANativeActivity *activity, void *, size_t) {
    bool made_again = main_started;
    // Set first, so that what binding CogActivity logs goes to logcat.
    main_started = true;
    cog_android_activity_created(activity);
    if (made_again) return;
    game_main = find_main();
    if (!game_main)
        cog_log(COG_LOG_FATAL, "Android: the game's library exports no main, which libcog.so calls: link it without "
                               "hiding main");
    Dl_info info;
    main_arguments[0] = (char *)(dladdr((void *)game_main, &info) && info.dli_fname ? info.dli_fname : "game");
    java_vm = activity->vm;
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
    pthread_t thread;
    if (pthread_create(&thread, &attributes, run_main, nullptr) != 0)
        cog_log(COG_LOG_FATAL, "Android: the main thread cannot start");
    pthread_attr_destroy(&attributes);
}
