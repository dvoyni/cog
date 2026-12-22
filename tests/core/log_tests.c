// Logging: levels, the sink and the console, COG_LOG_FATAL, a wrapper of vlog, and COG_ASSERT.

// COG_ASSERT checks here in every build; log_ndebug_tests.c checks it under NDEBUG.
#undef NDEBUG

#include "test.h"

#include "cog.h"

#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#elif !defined(__wasm__)
#include <pthread.h>
#endif

// What a test's own sink heard: how many messages, and the last.
static struct {
    int count;
    cog_log_level level;
    char message[256];
} heard;

static void record(void *payload, cog_log_level level, const char *message) {
    CHECK_EQ_PTR(&heard, payload);
    heard.count++;
    heard.level = level;
    snprintf(heard.message, sizeof heard.message, "%s", message);
}

static void start_hearing(void) {
    heard.count = 0;
    heard.message[0] = '\0';
    core_api->on_log(record, &heard);
}

static void swallow(void *, cog_log_level, const char *) {}

TEST(a_message_at_or_above_the_minimum_reaches_the_sink_with_its_level_and_text) {
    start_hearing();
    core_api->set_log_level(COG_LOG_WARN);
    core_api->log(COG_LOG_WARN, "%d %s", 3, "pears");
    CHECK_EQ_INT(1, heard.count);
    CHECK_EQ_INT(COG_LOG_WARN, heard.level);
    CHECK_EQ_STR("3 pears", heard.message);
    core_api->log(COG_LOG_ERROR, "above");
    CHECK_EQ_INT(2, heard.count);
    CHECK_EQ_INT(COG_LOG_ERROR, heard.level);
    CHECK_EQ_STR("above", heard.message);
}

TEST(a_message_below_the_minimum_reaches_nothing) {
    start_hearing();
    core_api->set_log_level(COG_LOG_WARN);
    core_api->log(COG_LOG_INFO, "below");
    core_api->log(COG_LOG_TRACE, "far below");
    CHECK_EQ_INT(0, heard.count);
    core_api->set_log_level(COG_LOG_TRACE);
    core_api->log(COG_LOG_TRACE, "now in");
    CHECK_EQ_INT(1, heard.count);
}

TEST(a_null_format_does_nothing) {
    start_hearing();
    core_api->log(COG_LOG_ERROR, nullptr);
    core_api->log(COG_LOG_FATAL, nullptr);
    CHECK_EQ_INT(0, heard.count);
}

TEST(a_level_outside_the_enum_does_nothing) {
    start_hearing();
    core_api->log((cog_log_level)(COG_LOG_FATAL + 1), "too high");
    core_api->log((cog_log_level)-1, "too low");
    CHECK_EQ_INT(0, heard.count);
    core_api->set_log_level(COG_LOG_WARN);
    core_api->set_log_level((cog_log_level)(COG_LOG_FATAL + 1));
    core_api->set_log_level((cog_log_level)-1);
    core_api->log(COG_LOG_INFO, "still below");
    core_api->log(COG_LOG_WARN, "still in");
    CHECK_EQ_INT(1, heard.count);
    CHECK_EQ_STR("still in", heard.message);
}

TEST(a_long_message_is_cut_to_fit) {
    start_hearing();
    char long_text[4096];
    memset(long_text, 'x', sizeof long_text - 1);
    long_text[sizeof long_text - 1] = '\0';
    core_api->log(COG_LOG_INFO, "%s", long_text);
    CHECK_EQ_INT(1, heard.count);
    CHECK(strspn(heard.message, "x") == strlen(heard.message));
}

TEST_CHILD(logs_to_the_console) {
    cog_plugin_register_builtins();
    test_get_apis();
    core_api->log(COG_LOG_DEBUG, "hidden by the default level");
    core_api->log(COG_LOG_INFO, "on the console %d", 1);
    core_api->on_log(swallow, nullptr);
    core_api->log(COG_LOG_WARN, "swallowed by the sink");
    core_api->on_log(nullptr, nullptr);
    core_api->log(COG_LOG_WARN, "on the console %d", 2);
}

TEST(with_no_sink_messages_reach_the_console_and_null_brings_it_back) {
    struct test_child child;
    SPAWN(logs_to_the_console, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("INFO: on the console 1\nWARN: on the console 2\n", child.output);
}

TEST_CHILD(logs_fatal_to_the_console) {
    cog_plugin_register_builtins();
    test_get_apis();
    core_api->log(COG_LOG_FATAL, "the end, %s", "logged");
    puts("went on after COG_LOG_FATAL");
}

TEST(fatal_writes_to_the_console_and_aborts) {
    struct test_child child;
    SPAWN(logs_fatal_to_the_console, &child);
    CHECK(child.aborted);
    CHECK_EQ_STR("FATAL: the end, logged\n", child.output);
}

static void print(void *, cog_log_level level, const char *message) {
    printf("sink heard %d: %s\n", level, message);
}

TEST_CHILD(logs_fatal_to_a_sink) {
    cog_plugin_register_builtins();
    test_get_apis();
    core_api->on_log(print, nullptr);
    core_api->set_log_level(COG_LOG_FATAL);
    core_api->log(COG_LOG_ERROR, "dropped");
    core_api->log(COG_LOG_FATAL, "the end, %s", "heard");
    puts("went on after COG_LOG_FATAL");
}

TEST(fatal_reaches_a_replaced_sink_and_aborts) {
    struct test_child child;
    SPAWN(logs_fatal_to_a_sink, &child);
    CHECK(child.aborted);
    char expected[64];
    snprintf(expected, sizeof expected, "sink heard %d: the end, heard\n", COG_LOG_FATAL);
    CHECK_EQ_STR(expected, child.output);
}

// ---- a wrapper of vlog alone

// The core the wrapper wraps, and the wrapper: core's own, but for its vlog.
static const cog_core_api *wrapped_core;
static cog_core_api vlog_wrapper;

// Prints what it hears, then passes it on.
static void hearing_vlog(cog_log_level level, const char *fmt, va_list args) {
    va_list copy;
    va_copy(copy, args);
    char line[256];
    vsnprintf(line, sizeof line, fmt, copy);
    va_end(copy);
    printf("vlog heard %d: %s\n", level, line);
    wrapped_core->vlog(level, fmt, args);
}

static void *wrap_vlog(void *, const void *current, uint32_t *) {
    wrapped_core = current;
    vlog_wrapper = *wrapped_core;
    vlog_wrapper.vlog = hearing_vlog;
    return &vlog_wrapper;
}

TEST_CHILD(logs_through_a_vlog_wrapper) {
    cog_plugin_register_builtins();
    cog_api_register(COG_CORE_API, wrap_vlog, nullptr);
    test_get_apis();
    core_api->log(COG_LOG_INFO, "%d %s", 3, "pears");
    core_api->set_background_budget(-1);     // core's own error
    tween_api->path(nullptr);                // another module's
    core_api->log(COG_LOG_DEBUG, "dropped"); // below the level, which the wrapped vlog drops
}

TEST(a_wrapper_of_vlog_alone_hears_every_line_logged_through_log_cores_own_and_other_modules_included) {
    struct test_child child;
    SPAWN(logs_through_a_vlog_wrapper, &child);
    CHECK_EQ_INT(0, child.exit_code);
    char expected[512];
    snprintf(expected, sizeof expected,
             "vlog heard %d: 3 pears\nINFO: 3 pears\n"
             "vlog heard %d: core_api->set_background_budget: seconds is -1, not 0 or more\n"
             "ERROR: core_api->set_background_budget: seconds is -1, not 0 or more\n"
             "vlog heard %d: tween_api->path: path is NULL\nERROR: tween_api->path: path is NULL\n"
             "vlog heard %d: dropped\n",
             COG_LOG_INFO, COG_LOG_ERROR, COG_LOG_ERROR, COG_LOG_DEBUG);
    CHECK_EQ_STR(expected, child.output);
}

TEST(an_assert_that_holds_does_nothing) {
    start_hearing();
    int evaluated = 0;
    COG_ASSERT(++evaluated == 1);
    CHECK_EQ_INT(1, evaluated);
    CHECK_EQ_INT(0, heard.count);
}

enum { failing_assert_line = __LINE__ + 5 };

TEST_CHILD(asserts_false) {
    cog_plugin_register_builtins();
    test_get_apis();
    COG_ASSERT(1 + 1 == 3);
    puts("went on after COG_ASSERT");
}

TEST(a_failed_assert_logs_its_condition_file_and_line_at_fatal_and_aborts) {
    struct test_child child;
    SPAWN(asserts_false, &child);
    CHECK(child.aborted);
    char expected[512];
    snprintf(expected, sizeof expected, "FATAL: assertion failed: 1 + 1 == 3 at %s:%d\n", __FILE__,
             failing_assert_line);
    CHECK_EQ_STR(expected, child.output);
}

// Four threads log at once, each its own numbered messages, long enough that a torn one shows.
enum { threads = 4, messages_per_thread = 500 };

static const char padding[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"
                              "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

static atomic_int whole[threads], torn;

static void count_whole(void *, cog_log_level, const char *message) {
    int thread, number;
    char expected[256];
    if (sscanf(message, "thread %d message %d", &thread, &number) == 2 && thread >= 0 && thread < threads) {
        snprintf(expected, sizeof expected, "thread %d message %d %s", thread, number, padding);
        if (strcmp(expected, message) == 0) {
            atomic_fetch_add(&whole[thread], 1);
            return;
        }
    }
    atomic_fetch_add(&torn, 1);
}

static void log_from(int thread) {
    for (int i = 0; i < messages_per_thread; i++)
        core_api->log(COG_LOG_INFO, "thread %d message %d %s", thread, i, padding);
}

#if defined(_WIN32)
static DWORD WINAPI logger(void *thread) {
    log_from((int)(intptr_t)thread);
    return 0;
}
#elif !defined(__wasm__)
static void *logger(void *thread) {
    log_from((int)(intptr_t)thread);
    return nullptr;
}
#endif

TEST(messages_from_four_threads_at_once_each_reach_the_sink_whole) {
#if defined(__wasm__)
    SKIP("no threads on the web");
#else
    for (int i = 0; i < threads; i++) atomic_store(&whole[i], 0);
    atomic_store(&torn, 0);
    core_api->on_log(count_whole, nullptr);
#if defined(_WIN32)
    HANDLE handles[threads];
    for (int i = 0; i < threads; i++) {
        handles[i] = CreateThread(nullptr, 0, logger, (void *)(intptr_t)i, 0, nullptr);
        CHECK(handles[i]);
    }
    WaitForMultipleObjects(threads, handles, TRUE, INFINITE);
    for (int i = 0; i < threads; i++) CloseHandle(handles[i]);
#else
    pthread_t handles[threads];
    for (int i = 0; i < threads; i++) CHECK_EQ_INT(0, pthread_create(&handles[i], nullptr, logger, (void *)(intptr_t)i));
    for (int i = 0; i < threads; i++) pthread_join(handles[i], nullptr);
#endif
    for (int i = 0; i < threads; i++) CHECK_EQ_INT(messages_per_thread, atomic_load(&whole[i]));
    CHECK_EQ_INT(0, atomic_load(&torn));
#endif
}
