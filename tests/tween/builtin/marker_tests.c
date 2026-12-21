// Markers, idle, the last end and skip: markers drained after the step reaching them in time order, those due together
// in the order scheduled, each once with its due time; cancelled ones never; none brought due by a paused step; a skip
// ending every override and bringing every marker due; idle only once every override has left and every marker has been
// drained; and draining that allocates nothing once the store has grown. Every time is a sum of halves and quarters, so
// each is exact.

#include "test.h"

#include "cog.h"
#include "tween/builtin/tween.h"

#include <stdio.h>

// Drains the next marker, checking its value and due time.
static void check_next(cog_timeline timeline, uint64_t value, double due) {
    uint64_t drained_value = 0;
    double drained_due = -1;
    CHECK(tween_api->timeline_next_marker(timeline, &drained_value, &drained_due));
    CHECK_EQ_UINT(value, drained_value);
    CHECK(drained_due == due);
}

TEST(markers_drain_in_time_order_and_those_due_together_as_scheduled) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t first = tween_api->mark(timeline, 1, 10);
    uint64_t second = tween_api->mark(timeline, 0.5, 20);
    uint64_t third = tween_api->mark(timeline, 1, 30);
    CHECK(first != 0 && second != 0 && third != 0);
    CHECK(first != second && second != third && first != third);
    CHECK(!tween_api->timeline_next_marker(timeline, nullptr, nullptr)); // none due before a step
    tween_api->timeline_step(timeline, 0.75);
    check_next(timeline, 20, 0.5);
    CHECK(!tween_api->timeline_next_marker(timeline, nullptr, nullptr));
    tween_api->timeline_step(timeline, 0.5);
    check_next(timeline, 10, 1);
    check_next(timeline, 30, 1);
    CHECK(!tween_api->timeline_next_marker(timeline, nullptr, nullptr));
    tween_api->timeline_destroy(timeline);
}

TEST(markers_due_at_one_step_drain_in_time_order_whatever_order_scheduled) {
    cog_timeline timeline = tween_api->timeline_create();
    tween_api->mark(timeline, 1, 10);
    tween_api->mark(timeline, 0.5, 20);
    tween_api->mark(timeline, 1, 30);
    tween_api->timeline_step(timeline, 1.25);
    check_next(timeline, 20, 0.5);
    check_next(timeline, 10, 1);
    check_next(timeline, 30, 1);
    CHECK(!tween_api->timeline_next_marker(timeline, nullptr, nullptr));
    tween_api->timeline_destroy(timeline);
}

TEST(a_marker_comes_due_at_the_step_reaching_its_time) {
    cog_timeline timeline = tween_api->timeline_create();
    tween_api->mark(timeline, 0.5, 10);
    tween_api->timeline_step(timeline, 0.25);
    CHECK(!tween_api->timeline_next_marker(timeline, nullptr, nullptr));
    tween_api->timeline_step(timeline, 0.25);
    check_next(timeline, 10, 0.5);
    tween_api->timeline_destroy(timeline);
}

TEST(a_marker_drains_once_however_many_steps_follow) {
    cog_timeline timeline = tween_api->timeline_create();
    tween_api->mark(timeline, 0.25, 10);
    tween_api->timeline_step(timeline, 0.5);
    uint64_t value = 0;
    CHECK(tween_api->timeline_next_marker(timeline, &value, nullptr));
    CHECK_EQ_UINT(10, value);
    for (int step = 0; step < 4; step++) {
        tween_api->timeline_step(timeline, 0.5);
        CHECK(!tween_api->timeline_next_marker(timeline, nullptr, nullptr));
    }
    tween_api->timeline_destroy(timeline);
}

TEST(an_unmarked_marker_never_drains) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t gone = tween_api->mark(timeline, 0.5, 10);
    tween_api->mark(timeline, 0.5, 20);
    tween_api->unmark(timeline, gone);
    tween_api->unmark(timeline, gone); // cancelled already: nothing
    tween_api->unmark(timeline, 999);  // unknown: nothing
    tween_api->timeline_step(timeline, 1);
    check_next(timeline, 20, 0.5);
    CHECK(!tween_api->timeline_next_marker(timeline, nullptr, nullptr));
    tween_api->timeline_destroy(timeline);
}

TEST(unmarking_a_marker_due_or_drained_does_nothing) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t due = tween_api->mark(timeline, 0.5, 10);
    uint64_t drained = tween_api->mark(timeline, 0.25, 20);
    tween_api->timeline_step(timeline, 1);
    check_next(timeline, 20, 0.25);
    tween_api->unmark(timeline, drained);
    tween_api->unmark(timeline, due);
    check_next(timeline, 10, 0.5);
    tween_api->timeline_destroy(timeline);
}

TEST(a_marker_at_or_before_now_drains_after_the_next_step) {
    cog_timeline timeline = tween_api->timeline_create();
    tween_api->timeline_step(timeline, 1);
    tween_api->mark(timeline, 1, 10);    // at now
    tween_api->mark(timeline, 0.25, 20); // before now
    CHECK(!tween_api->timeline_next_marker(timeline, nullptr, nullptr));
    tween_api->timeline_step(timeline, 0);
    check_next(timeline, 20, 0.25);
    check_next(timeline, 10, 1);
    tween_api->timeline_destroy(timeline);
}

TEST(a_paused_timelines_steps_bring_no_marker_due) {
    cog_timeline timeline = tween_api->timeline_create();
    tween_api->timeline_step(timeline, 0.5);
    tween_api->mark(timeline, 0.25, 10); // before now, due at the next step that is not paused
    tween_api->timeline_pause(timeline);
    tween_api->timeline_step(timeline, 1);
    CHECK(!tween_api->timeline_next_marker(timeline, nullptr, nullptr));
    tween_api->timeline_resume(timeline);
    tween_api->timeline_step(timeline, 0.25);
    check_next(timeline, 10, 0.25);
    tween_api->timeline_destroy(timeline);
}

TEST(a_skip_ends_every_override_and_brings_every_marker_due) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t health = tween_api->path("health");
    tween_api->f32(timeline, health, nullptr, 0, 0, 10, 0, 2, COG_EASE_LINEAR);
    tween_api->mark(timeline, 0.25, 10);
    tween_api->mark(timeline, 1.5, 20);
    tween_api->mark(timeline, 1, 30);
    tween_api->timeline_step(timeline, 0.5); // the first due, not yet drained
    tween_api->timeline_skip(timeline);
    CHECK(tween_api->timeline_get_now(timeline) == 2);
    CHECK(tween_api->get_float(timeline, health, nullptr, 0, 42) == 42);
    check_next(timeline, 10, 0.25);
    check_next(timeline, 30, 1);
    check_next(timeline, 20, 1.5);
    CHECK(!tween_api->timeline_next_marker(timeline, nullptr, nullptr));
    CHECK(tween_api->timeline_is_idle(timeline));
    tween_api->timeline_destroy(timeline);
}

TEST(a_skip_reaches_a_marker_later_than_every_override) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t health = tween_api->path("health");
    tween_api->f32(timeline, health, nullptr, 0, 0, 10, 0, 1, COG_EASE_LINEAR);
    tween_api->mark(timeline, 2.5, 10);
    tween_api->timeline_skip(timeline);
    CHECK(tween_api->timeline_get_now(timeline) == 2.5);
    CHECK(tween_api->get_float(timeline, health, nullptr, 0, 42) == 42);
    check_next(timeline, 10, 2.5);
    tween_api->timeline_destroy(timeline);
}

TEST(a_skip_with_nothing_scheduled_keeps_now) {
    cog_timeline timeline = tween_api->timeline_create();
    tween_api->timeline_step(timeline, 0.5);
    tween_api->timeline_skip(timeline);
    CHECK(tween_api->timeline_get_now(timeline) == 0.5);
    CHECK(tween_api->timeline_is_idle(timeline));
    tween_api->timeline_destroy(timeline);
}

TEST(the_last_end_is_the_latest_override_end_or_undrained_marker_or_now) {
    cog_timeline timeline = tween_api->timeline_create();
    CHECK(tween_api->timeline_get_last_end(timeline) == 0);
    uint64_t health = tween_api->path("health");
    tween_api->f32(timeline, health, nullptr, 0, 0, 10, 0.5, 1, COG_EASE_LINEAR);
    CHECK(tween_api->timeline_get_last_end(timeline) == 1.5);
    tween_api->mark(timeline, 2, 10);
    CHECK(tween_api->timeline_get_last_end(timeline) == 2);
    tween_api->timeline_step(timeline, 2.5); // the marker due, not drained, and earlier than now
    CHECK(tween_api->timeline_get_last_end(timeline) == 2.5);
    uint64_t late = tween_api->mark(timeline, 3, 20);
    CHECK(tween_api->timeline_get_last_end(timeline) == 3);
    tween_api->unmark(timeline, late);
    CHECK(tween_api->timeline_get_last_end(timeline) == 2.5);
    tween_api->timeline_destroy(timeline);
}

TEST(a_timeline_is_idle_once_every_override_has_left_and_every_marker_drained) {
    cog_timeline timeline = tween_api->timeline_create();
    CHECK(tween_api->timeline_is_idle(timeline));
    uint64_t health = tween_api->path("health");
    tween_api->f32(timeline, health, nullptr, 0, 0, 10, 0.5, 0.5, COG_EASE_LINEAR);
    CHECK(!tween_api->timeline_is_idle(timeline)); // yet to start
    tween_api->mark(timeline, 0.25, 10);
    tween_api->timeline_step(timeline, 0.75);
    CHECK(!tween_api->timeline_is_idle(timeline)); // active, and the marker due
    tween_api->timeline_step(timeline, 0.25);
    CHECK(!tween_api->timeline_is_idle(timeline)); // at its end, until the next step
    tween_api->timeline_step(timeline, 0.25);
    CHECK(!tween_api->timeline_is_idle(timeline)); // left, but the marker waits to be drained
    check_next(timeline, 10, 0.25);
    CHECK(tween_api->timeline_is_idle(timeline));
    uint64_t pending = tween_api->mark(timeline, 5, 20);
    CHECK(!tween_api->timeline_is_idle(timeline)); // a marker yet to come due
    tween_api->unmark(timeline, pending);
    CHECK(tween_api->timeline_is_idle(timeline));
    tween_api->timeline_destroy(timeline);
}

// Schedules count markers at now, in reverse time order of their values, steps past them all and drains them.
static void play_markers(cog_timeline timeline, uint64_t count) {
    double now = tween_api->timeline_get_now(timeline);
    for (uint64_t marker = 0; marker < count; marker++)
        tween_api->mark(timeline, now + (double)(count - marker) / 1024, marker);
    tween_api->timeline_step(timeline, 2);
    for (uint64_t marker = count; marker-- > 0;) check_next(timeline, marker, now + (double)(count - marker) / 1024);
    CHECK(!tween_api->timeline_next_marker(timeline, nullptr, nullptr));
}

TEST(once_the_store_has_grown_marking_steps_and_draining_allocate_nothing) {
    cog_timeline timeline = tween_api->timeline_create();
    play_markers(timeline, 1000);
    uint64_t grown = tween_allocation_count();
    play_markers(timeline, 1000);
    CHECK_EQ_UINT(grown, tween_allocation_count());
    tween_api->timeline_destroy(timeline);
}

TEST(no_timeline_is_ignored_silently_by_markers_and_skips) {
    cog_timeline none = {};
    CHECK_EQ_UINT(0, tween_api->mark(none, 1, 10));
    tween_api->unmark(none, 1);
    CHECK(!tween_api->timeline_next_marker(none, nullptr, nullptr));
    tween_api->timeline_skip(none);
    CHECK(tween_api->timeline_get_last_end(none) == 0);
    CHECK(!tween_api->timeline_is_idle(none));
}

// "<call>: timeline <id> is stale", written into message, which the test keeps until it ends.
static const char *stale(char message[static 128], const char *call, cog_timeline timeline) {
    snprintf(message, 128, "%s: timeline 0x%016llx is stale", call, (unsigned long long)timeline.id);
    return message;
}

TEST(a_destroyed_timeline_is_stale_to_markers_and_skips) {
    cog_timeline timeline = tween_api->timeline_create();
    tween_api->mark(timeline, 0.5, 10);
    tween_api->timeline_destroy(timeline);
    static const char *calls[] = {"tween_api->mark",       "tween_api->unmark",          "tween_api->timeline_next_marker",
                                  "tween_api->timeline_skip",    "tween_api->timeline_get_last_end", "tween_api->timeline_is_idle"};
    char messages[6][128];
    for (int i = 0; i < 6; i++) EXPECT_ERROR(stale(messages[i], calls[i], timeline));
    CHECK_EQ_UINT(0, tween_api->mark(timeline, 1, 10));
    tween_api->unmark(timeline, 1);
    CHECK(!tween_api->timeline_next_marker(timeline, nullptr, nullptr));
    tween_api->timeline_skip(timeline);
    CHECK(tween_api->timeline_get_last_end(timeline) == 0);
    CHECK(!tween_api->timeline_is_idle(timeline));
}
