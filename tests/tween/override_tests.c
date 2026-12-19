// Float tweens read back: a tween's value at its start, middle and end, the model's value before and after it, starts in
// the past and the future, addresses kept apart by their holes, logged refusals, an address forgetting its overrides,
// reads that allocate nothing once the stores have grown, and reads on several job items at once. Every time is a sum
// of halves and quarters, so each value is exact.

#include "test.h"

#include "cog.h"
#include "tween/tween.h"

#include <stdio.h>

TEST(a_tween_reads_its_start_middle_and_end_and_the_model_around_it) {
    cog_timeline timeline = cog_timeline_create();
    uint64_t health = cog_tween_path("health");
    cog_tween_float(timeline, health, nullptr, 0, 0, 10, 1, 1, COG_EASE_LINEAR);
    CHECK(cog_tween_get_float(timeline, health, nullptr, 0, 42) == 42); // before its start
    cog_timeline_step(timeline, 1);
    CHECK(cog_tween_get_float(timeline, health, nullptr, 0, 42) == 0);
    cog_timeline_step(timeline, 0.5);
    CHECK(cog_tween_get_float(timeline, health, nullptr, 0, 42) == 5);
    cog_timeline_step(timeline, 0.5);
    CHECK(cog_tween_get_float(timeline, health, nullptr, 0, 42) == 10); // at its end, until the next step
    cog_timeline_step(timeline, 0.25);
    CHECK(cog_tween_get_float(timeline, health, nullptr, 0, 42) == 42); // left
    cog_timeline_destroy(timeline);
}

TEST(a_step_past_the_end_shows_the_end_until_the_next) {
    cog_timeline timeline = cog_timeline_create();
    uint64_t health = cog_tween_path("health");
    cog_tween_float(timeline, health, nullptr, 0, 0, 10, 0, 1, COG_EASE_LINEAR);
    cog_timeline_step(timeline, 1.5);
    CHECK(cog_tween_get_float(timeline, health, nullptr, 0, 42) == 10);
    cog_timeline_pause(timeline); // a paused step lets it go all the same
    cog_timeline_step(timeline, 0.25);
    CHECK(cog_tween_get_float(timeline, health, nullptr, 0, 42) == 42);
    cog_timeline_destroy(timeline);
}

TEST(a_tween_started_in_the_past_reads_partway_at_once) {
    cog_timeline timeline = cog_timeline_create();
    cog_timeline_step(timeline, 2);
    uint64_t health = cog_tween_path("health");
    cog_tween_float(timeline, health, nullptr, 0, 0, 10, 1.5, 1, COG_EASE_LINEAR);
    CHECK(cog_tween_get_float(timeline, health, nullptr, 0, 42) == 5);
    cog_timeline_destroy(timeline);
}

TEST(a_tween_starting_in_the_future_reads_the_model_until_it_starts) {
    cog_timeline timeline = cog_timeline_create();
    uint64_t health = cog_tween_path("health");
    cog_tween_float(timeline, health, nullptr, 0, 0, 10, 0.5, 1, COG_EASE_LINEAR);
    CHECK(cog_tween_get_float(timeline, health, nullptr, 0, 42) == 42);
    cog_timeline_step(timeline, 0.25);
    CHECK(cog_tween_get_float(timeline, health, nullptr, 0, 42) == 42);
    cog_timeline_step(timeline, 0.25);
    CHECK(cog_tween_get_float(timeline, health, nullptr, 0, 42) == 0);
    cog_timeline_step(timeline, 0.25);
    CHECK(cog_tween_get_float(timeline, health, nullptr, 0, 42) == 2.5f);
    cog_timeline_destroy(timeline);
}

TEST(addresses_of_one_path_keep_their_overrides_apart) {
    cog_timeline timeline = cog_timeline_create();
    uint64_t units = cog_tween_path("units[].health");
    uint64_t one[] = {1}, two[] = {2}, one_two[] = {1, 2}, two_one[] = {2, 1};
    cog_tween_float(timeline, units, one, 1, 0, 10, 0, 1, COG_EASE_LINEAR);
    cog_tween_float(timeline, units, two, 1, 0, 20, 0, 1, COG_EASE_LINEAR);
    cog_tween_float(timeline, units, nullptr, 0, 0, 30, 0, 1, COG_EASE_LINEAR);
    cog_tween_float(timeline, units, one_two, 2, 0, 40, 0, 1, COG_EASE_LINEAR);
    cog_tween_float(timeline, units, two_one, 2, 0, 50, 0, 1, COG_EASE_LINEAR);
    cog_timeline_step(timeline, 0.5);
    CHECK(cog_tween_get_float(timeline, units, one, 1, -1) == 5);
    CHECK(cog_tween_get_float(timeline, units, two, 1, -1) == 10);
    CHECK(cog_tween_get_float(timeline, units, nullptr, 0, -1) == 15);
    CHECK(cog_tween_get_float(timeline, units, one_two, 2, -1) == 20);
    CHECK(cog_tween_get_float(timeline, units, two_one, 2, -1) == 25);
    uint64_t three[] = {3};
    CHECK(cog_tween_get_float(timeline, units, three, 1, -1) == -1);
    CHECK(cog_tween_get_float(timeline, cog_tween_path("units[].mana"), one, 1, -1) == -1);
    cog_timeline_destroy(timeline);
}

TEST(timelines_keep_their_overrides_apart) {
    cog_timeline game = cog_timeline_create(), menu = cog_timeline_create();
    uint64_t health = cog_tween_path("health");
    cog_tween_float(game, health, nullptr, 0, 0, 10, 0, 1, COG_EASE_LINEAR);
    cog_timeline_step(game, 0.5);
    cog_timeline_step(menu, 0.5);
    CHECK(cog_tween_get_float(game, health, nullptr, 0, 42) == 5);
    CHECK(cog_tween_get_float(menu, health, nullptr, 0, 42) == 42);
    cog_timeline_destroy(game);
    cog_timeline_destroy(menu);
}

TEST(of_overrides_started_the_latest_start_shows_until_blending) {
    cog_timeline timeline = cog_timeline_create();
    uint64_t health = cog_tween_path("health");
    cog_tween_float(timeline, health, nullptr, 0, 0, 10, 0, 2, COG_EASE_LINEAR);
    cog_tween_float(timeline, health, nullptr, 0, 100, 200, 1, 1, COG_EASE_LINEAR);
    cog_timeline_step(timeline, 0.5);
    CHECK(cog_tween_get_float(timeline, health, nullptr, 0, 42) == 2.5f);
    cog_timeline_step(timeline, 1);
    CHECK(cog_tween_get_float(timeline, health, nullptr, 0, 42) == 150);
    cog_timeline_destroy(timeline);
}

TEST(a_length_of_zero_or_less_schedules_nothing_and_logs) {
    cog_timeline timeline = cog_timeline_create();
    uint64_t health = cog_tween_path("health");
    EXPECT_ERROR("cog_tween_float: length 0 is not more than 0");
    cog_tween_float(timeline, health, nullptr, 0, 0, 10, 0, 0, COG_EASE_LINEAR);
    EXPECT_ERROR("cog_tween_float: length -1 is not more than 0");
    cog_tween_float(timeline, health, nullptr, 0, 0, 10, 0, -1, COG_EASE_LINEAR);
    CHECK(cog_tween_get_float(timeline, health, nullptr, 0, 42) == 42);
    cog_timeline_destroy(timeline);
}

TEST(an_easing_with_no_curve_schedules_nothing_and_logs) {
    cog_timeline timeline = cog_timeline_create();
    uint64_t health = cog_tween_path("health");
    EXPECT_ERROR("cog_tween_float: easing 300 has no curve");
    cog_tween_float(timeline, health, nullptr, 0, 0, 10, 0, 1, 300);
    CHECK(cog_tween_get_float(timeline, health, nullptr, 0, 42) == 42);
    cog_timeline_destroy(timeline);
}

TEST(holes_null_with_a_count_do_nothing_and_log) {
    cog_timeline timeline = cog_timeline_create();
    uint64_t units = cog_tween_path("units[].health");
    EXPECT_ERROR("cog_tween_float: holes is NULL with a count of 1");
    cog_tween_float(timeline, units, nullptr, 1, 0, 10, 0, 1, COG_EASE_LINEAR);
    EXPECT_ERROR("cog_tween_get_float: holes is NULL with a count of 1");
    CHECK(cog_tween_get_float(timeline, units, nullptr, 1, 42) == 42);
    cog_timeline_destroy(timeline);
}

TEST(no_timeline_or_a_stale_one_reads_the_model) {
    uint64_t health = cog_tween_path("health");
    cog_tween_float((cog_timeline){}, health, nullptr, 0, 0, 10, 0, 1, COG_EASE_LINEAR);
    CHECK(cog_tween_get_float((cog_timeline){}, health, nullptr, 0, 42) == 42);
    cog_timeline timeline = cog_timeline_create();
    cog_tween_float(timeline, health, nullptr, 0, 0, 10, -0.5, 1, COG_EASE_LINEAR);
    cog_timeline_destroy(timeline);
    char message[128];
    snprintf(message, sizeof message, "cog_tween_get_float: timeline 0x%016llx is stale",
             (unsigned long long)timeline.id);
    EXPECT_ERROR(message);
    CHECK(cog_tween_get_float(timeline, health, nullptr, 0, 42) == 42);
}

TEST(an_address_whose_overrides_left_takes_another_type_without_a_log) {
    cog_timeline timeline = cog_timeline_create();
    uint64_t units = cog_tween_path("units[].position");
    uint64_t unit[] = {7};
    cog_tween_float(timeline, units, unit, 1, 0, 10, 0, 1, COG_EASE_LINEAR);
    cog_timeline_step(timeline, 1);
    cog_timeline_step(timeline, 0.25);
    cog_tween_vec2(timeline, units, unit, 1, (cog_vec2){0, 0}, (cog_vec2){4, 8}, 1.25, 1, COG_EASE_LINEAR);
    cog_timeline_step(timeline, 2);
    cog_timeline_step(timeline, 0.25);
    cog_tween_float(timeline, units, unit, 1, 0, 10, 3.5, 1, COG_EASE_LINEAR);
    cog_timeline_step(timeline, 0.5);
    CHECK(cog_tween_get_float(timeline, units, unit, 1, 42) == 5);
    cog_timeline_destroy(timeline);
}

// Schedules a tween on each of count units from first, at now, and reads them all halfway and after they have left.
static void play_units(cog_timeline timeline, uint64_t path, uint64_t first, uint64_t count) {
    double now = cog_timeline_get_now(timeline);
    for (uint64_t unit = first; unit < first + count; unit++)
        cog_tween_float(timeline, path, &unit, 1, 0, (float)unit, now, 1, COG_EASE_LINEAR);
    cog_timeline_step(timeline, 0.5);
    for (uint64_t unit = first; unit < first + count; unit++)
        CHECK(cog_tween_get_float(timeline, path, &unit, 1, -1) == (float)unit / 2);
    cog_timeline_step(timeline, 0.5);
    cog_timeline_step(timeline, 0.25);
    for (uint64_t unit = first; unit < first + count; unit++)
        CHECK(cog_tween_get_float(timeline, path, &unit, 1, -1) == -1);
}

TEST(once_the_stores_have_grown_scheduling_steps_and_reads_allocate_nothing) {
    cog_timeline timeline = cog_timeline_create();
    uint64_t units = cog_tween_path("units[].health");
    play_units(timeline, units, 0, 1000);
    uint64_t grown = tween_allocation_count();
    play_units(timeline, units, 5000, 1000); // other addresses, in the slots the first left
    play_units(timeline, units, 0, 1000);
    CHECK_EQ_UINT(grown, tween_allocation_count());
    cog_timeline_destroy(timeline);
}

// ---- reads on several job items at once

enum { read_units = 256, reader_count = 16, reader_rounds = 64 };

static struct {
    cog_timeline timeline;
    uint64_t path;
    float expected[read_units];
    _Atomic uint32_t mismatches;
} readers;

static bool read_every_unit(void *, uint32_t) {
    for (uint32_t round = 0; round < reader_rounds; round++)
        for (uint64_t unit = 0; unit < read_units; unit++)
            if (cog_tween_get_float(readers.timeline, readers.path, &unit, 1, -1) != readers.expected[unit])
                readers.mismatches++;
    return true;
}

TEST(reads_on_several_job_items_at_once_answer_alike) {
    readers.timeline = cog_timeline_create();
    readers.path = cog_tween_path("units[].health");
    readers.mismatches = 0;
    for (uint64_t unit = 0; unit < read_units; unit++)
        cog_tween_float(readers.timeline, readers.path, &unit, 1, 0, (float)unit, (double)(unit % 4) / 4, 1,
                        COG_EASE_LINEAR);
    for (int write = 0; write < 6; write++) {
        cog_timeline_step(readers.timeline, 0.25);
        for (uint64_t unit = 0; unit < read_units; unit++)
            readers.expected[unit] = cog_tween_get_float(readers.timeline, readers.path, &unit, 1, -1);
        cog_job job = cog_job_run(read_every_unit, nullptr, reader_count, COG_JOB_HIGH);
        cog_job_wait(job);
        cog_job_release(job);
    }
    CHECK_EQ_UINT(0, readers.mismatches);
    cog_timeline_destroy(readers.timeline);
}
