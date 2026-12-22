// Handle tables: ids never reused, stale uses logged, handle 0 ignored and empty handles, through a test type.

// threads.h's nanosleep, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "test.h"

#include "cog.h"
#include "core/threads.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- a test type, as a module would write one

typedef struct widget {
    int value;
} widget;

static cog_handles widgets = {.name = "widget"};

static int widget_get_value(uint64_t w) {
    widget *object = cog_handle_get(&widgets, w, __func__, nullptr);
    return object ? object->value : 0;
}

static cog_resource_state widget_get_state(uint64_t w) {
    bool failed;
    widget *object = cog_handle_get(&widgets, w, __func__, &failed);
    if (failed) return COG_RESOURCE_FAILED;
    return object ? COG_RESOURCE_READY : COG_RESOURCE_PENDING;
}

static void widget_destroy(uint64_t w) {
    core_api->handle_retire(&widgets, w, __func__);
}

// What a test's own sink heard at COG_LOG_ERROR: how many errors, and the last.
static struct {
    int count;
    char last[256];
} heard;

static void record(void *, cog_log_level level, const char *message) {
    if (level != COG_LOG_ERROR) return;
    heard.count++;
    snprintf(heard.last, sizeof heard.last, "%s", message);
}

static void hear(void) {
    heard.count = 0;
    heard.last[0] = '\0';
    core_api->on_log(record, nullptr);
}

// Fails a call the test declared, so a later check can tell the last error was left as it was. The harness fails the
// test on any other error logged.
static void fail_before(void) {
    EXPECT_ERROR("before: failed");
    core_api->fail_at_call("before", "failed");
}

// ---- never reused

TEST(handles_made_destroyed_and_made_again_in_one_slot_never_repeat) {
    static widget w;
    uint64_t made[1000];
    for (int i = 0; i < 1000; i++) {
        made[i] = core_api->handle_make(&widgets, &w);
        CHECK(made[i] != 0);
        // Each comes back in the slot the one before freed, under a counter grown past the one before.
        if (i > 0) CHECK_EQ_UINT((uint32_t)made[i - 1], (uint32_t)made[i]);
        if (i > 0) CHECK(made[i] > made[i - 1]);
        widget_destroy(made[i]);
    }
}

TEST(handles_of_two_types_never_repeat) {
    static cog_handles a = {.name = "a"}, b = {.name = "b"};
    uint64_t from_a = core_api->handle_make(&a, nullptr);
    uint64_t from_b = core_api->handle_make(&b, nullptr);
    CHECK(from_a != from_b);
    // Neither table knows the other's handle.
    EXPECT_ERROR("get: b 0x");
    CHECK(cog_handle_get(&b, from_a, "get", nullptr) == nullptr);
}

TEST(a_slot_whose_counter_is_exhausted_is_never_handed_out_again) {
    static cog_handles near_end = {.name = "near_end", .first_counter = COG_HANDLE_LAST_COUNTER - 1};
    uint64_t first = core_api->handle_make(&near_end, nullptr);
    core_api->handle_retire(&near_end, first, "retire");
    uint64_t last = core_api->handle_make(&near_end, nullptr);
    CHECK_EQ_UINT((uint32_t)first, (uint32_t)last);
    CHECK_EQ_UINT(COG_HANDLE_LAST_COUNTER, last >> 40);
    core_api->handle_retire(&near_end, last, "retire");
    for (int i = 0; i < 3; i++) {
        uint64_t next = core_api->handle_make(&near_end, nullptr);
        CHECK((uint32_t)next != (uint32_t)first);
    }
}

// ---- stale

TEST(a_stale_handle_gives_the_zero_value_reads_failed_logs_and_sets_the_last_error) {
    static widget w = {.value = 7};
    uint64_t h = core_api->handle_make(&widgets, &w);
    CHECK_EQ_INT(7, widget_get_value(h));
    CHECK_EQ_INT(COG_RESOURCE_READY, widget_get_state(h));
    widget_destroy(h);

    char expected[128];
    snprintf(expected, sizeof expected, "widget_get_value: widget 0x%016llx is stale", (unsigned long long)h);
    hear();
    CHECK_EQ_INT(0, widget_get_value(h));
    CHECK_EQ_INT(1, heard.count);
    CHECK_EQ_STR(expected, heard.last);
    CHECK_EQ_STR(expected, core_api->get_last_error());
    CHECK_EQ_INT(COG_RESOURCE_FAILED, widget_get_state(h));
    CHECK_EQ_INT(2, heard.count);
    // A put or a retire given it is a stale use too.
    CHECK(!core_api->handle_put(&widgets, h, &w, "put"));
    CHECK(core_api->handle_retire(&widgets, h, "retire") == nullptr);
    CHECK_EQ_INT(4, heard.count);
}

TEST(a_silent_types_stale_use_logs_nothing) {
    static cog_handles voices = {.name = "voice", .silent = true};
    uint64_t h = core_api->handle_make(&voices, nullptr);
    core_api->handle_retire(&voices, h, "retire");
    fail_before();
    bool failed;
    CHECK(cog_handle_get(&voices, h, "get", &failed) == nullptr);
    CHECK(failed);
    CHECK(!core_api->handle_put(&voices, h, nullptr, "put"));
    CHECK(core_api->handle_retire(&voices, h, "retire") == nullptr);
    core_api->handle_fail_stale(&voices, h, "report");
    CHECK_EQ_STR("before: failed", core_api->get_last_error());
}

TEST(a_stale_use_given_no_call_fails_nothing_until_the_caller_reports_it) {
    uint64_t h = core_api->handle_make(&widgets, nullptr);
    widget_destroy(h);
    fail_before();
    bool failed;
    CHECK(cog_handle_get(&widgets, h, nullptr, &failed) == nullptr);
    CHECK(failed);
    CHECK(!core_api->handle_put(&widgets, h, nullptr, nullptr));
    CHECK(core_api->handle_retire(&widgets, h, nullptr) == nullptr);
    CHECK_EQ_STR("before: failed", core_api->get_last_error());

    char expected[128];
    snprintf(expected, sizeof expected, "report: widget 0x%016llx is stale", (unsigned long long)h);
    hear();
    core_api->handle_fail_stale(&widgets, h, "report");
    CHECK_EQ_INT(1, heard.count);
    CHECK_EQ_STR(expected, heard.last);
    CHECK_EQ_STR(expected, core_api->get_last_error());
}

// ---- handle 0

TEST(handle_0_gives_the_zero_value_and_reads_failed_with_no_log_and_no_last_error) {
    fail_before();
    CHECK_EQ_INT(0, widget_get_value(0));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, widget_get_state(0));
    CHECK(!core_api->handle_put(&widgets, 0, nullptr, "put"));
    CHECK(core_api->handle_retire(&widgets, 0, "retire") == nullptr);
    CHECK_EQ_STR("before: failed", core_api->get_last_error());
}

// ---- empty handles

TEST(a_handle_reserved_before_its_object_gives_the_zero_value_quietly_and_finds_it_once_put) {
    static widget w = {.value = 3};
    uint64_t h = core_api->handle_make(&widgets, nullptr);
    fail_before();
    CHECK_EQ_INT(0, widget_get_value(h));
    CHECK_EQ_INT(COG_RESOURCE_PENDING, widget_get_state(h));
    CHECK_EQ_STR("before: failed", core_api->get_last_error());
    CHECK(core_api->handle_put(&widgets, h, &w, "put"));
    CHECK_EQ_INT(3, widget_get_value(h));
    widget_destroy(h);
}

TEST(a_handle_whose_object_was_removed_gives_the_zero_value_quietly_and_finds_the_next_one) {
    static widget first = {.value = 1}, second = {.value = 2};
    uint64_t h = core_api->handle_make(&widgets, &first);
    CHECK_EQ_INT(1, widget_get_value(h));
    CHECK(core_api->handle_put(&widgets, h, nullptr, "put"));
    CHECK_EQ_INT(0, widget_get_value(h));
    CHECK_EQ_INT(COG_RESOURCE_PENDING, widget_get_state(h));
    CHECK(core_api->handle_put(&widgets, h, &second, "put"));
    CHECK_EQ_INT(2, widget_get_value(h));
    CHECK_EQ_PTR(&second, core_api->handle_retire(&widgets, h, "retire"));
}

// ---- threads

#if !defined(__wasm__) && !defined(COG_SINGLE_THREAD)
constexpr int rounds = 20000;
constexpr int kept = 64;

static cog_handles shared = {.name = "shared"};
static _Atomic int wrong_objects;
// Every handle the threads made, by thread, for the check for duplicates.
static uint64_t made_by[max_threads][rounds];

// Each thread makes handles to objects of its own, looks each up while others churn, and retires them, keeping up to
// kept alive at once.
static void churn(int index) {
    static int objects[max_threads][kept];
    uint64_t alive[kept] = {};
    for (int i = 0; i < rounds; i++) {
        int k = i % kept;
        if (alive[k] && core_api->handle_retire(&shared, alive[k], "retire") != &objects[index][k]) wrong_objects++;
        alive[k] = made_by[index][i] = core_api->handle_make(&shared, &objects[index][k]);
        int l = (i * 7) % kept;
        if (alive[l] && cog_handle_get(&shared, alive[l], "get", nullptr) != &objects[index][l]) wrong_objects++;
    }
    for (int k = 0; k < kept; k++)
        if (core_api->handle_retire(&shared, alive[k], "retire") != &objects[index][k]) wrong_objects++;
}

static int compare_ids(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}
#endif

TEST(eight_threads_making_looking_up_and_destroying_handles_never_get_a_duplicate_or_a_wrong_object) {
#if defined(__wasm__)
    SKIP("no threads on the web");
#elif defined(COG_SINGLE_THREAD)
    SKIP("single-thread mode runs on one thread, its mutex doing nothing");
#else
    wrong_objects = 0;
    CHECK(run_threads(max_threads, churn));
    CHECK_EQ_INT(0, wrong_objects);
    uint64_t *all = &made_by[0][0];
    size_t count = (size_t)max_threads * rounds;
    qsort(all, count, sizeof *all, compare_ids);
    for (size_t i = 1; i < count; i++) CHECK(all[i - 1] != all[i]);
#endif
}

// ---- a wrapper of core seeing another module's handles and errors arrive

static const cog_core_api *wrapped_core;
static cog_core_api handles_wrapper;

static uint64_t heard_make(cog_handles *handles, void *object) {
    printf("handle_make: %s\n", handles->name);
    return wrapped_core->handle_make(handles, object);
}

static void *heard_retire(cog_handles *handles, uint64_t id, const char *call) {
    printf("handle_retire: %s by %s\n", handles->name, call);
    return wrapped_core->handle_retire(handles, id, call);
}

static void heard_fail_stale(const cog_handles *handles, uint64_t id, const char *call) {
    printf("handle_fail_stale: %s by %s\n", handles->name, call);
    wrapped_core->handle_fail_stale(handles, id, call);
}

static void heard_fail_at_call(const char *call, const char *fmt, ...) {
    printf("fail_at_call: %s\n", call);
    char message[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(message, sizeof message, fmt, args);
    va_end(args);
    wrapped_core->fail_at_call(call, "%s", message);
}

static void *wrap_handles(void *, const void *current, uint32_t *out_version) {
    (void)out_version; // current's, which the wrapper reports as it is
    wrapped_core = current;
    handles_wrapper = *wrapped_core;
    handles_wrapper.handle_make = heard_make;
    handles_wrapper.handle_retire = heard_retire;
    handles_wrapper.handle_fail_stale = heard_fail_stale;
    handles_wrapper.fail_at_call = heard_fail_at_call;
    return &handles_wrapper;
}

TEST_CHILD(tween_makes_handles_and_fails_through_a_wrapped_core) {
    cog_plugin_register_builtins();
    cog_api_register(COG_CORE_API, wrap_handles, nullptr);
    test_get_apis();
    setvbuf(stdout, nullptr, _IONBF, 0); // the wrapper's lines and the log's in the order they come
    cog_timeline timeline = tween_api->timeline_create();
    tween_api->timeline_destroy(timeline);
    tween_api->timeline_step(timeline, 1); // stale: cog_handle_get reports it through the registered core
    tween_api->path(nullptr);
}

TEST(a_wrapper_of_core_sees_another_modules_handles_made_retired_and_stale_and_its_calls_failing) {
    struct test_child child;
    SPAWN(tween_makes_handles_and_fails_through_a_wrapped_core, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *expected[] = {
        "handle_make: timeline\n",
        "handle_retire: timeline by tween_api->timeline_destroy\n",
        "handle_fail_stale: timeline by tween_api->timeline_step\n",
        "tween_api->timeline_step: timeline 0x",
        "fail_at_call: tween_api->path\n",
        "tween_api->path: path is NULL\n",
    };
    const char *at = child.output;
    for (size_t i = 0; i < sizeof expected / sizeof *expected; i++) {
        const char *found = strstr(at, expected[i]);
        if (!found) CHECK_EQ_STR(expected[i], at); // shows what the child wrote from there on
        at = found + strlen(expected[i]);
    }
}
