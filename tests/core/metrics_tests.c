// Metrics, by frames the test ends itself (api.md, Metrics; architecture.md, Profiling): names, units and what stands;
// a read whole and of the last finished frame; adds from jobs at once; the text, over seconds the test adds, none
// waited for; each call while profiling is off; and the call that turns it on, made too late or with no core. Each runs
// in a child, since profiling is on for a whole process.

#include "metrics.h"
#include "test.h"

#include "cog.h"

#include <math.h>
#include <stdio.h>

#define CHECK_CHILD_PASSED(name)                                                                                       \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        CHECK_EQ_STR("", child.output);                                                                                \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

static void ignore_log(void *, cog_log_level, const char *) {}

static void compose_counting_core(void) {
    cog_core_builtin_register();
    cog_core_metrics_register();
    test_get_apis();
    core_api->on_log(ignore_log, nullptr);
}

TEST_CHILD(names_metrics) {
    compose_counting_core();
    char name[16] = "game.ai";
    cog_metric ai = core_api->metric_get(name, COG_METRIC_SECONDS, false);
    CHECK_EQ_UINT(1, ai);
    name[0] = 'x'; // the name is copied
    CHECK_EQ_UINT(ai, core_api->metric_get("game.ai", COG_METRIC_SECONDS, false));
    CHECK_EQ_UINT(0, core_api->metric_get("game.ai", COG_METRIC_BYTES, false));
    CHECK_EQ_STR("core_api->metric_get: \"game.ai\" is seconds already, not bytes", core_api->get_last_error());
    CHECK_EQ_UINT(0, core_api->metric_get("game.ai", COG_METRIC_SECONDS, true));
    CHECK_EQ_STR("core_api->metric_get: \"game.ai\" is seconds already, not seconds that stands",
                 core_api->get_last_error());
    CHECK_EQ_UINT(0, core_api->metric_get(nullptr, COG_METRIC_COUNT, false));
    CHECK_EQ_UINT(0, core_api->metric_get("", COG_METRIC_COUNT, false));
    CHECK_EQ_UINT(0, core_api->metric_get("game.other", (cog_metric_unit)3, false));
    // More than the list's first two blocks hold, each keeping its place and its value.
    for (uint32_t i = 2; i <= 60; i++) {
        snprintf(name, sizeof name, "game.%u", i);
        CHECK_EQ_UINT(i, core_api->metric_get(name, COG_METRIC_COUNT, false));
        core_api->metric_add(i, i);
    }
    core_api->metrics_end_frame();
    cog_metric_value values[60];
    CHECK_EQ_UINT(60, core_api->metrics_read(values, 60, nullptr));
    CHECK_EQ_STR("game.ai", values[0].name);
    CHECK_EQ_INT(COG_METRIC_SECONDS, values[0].unit);
    for (uint32_t i = 2; i <= 60; i++) CHECK_EQ_FLOAT(i, values[i - 1].value, 0);
}

TEST(a_name_is_one_metric_and_another_unit_or_kind_for_it_a_bad_name_and_a_bad_unit_give_0) {
    CHECK_CHILD_PASSED(names_metrics);
}

TEST_CHILD(reads_the_last_finished_frame) {
    compose_counting_core();
    cog_metric made = core_api->metric_get("game.made", COG_METRIC_COUNT, false);
    cog_metric alive = core_api->metric_get("game.alive", COG_METRIC_COUNT, true);
    core_api->metric_add(made, 3);
    core_api->metric_add(alive, 3);
    uint64_t frame = 99;
    CHECK_EQ_UINT(0, core_api->metrics_read(nullptr, 0, &frame));
    CHECK_EQ_UINT(0, frame);
    CHECK_EQ_FLOAT(0, core_api->metric_read(made), 0);
    core_api->metrics_end_frame();

    // The running frame's shows in no read, nor does what is named in it.
    core_api->metric_add(alive, -1);
    core_api->metric_add(0, 5);
    core_api->metric_add(alive, NAN);
    CHECK_EQ_STR("core_api->metric_add: \"game.alive\": value is nan, not finite", core_api->get_last_error());
    core_api->metric_add(core_api->metric_get("game.late", COG_METRIC_COUNT, false), 1);
    CHECK_EQ_UINT(2, core_api->metrics_read(nullptr, 0, &frame));
    CHECK_EQ_UINT(1, frame);
    CHECK_EQ_FLOAT(3, core_api->metric_read(made), 0);
    CHECK_EQ_FLOAT(3, core_api->metric_read(alive), 0);
    CHECK_EQ_PTR(nullptr, find_metric("game.late").name);

    core_api->metrics_end_frame();
    CHECK_EQ_FLOAT(0, find_metric("game.made").value, 0);
    CHECK_EQ_FLOAT(2, find_metric("game.alive").value, 0);
    CHECK(find_metric("game.alive").stands);
    CHECK_EQ_FLOAT(1, find_metric("game.late").value, 0);
    // A list cut short still says how many there are.
    cog_metric_value one[2] = {{}, {.name = "untouched"}};
    CHECK_EQ_UINT(3, core_api->metrics_read(one, 1, &frame));
    CHECK_EQ_UINT(2, frame);
    CHECK_EQ_STR("game.made", one[0].name);
    CHECK_EQ_STR("untouched", one[1].name);
    CHECK_EQ_UINT(0, core_api->metrics_read(nullptr, 1, nullptr));
}

TEST(a_read_is_of_the_last_finished_frame_where_what_stands_is_kept_and_the_rest_starts_at_0) {
    CHECK_CHILD_PASSED(reads_the_last_finished_frame);
}

constexpr uint32_t adding_items = 64, adds_per_item = 1000;

static bool add_in_an_item(void *, uint32_t) {
    // Asked for by every item, at once too.
    cog_metric metric = core_api->metric_get("game.added", COG_METRIC_COUNT, false);
    for (uint32_t i = 0; i < adds_per_item; i++) core_api->metric_add(metric, 1);
    return true;
}

TEST_CHILD(adds_from_jobs) {
    compose_counting_core();
    cog_job job = core_api->job_run(add_in_an_item, nullptr, adding_items, COG_JOB_HIGH);
    double total = 0;
    for (int i = 0; i < 200; i++) {
        core_api->metrics_end_frame();
        total += find_metric("game.added").value;
    }
    core_api->job_wait(job);
    core_api->metrics_end_frame();
    total += find_metric("game.added").value;
    CHECK_EQ_FLOAT(adding_items * adds_per_item, total, 0);
}

TEST(adds_from_jobs_at_once_are_each_in_one_frame_and_none_is_lost_while_frames_end) {
    CHECK_CHILD_PASSED(adds_from_jobs);
}

// ---- as text

// Ends a frame that took seconds, a fraction with no rounding, so that a test knows which ends a second.
static void end_frame(double frame_seconds) {
    core_api->metric_add(core_api->metric_get("cog.frame", COG_METRIC_SECONDS, false), frame_seconds);
    core_api->metrics_end_frame();
}

static const char *format_metrics(void) {
    static char text[1024];
    core_api->metrics_format(text, sizeof text);
    return text;
}

TEST_CHILD(formats_each_second) {
    compose_counting_core();
    cog_metric ai = core_api->metric_get("game.ai", COG_METRIC_SECONDS, false);
    cog_metric alive = core_api->metric_get("game.alive", COG_METRIC_COUNT, true);
    core_api->metric_add(alive, 10);
    core_api->metric_add(ai, 0.004);
    end_frame(0.5);
    CHECK_EQ_STR("", format_metrics());
    // One that joins is told over the frames it was there for.
    core_api->metric_add(core_api->metric_get("score", COG_METRIC_COUNT, false), 3);
    core_api->metric_add(alive, 5);
    core_api->metric_add(ai, 0.0005);
    end_frame(0.5);
    static const char first[] = "game: ai 2.25/4ms, alive 12.5/15\ncog: frame 500/500ms\nscore 3/3";
    CHECK_EQ_STR(first, format_metrics());

    // Within the next second it stays; after it, it is that second's alone.
    core_api->metric_add(ai, 9);
    end_frame(0.75);
    CHECK_EQ_STR(first, format_metrics());
    core_api->metric_add(alive, -15);
    end_frame(0.25);
    CHECK_EQ_STR("game: ai 4500/9000ms, alive 7.50/15\ncog: frame 500/750ms\nscore 0/0", format_metrics());
}

TEST(the_text_is_each_metrics_mean_and_highest_over_the_last_whole_second_and_stays_within_the_next) {
    CHECK_CHILD_PASSED(formats_each_second);
}

TEST_CHILD(formats_lines) {
    compose_counting_core();
    const struct {
        const char *name;
        cog_metric_unit unit;
        double value;
    } added[] = {
        {"cog.gfx.draws", COG_METRIC_COUNT, 1200},
        {"cog.gfx.written_bytes", COG_METRIC_BYTES, 1536},
        {"cog.gfx.texture_bytes", COG_METRIC_BYTES, 12.5 * 1024 * 1024},
        {"cog.gfx.buffer_bytes", COG_METRIC_BYTES, 256 * 1024},
        {"game.raycast", COG_METRIC_SECONDS, 0.0000123},
    };
    for (size_t i = 0; i < sizeof added / sizeof added[0]; i++)
        core_api->metric_add(core_api->metric_get(added[i].name, added[i].unit, false), added[i].value);
    end_frame(1);
    static const char whole[] = "cog.gfx: draws 1200/1200, written_bytes 1.50/1.50KB,\n"
                                "  texture_bytes 12.5/12.5MB, buffer_bytes 256/256KB\n"
                                "game: raycast 0.012/0.012ms\n"
                                "cog: frame 1000/1000ms";
    CHECK_EQ_STR(whole, format_metrics());

    // Cut to any size, it ends in a zero after a whole metric, and nothing past the size is written.
    for (size_t size = 1; size <= sizeof whole; size++) {
        char text[sizeof whole + 1];
        memset(text, '#', sizeof text);
        core_api->metrics_format(text, size);
        const char *end = memchr(text, 0, size);
        CHECK(end != nullptr);
        size_t length = (size_t)(end - text);
        CHECK_EQ_INT('#', text[size]);
        CHECK(memcmp(whole, text, length) == 0);
        CHECK(!length || whole[length] == ',' || whole[length] == '\n' || whole[length] == 0);
    }
    char text[] = "#";
    core_api->metrics_format(text, 0);
    CHECK_EQ_STR("#", text);
    core_api->metrics_format(nullptr, 5);
}

TEST(the_text_is_grouped_in_short_lines_and_a_small_buffer_gets_the_metrics_that_fit_whole) {
    CHECK_CHILD_PASSED(formats_lines);
}

// ---- profiling off, and the call

TEST_CHILD(does_nothing_while_off) {
    cog_core_builtin_register();
    test_get_apis();
    CHECK_EQ_UINT(0, core_api->metric_get("game.ai", COG_METRIC_SECONDS, false));
    CHECK_EQ_UINT(0, core_api->metric_get(nullptr, (cog_metric_unit)9, false));
    core_api->metric_add(7, NAN);
    core_api->metrics_end_frame();
    CHECK_EQ_FLOAT(0, core_api->metric_read(7), 0);
    char text[8] = "before";
    core_api->metrics_format(text, sizeof text);
    CHECK_EQ_STR("", text);
    core_api->metrics_format(nullptr, 5);
    uint64_t frame = 99;
    CHECK_EQ_UINT(0, core_api->metrics_read(nullptr, 5, &frame));
    CHECK_EQ_UINT(0, frame);
    CHECK_EQ_STR("", core_api->get_last_error());
}

TEST(while_profiling_is_off_each_call_does_nothing_and_fails_nothing) {
    CHECK_CHILD_PASSED(does_nothing_while_off);
}

TEST_CHILD(turns_on_in_main_alone) {
    cog_core_builtin_register();
    test_get_apis();
    core_api->on_log(ignore_log, nullptr);
    const cog_core_api *off = core_api;
    cog_plugin_run_phase(COG_PLUGIN_INIT, 0);
    cog_core_metrics_register();
    CHECK_EQ_STR("cog_core_metrics_register: called once the loop has started: call it in main(), before cog_run",
                 core_api->get_last_error());
    CHECK_EQ_PTR(off, cog_core_api_get());
}

TEST(called_once_the_loop_has_started_it_does_nothing_and_fails_the_call) {
    CHECK_CHILD_PASSED(turns_on_in_main_alone);
}

TEST_CHILD(turns_on_once_over_a_core) {
    cog_core_metrics_register(); // with none, which the console says
    CHECK_EQ_PTR(nullptr, cog_core_api_get());
    cog_core_builtin_register();
    cog_core_metrics_register();
    const cog_core_api *on = cog_core_api_get();
    cog_core_metrics_register();
    CHECK_EQ_PTR(on, cog_core_api_get());
    CHECK_EQ_UINT(1, on->metric_get("game.ai", COG_METRIC_SECONDS, false));
}

TEST(with_no_core_it_fails_the_call_and_can_be_made_again_after_one_and_a_second_call_does_nothing) {
    struct test_child child;
    SPAWN(turns_on_once_over_a_core, &child);
    CHECK_EQ_STR("ERROR: cog_core_metrics_register: no cog.core of this version is registered: compose first, with "
                 "cog_plugin_register_builtins()\n",
                 child.output);
    CHECK_EQ_INT(0, child.exit_code);
}
