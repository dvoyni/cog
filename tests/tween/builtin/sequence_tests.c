// Sequences' placement, read back through each address's end and the markers drained: tweens after everything placed
// so far, the waits included; a with alongside what was placed last, or at the sequence's start; a marker after
// everything, a with after it starting with it; a sequence queued at an address's end or the timeline's last end; each
// of the six types; refusals that place nothing, logged under the sequence's own calls; and building one that
// allocates nothing once the stores have grown. A time that is no sum of halves and quarters is written as the sum the
// sequence works out, in its order, so each is exact.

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

// Whether the single address path names, with no holes, ends at end.
static bool ends_at(cog_timeline timeline, uint64_t path, double end) {
    return tween_api->get_end(timeline, path, nullptr, 0) == end;
}

TEST(walk_then_attack_with_a_turn_then_wait_then_drain_then_mark_places_as_it_plays) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t walk = tween_api->path("units[].position"), attack = tween_api->path("units[].attack");
    uint64_t turn = tween_api->path("units[].angle"), drain = tween_api->path("units[].health");
    uint64_t unit = 3;
    cog_tween_sequence sequence = tween_api->sequence_make(timeline, 0);
    tween_api->sequence_vec2(&sequence, walk, &unit, 1, (cog_vec2){0, 0}, (cog_vec2){1, 0}, 1, COG_EASE_LINEAR);
    tween_api->sequence_float(&sequence, attack, &unit, 1, 0, 1, 0.5, COG_EASE_LINEAR);
    tween_api->sequence_with_float(&sequence, turn, &unit, 1, 0, 1, 0.3, COG_EASE_LINEAR);
    tween_api->sequence_wait(&sequence, 0.2);
    tween_api->sequence_float(&sequence, drain, &unit, 1, 10, 7, 1, COG_EASE_LINEAR);
    uint64_t id = tween_api->sequence_mark(&sequence, 99);
    CHECK(id != 0);
    // Starts of 0, 1, 1 and 1.7, each end its start plus its length.
    CHECK(tween_api->get_end(timeline, walk, &unit, 1) == 1);
    CHECK(tween_api->get_end(timeline, attack, &unit, 1) == 1.5);
    CHECK(tween_api->get_end(timeline, turn, &unit, 1) == 1 + 0.3);
    CHECK(tween_api->get_end(timeline, drain, &unit, 1) == 1 + 0.5 + 0.2 + 1);
    CHECK(tween_api->timeline_get_last_end(timeline) == 1 + 0.5 + 0.2 + 1);
    tween_api->timeline_step(timeline, 1.5);
    CHECK(tween_api->get_state(timeline, drain, &unit, 1) == COG_TWEEN_PENDING);
    tween_api->timeline_step(timeline, 0.25);
    CHECK(tween_api->get_state(timeline, drain, &unit, 1) == COG_TWEEN_ACTIVE);
    CHECK(!tween_api->timeline_next_marker(timeline, nullptr, nullptr));
    tween_api->timeline_step(timeline, 1.25);
    check_next(timeline, 99, 1 + 0.5 + 0.2 + 1); // the marker at 2.7, when the drain ends
    CHECK(!tween_api->timeline_next_marker(timeline, nullptr, nullptr));
    tween_api->timeline_destroy(timeline);
}

TEST(a_with_first_in_a_sequence_starts_at_the_sequences_start) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t camera = tween_api->path("camera.y"), health = tween_api->path("health");
    cog_tween_sequence sequence = tween_api->sequence_make(timeline, 1);
    tween_api->sequence_with_float(&sequence, camera, nullptr, 0, 0, 10, 1, COG_EASE_LINEAR);
    tween_api->sequence_wait(&sequence, 1);
    tween_api->sequence_float(&sequence, health, nullptr, 0, 10, 0, 1, COG_EASE_LINEAR);
    CHECK(ends_at(timeline, camera, 2));
    CHECK(ends_at(timeline, health, 4)); // after the with and the wait
    tween_api->timeline_step(timeline, 0.75);
    CHECK(tween_api->get_state(timeline, camera, nullptr, 0) == COG_TWEEN_PENDING);
    tween_api->timeline_step(timeline, 0.25);
    CHECK(tween_api->get_state(timeline, camera, nullptr, 0) == COG_TWEEN_ACTIVE);
    tween_api->timeline_destroy(timeline);
}

TEST(a_with_after_a_wait_starts_alongside_what_was_placed_last) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t camera = tween_api->path("camera.y"), health = tween_api->path("health"), turn = tween_api->path("angle");
    cog_tween_sequence sequence = tween_api->sequence_make(timeline, 0);
    tween_api->sequence_float(&sequence, camera, nullptr, 0, 0, 10, 1, COG_EASE_LINEAR);
    tween_api->sequence_float(&sequence, health, nullptr, 0, 10, 0, 1, COG_EASE_LINEAR);
    tween_api->sequence_wait(&sequence, 1);
    tween_api->sequence_with_float(&sequence, turn, nullptr, 0, 0, 1, 0.5, COG_EASE_LINEAR);
    CHECK(ends_at(timeline, turn, 1.5)); // started at 1, with the health, not at 3 after the wait
    // The wait still counts toward what is placed next.
    tween_api->sequence_float(&sequence, camera, nullptr, 0, 10, 0, 1, COG_EASE_LINEAR);
    CHECK(ends_at(timeline, camera, 4));
    tween_api->timeline_destroy(timeline);
}

TEST(a_with_after_a_marker_starts_at_the_markers_time) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t camera = tween_api->path("camera.y"), fade = tween_api->path("alpha");
    cog_tween_sequence sequence = tween_api->sequence_make(timeline, 0.5);
    tween_api->sequence_float(&sequence, camera, nullptr, 0, 0, 10, 1, COG_EASE_LINEAR);
    tween_api->sequence_wait(&sequence, 0.5);
    tween_api->sequence_mark(&sequence, 7);
    tween_api->sequence_with_float(&sequence, fade, nullptr, 0, 1, 0, 0.25, COG_EASE_LINEAR);
    CHECK(ends_at(timeline, fade, 2.25)); // started at 2, the marker's time
    // A marker has no length: what follows starts after the with, which ends last.
    tween_api->sequence_float(&sequence, camera, nullptr, 0, 10, 0, 1, COG_EASE_LINEAR);
    CHECK(ends_at(timeline, camera, 3.25));
    tween_api->timeline_step(timeline, 2);
    check_next(timeline, 7, 2);
    tween_api->timeline_destroy(timeline);
}

TEST(a_with_ending_last_puts_what_is_placed_next_after_it) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t walk = tween_api->path("position"), banner = tween_api->path("banner"), attack = tween_api->path("attack");
    cog_tween_sequence sequence = tween_api->sequence_make(timeline, 0);
    tween_api->sequence_float(&sequence, walk, nullptr, 0, 0, 1, 1, COG_EASE_LINEAR);
    tween_api->sequence_with_float(&sequence, banner, nullptr, 0, 0, 1, 1.5, COG_EASE_LINEAR);
    tween_api->sequence_float(&sequence, attack, nullptr, 0, 0, 1, 0.5, COG_EASE_LINEAR);
    CHECK(ends_at(timeline, banner, 1.5));
    CHECK(ends_at(timeline, attack, 2));
    tween_api->timeline_destroy(timeline);
}

TEST(a_sequence_started_at_an_addresss_end_queues_after_what_plays_there) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t camera = tween_api->path("camera.y");
    tween_api->f32(timeline, camera, nullptr, 0, 0, 10, 0, 2, COG_EASE_LINEAR);
    tween_api->timeline_step(timeline, 0.5);
    cog_tween_sequence sequence = tween_api->sequence_make(timeline, tween_api->get_end(timeline, camera, nullptr, 0));
    tween_api->sequence_float(&sequence, camera, nullptr, 0, 10, 20, 1, COG_EASE_LINEAR);
    CHECK(ends_at(timeline, camera, 3));
    tween_api->timeline_step(timeline, 1.5);
    CHECK(tween_api->get_float(timeline, camera, nullptr, 0, 42) == 10);
    tween_api->timeline_step(timeline, 0.5);
    CHECK(tween_api->get_float(timeline, camera, nullptr, 0, 42) == 15);
    tween_api->timeline_destroy(timeline);
}

TEST(a_sequence_started_at_the_last_end_queues_behind_everything) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t camera = tween_api->path("camera.y"), health = tween_api->path("units[].health");
    uint64_t player = 0, enemy = 1;
    // The player's move: the camera pans, a unit is hit, and after a pause the turn passes.
    cog_tween_sequence player_move = tween_api->sequence_make(timeline, tween_api->timeline_get_last_end(timeline));
    tween_api->sequence_float(&player_move, camera, nullptr, 0, 0, 10, 1, COG_EASE_LINEAR);
    tween_api->sequence_float(&player_move, health, &player, 1, 10, 4, 1, COG_EASE_LINEAR);
    tween_api->sequence_wait(&player_move, 1);
    tween_api->sequence_mark(&player_move, 1);
    tween_api->timeline_step(timeline, 0.5);
    // The enemy's move, chosen meanwhile, queues behind the player's, its pause and marker included.
    cog_tween_sequence enemy_move = tween_api->sequence_make(timeline, tween_api->timeline_get_last_end(timeline));
    tween_api->sequence_float(&enemy_move, health, &enemy, 1, 10, 7, 1, COG_EASE_LINEAR);
    CHECK(tween_api->get_end(timeline, health, &enemy, 1) == 4);
    tween_api->timeline_destroy(timeline);
}

TEST(a_negative_wait_does_nothing_and_logs) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t camera = tween_api->path("camera.y");
    cog_tween_sequence sequence = tween_api->sequence_make(timeline, 0);
    tween_api->sequence_float(&sequence, camera, nullptr, 0, 0, 10, 1, COG_EASE_LINEAR);
    EXPECT_ERROR("tween_api->sequence_wait: seconds -1 is less than 0");
    tween_api->sequence_wait(&sequence, -1);
    tween_api->sequence_float(&sequence, camera, nullptr, 0, 10, 0, 1, COG_EASE_LINEAR);
    CHECK(ends_at(timeline, camera, 2));
    tween_api->timeline_destroy(timeline);
}

TEST(each_type_is_placed_after_and_alongside) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t paths[12];
    char name[16];
    for (int i = 0; i < 12; i++) {
        snprintf(name, sizeof name, "value%d", i);
        paths[i] = tween_api->path(name);
    }
    cog_color black = {0, 0, 0, 255}, white = {255, 255, 255, 255};
    cog_quat from = cog_quat_identity(), to = cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, 1.5f);
    cog_tween_sequence sequence = tween_api->sequence_make(timeline, 0);
    // Each type after everything so far, with one of each alongside it lasting twice as long.
    tween_api->sequence_float(&sequence, paths[0], nullptr, 0, 0, 1, 1, COG_EASE_LINEAR);
    tween_api->sequence_with_float(&sequence, paths[1], nullptr, 0, 0, 1, 2, COG_EASE_LINEAR);
    tween_api->sequence_vec2(&sequence, paths[2], nullptr, 0, (cog_vec2){0, 0}, (cog_vec2){1, 2}, 1, COG_EASE_LINEAR);
    tween_api->sequence_with_vec2(&sequence, paths[3], nullptr, 0, (cog_vec2){0, 0}, (cog_vec2){1, 2}, 2,
                                 COG_EASE_LINEAR);
    tween_api->sequence_vec3(&sequence, paths[4], nullptr, 0, (cog_vec3){0}, (cog_vec3){1, 2, 3}, 1, COG_EASE_LINEAR);
    tween_api->sequence_with_vec3(&sequence, paths[5], nullptr, 0, (cog_vec3){0}, (cog_vec3){1, 2, 3}, 2,
                                 COG_EASE_LINEAR);
    tween_api->sequence_vec4(&sequence, paths[6], nullptr, 0, (cog_vec4){0}, (cog_vec4){1, 2, 3, 4}, 1,
                            COG_EASE_LINEAR);
    tween_api->sequence_with_vec4(&sequence, paths[7], nullptr, 0, (cog_vec4){0}, (cog_vec4){1, 2, 3, 4}, 2,
                                 COG_EASE_LINEAR);
    tween_api->sequence_color(&sequence, paths[8], nullptr, 0, black, white, 1, COG_EASE_LINEAR);
    tween_api->sequence_with_color(&sequence, paths[9], nullptr, 0, black, white, 2, COG_EASE_LINEAR);
    tween_api->sequence_quat(&sequence, paths[10], nullptr, 0, from, to, 1, COG_EASE_LINEAR);
    tween_api->sequence_with_quat(&sequence, paths[11], nullptr, 0, from, to, 2, COG_EASE_LINEAR);
    // Each pair starts where the with before it ended: at 0, 2, 4, 6, 8 and 10.
    for (int i = 0; i < 12; i += 2) {
        CHECK(ends_at(timeline, paths[i], i + 1));
        CHECK(ends_at(timeline, paths[i + 1], i + 2));
    }
    // Each reads its type's value back at its end, shown until the next step.
    tween_api->timeline_step(timeline, 1);
    CHECK(tween_api->get_float(timeline, paths[0], nullptr, 0, 42) == 1);
    tween_api->timeline_step(timeline, 2);
    CHECK(tween_api->get_vec2(timeline, paths[2], nullptr, 0, (cog_vec2){}).y == 2);
    tween_api->timeline_step(timeline, 2);
    CHECK(tween_api->get_vec3(timeline, paths[4], nullptr, 0, (cog_vec3){}).z == 3);
    tween_api->timeline_step(timeline, 2);
    CHECK(tween_api->get_vec4(timeline, paths[6], nullptr, 0, (cog_vec4){}).w == 4);
    tween_api->timeline_step(timeline, 2);
    cog_color tint = tween_api->get_color(timeline, paths[8], nullptr, 0, (cog_color){});
    CHECK(tint.r == 255 && tint.g == 255 && tint.b == 255 && tint.a == 255);
    tween_api->timeline_step(timeline, 2);
    cog_quat turn = tween_api->get_quat(timeline, paths[10], nullptr, 0, (cog_quat){});
    CHECK(turn.x == to.x && turn.y == to.y && turn.z == to.z && turn.w == to.w);
    tween_api->timeline_destroy(timeline);
}

TEST(a_refused_tween_places_nothing_and_leaves_the_sequence_as_it_was) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t camera = tween_api->path("camera.y"), turn = tween_api->path("angle");
    cog_tween_sequence sequence = tween_api->sequence_make(timeline, 0);
    tween_api->sequence_float(&sequence, camera, nullptr, 0, 0, 10, 1, COG_EASE_LINEAR);
    EXPECT_ERROR("tween_api->sequence_float: length -1 is not more than 0");
    tween_api->sequence_float(&sequence, turn, nullptr, 0, 0, 1, -1, COG_EASE_LINEAR);
    EXPECT_ERROR("tween_api->sequence_with_float: length 0 is not more than 0");
    tween_api->sequence_with_float(&sequence, turn, nullptr, 0, 0, 1, 0, COG_EASE_LINEAR);
    EXPECT_ERROR("tween_api->sequence_vec2: easing 300 has no curve");
    tween_api->sequence_vec2(&sequence, turn, nullptr, 0, (cog_vec2){}, (cog_vec2){}, 1, 300);
    EXPECT_ERROR("tween_api->sequence_vec2: the address has float overrides");
    tween_api->sequence_vec2(&sequence, camera, nullptr, 0, (cog_vec2){}, (cog_vec2){}, 1, COG_EASE_LINEAR);
    EXPECT_ERROR("tween_api->sequence_with_quat: holes is NULL with a count of 1");
    tween_api->sequence_with_quat(&sequence, turn, nullptr, 1, cog_quat_identity(), cog_quat_identity(), 5,
                                 COG_EASE_LINEAR);
    CHECK(tween_api->get_state(timeline, turn, nullptr, 0) == COG_TWEEN_NONE);
    // What follows is placed as though none of them had been called.
    tween_api->sequence_with_float(&sequence, turn, nullptr, 0, 0, 1, 0.5, COG_EASE_LINEAR);
    tween_api->sequence_float(&sequence, camera, nullptr, 0, 10, 0, 1, COG_EASE_LINEAR);
    CHECK(ends_at(timeline, turn, 0.5));
    CHECK(ends_at(timeline, camera, 2));
    tween_api->timeline_destroy(timeline);
}

TEST(a_stale_timeline_logs_under_the_sequences_own_calls) {
    cog_timeline timeline = tween_api->timeline_create();
    cog_tween_sequence sequence = tween_api->sequence_make(timeline, 0);
    tween_api->timeline_destroy(timeline);
    static const char *calls[] = {"tween_api->sequence_make", "tween_api->sequence_float",
                                  "tween_api->sequence_with_color", "tween_api->sequence_mark"};
    char messages[4][128];
    for (int i = 0; i < 4; i++) {
        snprintf(messages[i], sizeof messages[i], "%s: timeline 0x%016llx is stale", calls[i],
                 (unsigned long long)timeline.id);
        EXPECT_ERROR(messages[i]);
    }
    cog_tween_sequence made = tween_api->sequence_make(timeline, 1);
    CHECK_EQ_UINT(0, made.timeline.id);
    tween_api->sequence_float(&sequence, tween_api->path("health"), nullptr, 0, 0, 1, 1, COG_EASE_LINEAR);
    tween_api->sequence_with_color(&sequence, tween_api->path("tint"), nullptr, 0, (cog_color){}, (cog_color){}, 1,
                                  COG_EASE_LINEAR);
    CHECK_EQ_UINT(0, tween_api->sequence_mark(&sequence, 1));
    CHECK(sequence.previous_start == 0 && sequence.end == 0);
}

// Builds a sequence of count tweens, each with one alongside and a marker after, steps past it and drains its markers.
static void play_sequence(cog_timeline timeline, uint64_t health, uint64_t turn, uint64_t count) {
    cog_tween_sequence sequence = tween_api->sequence_make(timeline, tween_api->timeline_get_now(timeline));
    for (uint64_t unit = 0; unit < count; unit++) {
        tween_api->sequence_float(&sequence, health, &unit, 1, 10, 0, 0.25, COG_EASE_LINEAR);
        tween_api->sequence_with_float(&sequence, turn, &unit, 1, 0, 1, 0.5, COG_EASE_LINEAR);
        tween_api->sequence_wait(&sequence, 0);
        tween_api->sequence_mark(&sequence, unit);
    }
    tween_api->timeline_step(timeline, (double)count);
    tween_api->timeline_step(timeline, 1);
    for (uint64_t unit = 0; unit < count; unit++) CHECK(tween_api->timeline_next_marker(timeline, nullptr, nullptr));
    CHECK(tween_api->timeline_is_idle(timeline));
}

TEST(once_the_stores_have_grown_building_a_sequence_allocates_nothing) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t health = tween_api->path("units[].health"), turn = tween_api->path("units[].angle");
    play_sequence(timeline, health, turn, 100);
    uint64_t grown = tween_allocation_count();
    play_sequence(timeline, health, turn, 100);
    CHECK_EQ_UINT(grown, tween_allocation_count());
    tween_api->timeline_destroy(timeline);
}
