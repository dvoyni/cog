// Timelines keeping their own time: made at 0, advanced by each step's seconds times their speed, held while paused
// or at speed 0, and stale once destroyed. Every step is a sum of halves and quarters, so each time is exact.

#include "test.h"

#include "cog.h"

#include <stdio.h>

TEST(a_timeline_starts_at_zero) {
    cog_timeline timeline = tween_api->timeline_create();
    CHECK(timeline.id != 0);
    CHECK(tween_api->timeline_get_now(timeline) == 0);
    tween_api->timeline_destroy(timeline);
    tween_api->timeline_destroy((cog_timeline){}); // ignored
}

TEST(a_step_advances_now_by_its_seconds) {
    cog_timeline timeline = tween_api->timeline_create();
    tween_api->timeline_step(timeline, 0.25);
    CHECK(tween_api->timeline_get_now(timeline) == 0.25);
    tween_api->timeline_step(timeline, 0.5);
    CHECK(tween_api->timeline_get_now(timeline) == 0.75);
    tween_api->timeline_destroy(timeline);
}

TEST(a_step_is_scaled_by_the_speed) {
    cog_timeline timeline = tween_api->timeline_create();
    tween_api->timeline_set_speed(timeline, 2);
    tween_api->timeline_step(timeline, 0.25);
    CHECK(tween_api->timeline_get_now(timeline) == 0.5);
    tween_api->timeline_set_speed(timeline, 0.5);
    tween_api->timeline_step(timeline, 1);
    CHECK(tween_api->timeline_get_now(timeline) == 1);
    tween_api->timeline_destroy(timeline);
}

TEST(speed_zero_holds_time) {
    cog_timeline timeline = tween_api->timeline_create();
    tween_api->timeline_step(timeline, 0.5);
    tween_api->timeline_set_speed(timeline, 0);
    tween_api->timeline_step(timeline, 1);
    CHECK(tween_api->timeline_get_now(timeline) == 0.5);
    tween_api->timeline_set_speed(timeline, 1);
    tween_api->timeline_step(timeline, 0.25);
    CHECK(tween_api->timeline_get_now(timeline) == 0.75);
    tween_api->timeline_destroy(timeline);
}

TEST(a_paused_timeline_holds_and_resumes_where_it_was) {
    cog_timeline timeline = tween_api->timeline_create();
    tween_api->timeline_step(timeline, 0.5);
    tween_api->timeline_pause(timeline);
    tween_api->timeline_step(timeline, 1);
    tween_api->timeline_pause(timeline); // twice is once
    tween_api->timeline_step(timeline, 1);
    CHECK(tween_api->timeline_get_now(timeline) == 0.5);
    tween_api->timeline_resume(timeline);
    tween_api->timeline_step(timeline, 0.25);
    CHECK(tween_api->timeline_get_now(timeline) == 0.75);
    tween_api->timeline_resume(timeline); // once running, nothing
    tween_api->timeline_step(timeline, 0.25);
    CHECK(tween_api->timeline_get_now(timeline) == 1);
    tween_api->timeline_destroy(timeline);
}

TEST(a_paused_timeline_keeps_its_speed) {
    cog_timeline timeline = tween_api->timeline_create();
    tween_api->timeline_pause(timeline);
    tween_api->timeline_set_speed(timeline, 2);
    tween_api->timeline_step(timeline, 1);
    CHECK(tween_api->timeline_get_now(timeline) == 0);
    tween_api->timeline_resume(timeline);
    tween_api->timeline_step(timeline, 0.25);
    CHECK(tween_api->timeline_get_now(timeline) == 0.5);
    tween_api->timeline_destroy(timeline);
}

TEST(a_negative_speed_does_nothing_and_logs) {
    cog_timeline timeline = tween_api->timeline_create();
    tween_api->timeline_set_speed(timeline, 2);
    EXPECT_ERROR("tween_api->timeline_set_speed: speed -1 is not 0 or more");
    tween_api->timeline_set_speed(timeline, -1);
    tween_api->timeline_step(timeline, 0.25);
    CHECK(tween_api->timeline_get_now(timeline) == 0.5); // still at 2
    tween_api->timeline_destroy(timeline);
}

TEST(timelines_keep_their_own_time) {
    cog_timeline game = tween_api->timeline_create(), menu = tween_api->timeline_create();
    CHECK(game.id != menu.id);
    tween_api->timeline_step(game, 0.5);
    tween_api->timeline_pause(menu);
    tween_api->timeline_step(menu, 0.25);
    CHECK(tween_api->timeline_get_now(game) == 0.5);
    CHECK(tween_api->timeline_get_now(menu) == 0);
    tween_api->timeline_destroy(game);
    tween_api->timeline_step(menu, 0.25);
    tween_api->timeline_resume(menu);
    tween_api->timeline_step(menu, 0.25);
    CHECK(tween_api->timeline_get_now(menu) == 0.25);
    tween_api->timeline_destroy(menu);
}

// "<call>: timeline <id> is stale", written into message, which the test keeps until it ends.
static const char *stale(char message[static 128], const char *call, cog_timeline timeline) {
    snprintf(message, 128, "%s: timeline 0x%016llx is stale", call, (unsigned long long)timeline.id);
    return message;
}

TEST(a_destroyed_timeline_is_stale) {
    cog_timeline timeline = tween_api->timeline_create();
    tween_api->timeline_step(timeline, 0.5);
    tween_api->timeline_destroy(timeline);
    static const char *calls[] = {"tween_api->timeline_step", "tween_api->timeline_pause", "tween_api->timeline_resume",
                                  "tween_api->timeline_set_speed", "tween_api->timeline_get_now", "tween_api->timeline_destroy"};
    char messages[6][128];
    for (int i = 0; i < 6; i++) EXPECT_ERROR(stale(messages[i], calls[i], timeline));
    tween_api->timeline_step(timeline, 1);
    tween_api->timeline_pause(timeline);
    tween_api->timeline_resume(timeline);
    tween_api->timeline_set_speed(timeline, 2);
    CHECK(tween_api->timeline_get_now(timeline) == 0);
    tween_api->timeline_destroy(timeline);
}

TEST(no_timeline_is_ignored_silently) {
    cog_timeline none = {};
    tween_api->timeline_step(none, 1);
    tween_api->timeline_pause(none);
    tween_api->timeline_resume(none);
    tween_api->timeline_set_speed(none, 2);
    CHECK(tween_api->timeline_get_now(none) == 0);
}
