// The settings of levels of detail (architecture.md, Scene, Levels of detail), in children and with no GPU: what is
// read before anything is set, what the setter takes and refuses, and that what is read is whole while another thread
// sets. What each does to a picture is in level_tests.c, fade_tests.c and detail_tests.c.

#include "cog.h"
#include "run.h"
#include "scene_run.h"
#include "test.h"

#include <float.h>
#include <math.h>
#include <string.h>

static bool is_same(const cog_detail_settings *a, const cog_detail_settings *b) {
    return !memcmp(a, b, sizeof *a);
}

// Checks that given is refused with error, and changes nothing.
static void check_refused(const cog_detail_settings *given, const char *error) {
    const cog_detail_settings before = scene_api->get_detail_settings();
    scene_api->set_detail_settings(given);
    CHECK_EQ_STR(error, core_api->get_last_error());
    const cog_detail_settings after = scene_api->get_detail_settings();
    CHECK(is_same(&before, &after));
}

// Checks that given is taken, whole.
static void check_taken(cog_detail_settings given) {
    scene_api->set_detail_settings(&given);
    const cog_detail_settings read = scene_api->get_detail_settings();
    CHECK(is_same(&given, &read));
}

// Checks that other settings with field changed to value are refused.
#define CHECK_FIELD_REFUSED(field, value, error)                                                                       \
    do {                                                                                                               \
        cog_detail_settings changed_ = {2, 3, .4f, .5f, 6};                                                            \
        changed_.field = (value);                                                                                      \
        check_refused(&changed_, "scene_api->set_detail_settings: settings->" #field " is " error);                    \
    } while (0)

TEST_CHILD(takes_and_refuses_detail_settings) {
    test_register_headless();
    test_get_apis();
    const cog_detail_settings defaults = scene_api->get_detail_settings();
    CHECK(is_same(&(cog_detail_settings){1, 1, .2f, .1f, 8}, &defaults));
    // All at the least of their ranges, and then at the most.
    check_taken((cog_detail_settings){1e-30f, 0, 0, 0, 1e-30f});
    check_taken((cog_detail_settings){FLT_MAX, FLT_MAX, nextafterf(1, 0), nextafterf(1, 0), FLT_MAX});

    CHECK_FIELD_REFUSED(detail, 0, "0, not a finite number above 0");
    CHECK_FIELD_REFUSED(detail, INFINITY, "inf, not a finite number above 0");
    CHECK_FIELD_REFUSED(smallest_size, -1, "-1, not a finite number of 0 or more");
    CHECK_FIELD_REFUSED(smallest_size, INFINITY, "inf, not a finite number of 0 or more");
    CHECK_FIELD_REFUSED(fade, -.1f, "-0.1, not a finite number of 0 or more and below 1");
    CHECK_FIELD_REFUSED(fade, 1, "1, not a finite number of 0 or more and below 1");
    CHECK_FIELD_REFUSED(switch_margin, 1, "1, not a finite number of 0 or more and below 1");
    CHECK_FIELD_REFUSED(switch_margin, NAN, "nan, not a finite number of 0 or more and below 1");
    CHECK_FIELD_REFUSED(triangle_pixels, 0, "0, not a finite number above 0");
    CHECK_FIELD_REFUSED(triangle_pixels, NAN, "nan, not a finite number above 0");
    check_refused(nullptr, "scene_api->set_detail_settings: settings is NULL");
}

TEST(detail_settings_are_the_defaults_then_what_was_last_set_and_a_field_out_of_its_range_has_all_refused) {
    struct test_child child;
    SPAWN(takes_and_refuses_detail_settings, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(!strstr(child.output, "detail_settings_tests.c"));
}

// ---- from another thread

// Two settings with no number alike, for which every mix of them is neither.
static const cog_detail_settings low = {1, 1, .1f, .1f, 1}, high = {2, 2, .2f, .2f, 2};

static uint32_t torn_count; // atomically

// Each even item sets, and each odd one reads.
static bool set_or_read(void *, uint32_t index) {
    for (int i = 0; i < 20000; i++) {
        if (index % 2 == 0) {
            scene_api->set_detail_settings(i % 2 ? &low : &high);
            continue;
        }
        const cog_detail_settings read = scene_api->get_detail_settings();
        if (!is_same(&read, &low) && !is_same(&read, &high)) __atomic_add_fetch(&torn_count, 1, __ATOMIC_RELAXED);
    }
    return true;
}

static void setting_from_a_job(void) {
    scene_api->set_detail_settings(&low);
    const cog_job job = core_api->job_run(set_or_read, nullptr, 4, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
    CHECK_EQ_UINT(0, torn_count);
}

BODY(setting_from_a_job)

TEST_CHILD(sets_detail_from_a_job) {
    test_register_headless();
    test_get_apis();
    run_offscreen(body_setting_from_a_job);
}

TEST(the_detail_settings_read_are_whole_while_another_thread_sets_them) {
    struct test_child child;
    SPAWN(sets_detail_from_a_job, &child);
    check_child(&child);
}
