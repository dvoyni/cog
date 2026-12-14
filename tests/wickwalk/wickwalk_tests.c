// Wickwalk's own tests (architecture.md, Testing): the release game driven offscreen through cog_test.h with no audio
// device, its update at its own rate, one step of 1/60 s each. Each runs in a child of its own, since cog_test_run runs
// once a process: a held D walks the lamplighter exactly its speed times the steps' time; its cloak is drawn where it
// stands; a wisp's touch is the first sound in the mix but the music's; the walk shows the frame its table names at
// each time; the camera shows the whole yard after each resize; a click throws a spark that lights the lantern under
// the cursor; the help's two lines are drawn in the walls, crisp at every zoom, and nowhere on the yard's floor; the
// next level loads while the music plays on, and unloads the one before with what only it held; a level missing from
// the pack fails, and the game says so and goes on; the score appears whole; a cube's face toward the moon is the
// brighter; and a close quits. The game's data reaches it through a file system the tests provide, holding its files
// embedded, so they read no folder of anyone's.

#include "scene/scene.h"
#include "cog.h"
#include "cog_test.h"
#include "game.h"
#include "probe.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

// The game's files, which data.pack holds where the game ships.
static const unsigned char font_ttf[] = {
#embed "../../examples/wickwalk/data/fonts/Micro5-Regular.ttf"
};
static const unsigned char level_1[] = {
#embed "../../examples/wickwalk/data/levels/1.level"
};
static const unsigned char level_2[] = {
#embed "../../examples/wickwalk/data/levels/2.level"
};
static const unsigned char level_3[] = {
#embed "../../examples/wickwalk/data/levels/3.level"
};
static const unsigned char yard_map[] = {
#embed "../../examples/wickwalk/data/levels/yard.map"
};
static const unsigned char court_map[] = {
#embed "../../examples/wickwalk/data/levels/court.map"
};
static const unsigned char walk_map[] = {
#embed "../../examples/wickwalk/data/levels/walk.map"
};
static const unsigned char music_ogg[] = {
#embed "../../examples/wickwalk/data/music/night-rounds.ogg"
};

static const struct {
    const char *path;
    cog_bytes bytes;
} data_files[] = {
    {HELP_FONT, COG_BYTES(font_ttf)},          {"levels/1.level", COG_BYTES(level_1)},
    {"levels/2.level", COG_BYTES(level_2)},    {"levels/3.level", COG_BYTES(level_3)},
    {"levels/yard.map", COG_BYTES(yard_map)},  {"levels/court.map", COG_BYTES(court_map)},
    {"levels/walk.map", COG_BYTES(walk_map)},  {MUSIC, COG_BYTES(music_ogg)},
};

// A path the tests' file system leaves out, as if data.pack lacked it; NULL for none.
static const char *missing_path;

// The game's file at path, or empty bytes for a path it has none at.
static cog_bytes data_file(const char *path) {
    if (missing_path && !strcmp(path, missing_path)) return (cog_bytes){};
    for (size_t i = 0; i < sizeof data_files / sizeof data_files[0]; i++)
        if (!strcmp(path, data_files[i].path)) return data_files[i].bytes;
    return (cog_bytes){};
}

// A read-only file system holding the game's data as data.pack would, in the pack's place, since it is not beside the
// tests.
static void data_read(void *, cog_fs_request request, const char *path) {
    cog_bytes file = data_file(path);
    cog_fs_complete_read(request, file.size ? COG_FS_OK : COG_FS_NOT_FOUND, file);
}

static void data_stat(void *, cog_fs_request request, const char *path) {
    cog_bytes file = data_file(path);
    cog_fs_complete_stat(request, file.size ? COG_FS_OK : COG_FS_NOT_FOUND, (cog_fs_entry){.size = file.size});
}

static void data_list(void *, cog_fs_request request, const char *) {
    cog_fs_complete_list(request, COG_FS_NOT_FOUND, nullptr, 0);
}

static const cog_fs_reader data_reader = {data_read, data_stat, data_list, nullptr, nullptr};

// Starts the game as its main() does, its data mounted in its pack's place, and runs checks offscreen in place of
// cog_run, with no audio device.
static void run_game(void (*checks)(void)) {
    checks_run = checks;
    cog_fs_mount_read_only(cog_fs_create(&data_reader, nullptr), "", 20);
    game_start();
    cog_fs_unmount(game.data_pack);
    cog_on_render(render, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true, .size = {width, height}}, body,
                                 nullptr));
}

// The glyphs of a line of help, laid out as its node lays it out, from the node's place: their count.
enum { MOST_GLYPHS = 96 };
static uint32_t help_glyphs(const char *text, cog_gfx_text_glyph glyphs[MOST_GLYPHS]) {
    return cog_gfx_font_layout_text(game.font, text, &help_style, glyphs, MOST_GLYPHS);
}

// Whether every glyph of text, in font at style, is rasterized: false while the font is not ready.
static bool rasterized(cog_gfx_font font, const char *text, const cog_gfx_text_style *style) {
    cog_gfx_text_glyph glyphs[MOST_GLYPHS];
    uint32_t count = cog_gfx_font_layout_text(font, text, style, glyphs, MOST_GLYPHS);
    for (uint32_t i = 0; i < count; i++)
        if (glyphs[i].sprite.id && cog_gfx_sprite_get_state(glyphs[i].sprite) != COG_RESOURCE_READY) return false;
    return count > 0 || !text[0];
}

// Steps until every sprite, the walk, both fonts and the glyphs of the text shown, the effects and the music are
// ready, the first level is laid out with its materials and the music plays, then while the variants of the shaders a
// render asked for compile, so the next render draws the yard whole. False if the game quit first.
static bool settle(void) {
    static const char *const ids[] = {WALK_SHEET, "art/wall", "art/floor", "art/life", "art/lantern",
                                      "art/lantern-lit", "art/wisp", "art/spark", HELP_FONT, MUSIC};
    for (size_t i = 0; i < sizeof ids / sizeof ids[0]; i++)
        while (cog_get_resource_state(ids[i]) == COG_RESOURCE_PENDING)
            if (!cog_test_step()) return false;
    while (game.level_index < 0 || game.loading_index >= 0 || game.resources_loading || !game.music_voice.id)
        if (!cog_test_step()) return false;
    while (!rasterized(game.font, goal_text, &help_style) || !rasterized(game.font, controls_text, &help_style) ||
           !rasterized(game.hud_font, game.level.name, &score_style) ||
           !rasterized(game.hud_font, game.score_line, &score_style) ||
           !rasterized(game.hud_font, game.message_line, &score_style))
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
    // The music's bus paused, so the mix holds the effects alone.
    cog_bus_set_paused(game.music_bus, true);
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

TEST(a_wisps_touch_takes_a_life_and_plays_its_effect_into_a_mix_silent_but_for_the_music_until_then) {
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

// ---- the help on the walls

// A colour as the target's bytes hold it: B, G, R, A.
static void bytes_of(cog_color color, uint8_t bytes[4]) {
    bytes[0] = color.b, bytes[1] = color.g, bytes[2] = color.r, bytes[3] = color.a;
}

// Whether the target's pixel at x, y, in data read of a {w, h} target, is color.
static bool pixel_is(cog_bytes data, cog_size size, int32_t x, int32_t y, cog_color color) {
    uint8_t want[4];
    bytes_of(color, want);
    return probe_near((const uint8_t *)data.ptr + ((size_t)y * (size_t)size.w + (size_t)x) * 4, want, 1);
}

// Checks a line of help in a target read at zoom, its art pixels as the target's: the line lies on the wall between
// the art pixels from bottom to top and from left to right, which leave out the wall's outline and inner edge; each of
// its glyphs has pixels of its colour; and each art pixel under them is the colour whole or not at all, so the text
// is crisp.
static bool check_line(cog_bytes data, cog_size size, int zoom, const char *text, cog_vec2 at, cog_color color,
                       int bottom, int top, int left, int right) {
    cog_gfx_text_glyph glyphs[MOST_GLYPHS];
    uint32_t count = help_glyphs(text, glyphs);
    if (!count) return probe_fail(__FILE__, __LINE__, "\"%s\" lays out no glyph", text);
    for (uint32_t i = 0; i < count; i++) {
        if (!glyphs[i].sprite.id) continue;
        // Its art pixels, whole but for the floats' rounding, from the left and from the bottom.
        cog_rect r = glyphs[i].rect;
        int x = (int)lroundf(at.x + r.x), y = (int)lroundf(at.y + r.y), w = (int)lroundf(r.w), h = (int)lroundf(r.h);
        if (x < left || x + w > right || y < bottom || y + h > top)
            return probe_fail(__FILE__, __LINE__, "glyph %u of \"%s\" at {%d, %d, %d, %d} is off its wall", i, text, x,
                              y, w, h);
        bool inked = false;
        for (int ay = y; ay < y + h; ay++)
            for (int ax = x; ax < x + w; ax++) {
                // The art pixel's top left in the target, +Y down.
                int32_t x0 = size.w / 2 + ax * zoom, y0 = size.h / 2 - (ay + 1) * zoom;
                bool ink = pixel_is(data, size, x0, y0, color);
                inked |= ink;
                for (int32_t dy = 0; dy < zoom; dy++)
                    for (int32_t dx = 0; dx < zoom; dx++)
                        if (pixel_is(data, size, x0 + dx, y0 + dy, color) != ink)
                            return probe_fail(__FILE__, __LINE__, "the art pixel {%d, %d} of \"%s\" is not whole at "
                                              "zoom %d", ax, ay, text, zoom);
            }
        if (!inked)
            return probe_fail(__FILE__, __LINE__, "glyph %u of \"%s\" has no pixel of its colour at zoom %d", i, text,
                              zoom);
    }
    return true;
}

static void helps(void) {
    CHECK(settle());
    constexpr int inside_x = YARD_WIDTH / 2 - WALL, inside_y = YARD_HEIGHT / 2 - WALL;
    // The lives' flames end before this art pixel; the goal keeps one clear of them.
    constexpr int lives_end = -inside_x + 8 * LIVES - 1;
    static const cog_size sizes[] = {{width, height}, {1280, 720}, {YARD_WIDTH, YARD_HEIGHT}, {1000, 600}};
    for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        cog_size size = sizes[i];
        if (i > 0) cog_test_window_resize(size);
        int zoom = size.w / YARD_WIDTH < size.h / YARD_HEIGHT ? size.w / YARD_WIDTH : size.h / YARD_HEIGHT;
        if (!probe_step_until_read(__FILE__, __LINE__)) return;
        CHECK_EQ_INT(zoom, game.zoom);
        cog_bytes data = cog_gfx_readback_get_data(probe.readback);
        CHECK_EQ_UINT((size_t)size.w * (size_t)size.h * 4, data.size);
        // The goal on the top wall's middle rows right of the lives, the controls on the bottom wall's.
        bool drawn = check_line(data, size, zoom, goal_text, goal_at, goal_color, inside_y + 1, YARD_HEIGHT / 2 - 1,
                                lives_end + 1, inside_x) &&
                     check_line(data, size, zoom, controls_text, controls_at, controls_color, -YARD_HEIGHT / 2 + 1,
                                -inside_y - 1, -inside_x, inside_x);
        // And no pixel of either on the yard's floor, where the wisps and lanterns are.
        int32_t floor_left = size.w / 2 - inside_x * zoom, floor_top = size.h / 2 - inside_y * zoom;
        for (int32_t y = floor_top; drawn && y < floor_top + 2 * inside_y * zoom; y++)
            for (int32_t x = floor_left; drawn && x < floor_left + 2 * inside_x * zoom; x++)
                if (pixel_is(data, size, x, y, goal_color) || pixel_is(data, size, x, y, controls_color))
                    drawn = probe_fail(__FILE__, __LINE__, "the help's colour at (%d, %d) on the floor at zoom %d",
                                       (int)x, (int)y, zoom);
        cog_gfx_readback_close(probe.readback);
        probe = (typeof(probe)){};
        if (!drawn) return;
    }
}

TEST_CHILD(wickwalk_helps) {
    run_game(helps);
}

TEST(both_lines_of_help_are_drawn_in_the_walls_crisp_at_each_zoom_and_never_on_the_yards_floor) {
    struct test_child child;
    SPAWN(wickwalk_helps, &child);
    check_child(&child);
}

// ---- the next level, loaded while the music plays

static void loads_next(void) {
    CHECK(settle());
    CHECK_EQ_INT(0, game.level_index);
    // The progress event's last word read as loading, so that only an event telling the load's end gives false.
    level_load(1);
    game.resources_loading = true;
    // The mix holds the music at every step, until the next level is laid out and the progress event has said loading
    // is done.
    while (game.level_index != 1 || game.resources_loading) {
        CHECK(!silent_step());
        CHECK(cog_test_step());
    }
    CHECK(!silent_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_get_resource_state(level_ids[1]));
    CHECK_EQ_STR("The Mossy Court", game.level.name);
}

TEST_CHILD(wickwalk_loads_next) {
    run_game(loads_next);
}

TEST(the_next_level_loads_while_the_music_plays_on_and_the_progress_event_ends_with_loading_false) {
    struct test_child child;
    SPAWN(wickwalk_loads_next, &child);
    check_child(&child);
}

// ---- the level before, unloaded

// Where the tests draw a stone of their own: the first cell of the maps' last row, which no map fills.
static const cog_vec2 empty_cell = {-(MAP_COLUMNS - 1) / 2.0f * MAP_CELL, -(MAP_ROWS - 1) / 2.0f * MAP_CELL};

// Hides the wisps, so that none drifts over a pixel a test compares from step to step.
static void hide_wisps(void) {
    for (int i = 0; i < MOST_WISPS; i++) cog_node_set_visible(game.wisps[i].node, false);
}

// The target's bytes at the yard's place at, read at the next render.
static bool read_at(cog_vec2 at, uint8_t bytes[4]) {
    if (!probe_step_until_read(__FILE__, __LINE__)) return false;
    probe_point p = at_pixel(at, (cog_color){});
    memcpy(bytes, (const uint8_t *)cog_gfx_readback_get_data(probe.readback).ptr + ((size_t)p.y * width + p.x) * 4, 4);
    cog_gfx_readback_close(probe.readback);
    probe = (typeof(probe)){};
    return true;
}

static void unloads(void) {
    CHECK(settle());
    hide_wisps();
    // Level 1's materials: granite, its cubes' alone, and moss, its spheres', which level 2 shares.
    cog_material granite = game.level.materials[STONE_CUBE];
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_get_resource_state("materials/granite"));
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_get_resource_state("materials/moss"));
    // A cube of granite on an empty cell draws over the floor there.
    uint8_t floor[4], drawn[4];
    if (!read_at(empty_cell, floor)) return;
    cog_node cube = cog_node_create(game.scene, game.stage);
    cog_node_set_layers(cube, LAYER_STONES);
    cog_node_set_mesh(cube, cog_mesh_get("cog:meshes/cube"));
    cog_node_set_material(cube, granite);
    cog_node_set_transform(cube, (cog_vec3){empty_cell.x, empty_cell.y, 0}, cog_quat_identity(),
                           (cog_vec3){STONE_SIZE, STONE_SIZE, STONE_SIZE});
    if (!read_at(empty_cell, drawn)) return;
    CHECK(memcmp(floor, drawn, 4) != 0);

    level_load(1);
    game.resources_loading = true;
    while (game.level_index != 1 || game.resources_loading) CHECK(cog_test_step());
    // Level 1 and granite read as ids not loaded do; moss stays, held by level 2.
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_get_resource_state(level_ids[0]));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_get_resource_state("materials/granite"));
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_get_resource_state("materials/moss"));
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_get_resource_state("materials/jade"));
    // Granite's handle draws nothing now, and logs nothing: the floor shows again where the cube is.
    hide_wisps();
    uint8_t after[4];
    if (!read_at(empty_cell, after)) return;
    CHECK_EQ_UINT(floor[0] | floor[1] << 8 | floor[2] << 16, after[0] | after[1] << 8 | after[2] << 16);
}

TEST_CHILD(wickwalk_unloads) {
    run_game(unloads);
}

TEST(an_unloaded_level_and_what_only_it_held_read_failed_and_their_handles_draw_nothing_with_no_error) {
    struct test_child child;
    SPAWN(wickwalk_unloads, &child);
    check_child(&child);
}

// ---- a level missing from the pack

static void misses(void) {
    CHECK(settle());
    level_load(1);
    // It fails, the game says so, and goes on to the level after it.
    bool told = false;
    while (game.level_index != 2) {
        CHECK(cog_test_step());
        told |= !strcmp(game.message_line, "levels/2.level failed to load");
    }
    CHECK(told);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_get_resource_state(level_ids[1]));
    CHECK_EQ_STR("The Verdigris Walk", game.level.name);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_get_resource_state(level_ids[0]));
}

TEST_CHILD(wickwalk_misses) {
    missing_path = "levels/2.level";
    run_game(misses);
}

TEST(a_level_missing_from_the_pack_fails_and_the_game_shows_it_and_goes_on_to_the_next) {
    struct test_child child;
    SPAWN(wickwalk_misses, &child);
    CHECK_EQ_INT(0, child.exit_code);
    // The one error logged: the level's file not found.
    CHECK_EQ_STR("ERROR: \"levels/2.level\": file not found\n", after_version(&child));
}

// ---- the score, whole

// The rows of the target the score lies in, at a zoom of 2, read at every step: from 2 above the art pixel its block
// hangs from to 2 below the HUD_SIZE art pixels under it.
enum { SCORE_ROWS = HUD_SIZE * 2 + 4 };

static void score_whole(void) {
    // Every step from the first, the rows the score lies in kept, until its glyphs are all rasterized and a few
    // steps after.
    size_t row_bytes = (size_t)width * 4, frame_bytes = row_bytes * SCORE_ROWS;
    int32_t first_row = height / 2 - (int32_t)score_at.y * 2 - 2;
    uint8_t *frames = nullptr;
    size_t count = 0;
    for (int after = 0; after < 10;) {
        if (!probe_step_until_read(__FILE__, __LINE__)) return;
        frames = realloc(frames, (count + 1) * frame_bytes);
        memcpy(frames + count * frame_bytes,
               (const uint8_t *)cog_gfx_readback_get_data(probe.readback).ptr + (size_t)first_row * row_bytes,
               frame_bytes);
        count++;
        cog_gfx_readback_close(probe.readback);
        probe = (typeof(probe)){};
        if (game.score_line[0] && rasterized(game.hud_font, game.score_line, &score_style) &&
            !cog_scene_shader_variants_pending())
            after++;
    }
    // In the last, a pixel of the text's colour in its first glyph and one in its last.
    cog_gfx_text_glyph glyphs[MOST_GLYPHS];
    uint32_t glyph_count = cog_gfx_font_layout_text(game.hud_font, game.score_line, &score_style, glyphs, MOST_GLYPHS);
    const cog_vec2 at = score_at;
    uint8_t text[4];
    bytes_of(hud_color, text);
    const uint8_t *last = frames + (count - 1) * frame_bytes;
    int32_t probes[2][2];
    for (int end = 0; end < 2 && glyph_count >= 2; end++) {
        cog_rect r = glyphs[end ? glyph_count - 1 : 0].rect;
        int32_t left = width / 2 + (int32_t)lroundf((at.x + r.x) * 2), right = left + (int32_t)lroundf(r.w * 2),
                top = height / 2 - (int32_t)lroundf((at.y + r.y + r.h) * 2) - first_row,
                bottom = top + (int32_t)lroundf(r.h * 2);
        bool found = false;
        for (int32_t y = top; !found && y < bottom; y++)
            for (int32_t x = left; !found && x < right; x++)
                if (y >= 0 && y < SCORE_ROWS && probe_near(last + (size_t)y * row_bytes + (size_t)x * 4, text, 2)) {
                    probes[end][0] = x, probes[end][1] = y;
                    found = true;
                }
        if (!found) glyph_count = 0;
    }
    // At every step, both are the text's colour or neither is.
    bool shown = false;
    for (size_t i = 0; i < count && glyph_count >= 2; i++) {
        const uint8_t *frame = frames + i * frame_bytes;
        bool first_drawn = probe_near(frame + (size_t)probes[0][1] * row_bytes + (size_t)probes[0][0] * 4, text, 2);
        bool last_drawn = probe_near(frame + (size_t)probes[1][1] * row_bytes + (size_t)probes[1][0] * 4, text, 2);
        if (first_drawn != last_drawn) {
            probe_fail(__FILE__, __LINE__,
                       "at step %zu of %zu, \"%s\" is half drawn: its first glyph is %s and its last %s",
                       i, count, game.score_line, first_drawn ? "drawn" : "not", last_drawn ? "drawn" : "not");
            break;
        }
        shown |= first_drawn;
    }
    CHECK(glyph_count >= 2);
    CHECK(shown);
    free(frames);
}

TEST_CHILD(wickwalk_score_whole) {
    run_game(score_whole);
}

TEST(the_score_appears_whole_its_first_and_last_glyphs_drawn_at_the_same_step) {
    struct test_child child;
    SPAWN(wickwalk_score_whole, &child);
    check_child(&child);
}

// ---- a lit cube

// The brightness of the target's bytes at pixel: their colour's channels summed.
static int brightness_at(cog_vec2 pixel) {
    const uint8_t *b = (const uint8_t *)cog_gfx_readback_get_data(probe.readback).ptr +
                       ((size_t)lroundf(pixel.y) * width + (size_t)lroundf(pixel.x)) * 4;
    return b[0] + b[1] + b[2];
}

static void lit_cube(void) {
    CHECK(settle());
    hide_wisps();
    // Of the level's cubes, the one farthest from the lamplighter, so the moon and the night alone light it.
    int farthest = -1;
    float distance = 0;
    for (int i = 0; i < game.level.stone_count; i++) {
        const stone *s = &game.level.stones[i];
        float d = cog_vec2_length(cog_vec2_sub(s->at, game.player.at));
        if (s->shape == STONE_CUBE && d > distance) farthest = i, distance = d;
    }
    CHECK(farthest >= 0);
    // Its faces the perspective camera sees, by where their middles appear: the one the moon lights most, and the
    // one it lights least.
    cog_mat4 cube = cog_node_get_world_transform(game.stones[farthest]);
    cog_mat4 moon = cog_node_get_world_transform(game.moon);
    cog_vec3 toward_moon = cog_vec3_normalize(cog_vec3_sub(cog_mat4_transform_point(moon, (cog_vec3){}),
                                                           cog_mat4_transform_point(moon, (cog_vec3){0, 0, -1})));
    cog_vec3 eye = cog_mat4_transform_point(cog_node_get_world_transform(game.stone_camera), (cog_vec3){});
    static const cog_vec3 normals[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    cog_vec2 lit = {}, far = {};
    float most = -2, least = 2;
    for (int i = 0; i < 6; i++) {
        cog_vec3 middle = cog_mat4_transform_point(cube, cog_vec3_scale(normals[i], 0.5f));
        cog_vec3 normal = cog_vec3_normalize(cog_vec3_sub(middle, cog_mat4_transform_point(cube, (cog_vec3){})));
        if (cog_vec3_dot(normal, cog_vec3_sub(eye, middle)) <= 0) continue;
        cog_vec2 pixel;
        CHECK(cog_node_get_camera_target_pixel(game.stone_camera, middle, &pixel));
        float light = cog_vec3_dot(normal, toward_moon);
        if (light > most) most = light, lit = pixel;
        if (light < least) least = light, far = pixel;
    }
    CHECK(most > 0.5f);
    CHECK(least <= 0);
    if (!probe_step_until_read(__FILE__, __LINE__)) return;
    int toward = brightness_at(lit), away = brightness_at(far);
    cog_gfx_readback_close(probe.readback);
    probe = (typeof(probe)){};
    // The face toward the moon is the brighter, and the far face is no black: the night's ambient light lights it.
    CHECK(toward > away);
    CHECK(away > 3 * 8);
}

TEST_CHILD(wickwalk_lit_cube) {
    run_game(lit_cube);
}

TEST(a_cubes_face_toward_the_moon_is_brighter_than_its_far_face_which_the_ambient_light_keeps_from_black) {
    struct test_child child;
    SPAWN(wickwalk_lit_cube, &child);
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
