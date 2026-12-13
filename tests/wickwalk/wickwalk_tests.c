// Wickwalk's own tests (architecture.md, Testing): the release game driven offscreen through cog_test.h with no audio
// device, its update at its own rate, one step of 1/60 s each. Each runs in a child of its own, since cog_test_run runs
// once a process: a held D walks the lamplighter exactly its speed times the steps' time; its cloak is drawn where it
// stands; a wisp's touch is the first sound in the mix; the walk shows the frame its table names at each time; the
// camera shows the whole yard after each resize; a click throws a spark that lights the lantern under the cursor; and a
// close quits.

#include "scene/scene.h"
#include "cog.h"
#include "cog_test.h"
#include "game.h"
#include "probe.h"
#include "run.h"
#include "test.h"

#include <math.h>

#if TARGET_OS_OSX

// The frame its table names at time seconds into the walk: the first whose end lies past time, else the last, each end
// the sum of the durations up to it, as a flipbook sums them.
static uint32_t frame_in_table(float time) {
    double end = 0;
    for (uint32_t i = 0; i < WALK_FRAMES; i++) {
        end += walk_durations[i];
        if ((float)end > time) return i;
    }
    return WALK_FRAMES - 1;
}

// The offscreen target, which shows the yard at a zoom of 2.
constexpr int32_t width = 640, height = 360;

// The game's own scene through the forward pipeline, as its default render draws it, read for PROBE.
static void render(void *, cog_gfx_texture target) {
    cog_scene_render_forward(game.scene, target);
    probe_read(target);
}

static void (*checks_run)(void);

static int body(void *) {
    checks_run();
    return 0;
}

// Starts the game as its main() does, and runs checks offscreen in place of cog_run, with no audio device.
static void run_game(void (*checks)(void)) {
    checks_run = checks;
    game_start();
    cog_on_render(render, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true, .size = {width, height}}, body,
                                 nullptr));
}

// Steps until every sprite, the walk and the effects are ready, then while the variants of the sprite shader a render
// asked for compile, so the next render draws the yard whole. False if the game quit first.
static bool settle(void) {
    static const char *const ids[] = {WALK_SHEET, "art/wall", "art/floor", "art/life",
                                      "art/lantern", "art/lantern-lit", "art/wisp", "art/spark"};
    for (size_t i = 0; i < sizeof ids / sizeof ids[0]; i++)
        while (cog_get_resource_state(ids[i]) == COG_RESOURCE_PENDING)
            if (!cog_test_step()) return false;
    const cog_sound sounds[] = {game.sounds.hit, game.sounds.light, game.sounds.clear, game.sounds.crackle};
    for (size_t i = 0; i < sizeof sounds / sizeof sounds[0]; i++)
        while (cog_sound_get_state(sounds[i]) == COG_RESOURCE_PENDING)
            if (!cog_test_step()) return false;
    if (!cog_test_step()) return false;
    while (cog_scene_shader_variants_pending())
        if (!cog_test_step()) return false;
    return true;
}

// The target pixel at the top left of the art pixel whose bottom left is the yard's place at, expected in color.
static probe_point at_pixel(cog_vec2 at, cog_color color) {
    constexpr int32_t zoom = 2;
    return (probe_point){width / 2 + (int32_t)roundf(at.x) * zoom, height / 2 - ((int32_t)roundf(at.y) + 1) * zoom,
                         {color.b, color.g, color.r, color.a}};
}

// ---- walking

static void hold_d(void) {
    CHECK(settle());
    cog_vec2 from = game.player.at;
    cog_test_key_down(COG_KEY_D);
    for (int steps = 1; steps <= 40; steps++) {
        CHECK(cog_test_step());
        CHECK_EQ_FLOAT(from.x + WALK_SPEED * (float)steps / RATE, game.player.at.x, 0);
        CHECK_EQ_FLOAT(from.y, game.player.at.y, 0);
    }
    // Let go, it stops where it is.
    cog_vec2 stopped = game.player.at;
    cog_test_key_up(COG_KEY_D);
    CHECK(cog_test_step());
    CHECK_EQ_FLOAT(stopped.x, game.player.at.x, 0);
}

TEST_CHILD(wickwalk_holds_d) {
    run_game(hold_d);
}

TEST(a_held_d_walks_the_lamplighter_exactly_its_speed_times_the_steps_time_and_letting_go_stops_it) {
    struct test_child child;
    SPAWN(wickwalk_holds_d, &child);
    check_child(&child);
}

// ---- the lamplighter drawn where it stands

static void drawn(void) {
    CHECK(settle());
    PROBE(at_pixel(game.player.at, cloak_color));
    // Walked left, mirrored, and right again, its cloak is where it now stands.
    cog_test_key_down(COG_KEY_LEFT);
    for (int i = 0; i < 25; i++) CHECK(cog_test_step());
    cog_test_key_up(COG_KEY_LEFT);
    PROBE(at_pixel(game.player.at, cloak_color));
    cog_test_key_down(COG_KEY_RIGHT);
    for (int i = 0; i < 50; i++) CHECK(cog_test_step());
    cog_test_key_up(COG_KEY_RIGHT);
    PROBE(at_pixel(game.player.at, cloak_color));
}

TEST_CHILD(wickwalk_drawn) {
    run_game(drawn);
}

TEST(a_probe_pixel_at_the_lamplighters_place_has_its_cloaks_colour_facing_either_way) {
    struct test_child child;
    SPAWN(wickwalk_drawn, &child);
    check_child(&child);
}

// ---- a wisp's touch heard

// The frames the mix renders a step: 48 kHz over 60 steps a second.
enum { STEP_FRAMES = 48000 / 60 };
static float mix[STEP_FRAMES * 2];

// Renders a step's frames of the mix: whether all of them are silent.
static bool silent_step(void) {
    if (cog_test_audio_render(mix, STEP_FRAMES) != STEP_FRAMES) return false;
    for (uint32_t i = 0; i < STEP_FRAMES * 2; i++)
        if (mix[i] != 0) return false;
    return true;
}

// Holds key while want, and lets it go otherwise, injecting only changes.
static void hold(cog_key key, bool want) {
    if (want == cog_is_key_down(key)) return;
    if (want) cog_test_key_down(key);
    else cog_test_key_up(key);
}

static void touched(void) {
    CHECK(settle());
    CHECK_EQ_INT(LIVES, game.lives);
    // The lamplighter walks to the first wisp, the mix silent at every step until it touches it.
    for (int steps = 0; game.lives == LIVES; steps++) {
        CHECK(steps < 10 * RATE);
        cog_vec2 to = cog_vec2_sub(game.wisps[0].at, game.player.at);
        hold(COG_KEY_D, to.x > 1);
        hold(COG_KEY_A, to.x < -1);
        hold(COG_KEY_W, to.y > 1);
        hold(COG_KEY_S, to.y < -1);
        CHECK(silent_step());
        CHECK(cog_test_step());
    }
    CHECK_EQ_INT(LIVES - 1, game.lives);
    CHECK(!silent_step());
}

TEST_CHILD(wickwalk_touched) {
    run_game(touched);
}

TEST(a_wisps_touch_takes_a_life_and_plays_its_effect_into_a_mix_silent_until_then) {
    struct test_child child;
    SPAWN(wickwalk_touched, &child);
    check_child(&child);
}

// ---- the walk's frames

static void walk_frames(void) {
    CHECK(settle());
    double total = 0;
    for (uint32_t i = 0; i < WALK_FRAMES; i++) total += walk_durations[i];
    // Every 1/240 s through the walk and past its end, where the last frame stays.
    for (int i = 0; i <= (int)(total * 240) + 24; i++) {
        float time = (float)i / 240;
        CHECK_EQ_UINT(frame_in_table(time), cog_animation_get_flipbook_frame(game.walk, time));
    }
    // Each frame's first and last moment.
    double start = 0;
    for (uint32_t i = 0; i < WALK_FRAMES; i++) {
        CHECK_EQ_UINT(i, cog_animation_get_flipbook_frame(game.walk, (float)start));
        start += walk_durations[i];
        if (i + 1 < WALK_FRAMES)
            CHECK_EQ_UINT(i, cog_animation_get_flipbook_frame(game.walk, nextafterf((float)start, 0)));
    }
    // Walking, the lamplighter plays its walk round and round: each step shows the frame the table names for its time,
    // and every frame comes.
    bool seen[WALK_FRAMES] = {};
    cog_test_key_down(COG_KEY_D);
    for (int steps = 0; steps < RATE; steps++) {
        CHECK(cog_test_step());
        float time = cog_node_get_animation_time(game.player.node);
        uint32_t frame = cog_animation_get_flipbook_frame(game.walk, time);
        CHECK_EQ_UINT(frame_in_table(time), frame);
        seen[frame] = true;
    }
    for (uint32_t i = 0; i < WALK_FRAMES; i++) CHECK(seen[i]);
}

TEST_CHILD(wickwalk_walk_frames) {
    run_game(walk_frames);
}

TEST(the_walk_shows_the_frame_its_frame_table_names_at_each_time_and_plays_every_frame_while_walking) {
    struct test_child child;
    SPAWN(wickwalk_walk_frames, &child);
    check_child(&child);
}

// ---- the whole yard after a resize

static void resizes(void) {
    CHECK(settle());
    static const cog_size sizes[] = {{1000, 600}, {700, 400}, {YARD_WIDTH, YARD_HEIGHT}, {400, 1000}, {1280, 720}};
    for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        cog_size size = sizes[i];
        cog_test_window_resize(size);
        int zoom = size.w / YARD_WIDTH < size.h / YARD_HEIGHT ? size.w / YARD_WIDTH : size.h / YARD_HEIGHT;
        int32_t left = size.w / 2 - YARD_WIDTH / 2 * zoom, top = size.h / 2 - YARD_HEIGHT / 2 * zoom,
                right = left + YARD_WIDTH * zoom - 1, bottom = top + YARD_HEIGHT * zoom - 1;
        const cog_color wall = wall_outline_color, night = night_color;
        // The wall's outermost pixels at the four corners, and the night just past them where the target goes on.
        probe_point points[8] = {
            {left, top, {wall.b, wall.g, wall.r, 255}},   {right, top, {wall.b, wall.g, wall.r, 255}},
            {left, bottom, {wall.b, wall.g, wall.r, 255}}, {right, bottom, {wall.b, wall.g, wall.r, 255}},
        };
        size_t count = 4;
        if (left > 0) {
            points[count++] = (probe_point){left - 1, top, {night.b, night.g, night.r, 255}};
            points[count++] = (probe_point){right + 1, bottom, {night.b, night.g, night.r, 255}};
        }
        if (top > 0) {
            points[count++] = (probe_point){left, top - 1, {night.b, night.g, night.r, 255}};
            points[count++] = (probe_point){right, bottom + 1, {night.b, night.g, night.r, 255}};
        }
        bool shown = probe_check(points, count, __FILE__, __LINE__);
        CHECK_EQ_INT(zoom, game.zoom);
        if (!shown) return;
    }
}

TEST_CHILD(wickwalk_resizes) {
    run_game(resizes);
}

TEST(after_each_resize_the_camera_shows_the_whole_yard_at_the_largest_whole_zoom_that_fits) {
    struct test_child child;
    SPAWN(wickwalk_resizes, &child);
    check_child(&child);
}

// ---- a spark thrown at the cursor

static void throws(void) {
    CHECK(settle());
    const thing *lantern = &game.lanterns[0];
    probe_point aim = at_pixel(lantern->at, (cog_color){});
    cog_test_mouse_move((cog_vec2){(float)aim.x, (float)aim.y});
    cog_test_mouse_button_down(COG_MOUSE_LEFT);
    CHECK(cog_test_step());
    cog_test_mouse_button_up(COG_MOUSE_LEFT);
    CHECK(game.spark_left > 0);
    // It flies until it reaches the lantern, which lights, and ends there.
    for (int steps = 0; game.spark_left; steps++) {
        CHECK(steps < 2 * RATE);
        CHECK(cog_test_step());
    }
    CHECK(game.lit[0]);
    CHECK_EQ_INT(1, game.lit_count);
    // Its glass glows: the art pixel 3 across and 3 down from the 8 by 14 lantern's top left.
    PROBE(at_pixel(cog_vec2_add(lantern->at, (cog_vec2){-1, 3}), (cog_color){255, 230, 140, 255}));
}

TEST_CHILD(wickwalk_throws) {
    run_game(throws);
}

TEST(a_click_throws_a_spark_at_the_cursor_which_lights_the_lantern_there) {
    struct test_child child;
    SPAWN(wickwalk_throws, &child);
    check_child(&child);
}

// ---- closing

static void closes(void) {
    CHECK(cog_test_step());
    cog_test_window_close();
    CHECK(!cog_test_step());
}

TEST_CHILD(wickwalk_closes) {
    run_game(closes);
}

TEST(closing_the_window_quits_the_game) {
    struct test_child child;
    SPAWN(wickwalk_closes, &child);
    check_child(&child);
}

#endif
