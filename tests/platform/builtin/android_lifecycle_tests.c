// Android's lifecycle as a plain executable, run through adb shell, meets it: low memory as NativeActivity's
// onLowMemory records it, and Back as a close request (architecture.md, Window events and lifecycle, Platform code).
// What needs an activity, a stop and a start, focus, and the app's end, is checked by hand in an APK, since adb shell
// runs no activity. The loop runs once per process, so each test runs its body in a child.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

#if defined(__ANDROID__)

// What the callbacks heard, in order, each as a word and a space: written on the update's thread, read by the body
// once its step has waited for the update.
static char android_heard[256];

static void android_hear(const char *what) {
    size_t length = strlen(android_heard);
    snprintf(android_heard + length, sizeof android_heard - length, "%s ", what);
}

static void android_hear_update(void *) {
    android_hear("update");
}

static void android_hear_low_memory(void *) {
    android_hear("low-memory");
}

// The close callback: it hears the first close, and quits at the second.
static int android_closes;

static void android_hear_close(void *) {
    android_hear("close");
    if (++android_closes == 2) platform_api->quit();
}

// What each step heard, and whether it went on.
static char android_heard_at[3][256];
static bool android_went_on[3];

static void android_take_heard(int step, bool went_on) {
    snprintf(android_heard_at[step], sizeof android_heard_at[step], "%s", android_heard);
    android_heard[0] = 0;
    android_went_on[step] = went_on;
}

#define ANDROID_RUN_OFFSCREEN(body)                                                                                    \
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, (body), nullptr))

// Low memory: recorded on any thread, as onLowMemory runs on the UI thread, and heard at the next update alone.

static int android_body_warning_of_low_memory(void *) {
    cog_android_record_low_memory(nullptr);
    android_take_heard(0, platform_api->test_step());
    android_take_heard(1, platform_api->test_step());
    return 0;
}

TEST_CHILD(android_hears_low_memory_once) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(android_hear_update, nullptr);
    platform_api->on_app_low_memory(android_hear_low_memory, nullptr);
    ANDROID_RUN_OFFSCREEN(android_body_warning_of_low_memory);
    CHECK_EQ_STR("low-memory update ", android_heard_at[0]);
    CHECK_EQ_STR("update ", android_heard_at[1]);
}

TEST(on_android_low_memory_from_on_low_memory_calls_its_callback_once_at_the_next_update) {
    struct test_child child;
    SPAWN(android_hears_low_memory_once, &child);
    check_child(&child);
}

// Back: a close request as it is let go, which quits with no close callback.

static int android_body_pressing_back(void *) {
    cog_android_back(true);
    android_take_heard(0, platform_api->test_step());
    cog_android_back(false);
    android_take_heard(1, platform_api->test_step());
    return 0;
}

TEST_CHILD(android_quits_at_back) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(android_hear_update, nullptr);
    ANDROID_RUN_OFFSCREEN(android_body_pressing_back);
    CHECK_EQ_STR("update ", android_heard_at[0]);
    CHECK(android_went_on[0]);
    CHECK(!android_went_on[1]);
}

TEST(on_android_back_let_go_with_no_close_callback_quits) {
    struct test_child child;
    SPAWN(android_quits_at_back, &child);
    check_child(&child);
}

// With a close callback, Back only calls it, and the game goes on until the callback quits.

static int android_body_pressing_back_twice(void *) {
    cog_android_back(true);
    cog_android_back(false);
    android_take_heard(0, platform_api->test_step());
    android_take_heard(1, platform_api->test_step());
    cog_android_back(true);
    cog_android_back(false);
    android_take_heard(2, platform_api->test_step());
    return 0;
}

TEST_CHILD(android_asks_the_close_callback_at_back) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(android_hear_update, nullptr);
    platform_api->on_window_close(android_hear_close, nullptr);
    ANDROID_RUN_OFFSCREEN(android_body_pressing_back_twice);
    CHECK_EQ_STR("close update ", android_heard_at[0]);
    CHECK(android_went_on[0]);
    CHECK_EQ_STR("update ", android_heard_at[1]);
    CHECK(android_went_on[1]);
    CHECK(!android_went_on[2]);
}

TEST(on_android_back_with_a_close_callback_only_calls_it_and_cog_quit_from_it_ends_the_loop) {
    struct test_child child;
    SPAWN(android_asks_the_close_callback_at_back, &child);
    check_child(&child);
}

#endif
