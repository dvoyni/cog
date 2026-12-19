// Timelines keeping their own time: made at 0, advanced by each step's seconds times their speed, held while paused
// or at speed 0, and stale once destroyed. Every step is a sum of halves and quarters, so each time is exact.

#include "test.h"

#include "cog.h"

#include <stdio.h>

TEST(a_timeline_starts_at_zero) {
    cog_timeline timeline = cog_timeline_create();
    CHECK(timeline.id != 0);
    CHECK(cog_timeline_get_now(timeline) == 0);
    cog_timeline_destroy(timeline);
    cog_timeline_destroy((cog_timeline){}); // ignored
}

TEST(a_step_advances_now_by_its_seconds) {
    cog_timeline timeline = cog_timeline_create();
    cog_timeline_step(timeline, 0.25);
    CHECK(cog_timeline_get_now(timeline) == 0.25);
    cog_timeline_step(timeline, 0.5);
    CHECK(cog_timeline_get_now(timeline) == 0.75);
    cog_timeline_destroy(timeline);
}

TEST(a_step_is_scaled_by_the_speed) {
    cog_timeline timeline = cog_timeline_create();
    cog_timeline_set_speed(timeline, 2);
    cog_timeline_step(timeline, 0.25);
    CHECK(cog_timeline_get_now(timeline) == 0.5);
    cog_timeline_set_speed(timeline, 0.5);
    cog_timeline_step(timeline, 1);
    CHECK(cog_timeline_get_now(timeline) == 1);
    cog_timeline_destroy(timeline);
}

TEST(speed_zero_holds_time) {
    cog_timeline timeline = cog_timeline_create();
    cog_timeline_step(timeline, 0.5);
    cog_timeline_set_speed(timeline, 0);
    cog_timeline_step(timeline, 1);
    CHECK(cog_timeline_get_now(timeline) == 0.5);
    cog_timeline_set_speed(timeline, 1);
    cog_timeline_step(timeline, 0.25);
    CHECK(cog_timeline_get_now(timeline) == 0.75);
    cog_timeline_destroy(timeline);
}

TEST(a_paused_timeline_holds_and_resumes_where_it_was) {
    cog_timeline timeline = cog_timeline_create();
    cog_timeline_step(timeline, 0.5);
    cog_timeline_pause(timeline);
    cog_timeline_step(timeline, 1);
    cog_timeline_pause(timeline); // twice is once
    cog_timeline_step(timeline, 1);
    CHECK(cog_timeline_get_now(timeline) == 0.5);
    cog_timeline_resume(timeline);
    cog_timeline_step(timeline, 0.25);
    CHECK(cog_timeline_get_now(timeline) == 0.75);
    cog_timeline_resume(timeline); // once running, nothing
    cog_timeline_step(timeline, 0.25);
    CHECK(cog_timeline_get_now(timeline) == 1);
    cog_timeline_destroy(timeline);
}

TEST(a_paused_timeline_keeps_its_speed) {
    cog_timeline timeline = cog_timeline_create();
    cog_timeline_pause(timeline);
    cog_timeline_set_speed(timeline, 2);
    cog_timeline_step(timeline, 1);
    CHECK(cog_timeline_get_now(timeline) == 0);
    cog_timeline_resume(timeline);
    cog_timeline_step(timeline, 0.25);
    CHECK(cog_timeline_get_now(timeline) == 0.5);
    cog_timeline_destroy(timeline);
}

TEST(a_negative_speed_does_nothing_and_logs) {
    cog_timeline timeline = cog_timeline_create();
    cog_timeline_set_speed(timeline, 2);
    EXPECT_ERROR("cog_timeline_set_speed: speed -1 is not 0 or more");
    cog_timeline_set_speed(timeline, -1);
    cog_timeline_step(timeline, 0.25);
    CHECK(cog_timeline_get_now(timeline) == 0.5); // still at 2
    cog_timeline_destroy(timeline);
}

TEST(timelines_keep_their_own_time) {
    cog_timeline game = cog_timeline_create(), menu = cog_timeline_create();
    CHECK(game.id != menu.id);
    cog_timeline_step(game, 0.5);
    cog_timeline_pause(menu);
    cog_timeline_step(menu, 0.25);
    CHECK(cog_timeline_get_now(game) == 0.5);
    CHECK(cog_timeline_get_now(menu) == 0);
    cog_timeline_destroy(game);
    cog_timeline_step(menu, 0.25);
    cog_timeline_resume(menu);
    cog_timeline_step(menu, 0.25);
    CHECK(cog_timeline_get_now(menu) == 0.25);
    cog_timeline_destroy(menu);
}

// "<call>: timeline <id> is stale", written into message, which the test keeps until it ends.
static const char *stale(char message[static 128], const char *call, cog_timeline timeline) {
    snprintf(message, 128, "%s: timeline 0x%016llx is stale", call, (unsigned long long)timeline.id);
    return message;
}

TEST(a_destroyed_timeline_is_stale) {
    cog_timeline timeline = cog_timeline_create();
    cog_timeline_step(timeline, 0.5);
    cog_timeline_destroy(timeline);
    static const char *calls[] = {"cog_timeline_step", "cog_timeline_pause", "cog_timeline_resume",
                                  "cog_timeline_set_speed", "cog_timeline_get_now", "cog_timeline_destroy"};
    char messages[6][128];
    for (int i = 0; i < 6; i++) EXPECT_ERROR(stale(messages[i], calls[i], timeline));
    cog_timeline_step(timeline, 1);
    cog_timeline_pause(timeline);
    cog_timeline_resume(timeline);
    cog_timeline_set_speed(timeline, 2);
    CHECK(cog_timeline_get_now(timeline) == 0);
    cog_timeline_destroy(timeline);
}

TEST(no_timeline_is_ignored_silently) {
    cog_timeline none = {};
    cog_timeline_step(none, 1);
    cog_timeline_pause(none);
    cog_timeline_resume(none);
    cog_timeline_set_speed(none, 2);
    CHECK(cog_timeline_get_now(none) == 0);
}
