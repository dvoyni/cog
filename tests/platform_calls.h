// A platform wrapper counting the calls other modules make of platform, for a test that composes it after the builtins
// in a child, as a game's plugin wraps an api (architecture.md, Plugins): it wraps the registered platform's reaches
// and the test fields ui's click injects through, and passes every call on, so it sees core, gfx, audio, scene and ui
// reach platform through the registry.

#pragma once

#include "test.h"

#include "cog.h"

// The calls the wrapper saw since the child composed it, counted atomically, since jobs and updates call from workers.
static struct test_platform_calls {
    int64_t loop_queue, loop_time, loop_frames, clock, window_reported_size, size_ok, event_record, file_path_problem,
        file_path_ok, log_write, file_read, test_body_ok, test_mouse_move, test_mouse_button_down, test_mouse_button_up;
} test_platform_calls;

static const cog_platform_api *test_platform_calls_wrapped;
static cog_platform_api test_platform_calls_api;

#define TEST_PLATFORM_CALLS_COUNT(field) __atomic_add_fetch(&test_platform_calls.field, 1, __ATOMIC_RELAXED)

static void test_platform_calls_loop_queue(void (*fn)(void *data), const void *data, size_t size) {
    TEST_PLATFORM_CALLS_COUNT(loop_queue);
    test_platform_calls_wrapped->loop_queue(fn, data, size);
}

static double test_platform_calls_loop_time(void) {
    TEST_PLATFORM_CALLS_COUNT(loop_time);
    return test_platform_calls_wrapped->loop_time();
}

static uint64_t test_platform_calls_loop_frames(void) {
    TEST_PLATFORM_CALLS_COUNT(loop_frames);
    return test_platform_calls_wrapped->loop_frames();
}

static double test_platform_calls_clock(void) {
    TEST_PLATFORM_CALLS_COUNT(clock);
    return test_platform_calls_wrapped->clock();
}

static cog_size test_platform_calls_window_reported_size(void) {
    TEST_PLATFORM_CALLS_COUNT(window_reported_size);
    return test_platform_calls_wrapped->window_reported_size();
}

static bool test_platform_calls_size_ok(const char *call, cog_size size) {
    TEST_PLATFORM_CALLS_COUNT(size_ok);
    return test_platform_calls_wrapped->size_ok(call, size);
}

static void test_platform_calls_event_record(cog_event_fn fn, void *payload) {
    TEST_PLATFORM_CALLS_COUNT(event_record);
    test_platform_calls_wrapped->event_record(fn, payload);
}

static const char *test_platform_calls_file_path_problem(const char *path) {
    TEST_PLATFORM_CALLS_COUNT(file_path_problem);
    return test_platform_calls_wrapped->file_path_problem(path);
}

static bool test_platform_calls_file_path_ok(const char *call, const char *path) {
    TEST_PLATFORM_CALLS_COUNT(file_path_ok);
    return test_platform_calls_wrapped->file_path_ok(call, path);
}

static bool test_platform_calls_log_write(cog_log_level level, const char *line) {
    TEST_PLATFORM_CALLS_COUNT(log_write);
    return test_platform_calls_wrapped->log_write(level, line);
}

static cog_file test_platform_calls_file_read(const char *path) {
    TEST_PLATFORM_CALLS_COUNT(file_read);
    return test_platform_calls_wrapped->file_read(path);
}

static bool test_platform_calls_test_body_ok(const char *call) {
    TEST_PLATFORM_CALLS_COUNT(test_body_ok);
    return test_platform_calls_wrapped->test_body_ok(call);
}

static void test_platform_calls_test_mouse_move(cog_vec2 position) {
    TEST_PLATFORM_CALLS_COUNT(test_mouse_move);
    test_platform_calls_wrapped->test_mouse_move(position);
}

static void test_platform_calls_test_mouse_button_down(cog_mouse_button button) {
    TEST_PLATFORM_CALLS_COUNT(test_mouse_button_down);
    test_platform_calls_wrapped->test_mouse_button_down(button);
}

static void test_platform_calls_test_mouse_button_up(cog_mouse_button button) {
    TEST_PLATFORM_CALLS_COUNT(test_mouse_button_up);
    test_platform_calls_wrapped->test_mouse_button_up(button);
}

// The API constructor: current with its reaches, file_read and the mouse's test fields counted, at current's
// version.
static void *test_platform_calls_platform(void *, const void *current, uint32_t *out_version) {
    (void)out_version; // current's, which the wrapper reports as it is
    test_platform_calls_wrapped = (const cog_platform_api *)current;
    test_platform_calls_api = *test_platform_calls_wrapped;
    test_platform_calls_api.loop_queue = test_platform_calls_loop_queue;
    test_platform_calls_api.loop_time = test_platform_calls_loop_time;
    test_platform_calls_api.loop_frames = test_platform_calls_loop_frames;
    test_platform_calls_api.clock = test_platform_calls_clock;
    test_platform_calls_api.window_reported_size = test_platform_calls_window_reported_size;
    test_platform_calls_api.size_ok = test_platform_calls_size_ok;
    test_platform_calls_api.event_record = test_platform_calls_event_record;
    test_platform_calls_api.file_path_problem = test_platform_calls_file_path_problem;
    test_platform_calls_api.file_path_ok = test_platform_calls_file_path_ok;
    test_platform_calls_api.log_write = test_platform_calls_log_write;
    test_platform_calls_api.file_read = test_platform_calls_file_read;
    test_platform_calls_api.test_body_ok = test_platform_calls_test_body_ok;
    test_platform_calls_api.test_mouse_move = test_platform_calls_test_mouse_move;
    test_platform_calls_api.test_mouse_button_down = test_platform_calls_test_mouse_button_down;
    test_platform_calls_api.test_mouse_button_up = test_platform_calls_test_mouse_button_up;
    return &test_platform_calls_api;
}

// A child's composition: the builtins, then the counting platform, and the apis filled.
static inline void test_compose_counting_platform(void) {
    cog_plugin_register_builtins();
    cog_api_register(COG_PLATFORM_API, test_platform_calls_platform, nullptr);
    test_get_apis();
}

// How many calls of field the wrapper has seen.
#define TEST_PLATFORM_CALLS(field) __atomic_load_n(&test_platform_calls.field, __ATOMIC_RELAXED)
