// The last error, failing at the call and found later, errors logged once a second, and the version.

// threads.h's nanosleep, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "test.h"

#include "cog.h"
#include "core/builtin/core.h"
#include "core/threads.h"

#include <stdio.h>
#include <string.h>

// What a test's own sink heard: how many errors whose message starts with `prefix`, and the last of them.
static struct {
    const char *prefix;
    int count;
    char last[256];
} heard;

static void record(void *, cog_log_level level, const char *message) {
    if (level != COG_LOG_ERROR || strncmp(message, heard.prefix, strlen(heard.prefix)) != 0) return;
    heard.count++;
    snprintf(heard.last, sizeof heard.last, "%s", message);
}

static void hear(const char *prefix) {
    heard.prefix = prefix;
    heard.count = 0;
    heard.last[0] = '\0';
    core_api->on_log(record, nullptr);
}

// ---- the last error

#if !defined(__wasm__)
// A copy, since the text lives in the thread's own storage, gone once it ends.
static char read_by_new_thread[64];

static void read_last_error(int) {
    snprintf(read_by_new_thread, sizeof read_by_new_thread, "%s", core_api->get_last_error());
}
#endif

TEST(a_new_thread_reads_no_last_error) {
#if defined(__wasm__)
    SKIP("no threads on the web");
#else
    EXPECT_ERROR("test_call: this thread failed");
    core_api->fail_at_call("test_call", "this thread failed");
    strcpy(read_by_new_thread, "unread");
    CHECK(run_threads(1, read_last_error));
    CHECK_EQ_STR("", read_by_new_thread);
#endif
}

TEST(a_failure_at_the_call_sets_the_last_error_and_logs_it) {
    EXPECT_ERROR("platform_api->file_read: \"../save.dat\": paths may not contain \"..\"");
    core_api->fail_at_call("platform_api->file_read", "\"%s\": paths may not contain \"..\"", "../save.dat");
    CHECK_EQ_STR("platform_api->file_read: \"../save.dat\": paths may not contain \"..\"", core_api->get_last_error());
}

TEST(a_successful_call_leaves_the_last_error_and_the_next_failure_replaces_it) {
    EXPECT_ERROR("core_api->rng_u32: rng is NULL");
    EXPECT_ERROR("core_api->mutex_lock: mutex is NULL");
    core_api->rng_u32(nullptr);
    cog_rng rng = core_api->rng_seed(1);
    core_api->rng_u32(&rng);
    CHECK_EQ_STR("core_api->rng_u32: rng is NULL", core_api->get_last_error());
    core_api->mutex_lock(nullptr);
    CHECK_EQ_STR("core_api->mutex_lock: mutex is NULL", core_api->get_last_error());
}

#if !defined(__wasm__)
static _Atomic int own_errors_read;

// Each thread fails under its own call's name, again and again, and reads its own failure back each time.
static void fail_as_own_call(int index) {
    char call[32];
    snprintf(call, sizeof call, "thread_%d", index);
    char expected[64];
    snprintf(expected, sizeof expected, "%s: failed", call);
    for (int i = 0; i < 10000; i++) {
        core_api->fail_at_call(call, "failed");
        if (strcmp(expected, core_api->get_last_error()) != 0) return;
    }
    own_errors_read++;
}
#endif

TEST(two_threads_failing_at_once_each_read_their_own_last_error) {
#if defined(__wasm__)
    SKIP("no threads on the web");
#else
    EXPECT_ERROR("thread_0: failed");
    EXPECT_ERROR("thread_1: failed");
    own_errors_read = 0;
    CHECK(run_threads(2, fail_as_own_call));
    CHECK_EQ_INT(2, own_errors_read);
#endif
}

TEST(a_failure_found_later_logs_and_leaves_the_last_error) {
    EXPECT_ERROR("core_api->rng_float: rng is NULL");
    EXPECT_ERROR("\"ui/logo.png\": texture: not a PNG or JPEG");
    core_api->rng_float(nullptr);
    core_api->fail_later("\"%s\": texture: not a PNG or JPEG", "ui/logo.png");
    CHECK_EQ_STR("core_api->rng_float: rng is NULL", core_api->get_last_error());
}

// ---- once a second

TEST(one_message_failing_60_times_within_a_second_is_logged_once_then_with_its_repeats) {
    hear("cog_same:");
    for (int i = 0; i < 60; i++) {
        // Another failure in between, so each of the 60 sets the last error anew.
        cog_report_error("cog_other: failed", true, 100 + i * 0.016);
        cog_report_error("cog_same: failed", true, 100 + i * 0.016);
        CHECK_EQ_STR("cog_same: failed", core_api->get_last_error());
    }
    CHECK_EQ_INT(1, heard.count);
    CHECK_EQ_STR("cog_same: failed", heard.last);
    cog_report_error("cog_same: failed", true, 101);
    CHECK_EQ_INT(2, heard.count);
    CHECK_EQ_STR("cog_same: failed (repeated 59 times)", heard.last);
    // The count starts again from that log.
    cog_report_error("cog_same: failed", true, 101.5);
    cog_report_error("cog_same: failed", true, 102);
    CHECK_EQ_INT(3, heard.count);
    CHECK_EQ_STR("cog_same: failed (repeated 1 time)", heard.last);
}

TEST(two_different_messages_within_a_second_are_both_logged) {
    hear("cog_");
    cog_report_error("cog_first: failed", true, 200);
    cog_report_error("cog_second: failed", true, 200.5);
    CHECK_EQ_INT(2, heard.count);
    CHECK_EQ_STR("cog_second: failed", heard.last);
}

TEST(failures_found_later_are_logged_once_a_second_too) {
    hear("\"a.png\"");
    for (int i = 0; i < 3; i++) cog_report_error("\"a.png\": texture: not a PNG or JPEG", false, 300 + i * 0.1);
    cog_report_error("\"a.png\": texture: not a PNG or JPEG", false, 301);
    CHECK_EQ_INT(2, heard.count);
    CHECK_EQ_STR("\"a.png\": texture: not a PNG or JPEG (repeated 2 times)", heard.last);
}

TEST(a_clock_standing_at_zero_still_logs_each_message_once) {
    // The web's clock until cog.js brings it.
    hear("cog_web");
    cog_report_error("cog_web: failed", true, 0);
    cog_report_error("cog_web: failed", true, 0);
    CHECK_EQ_INT(1, heard.count);
}

TEST(more_distinct_messages_than_the_limiter_tracks_are_each_logged) {
    hear("cog_many_");
    char message[32];
    for (int i = 0; i < 1000; i++) {
        snprintf(message, sizeof message, "cog_many_%d: failed", i);
        cog_report_error(message, true, 400);
    }
    CHECK_EQ_INT(1000, heard.count);
}

// ---- the version

TEST(the_version_is_the_headers) {
    CHECK_EQ_INT(COG_VERSION, core_api->get_version());
    CHECK_EQ_INT(1000, core_api->get_version());
}
