// An address's overrides as a whole: Go's blend of those that overlap, on its own spans and numbers, a lone override
// shown as it is, the latest start winning while none weighs anything, a cancel, when the address is next free, and its
// state, with their logged refusals. Every time is a sum of halves and quarters, so each value is exact.

#include "test.h"

#include "cog.h"
#include "tween/builtin/tween.h"

#include <stdio.h>

static float read_health(cog_timeline timeline) {
    return tween_api->get_float(timeline, tween_api->path("health"), nullptr, 0, 42);
}

static void tween_health(cog_timeline timeline, float from, float to, double start, double length) {
    tween_api->f32(timeline, tween_api->path("health"), nullptr, 0, from, to, start, length, COG_EASE_LINEAR);
}

// Go's TestOverlappingOverridesBlendByTriangleWeight: each weighs by its progress, and its value by its eased progress.
TEST(overlapping_overrides_blend_by_their_weights_as_go_did) {
    cog_timeline timeline = tween_api->timeline_create();
    tween_health(timeline, 0, 8, 0, 4);
    tween_api->f32(timeline, tween_api->path("health"), nullptr, 0, 0, 16, 0.75, 1, COG_EASE_QUAD_IN);
    tween_health(timeline, 20, 20, 0.5, 1); // a hold
    tween_api->timeline_step(timeline, 0.25);
    CHECK(read_health(timeline) == 0.5f); // the first alone, shown as it is though it weighs less than 1
    tween_api->timeline_step(timeline, 0.75);
    // A quarter through, weighing 0.5, at 2; a quarter through, weighing 0.5, eased to a sixteenth, at 1; the hold
    // halfway, weighing 1, at 20.
    CHECK(read_health(timeline) == 10.75f);
    tween_api->timeline_step(timeline, 0.75);
    CHECK(read_health(timeline) == 3.5f); // the others at or past their ends, weighing nothing
    tween_api->timeline_destroy(timeline);
}

// Go's TestOverridesThatAllWeighNothingShowTheOneStartedLast.
TEST(overrides_that_all_weigh_nothing_show_the_one_started_last_as_go_did) {
    cog_timeline timeline = tween_api->timeline_create();
    tween_api->timeline_step(timeline, 1);
    // A tween so near its end that its progress rounds to 1 weighs nothing, as do a tween and a hold starting now. Of
    // those two, started last, the hold was scheduled last.
    tween_health(timeline, 30, 9, 0, 1 + 1e-9);
    tween_health(timeline, 5, 50, 1, 1);
    tween_health(timeline, 7, 7, 1, 1);
    CHECK(read_health(timeline) == 7);
    // Once they weigh something, the two left blend, the first tween having ended.
    tween_api->timeline_step(timeline, 0.25);
    CHECK(read_health(timeline) == 11.625f);
    tween_api->timeline_step(timeline, 0.25);
    CHECK(read_health(timeline) == 17.25f);
    tween_api->timeline_destroy(timeline);
}

TEST(two_tweens_halfway_through_each_other_blend_evenly) {
    cog_timeline timeline = tween_api->timeline_create();
    tween_health(timeline, 0, 10, 0, 2);
    tween_health(timeline, 20, 30, 1, 2);
    tween_api->timeline_step(timeline, 1.5); // 7.5 and 22.5, each weighing 0.5
    CHECK(read_health(timeline) == 15);
    tween_api->timeline_destroy(timeline);
}

TEST(while_every_weight_is_0_the_latest_start_wins_then_the_last_scheduled) {
    cog_timeline timeline = tween_api->timeline_create();
    tween_api->timeline_step(timeline, 1);
    tween_health(timeline, 30, 40, 1, 1);
    tween_health(timeline, 20, 40, 1, 1);
    tween_health(timeline, 0, 10, 0, 1); // at its end, not yet left: scheduled last, but started first
    CHECK(read_health(timeline) == 20);
    tween_api->timeline_destroy(timeline);
}

TEST(a_cancel_shows_the_model_at_once_and_its_pending_overrides_never) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t units = tween_api->path("units[].health");
    uint64_t one[] = {1}, two[] = {2};
    tween_api->f32(timeline, units, one, 1, 0, 10, 0, 2, COG_EASE_LINEAR);
    tween_api->f32(timeline, units, one, 1, 50, 60, 1, 1, COG_EASE_LINEAR);
    tween_api->f32(timeline, units, two, 1, 0, 20, 0, 2, COG_EASE_LINEAR);
    tween_api->timeline_step(timeline, 0.5);
    tween_api->cancel(timeline, units, one, 1);
    CHECK(tween_api->get_float(timeline, units, one, 1, 42) == 42);
    CHECK(tween_api->get_state(timeline, units, one, 1) == COG_TWEEN_NONE);
    CHECK(tween_api->get_end(timeline, units, one, 1) == 0.5);
    tween_api->timeline_step(timeline, 1);
    CHECK(tween_api->get_float(timeline, units, one, 1, 42) == 42);
    CHECK(tween_api->get_float(timeline, units, two, 1, 42) == 15); // another address keeps its own
    tween_api->cancel(timeline, units, one, 1);                     // nothing left to cancel
    tween_api->timeline_destroy(timeline);
}

TEST(overrides_scheduled_after_a_cancel_reuse_its_slots) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t units = tween_api->path("units[].health");
    for (uint64_t unit = 0; unit < 100; unit++)
        tween_api->f32(timeline, units, &unit, 1, 0, 10, 0, 1, COG_EASE_LINEAR);
    for (uint64_t unit = 0; unit < 100; unit++) tween_api->cancel(timeline, units, &unit, 1);
    uint64_t grown = tween_allocation_count();
    for (uint64_t unit = 100; unit < 200; unit++)
        tween_api->f32(timeline, units, &unit, 1, 0, (float)unit, 0, 1, COG_EASE_LINEAR);
    CHECK_EQ_UINT(grown, tween_allocation_count());
    tween_api->timeline_step(timeline, 0.5);
    for (uint64_t unit = 0; unit < 200; unit++)
        CHECK(tween_api->get_float(timeline, units, &unit, 1, -1) == (unit < 100 ? -1 : (float)unit / 2));
    tween_api->timeline_destroy(timeline);
}

TEST(the_end_is_the_last_overrides_then_now) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t health = tween_api->path("health");
    CHECK(tween_api->get_end(timeline, health, nullptr, 0) == 0); // none
    tween_health(timeline, 0, 10, 1, 2);                         // ends at 3, scheduled first
    tween_health(timeline, 0, 10, 0, 2);                         // ends at 2
    CHECK(tween_api->get_end(timeline, health, nullptr, 0) == 3);
    tween_api->timeline_step(timeline, 2.5);
    CHECK(tween_api->get_end(timeline, health, nullptr, 0) == 3);
    tween_api->timeline_step(timeline, 1);
    CHECK(tween_api->get_end(timeline, health, nullptr, 0) == 3.5); // ended, not yet left
    tween_api->timeline_step(timeline, 0.25);
    CHECK(tween_api->get_end(timeline, health, nullptr, 0) == 3.75); // left
    tween_api->timeline_destroy(timeline);
}

TEST(the_state_is_pending_before_a_start_active_until_it_leaves_then_none) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t health = tween_api->path("health");
    CHECK(tween_api->get_state(timeline, health, nullptr, 0) == COG_TWEEN_NONE);
    tween_health(timeline, 0, 10, 1, 1);
    CHECK(tween_api->get_state(timeline, health, nullptr, 0) == COG_TWEEN_PENDING);
    tween_api->timeline_step(timeline, 1);
    CHECK(tween_api->get_state(timeline, health, nullptr, 0) == COG_TWEEN_ACTIVE);
    tween_api->timeline_step(timeline, 1);
    CHECK(tween_api->get_state(timeline, health, nullptr, 0) == COG_TWEEN_ACTIVE); // at its end, still shown
    tween_health(timeline, 0, 10, 3, 1);
    CHECK(tween_api->get_state(timeline, health, nullptr, 0) == COG_TWEEN_ACTIVE); // one shown, one to come
    tween_api->timeline_step(timeline, 0.5);
    CHECK(tween_api->get_state(timeline, health, nullptr, 0) == COG_TWEEN_PENDING); // the first left
    tween_api->timeline_step(timeline, 1.5);
    CHECK(tween_api->get_state(timeline, health, nullptr, 0) == COG_TWEEN_ACTIVE);
    tween_api->timeline_step(timeline, 0.25);
    CHECK(tween_api->get_state(timeline, health, nullptr, 0) == COG_TWEEN_NONE);
    tween_api->timeline_destroy(timeline);
}

TEST(holes_null_with_a_count_do_nothing_and_log_for_an_address_as_a_whole) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t units = tween_api->path("units[].health");
    tween_api->f32(timeline, units, nullptr, 0, 0, 10, 0, 2, COG_EASE_LINEAR);
    tween_api->timeline_step(timeline, 1);
    EXPECT_ERROR("tween_api->cancel: holes is NULL with a count of 1");
    tween_api->cancel(timeline, units, nullptr, 1);
    EXPECT_ERROR("tween_api->get_end: holes is NULL with a count of 1");
    CHECK(tween_api->get_end(timeline, units, nullptr, 1) == 1);
    EXPECT_ERROR("tween_api->get_state: holes is NULL with a count of 1");
    CHECK(tween_api->get_state(timeline, units, nullptr, 1) == COG_TWEEN_NONE);
    CHECK(tween_api->get_float(timeline, units, nullptr, 0, 42) == 5); // the address without holes stays
    tween_api->timeline_destroy(timeline);
}

TEST(no_timeline_or_a_stale_one_answers_zero_values_for_an_address_as_a_whole) {
    uint64_t health = tween_api->path("health");
    tween_api->cancel((cog_timeline){}, health, nullptr, 0);
    CHECK(tween_api->get_end((cog_timeline){}, health, nullptr, 0) == 0);
    CHECK(tween_api->get_state((cog_timeline){}, health, nullptr, 0) == COG_TWEEN_NONE);
    cog_timeline timeline = tween_api->timeline_create();
    tween_api->timeline_step(timeline, 1);
    tween_health(timeline, 0, 10, 0, 2);
    tween_api->timeline_destroy(timeline);
    static const char *const calls[] = {"tween_api->cancel", "tween_api->get_end", "tween_api->get_state"};
    char messages[3][128];
    for (int i = 0; i < 3; i++) {
        snprintf(messages[i], sizeof messages[i], "%s: timeline 0x%016llx is stale", calls[i],
                 (unsigned long long)timeline.id);
        EXPECT_ERROR(messages[i]);
    }
    tween_api->cancel(timeline, health, nullptr, 0);
    CHECK(tween_api->get_end(timeline, health, nullptr, 0) == 0);
    CHECK(tween_api->get_state(timeline, health, nullptr, 0) == COG_TWEEN_NONE);
}
