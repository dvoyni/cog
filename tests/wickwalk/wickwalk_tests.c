// Wickwalk's own tests (architecture.md, Testing): the release game driven through cog/test.h, its update at its own
// rate, one step of 1/60 s each. Those that read pixels or hear the mix compose on the builtins, offscreen with no
// audio device; the rest on headless platform, gfx, network and audio, with this machine's platform info, which the touch
// controls and the Quit button follow. Each runs in a child of its own, since cog_test_run runs once a process, from
// the title, where each clicks Play but the menus' own: a held D walks the lamplighter exactly its speed times the
// steps' time; its cloak is drawn where it stands; a wisp's touch is the first sound in the mix but the music's; the
// walk shows the frame its table names at each time; the camera shows the whole yard after each resize; a click throws
// a spark that lights the lantern under the cursor; the help's two lines are drawn in the walls, crisp at every zoom,
// and nowhere on the yard's floor; the next level loads while the music plays on, and unloads the one before with what
// only it held; a level missing from the pack fails, and the game says so and goes on; the score appears whole; a
// cube's face toward the moon is the brighter; two fingers walk and throw at once on the touch controls, which sit in
// the safe area as it changes; a gamepad walks and throws, and leaving pauses; losing focus pauses; a save made as the
// app suspends reads back and a new run starts from it; a close asks whether to save, and confirming saves and quits;
// the debug key and the touch gesture lose the device, and the game comes back under its loading screen drawing as
// before; a low memory warning unloads the level loaded ahead; the title, pause and settings menus open and close by
// ui_api->test_click and by a gamepad's presses; Resume by Enter or south does nothing in the yard; and the settings'
// sliders move by a click on the track and a drag of the thumb, and a tap on a menu is a click; and an agent plays
// the first level from the title to its end by MCP's tools alone. The game's data reaches it through a file system
// the tests provide, holding its files embedded, and its saves go to a home of the tests' own, so they read and write
// no folder of anyone's; on the web, to the page's IndexedDB database, which each child starting anew deletes, and on
// Android to the program's own folder, from which each child starting anew removes the save.

// setenv, unsetenv and mkdtemp, for the saves' home, which glibc declares only when asked.
#define _DEFAULT_SOURCE

#include "scene/builtin/scene.h"
#include "cog.h"
#include "game.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if !defined(__wasm__)
#include "mcp/builtin/calls.h"
#endif

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#undef near
#undef far
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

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
    scene_api->render_forward(game.scene, target);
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
static const unsigned char web_music_opus[] = {
#embed "../../examples/wickwalk/data/music/night-rounds.@web.ogg"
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
    fs_api->complete_read(request, file.size ? COG_FS_OK : COG_FS_NOT_FOUND, file);
}

static void data_stat(void *, cog_fs_request request, const char *path) {
    cog_bytes file = data_file(path);
    fs_api->complete_stat(request, file.size ? COG_FS_OK : COG_FS_NOT_FOUND, (cog_fs_entry){.size = file.size});
}

static void data_list(void *, cog_fs_request request, const char *) {
    fs_api->complete_list(request, COG_FS_NOT_FOUND, nullptr, 0);
}

static const cog_fs_reader data_reader = {data_read, data_stat, data_list, nullptr, nullptr};

// ---- the saves' home

#if defined(__wasm__)
// On the web the saves go to the IndexedDB database named after the app, which every child of the program's page
// shares: a child starting anew deletes it, which IndexedDB finishes before the game opens it, and one starting from
// the save the child before it made keeps it.
static void use_saves(bool from_last_save) {
    if (!from_last_save) test_web_run_script("indexedDB.deleteDatabase(\"" APP_NAME "\"); return 0;");
}
#else
enum { PATH_SIZE = 600 };

// The save's file under home, then the folders above it up to home, deepest first: their count.
static int save_paths(const char *home, char paths[4][PATH_SIZE]) {
#if defined(__APPLE__)
    snprintf(paths[1], PATH_SIZE, "%s/Library/Application Support/" APP_NAME, home);
    snprintf(paths[2], PATH_SIZE, "%s/Library/Application Support", home);
    snprintf(paths[3], PATH_SIZE, "%s/Library", home);
#else
    snprintf(paths[1], PATH_SIZE, "%s/" APP_NAME, home);
#endif
    snprintf(paths[0], PATH_SIZE, "%s/progress.txt", paths[1]);
#if defined(__APPLE__)
    return 4;
#else
    return 2;
#endif
}

// The home the saves' folder is in.
static char saves_home[PATH_SIZE];

#if defined(__ANDROID__)
// A plain executable on Android saves into its own folder (architecture.md, Files), which no variable points
// elsewhere: every child, the same program, shares it, so a child starting anew removes the save the one before left,
// and the runner removes the folder with the program.
static void use_saves(bool from_last_save) {
    ssize_t length = readlink("/proc/self/exe", saves_home, sizeof saves_home - 1);
    if (length <= 0) {
        fprintf(stderr, "the program's own folder could not be read\n");
        exit(1);
    }
    saves_home[length] = '\0';
    *strrchr(saves_home, '/') = '\0';
    if (from_last_save) return;
    char paths[4][PATH_SIZE];
    save_paths(saves_home, paths);
    remove(paths[0]);
    rmdir(paths[1]);
}
#else
// The user data folder the game's saves go to is pointed into a home of the tests' own: LOCALAPPDATA at it on
// Windows, XDG_DATA_HOME on Linux and HOME on macOS. A test whose children share one names it in SAVES_HOME; any other
// child makes its own, removed as it exits.
#define SAVES_HOME "WICKWALK_TESTS_SAVES_HOME"

static void set_variable(const char *name, const char *value) {
#if defined(_WIN32)
    SetEnvironmentVariableA(name, value);
#else
    if (value) setenv(name, value, 1);
    else unsetenv(name);
#endif
}

// Makes a new, empty home folder for the saves into home: false if it cannot.
static bool make_home(char home[PATH_SIZE]) {
#if defined(_WIN32)
    char temp[MAX_PATH + 1];
    DWORD length = GetTempPathA(sizeof temp, temp);
    if (length == 0 || length > MAX_PATH) return false;
    for (unsigned n = 0; n < 1000; n++) {
        snprintf(home, PATH_SIZE, "%swickwalk-tests-%lu-%u", temp, (unsigned long)GetCurrentProcessId(), n);
        if (CreateDirectoryA(home, nullptr)) return true;
    }
    return false;
#else
    const char *temp = getenv("TMPDIR");
    snprintf(home, PATH_SIZE, "%s/wickwalk-tests-XXXXXX", temp && *temp ? temp : "/tmp");
    return mkdtemp(home) != nullptr;
#endif
}

// Removes the save from home, and the folders it made, and home, if nothing else is in them.
static void remove_home(const char *home) {
    char paths[4][PATH_SIZE];
    int count = save_paths(home, paths);
    remove(paths[0]);
    for (int i = 1; i <= count; i++) {
        const char *folder = i < count ? paths[i] : home;
#if defined(_WIN32)
        RemoveDirectoryA(folder);
#else
        rmdir(folder);
#endif
    }
}

static void remove_saves_home(void) {
    remove_home(saves_home);
}

// Points the user data folder at the home SAVES_HOME names, or at a new one of this child's own.
static void use_saves_home(void) {
    const char *shared = getenv(SAVES_HOME);
    if (shared) {
        snprintf(saves_home, sizeof saves_home, "%s", shared);
    } else {
        if (!make_home(saves_home)) {
            fprintf(stderr, "no home for the saves could be made\n");
            exit(1);
        }
        atexit(remove_saves_home);
    }
#if defined(_WIN32)
    set_variable("LOCALAPPDATA", saves_home);
#elif defined(__APPLE__)
    set_variable("HOME", saves_home);
#else
    set_variable("XDG_DATA_HOME", saves_home);
#endif
}

// Natively a child starting from the last save finds it in the home SAVES_HOME names.
static void use_saves(bool) {
    use_saves_home();
}
#endif
#endif

// Starts the game as its main() does, its data mounted in its pack's place and its saves in the tests' home, and runs
// checks offscreen in place of cog_run, with no audio device; from_last_save, from the save the child before made.
static void run_game_saved(void (*checks)(void), bool from_last_save) {
    checks_run = checks;
    use_saves(from_last_save);
    game_start(fs_api->create(&data_reader, nullptr));
    platform_api->on_render(render, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true, .size = {width, height}}, body,
                                 nullptr));
}

static void run_game(void (*checks)(void)) {
    run_game_saved(checks, false);
}

// The glyphs of a line of help, laid out as its node lays it out, from the node's place: their count.
enum { MOST_GLYPHS = 96 };
static uint32_t help_glyphs(const char *text, cog_gfx_text_glyph glyphs[MOST_GLYPHS]) {
    return gfx_api->font_layout_text(game.font, text, &help_style, glyphs, MOST_GLYPHS);
}

// Whether every glyph of text, in font at style, is rasterized: false while the font is not ready.
static bool rasterized(cog_gfx_font font, const char *text, const cog_gfx_text_style *style) {
    cog_gfx_text_glyph glyphs[MOST_GLYPHS];
    uint32_t count = gfx_api->font_layout_text(font, text, style, glyphs, MOST_GLYPHS);
    for (uint32_t i = 0; i < count; i++)
        if (glyphs[i].sprite.id && gfx_api->sprite_get_state(glyphs[i].sprite) != COG_RESOURCE_READY) return false;
    return count > 0 || !text[0];
}

// Steps under the title, which the game starts on, until every sprite, the walk, both fonts and the music are ready,
// and the first level is laid out with its materials and the music plays. False if the game quit first.
static bool load_under_title(void) {
    static const char *const ids[] = {WALK_SHEET,  "art/wall",  "art/floor", "art/life",   "art/lantern",
                                      "art/lantern-lit", "art/wisp", "art/spark", "art/stick", "art/knob",
                                      "art/button", HELP_FONT, MUSIC};
    for (size_t i = 0; i < sizeof ids / sizeof ids[0]; i++)
        while (core_api->get_resource_state(ids[i]) == COG_RESOURCE_PENDING)
            if (!platform_api->test_step()) return false;
    while (game.level_index < 0 || game.loading_index >= 0 || game.resources_loading || !game.music_voice.id)
        if (!platform_api->test_step()) return false;
    return true;
}

// Loads under the title, clicks Play, which plays from that step, and steps until the glyphs of the text shown and the
// effects are ready, then while the variants of the shaders a render asked for compile, so the next render draws the
// yard whole. False if the game quit first, or Play played nothing.
static bool settle(void) {
    if (!load_under_title()) return false;
    if (game.menu == MENU_TITLE &&
        (!ui_api->test_click(game.ui, game.menus.play) || !platform_api->test_step() || game.menu != MENU_NONE))
        return false;
    while (!rasterized(game.font, goal_text, &help_style) || !rasterized(game.font, game.controls_line, &help_style) ||
           !rasterized(game.hud_font, game.level.name, &score_style) ||
           !rasterized(game.hud_font, game.score_line, &score_style) ||
           !rasterized(game.hud_font, game.message_line, &score_style))
        if (!platform_api->test_step()) return false;
    const cog_sound sounds[] = {game.sounds.hit, game.sounds.light, game.sounds.clear, game.sounds.crackle};
    for (size_t i = 0; i < sizeof sounds / sizeof sounds[0]; i++)
        while (audio_api->sound_get_state(sounds[i]) == COG_RESOURCE_PENDING)
            if (!platform_api->test_step()) return false;
    if (!platform_api->test_step()) return false;
    while (scene_shader_variants_pending())
        if (!platform_api->test_step()) return false;
    return true;
}

// ---- the world

static cog_vec2 player_at(void) {
    return thing_of(game.player)->at;
}

// The first entity query hands out, {0} for none: the game's own queries, walked as it walks them.
static cog_entity first_of(cog_query query) {
    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(query, &count);
    return count ? chunk_entities(&chunks[0])[0] : (cog_entity){};
}

// Destroys the wisps at once, so that none drifts over a pixel a test compares from step to step.
static void destroy_wisps(void) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(game.world);
    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(game.queries.wisps, &count);
    for (uint32_t i = 0; i < count; i++)
        ecs_api->command_buffer_destroy_entities(buffer, chunk_entities(&chunks[i]), chunks[i].count);
    ecs_api->world_submit(game.world, buffer);
    ecs_api->world_drain_buffers(game.world);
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
    cog_vec2 from = player_at();
    platform_api->test_key_down(COG_KEY_D);
    for (int steps = 1; steps <= 40; steps++) {
        CHECK(platform_api->test_step());
        CHECK_EQ_FLOAT(from.x + WALK_SPEED * (float)steps / RATE, player_at().x, 0);
        CHECK_EQ_FLOAT(from.y, player_at().y, 0);
    }
    // Let go, it stops where it is.
    cog_vec2 stopped = player_at();
    platform_api->test_key_up(COG_KEY_D);
    CHECK(platform_api->test_step());
    CHECK_EQ_FLOAT(stopped.x, player_at().x, 0);
}

TEST_CHILD(wickwalk_holds_d) {
    test_register_headless();
    test_get_apis();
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
    PROBE(at_pixel(player_at(), cloak_color));
    // Walked left, mirrored, and right again, its cloak is where it now stands.
    platform_api->test_key_down(COG_KEY_LEFT);
    for (int i = 0; i < 25; i++) CHECK(platform_api->test_step());
    platform_api->test_key_up(COG_KEY_LEFT);
    PROBE(at_pixel(player_at(), cloak_color));
    platform_api->test_key_down(COG_KEY_RIGHT);
    for (int i = 0; i < 50; i++) CHECK(platform_api->test_step());
    platform_api->test_key_up(COG_KEY_RIGHT);
    PROBE(at_pixel(player_at(), cloak_color));
}

TEST_CHILD(wickwalk_drawn) {
    test_register_builtins();
    test_get_apis();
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
    if (audio_api->test_render(mix, STEP_FRAMES) != STEP_FRAMES) return false;
    for (uint32_t i = 0; i < STEP_FRAMES * 2; i++)
        if (mix[i] != 0) return false;
    return true;
}

// Holds key while want, and lets it go otherwise, injecting only changes.
static void hold(cog_key key, bool want) {
    if (want == platform_api->is_key_down(key)) return;
    if (want) platform_api->test_key_down(key);
    else platform_api->test_key_up(key);
}

static void touched(void) {
    // The music's bus paused, so the mix holds the effects alone.
    audio_api->bus_set_paused(game.music_bus, true);
    CHECK(settle());
    CHECK_EQ_INT(LIVES, game.lives);
    cog_entity wisp = first_of(game.queries.wisps);
    // The lamplighter walks to the first wisp, the mix silent at every step until it touches it.
    for (int steps = 0; game.lives == LIVES; steps++) {
        CHECK(steps < 10 * RATE);
        cog_vec2 to = cog_vec2_sub(thing_of(wisp)->at, player_at());
        hold(COG_KEY_D, to.x > 1);
        hold(COG_KEY_A, to.x < -1);
        hold(COG_KEY_W, to.y > 1);
        hold(COG_KEY_S, to.y < -1);
        CHECK(silent_step());
        CHECK(platform_api->test_step());
    }
    CHECK_EQ_INT(LIVES - 1, game.lives);
    CHECK(!silent_step());
}

TEST_CHILD(wickwalk_touched) {
    test_register_builtins();
    test_get_apis();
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
        CHECK_EQ_UINT(frame_in_table(time), scene_api->animation_get_flipbook_frame(game.walk, time));
    }
    // Each frame's first and last moment.
    double start = 0;
    for (uint32_t i = 0; i < WALK_FRAMES; i++) {
        CHECK_EQ_UINT(i, scene_api->animation_get_flipbook_frame(game.walk, (float)start));
        start += walk_durations[i];
        if (i + 1 < WALK_FRAMES)
            CHECK_EQ_UINT(i, scene_api->animation_get_flipbook_frame(game.walk, nextafterf((float)start, 0)));
    }
    // Walking, the lamplighter plays its walk round and round: each step shows the frame the table names for its time,
    // and every frame comes.
    bool seen[WALK_FRAMES] = {};
    platform_api->test_key_down(COG_KEY_D);
    for (int steps = 0; steps < RATE; steps++) {
        CHECK(platform_api->test_step());
        float time = scene_api->animation_get_time(game.scene, game.player);
        uint32_t frame = scene_api->animation_get_flipbook_frame(game.walk, time);
        CHECK_EQ_UINT(frame_in_table(time), frame);
        seen[frame] = true;
    }
    for (uint32_t i = 0; i < WALK_FRAMES; i++) CHECK(seen[i]);
}

TEST_CHILD(wickwalk_walk_frames) {
    test_register_headless();
    test_get_apis();
    run_game(walk_frames);
}

TEST(the_walk_shows_the_frame_its_frame_table_names_at_each_time_and_plays_every_frame_while_walking) {
    struct test_child child;
    SPAWN(wickwalk_walk_frames, &child);
    check_child(&child);
}

// ---- the whole yard after a resize

// On a phone the game shows its touch controls from the start, in the window's lower corners, over the yard's corners
// and the bottom wall's help, which the checks below read: they hide them, as the game keeps them hidden elsewhere
// until a touch.
static void hide_touch_controls(void) {
    controls_show_touch(false);
}

static void resizes(void) {
    CHECK(settle());
    hide_touch_controls();
    static const cog_size sizes[] = {{1000, 600}, {700, 400}, {YARD_WIDTH, YARD_HEIGHT}, {400, 1000}, {1280, 720}};
    for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        cog_size size = sizes[i];
        platform_api->test_window_resize(size);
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
    test_register_builtins();
    test_get_apis();
    run_game(resizes);
}

TEST(after_each_resize_the_camera_shows_the_whole_yard_at_the_largest_whole_zoom_that_fits) {
    struct test_child child;
    SPAWN(wickwalk_resizes, &child);
    check_child(&child);
}

// ---- a spark thrown at the cursor

// Throws a spark at the first lantern, which lights.
static void light_first_lantern(void) {
    cog_entity aimed = first_of(game.queries.lanterns);
    probe_point aim = at_pixel(thing_of(aimed)->at, (cog_color){});
    platform_api->test_mouse_move((cog_vec2){(float)aim.x, (float)aim.y});
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
    CHECK(platform_api->test_step());
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
    CHECK(game.spark_left > 0);
    // It flies until it reaches the lantern, which lights, and ends there.
    for (int steps = 0; game.spark_left; steps++) {
        CHECK(steps < 2 * RATE);
        CHECK(platform_api->test_step());
    }
    CHECK(((const lantern *)ecs_api->entity_read(game.world, aimed, game.components.lantern))->lit);
    CHECK_EQ_INT(1, game.lit_count);
}

static void throws(void) {
    CHECK(settle());
    light_first_lantern();
}

TEST_CHILD(wickwalk_throws) {
    test_register_headless();
    test_get_apis();
    run_game(throws);
}

TEST(a_click_throws_a_spark_at_the_cursor_which_lights_the_lantern_there) {
    struct test_child child;
    SPAWN(wickwalk_throws, &child);
    check_child(&child);
}

static void draws_lit_lantern(void) {
    CHECK(settle());
    cog_vec2 at = thing_of(first_of(game.queries.lanterns))->at;
    light_first_lantern();
    // Its glass glows: the art pixel 3 across and 3 down from the 8 by 14 lantern's top left.
    PROBE(at_pixel(cog_vec2_add(at, (cog_vec2){-1, 3}), (cog_color){255, 230, 140, 255}));
}

TEST_CHILD(wickwalk_draws_lit_lantern) {
    test_register_builtins();
    test_get_apis();
    run_game(draws_lit_lantern);
}

TEST(the_glass_of_a_lantern_a_spark_lit_glows) {
    struct test_child child;
    SPAWN(wickwalk_draws_lit_lantern, &child);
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
    hide_touch_controls();
    constexpr int inside_x = YARD_WIDTH / 2 - WALL, inside_y = YARD_HEIGHT / 2 - WALL;
    // The lives' flames end before this art pixel; the goal keeps one clear of them.
    constexpr int lives_end = -inside_x + 8 * LIVES - 1;
    static const cog_size sizes[] = {{width, height}, {1280, 720}, {YARD_WIDTH, YARD_HEIGHT}, {1000, 600}};
    for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        cog_size size = sizes[i];
        if (i > 0) platform_api->test_window_resize(size);
        int zoom = size.w / YARD_WIDTH < size.h / YARD_HEIGHT ? size.w / YARD_WIDTH : size.h / YARD_HEIGHT;
        if (!probe_step_until_read(__FILE__, __LINE__)) return;
        CHECK_EQ_INT(zoom, game.zoom);
        cog_bytes data = gfx_api->readback_get_data(probe.readback);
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
        gfx_api->readback_close(probe.readback);
        probe = (typeof(probe)){};
        if (!drawn) return;
    }
}

TEST_CHILD(wickwalk_helps) {
    test_register_builtins();
    test_get_apis();
    run_game(helps);
}

TEST(both_lines_of_help_are_drawn_in_the_walls_crisp_at_each_zoom_and_never_on_the_yards_floor) {
    struct test_child child;
    SPAWN(wickwalk_helps, &child);
    check_child(&child);
}

// ---- the next level, loaded while the music plays

// Asks for the level after the first, the progress event's last word read as loading, so that only an event telling
// the load's end gives false.
static void start_second_level_load(void) {
    level_load(1);
    game.resources_loading = true;
}

// Whether the second level is yet to be laid out, or the progress event to say loading is done.
static bool is_second_level_loading(void) {
    return game.level_index != 1 || game.resources_loading;
}

static void load_second_level(void) {
    start_second_level_load();
    while (is_second_level_loading()) CHECK(platform_api->test_step());
}

static void loads_next(void) {
    CHECK(settle());
    CHECK_EQ_INT(0, game.level_index);
    load_second_level();
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(level_ids[1]));
    CHECK_EQ_STR("The Mossy Court", game.level.name);
}

TEST_CHILD(wickwalk_loads_next) {
    test_register_headless();
    test_get_apis();
    run_game(loads_next);
}

TEST(the_next_level_loads_and_the_progress_event_ends_with_loading_false) {
    struct test_child child;
    SPAWN(wickwalk_loads_next, &child);
    check_child(&child);
}

static void plays_music_while_loading(void) {
    CHECK(settle());
    start_second_level_load();
    // The mix holds the music at every step.
    while (is_second_level_loading()) {
        CHECK(!silent_step());
        CHECK(platform_api->test_step());
    }
    CHECK(!silent_step());
}

TEST_CHILD(wickwalk_plays_music_while_loading) {
    test_register_builtins();
    test_get_apis();
    run_game(plays_music_while_loading);
}

TEST(the_music_plays_on_in_the_mix_while_the_next_level_loads) {
    struct test_child child;
    SPAWN(wickwalk_plays_music_while_loading, &child);
    check_child(&child);
}

// ---- the web's version of the music

// The music's length, music.py's LENGTH: its loop has no click only at exactly this many frames.
constexpr uint32_t MUSIC_FRAMES = 1280000;

// Reads every frame of file, streamed as the game plays it, into samples, interleaved.
static void read_music(cog_bytes file, float *samples) {
    cog_sound_stream stream = {};
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(file, &stream));
    CHECK_EQ_INT(48000, stream.sample_rate);
    CHECK_EQ_INT(2, stream.channels);
    CHECK_EQ_INT(MUSIC_FRAMES, stream.frame_count);
    uint32_t read = 0;
    for (uint32_t got = 1; got && read < MUSIC_FRAMES; read += got) {
        got = 0;
        CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_read_stream(&stream, samples + read * 2, MUSIC_FRAMES - read, &got));
    }
    CHECK_EQ_INT(MUSIC_FRAMES, read);
    cog_decoder_close_stream(&stream);
}

// The mean square of frames of a from start, less b's where b is not NULL.
static double mean_square(const float *a, const float *b, uint32_t start, uint32_t frames) {
    double sum = 0;
    for (uint32_t i = start * 2; i < (start + frames) * 2; i++) {
        const double difference = a[i] - (b ? b[i] : 0);
        sum += difference * difference;
    }
    return sum / (frames * 2);
}

static void web_music_matches(void) {
    static float original[MUSIC_FRAMES * 2], web[MUSIC_FRAMES * 2];
    read_music(COG_BYTES(music_ogg), original);
    read_music(COG_BYTES(web_music_opus), web);
    // Two lossy encodings of the same samples: they differ by far less than the music, as a whole and in the 10 ms at
    // each end, which the loop joins. One shifted by a millisecond, or faded in, differs by as much as the music.
    const double music = mean_square(original, nullptr, 0, MUSIC_FRAMES);
    CHECK(music > 0);
    CHECK(mean_square(web, original, 0, MUSIC_FRAMES) < music / 10);
    CHECK(mean_square(web, original, 0, 480) < music / 10);
    CHECK(mean_square(web, original, MUSIC_FRAMES - 480, 480) < music / 10);
}

TEST_CHILD(wickwalk_web_music_matches) {
    test_register_headless();
    test_get_apis();
    run_game(web_music_matches);
}

TEST(the_webs_opus_music_is_the_originals_frame_for_frame_as_long_so_it_loops_with_no_click) {
    struct test_child child;
    SPAWN(wickwalk_web_music_matches, &child);
    check_child(&child);
}

// ---- the level before, unloaded

static void unloads(void) {
    CHECK(settle());
    // Level 1's materials: granite, its cubes' alone, and moss, its spheres', which level 2 shares.
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("materials/granite"));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("materials/moss"));
    load_second_level();
    // Level 1 and granite read as ids not loaded do; moss stays, held by level 2.
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state(level_ids[0]));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("materials/granite"));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("materials/moss"));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("materials/jade"));
}

TEST_CHILD(wickwalk_unloads) {
    test_register_headless();
    test_get_apis();
    run_game(unloads);
}

TEST(an_unloaded_level_and_what_only_it_held_read_failed) {
    struct test_child child;
    SPAWN(wickwalk_unloads, &child);
    check_child(&child);
}

// Where the tests draw a stone of their own: the first cell of the maps' last row, which no map fills.
static const cog_vec2 empty_cell = {-(MAP_COLUMNS - 1) / 2.0f * MAP_CELL, -(MAP_ROWS - 1) / 2.0f * MAP_CELL};

// The target's bytes at the yard's place at, read at the next render.
static bool read_at(cog_vec2 at, uint8_t bytes[4]) {
    if (!probe_step_until_read(__FILE__, __LINE__)) return false;
    probe_point p = at_pixel(at, (cog_color){});
    memcpy(bytes, (const uint8_t *)gfx_api->readback_get_data(probe.readback).ptr + ((size_t)p.y * width + p.x) * 4, 4);
    gfx_api->readback_close(probe.readback);
    probe = (typeof(probe)){};
    return true;
}

static void draws_nothing_unloaded(void) {
    CHECK(settle());
    destroy_wisps();
    cog_material granite = game.level.materials[STONE_CUBE];
    // A cube of granite on an empty cell draws over the floor there.
    uint8_t floor[4], drawn[4];
    if (!read_at(empty_cell, floor)) return;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(game.world);
    cog_transform transform = {{empty_cell.x, empty_cell.y, 0}, cog_quat_identity(),
                               {STONE_SIZE, STONE_SIZE, STONE_SIZE}};
    cog_mesh mesh = scene_api->mesh_get("cog:meshes/cube");
    ecs_api->command_buffer_create_entities(buffer, 1,
                                            (const cog_component[]){scene_api->transform_component(), scene_api->node_component(),
                                                               scene_api->visibility_component(), scene_api->mesh_component(),
                                                               scene_api->material_component()},
                                       (const void *const[]){&transform, &(cog_node){.parent = game.stage},
                                                             &(cog_visibility){true, LAYER_STONES}, &mesh, &granite},
                                       5, nullptr);
    ecs_api->world_submit(game.world, buffer);
    ecs_api->world_drain_buffers(game.world);
    if (!read_at(empty_cell, drawn)) return;
    CHECK(memcmp(floor, drawn, 4) != 0);

    load_second_level();
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("materials/granite"));
    // Granite's handle draws nothing now, and logs nothing: the floor shows again where the cube is.
    destroy_wisps();
    uint8_t after[4];
    if (!read_at(empty_cell, after)) return;
    CHECK_EQ_UINT(floor[0] | floor[1] << 8 | floor[2] << 16, after[0] | after[1] << 8 | after[2] << 16);
}

TEST_CHILD(wickwalk_draws_nothing_unloaded) {
    test_register_builtins();
    test_get_apis();
    run_game(draws_nothing_unloaded);
}

TEST(an_unloaded_materials_handle_draws_nothing_with_no_error) {
    struct test_child child;
    SPAWN(wickwalk_draws_nothing_unloaded, &child);
    check_child(&child);
}

// ---- a level missing from the pack

static void misses(void) {
    CHECK(settle());
    level_load(1);
    // It fails, the game says so, and goes on to the level after it.
    bool told = false;
    while (game.level_index != 2) {
        CHECK(platform_api->test_step());
        told |= !strcmp(game.message_line, "levels/2.level failed to load");
    }
    CHECK(told);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state(level_ids[1]));
    CHECK_EQ_STR("The Verdigris Walk", game.level.name);
    // The level after it, round again, is the first, loaded ahead.
    CHECK_EQ_INT(0, game.preloaded_index);
}

TEST_CHILD(wickwalk_misses) {
    test_register_headless();
    test_get_apis();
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
    // The title away from the start, so that it dims nothing.
    menus_show(MENU_NONE);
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
               (const uint8_t *)gfx_api->readback_get_data(probe.readback).ptr + (size_t)first_row * row_bytes,
               frame_bytes);
        count++;
        gfx_api->readback_close(probe.readback);
        probe = (typeof(probe)){};
        if (game.score_line[0] && rasterized(game.hud_font, game.score_line, &score_style) &&
            !scene_shader_variants_pending())
            after++;
    }
    // In the last, a pixel of the text's colour in its first glyph and one in its last.
    cog_gfx_text_glyph glyphs[MOST_GLYPHS];
    uint32_t glyph_count = gfx_api->font_layout_text(game.hud_font, game.score_line, &score_style, glyphs, MOST_GLYPHS);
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
    test_register_builtins();
    test_get_apis();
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
    const uint8_t *b = (const uint8_t *)gfx_api->readback_get_data(probe.readback).ptr +
                       ((size_t)lroundf(pixel.y) * width + (size_t)lroundf(pixel.x)) * 4;
    return b[0] + b[1] + b[2];
}

static void lit_cube(void) {
    CHECK(settle());
    destroy_wisps();
    // Of the level's cubes, the one farthest from the lamplighter, so the moon and the night alone light it.
    cog_entity farthest = {};
    float distance = 0;
    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(game.queries.stones, &count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_entity *entities = chunk_entities(&chunks[i]);
        const stone *stones = cog_chunk_column(&chunks[i], 0);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            float d = cog_vec2_length(cog_vec2_sub(stones[row].at, player_at()));
            if (stones[row].shape == STONE_CUBE && d > distance) farthest = entities[row], distance = d;
        }
    }
    CHECK(farthest.index != 0);
    // Its faces the perspective camera sees, by where their middles appear: the one the moon lights most, and the
    // one it lights least.
    cog_mat4 cube = scene_api->entity_world_transform(game.world, farthest);
    cog_mat4 moon = scene_api->entity_world_transform(game.world, game.moon);
    cog_vec3 toward_moon = cog_vec3_normalize(cog_vec3_sub(cog_mat4_transform_point(moon, (cog_vec3){}),
                                                           cog_mat4_transform_point(moon, (cog_vec3){0, 0, -1})));
    cog_vec3 eye = cog_mat4_transform_point(scene_api->entity_world_transform(game.world, game.stone_camera), (cog_vec3){});
    static const cog_vec3 normals[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    cog_vec2 lit = {}, far = {};
    float most = -2, least = 2;
    for (int i = 0; i < 6; i++) {
        cog_vec3 middle = cog_mat4_transform_point(cube, cog_vec3_scale(normals[i], 0.5f));
        cog_vec3 normal = cog_vec3_normalize(cog_vec3_sub(middle, cog_mat4_transform_point(cube, (cog_vec3){})));
        if (cog_vec3_dot(normal, cog_vec3_sub(eye, middle)) <= 0) continue;
        cog_vec2 pixel;
        CHECK(scene_api->camera_get_target_pixel(game.scene, game.stone_camera, middle, &pixel));
        float light = cog_vec3_dot(normal, toward_moon);
        if (light > most) most = light, lit = pixel;
        if (light < least) least = light, far = pixel;
    }
    CHECK(most > 0.5f);
    CHECK(least <= 0);
    if (!probe_step_until_read(__FILE__, __LINE__)) return;
    int toward = brightness_at(lit), away = brightness_at(far);
    gfx_api->readback_close(probe.readback);
    probe = (typeof(probe)){};
    // The face toward the moon is the brighter, and the far face is no black: the night's ambient light lights it.
    CHECK(toward > away);
    CHECK(away > 3 * 8);
}

TEST_CHILD(wickwalk_lit_cube) {
    test_register_builtins();
    test_get_apis();
    run_game(lit_cube);
}

TEST(a_cubes_face_toward_the_moon_is_brighter_than_its_far_face_which_the_ambient_light_keeps_from_black) {
    struct test_child child;
    SPAWN(wickwalk_lit_cube, &child);
    check_child(&child);
}

// ---- closing

// What the save holds, saved as the game quits from its first yard.
static const char save_written_on_quitting[] = "wickwalk 1\nlevel 0\nyard 1\nscore 0\n";

static void closes(void) {
    CHECK(settle());
    // Closing asks whether to save, holding the yard still, and Esc plays on.
    platform_api->test_window_close();
    CHECK(platform_api->test_step());
    CHECK(game.closing);
    CHECK_EQ_STR("Save before quitting?\nY: save  N: don't  Esc: play on", game.message_line);
    cog_vec2 from = player_at();
    platform_api->test_key_down(COG_KEY_D);
    CHECK(platform_api->test_step());
    CHECK_EQ_FLOAT(from.x, player_at().x, 0);
    platform_api->test_key_up(COG_KEY_D);
    platform_api->test_key_down(COG_KEY_ESCAPE);
    CHECK(platform_api->test_step());
    platform_api->test_key_up(COG_KEY_ESCAPE);
    CHECK(!game.closing);
    CHECK_EQ_INT(MENU_NONE, game.menu);
    // Closed again, Y saves and quits: the step quitting returns false once the save is written.
    platform_api->test_window_close();
    CHECK(platform_api->test_step());
    CHECK(game.closing);
    platform_api->test_key_down(COG_KEY_Y);
    CHECK(!platform_api->test_step());
#if !defined(__wasm__)
    char paths[4][PATH_SIZE];
    save_paths(saves_home, paths);
    FILE *save = fopen(paths[0], "rb");
    CHECK(save != nullptr);
    char text[64] = "";
    size_t read = fread(text, 1, sizeof text - 1, save);
    fclose(save);
    CHECK_EQ_STR(save_written_on_quitting, text);
    CHECK(read > 0);
#endif
}

TEST_CHILD(wickwalk_closes) {
    test_register_headless();
    test_get_apis();
    run_game(closes);
}

#if defined(__wasm__)
// On the web the save is in IndexedDB, which the engine reads alone, so a child of its own prints it.
static void printing_the_save(void) {
    cog_file save = fs_api->read(SAVE_PATH);
    while (fs_api->poll(save) == COG_FILE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_FILE_READY, fs_api->poll(save));
    cog_bytes data = fs_api->get_data(save);
    printf("%.*s", (int)data.size, (const char *)data.ptr);
    fs_api->close(save);
}

TEST_CHILD(wickwalk_prints_the_save) {
    test_register_headless();
    test_get_apis();
    checks_run = printing_the_save;
    fs_api->mount_read_write(fs_api->rw_create_disk(APP_NAME, ""), "saves", 0);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true, .size = {16, 16}}, body,
                                 nullptr));
}
#endif

TEST(closing_the_window_asks_whether_to_save_and_confirming_saves_and_quits_the_game) {
    SKIP_QUITTING_ON_IOS();
    struct test_child child;
    SPAWN(wickwalk_closes, &child);
    check_child(&child);
#if defined(__wasm__)
    SPAWN(wickwalk_prints_the_save, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR(save_written_on_quitting, after_version(&child));
#endif
}

// ---- two fingers on the touch controls

static void two_fingers(void) {
    CHECK(settle());
    const touch_controls *on_screen = &game.touch;
    cog_vec2 from = player_at();
    // In one step, one finger takes the stick and drags it right while another presses the button.
    platform_api->test_touch_down(1, on_screen->stick_at);
    platform_api->test_touch_move(1, (cog_vec2){on_screen->stick_at.x + on_screen->radius, on_screen->stick_at.y});
    platform_api->test_touch_down(2, on_screen->button_at);
    CHECK(platform_api->test_step());
    CHECK(game.touch.shown);
    CHECK_EQ_FLOAT(from.x + WALK_SPEED / RATE, player_at().x, 0);
    CHECK_EQ_FLOAT(from.y, player_at().y, 0);
    // The spark flies the way the lamplighter walks.
    CHECK(game.spark_left > 0);
    CHECK(thing_of(game.spark)->velocity.x > 0);
    CHECK_EQ_FLOAT(0, thing_of(game.spark)->velocity.y, 0);
    // Held, the stick walks on, and the button throws no second spark; dragged up, the stick walks up.
    for (int steps = 2; steps <= 10; steps++) {
        CHECK(platform_api->test_step());
        CHECK_EQ_FLOAT(from.x + WALK_SPEED * (float)steps / RATE, player_at().x, 0);
    }
    platform_api->test_touch_move(1, (cog_vec2){on_screen->stick_at.x, on_screen->stick_at.y - on_screen->radius});
    CHECK(platform_api->test_step());
    CHECK_EQ_FLOAT(from.y + WALK_SPEED / RATE, player_at().y, 0);
    // Lifted, it stops.
    platform_api->test_touch_up(1);
    platform_api->test_touch_up(2);
    CHECK(platform_api->test_step());
    cog_vec2 stopped = player_at();
    CHECK(platform_api->test_step());
    CHECK_EQ_FLOAT(stopped.x, player_at().x, 0);
    CHECK_EQ_FLOAT(stopped.y, player_at().y, 0);
}

TEST_CHILD(wickwalk_two_fingers) {
    test_register_headless();
    test_get_apis();
    run_game(two_fingers);
}

TEST(two_fingers_on_the_touch_controls_walk_the_lamplighter_and_throw_a_spark_at_once) {
    struct test_child child;
    SPAWN(wickwalk_two_fingers, &child);
    check_child(&child);
}

// ---- the touch controls in the safe area

// Whether the disc of radius about at lies inside area.
static bool inside(cog_vec2 at, float radius, cog_rect area) {
    return at.x - radius >= area.x && at.x + radius <= area.x + area.w && at.y - radius >= area.y &&
           at.y + radius <= area.y + area.h;
}

// A tap away from the touch controls, which shows them, its finger lifted for the next step.
static void tap_away_from_controls(void) {
    platform_api->test_touch_down(1, (cog_vec2){width / 2, height / 4});
    CHECK(platform_api->test_step());
    platform_api->test_touch_up(1);
}

static const cog_rect safe_areas[] = {{40, 0, 560, 360}, {0, 0, 640, 300}, {100, 30, 400, 280}};
enum { SAFE_AREAS = sizeof safe_areas / sizeof safe_areas[0] };

static void safe_area(void) {
    CHECK(settle());
    tap_away_from_controls();
    CHECK(platform_api->test_step());
    CHECK(game.touch.shown);
    for (size_t i = 0; i < SAFE_AREAS; i++) {
        cog_rect area = safe_areas[i];
        platform_api->test_window_safe_area(area);
        CHECK(platform_api->test_step());
        const touch_controls *on_screen = &game.touch;
        CHECK(inside(on_screen->stick_at, on_screen->radius, area));
        CHECK(inside(on_screen->button_at, on_screen->radius, area));
    }
    // A resize makes the whole window safe again, and the controls go back to its corners.
    platform_api->test_window_resize((cog_size){1280, 720});
    CHECK(platform_api->test_step());
    CHECK(inside(game.touch.stick_at, game.touch.radius, (cog_rect){0, 0, 1280, 720}));
    CHECK_EQ_FLOAT(1280 - game.touch.button_at.x, game.touch.stick_at.x, 0);
}

TEST_CHILD(wickwalk_safe_area) {
    test_register_headless();
    test_get_apis();
    run_game(safe_area);
}

TEST(after_the_safe_area_changes_the_touch_controls_sit_inside_it) {
    struct test_child child;
    SPAWN(wickwalk_safe_area, &child);
    check_child(&child);
}

static void draws_touch_button(void) {
    CHECK(settle());
    tap_away_from_controls();
    CHECK(platform_api->test_step());
    for (size_t i = 0; i < SAFE_AREAS; i++) {
        platform_api->test_window_safe_area(safe_areas[i]);
        CHECK(platform_api->test_step());
        // The button is drawn where it is: its middle in its colour.
        const cog_color c = button_color;
        int32_t x = (int32_t)lroundf(game.touch.button_at.x), y = (int32_t)lroundf(game.touch.button_at.y);
        PROBE((probe_point){x, y, {c.b, c.g, c.r, c.a}});
    }
}

TEST_CHILD(wickwalk_draws_touch_button) {
    test_register_builtins();
    test_get_apis();
    run_game(draws_touch_button);
}

TEST(after_the_safe_area_changes_the_touch_button_is_drawn_where_it_sits) {
    struct test_child child;
    SPAWN(wickwalk_draws_touch_button, &child);
    check_child(&child);
}

// ---- a gamepad

static void gamepad(void) {
    CHECK(settle());
    platform_api->test_gamepad_connect(0, COG_GAMEPAD_FAMILY_UNKNOWN);
    CHECK(platform_api->test_step());
    // The left stick walks.
    cog_vec2 from = player_at();
    platform_api->test_gamepad_axis(0, COG_GAMEPAD_LEFT_X, 1);
    for (int steps = 1; steps <= 20; steps++) {
        CHECK(platform_api->test_step());
        CHECK_EQ_FLOAT(from.x + WALK_SPEED * (float)steps / RATE, player_at().x, 0);
    }
    platform_api->test_gamepad_axis(0, COG_GAMEPAD_LEFT_X, 0);
    // Within the dead zone, it stands; the D-pad walks too.
    platform_api->test_gamepad_axis(0, COG_GAMEPAD_LEFT_Y, 0.1f);
    CHECK(platform_api->test_step());
    cog_vec2 stood = player_at();
    CHECK(platform_api->test_step());
    CHECK_EQ_FLOAT(stood.y, player_at().y, 0);
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_DPAD_DOWN);
    CHECK(platform_api->test_step());
    CHECK_EQ_FLOAT(stood.y - WALK_SPEED / RATE, player_at().y, 0);
    platform_api->test_gamepad_button_up(0, COG_GAMEPAD_DPAD_DOWN);
    // South throws a spark the way the lamplighter last walked, down.
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_SOUTH);
    CHECK(platform_api->test_step());
    platform_api->test_gamepad_button_up(0, COG_GAMEPAD_SOUTH);
    CHECK(game.spark_left > 0);
    CHECK(thing_of(game.spark)->velocity.y < 0);
    // The help names its buttons: Xbox's, for a pad of an unknown family.
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("Stick/D-pad: walk  A: throw spark  Menu: pause", game.controls_line);
    // Start pauses, and plays on.
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_START);
    CHECK(platform_api->test_step());
    platform_api->test_gamepad_button_up(0, COG_GAMEPAD_START);
    CHECK_EQ_INT(MENU_PAUSE, game.menu);
    // The menu's from here, start released for a step before it is pressed again.
    CHECK(platform_api->test_step());
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_START);
    CHECK(platform_api->test_step());
    platform_api->test_gamepad_button_up(0, COG_GAMEPAD_START);
    CHECK_EQ_INT(MENU_NONE, game.menu);
    // The pad leaving pauses the game.
    platform_api->test_gamepad_disconnect(0);
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(MENU_PAUSE, game.menu);
}

TEST_CHILD(wickwalk_gamepad) {
    test_register_headless();
    test_get_apis();
    run_game(gamepad);
}

TEST(a_gamepad_walks_and_throws_names_its_buttons_and_pauses_the_game_as_it_leaves) {
    struct test_child child;
    SPAWN(wickwalk_gamepad, &child);
    check_child(&child);
}

// ---- losing focus

static void unfocused(void) {
    CHECK(settle());
    platform_api->test_window_focus(false);
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(MENU_PAUSE, game.menu);
    // Paused, the yard holds still, and focus coming back leaves it paused.
    platform_api->test_window_focus(true);
    cog_vec2 from = player_at();
    platform_api->test_key_down(COG_KEY_D);
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(MENU_PAUSE, game.menu);
    CHECK_EQ_FLOAT(from.x, player_at().x, 0);
    // Esc plays on, the keys the menu's for that step, and D walks from the next.
    platform_api->test_key_down(COG_KEY_ESCAPE);
    CHECK(platform_api->test_step());
    platform_api->test_key_up(COG_KEY_ESCAPE);
    CHECK_EQ_INT(MENU_NONE, game.menu);
    CHECK_EQ_FLOAT(from.x, player_at().x, 0);
    CHECK(platform_api->test_step());
    CHECK_EQ_FLOAT(from.x + WALK_SPEED / RATE, player_at().x, 0);
}

TEST_CHILD(wickwalk_unfocused) {
    test_register_headless();
    test_get_apis();
    run_game(unfocused);
}

TEST(losing_focus_pauses_the_game_until_esc_plays_on) {
    struct test_child child;
    SPAWN(wickwalk_unfocused, &child);
    check_child(&child);
}

// ---- a save as the app suspends

static void saves(void) {
    CHECK(settle());
    // A spark lights a lantern, scoring 10, and the next level begins with it.
    light_first_lantern();
    CHECK_EQ_UINT(10, game.score);
    load_second_level();
    CHECK_EQ_UINT(2, game.yard);
    // Suspended, it saves; resumed, it shows the pause menu.
    platform_api->test_app_suspend();
    CHECK(platform_api->test_step());
    platform_api->test_app_resume();
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(MENU_PAUSE, game.menu);
    cog_file save = fs_api->read(SAVE_PATH);
    while (fs_api->poll(save) == COG_FILE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_FILE_READY, fs_api->poll(save));
    cog_bytes data = fs_api->get_data(save);
    char text[64] = "";
    memcpy(text, data.ptr, data.size < sizeof text - 1 ? data.size : sizeof text - 1);
    fs_api->close(save);
    CHECK_EQ_STR("wickwalk 1\nlevel 1\nyard 2\nscore 10\n", text);
}

TEST_CHILD(wickwalk_saves) {
    test_register_headless();
    test_get_apis();
    run_game(saves);
}

static void starts_from_save(void) {
    CHECK(settle());
    CHECK_EQ_INT(1, game.level_index);
    CHECK_EQ_STR("The Mossy Court", game.level.name);
    CHECK_EQ_UINT(2, game.yard);
    CHECK_EQ_UINT(10, game.score);
}

TEST_CHILD(wickwalk_starts_from_save) {
    test_register_headless();
    test_get_apis();
    run_game_saved(starts_from_save, true);
}

#if !defined(__wasm__) && !defined(__ANDROID__)
static char shared_home[PATH_SIZE];

static void remove_shared_home(void) {
    set_variable(SAVES_HOME, nullptr);
    remove_home(shared_home);
}
#endif

TEST(a_save_made_as_the_app_suspends_reads_back_and_a_new_run_starts_from_it) {
#if !defined(__wasm__) && !defined(__ANDROID__)
    CHECK(make_home(shared_home));
    set_variable(SAVES_HOME, shared_home);
    test_at_end(remove_shared_home);
#endif
    struct test_child child;
    SPAWN(wickwalk_saves, &child);
    check_child(&child);
    SPAWN(wickwalk_starts_from_save, &child);
    check_child(&child);
}

// ---- losing the device

// Steps until the device lost is made again and the reload it started is done: the progress event heard during it,
// and the loading screen shown until the progress event says it is done; then settles. False if the game quit, or the
// loading screen never showed.
static bool recover(void) {
    uint32_t heard = game.reload_progress_events;
    bool shown = false;
    do {
        if (!platform_api->test_step()) return false;
        shown |= !strncmp(game.message_line, "Loading", strlen("Loading"));
    } while (game.reload_progress_events == heard || game.recovering);
    if (!shown) return probe_fail(__FILE__, __LINE__, "the reload never showed on the loading screen");
    return settle();
}

// Loses the device by the debug key, and recovers.
static bool lose_by_key(void) {
    platform_api->test_key_down(LOSS_KEY);
    if (!platform_api->test_step()) return false;
    platform_api->test_key_up(LOSS_KEY);
    return recover();
}

// Loses the device by three fingers down at once, and recovers.
static bool lose_by_fingers(void) {
    for (uint64_t finger = 1; finger <= LOSS_FINGERS; finger++)
        platform_api->test_touch_down(10 + finger, (cog_vec2){width / 2 + 20 * (float)finger, height / 4});
    if (!platform_api->test_step()) return false;
    for (uint64_t finger = 1; finger <= LOSS_FINGERS; finger++) platform_api->test_touch_up(10 + finger);
    return recover();
}

static void loses_device(void) {
    CHECK(settle());
    CHECK(lose_by_key());
    CHECK(lose_by_fingers());
}

TEST_CHILD(wickwalk_loses_device) {
    test_register_headless();
    test_get_apis();
    run_game(loses_device);
}

TEST(the_debug_key_and_three_fingers_lose_the_device_and_the_game_comes_back_under_its_loading_screen) {
    struct test_child child;
    SPAWN(wickwalk_loses_device, &child);
    check_child(&child);
}

static uint8_t before[width * height * 4], after[width * height * 4];

// Reads the target at the next render into frame.
static bool read_frame(uint8_t *frame) {
    if (!probe_step_until_read(__FILE__, __LINE__)) return false;
    cog_bytes data = gfx_api->readback_get_data(probe.readback);
    bool whole = data.size == sizeof before;
    if (whole) memcpy(frame, data.ptr, sizeof before);
    gfx_api->readback_close(probe.readback);
    probe = (typeof(probe)){};
    return whole || probe_fail(__FILE__, __LINE__, "read %zu bytes, not a frame's %zu", data.size, sizeof before);
}

static const uint8_t *pixel_in(const uint8_t *frame, int32_t x, int32_t y) {
    return frame + ((size_t)y * width + (size_t)x) * 4;
}

// What the loss is checked by: a pixel of the lamplighter's cloak, a sprite's; one of the score's text; and the middle
// of a sphere stone, a lit mesh.
typedef struct loss_probes {
    probe_point cloak, text, stone;
} loss_probes;

// Finds the probes in before: false, failing the test, if one is not there.
static bool find_probes(loss_probes *p) {
    p->cloak = at_pixel(player_at(), cloak_color);
    if (memcmp(pixel_in(before, p->cloak.x, p->cloak.y), p->cloak.bytes, 4))
        return probe_fail(__FILE__, __LINE__, "the cloak is not drawn at (%d, %d)", (int)p->cloak.x, (int)p->cloak.y);
    // The score hangs from its top right; its first pixel of the text's colour, row by row from there.
    uint8_t text[4] = {hud_color.b, hud_color.g, hud_color.r, hud_color.a};
    int32_t right = width / 2 + (int32_t)score_at.x * 2, top = height / 2 - (int32_t)score_at.y * 2;
    bool found = false;
    for (int32_t y = top; !found && y < top + HUD_SIZE * 2; y++)
        for (int32_t x = right - 1; !found && x > right - 200; x--)
            if (!memcmp(pixel_in(before, x, y), text, 4)) {
                p->text = (probe_point){x, y, {text[0], text[1], text[2], text[3]}};
                found = true;
            }
    if (!found) return probe_fail(__FILE__, __LINE__, "the score's text is not drawn");
    found = false;
    for (int i = 0; !found && i < game.level.stone_count; i++)
        if (game.level.stones[i].shape == STONE_SPHERE) {
            p->stone = at_pixel(game.level.stones[i].at, (cog_color){});
            memcpy(p->stone.bytes, pixel_in(before, p->stone.x, p->stone.y), 4);
            found = true;
        }
    return found || probe_fail(__FILE__, __LINE__, "the level has no sphere stone");
}

// Checks the probes against what after holds.
static bool same_as_before(const loss_probes *p, const char *how) {
    const probe_point *points[] = {&p->cloak, &p->text, &p->stone};
    static const char *const names[] = {"the cloak", "the score's text", "the sphere stone"};
    bool same = true;
    for (size_t i = 0; i < 3; i++) {
        const uint8_t *read = pixel_in(after, points[i]->x, points[i]->y);
        if (!memcmp(read, points[i]->bytes, 4)) continue;
        same = probe_fail(__FILE__, __LINE__, "after %s, %s at (%d, %d) is (%u, %u, %u, %u), not (%u, %u, %u, %u)", how,
                          names[i], (int)points[i]->x, (int)points[i]->y, read[0], read[1], read[2], read[3],
                          points[i]->bytes[0], points[i]->bytes[1], points[i]->bytes[2], points[i]->bytes[3]);
    }
    return same;
}

static void draws_as_before_loss(void) {
    CHECK(settle());
    // A tap away from the controls shows them first, so the gesture changes nothing drawn.
    tap_away_from_controls();
    CHECK(settle());
    destroy_wisps();
    loss_probes probes;
    if (!read_frame(before) || !find_probes(&probes)) return;
    CHECK(lose_by_key());
    if (!read_frame(after) || !same_as_before(&probes, "the debug key")) return;
    CHECK(lose_by_fingers());
    if (!read_frame(after)) return;
    same_as_before(&probes, "three fingers");
}

TEST_CHILD(wickwalk_draws_as_before_loss) {
    test_register_builtins();
    test_get_apis();
    run_game(draws_as_before_loss);
}

TEST(after_the_device_is_lost_by_the_debug_key_and_by_three_fingers_the_game_draws_as_before) {
    struct test_child child;
    SPAWN(wickwalk_draws_as_before_loss, &child);
    check_child(&child);
}

// ---- low memory

static void low_memory(void) {
    CHECK(settle());
    // The next level is loaded ahead, with jade, its material alone.
    CHECK_EQ_INT(1, game.preloaded_index);
    while (core_api->get_resource_state(level_ids[1]) == COG_RESOURCE_PENDING ||
           core_api->get_resource_state("materials/jade") == COG_RESOURCE_PENDING)
        CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(level_ids[1]));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("materials/jade"));
    platform_api->test_app_low_memory();
    CHECK(platform_api->test_step());
    // They go; the level played and its materials stay.
    CHECK_EQ_INT(-1, game.preloaded_index);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state(level_ids[1]));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("materials/jade"));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(level_ids[0]));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("materials/granite"));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("materials/moss"));
    // The next level loads again as its yard comes.
    level_load(1);
    while (game.level_index != 1) CHECK(platform_api->test_step());
    CHECK_EQ_STR("The Mossy Court", game.level.name);
}

TEST_CHILD(wickwalk_low_memory) {
    test_register_headless();
    test_get_apis();
    run_game(low_memory);
}

TEST(a_low_memory_warning_unloads_the_level_loaded_ahead_and_what_only_it_holds) {
    struct test_child child;
    SPAWN(wickwalk_low_memory, &child);
    check_child(&child);
}

// ---- the menus

static bool same_entity(cog_entity one, cog_entity other) {
    return one.index == other.index && one.generation == other.generation;
}

// Whether a menu's element is in sight, as the last layout left it.
static bool in_sight(cog_entity entity) {
    cog_rect rect = ui_api->get_window_rect(game.ui, entity);
    return rect.w > 0 && rect.h > 0;
}

// Clicks a menu's element by ui_api->test_click, taken at the next step.
static void click(cog_entity entity) {
    CHECK(ui_api->test_click(game.ui, entity));
    CHECK(platform_api->test_step());
}

// A window pixel's click, taken at the next step.
static void click_at(cog_vec2 pixel) {
    platform_api->test_mouse_move(pixel);
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
    CHECK(platform_api->test_step());
}

// A key pressed for a step, then let go for one.
static void tap_key(cog_key key) {
    platform_api->test_key_down(key);
    CHECK(platform_api->test_step());
    platform_api->test_key_up(key);
    CHECK(platform_api->test_step());
}

// A button of the pad in slot 0 pressed for a step, then let go for one.
static void press(cog_gamepad_button button) {
    platform_api->test_gamepad_button_down(0, button);
    CHECK(platform_api->test_step());
    platform_api->test_gamepad_button_up(0, button);
    CHECK(platform_api->test_step());
}

static bool has_focus(cog_entity entity) {
    return same_entity(entity, ui_api->get_focus(game.ui));
}

// Whether a game quits here: everywhere but iOS and the web, where the title hides Quit.
static bool quits_here(void) {
    cog_platform platform = platform_api->get_platform_info().platform;
    return platform != COG_PLATFORM_IOS && platform != COG_PLATFORM_WEB;
}

static void menus_clicked(void) {
    CHECK(load_under_title());
    // The game starts on the title, the yard held still under it.
    CHECK_EQ_INT(MENU_TITLE, game.menu);
    CHECK(in_sight(game.menus.play));
    CHECK(!in_sight(game.menus.resume));
    CHECK_EQ_INT(quits_here(), in_sight(game.menus.quit));
    cog_vec2 from = player_at();
    tap_key(COG_KEY_D);
    CHECK_EQ_FLOAT(from.x, player_at().x, 0);
    // Settings lists the keys' controls, and Back goes back.
    click(game.menus.open_settings);
    CHECK_EQ_INT(MENU_SETTINGS, game.menu);
    CHECK(in_sight(game.menus.back));
    CHECK(!in_sight(game.menus.play));
    CHECK_EQ_STR(controls_list(), game.menus.controls_list);
    CHECK(!strncmp("WASD", game.menus.controls_list, 4));
    click(game.menus.back);
    CHECK_EQ_INT(MENU_TITLE, game.menu);
    CHECK(has_focus(game.menus.open_settings));
    // Play plays.
    click(game.menus.play);
    CHECK_EQ_INT(MENU_NONE, game.menu);
    CHECK(!in_sight(game.menus.play));
    // Esc pauses, and a click on Resume plays on, throwing no spark at the cursor.
    tap_key(COG_KEY_ESCAPE);
    CHECK_EQ_INT(MENU_PAUSE, game.menu);
    CHECK(in_sight(game.menus.resume));
    click(game.menus.resume);
    CHECK_EQ_INT(MENU_NONE, game.menu);
    CHECK_EQ_INT(0, game.spark_left);
    // Restart lays the yard out again: the lamplighter, walked away, is back in its middle.
    platform_api->test_key_down(COG_KEY_D);
    for (int i = 0; i < 10; i++) CHECK(platform_api->test_step());
    platform_api->test_key_up(COG_KEY_D);
    CHECK(player_at().x > 0);
    tap_key(COG_KEY_ESCAPE);
    click(game.menus.restart);
    CHECK_EQ_INT(MENU_NONE, game.menu);
    CHECK_EQ_FLOAT(0, player_at().x, 0);
    // Quit to title shows the title, and saves the yard as it began, read once Quit has quit, waiting for the write.
    tap_key(COG_KEY_ESCAPE);
    click(game.menus.quit_to_title);
    CHECK_EQ_INT(MENU_TITLE, game.menu);
    if (!quits_here()) return;
    CHECK(ui_api->test_click(game.ui, game.menus.quit));
    CHECK(!platform_api->test_step());
#if !defined(__wasm__)
    char paths[4][PATH_SIZE];
    save_paths(saves_home, paths);
    FILE *save = fopen(paths[0], "rb");
    CHECK(save != nullptr);
    char text[64] = "";
    fread(text, 1, sizeof text - 1, save);
    fclose(save);
    CHECK_EQ_STR("wickwalk 1\nlevel 0\nyard 1\nscore 0\n", text);
#endif
}

TEST_CHILD(wickwalk_menus_clicked) {
    test_register_headless();
    test_get_apis();
    run_game(menus_clicked);
}

TEST(the_title_pause_and_settings_menus_open_and_close_by_clicks) {
    struct test_child child;
    SPAWN(wickwalk_menus_clicked, &child);
    check_child(&child);
}

static void menus_by_gamepad(void) {
    CHECK(load_under_title());
    platform_api->test_gamepad_connect(0, COG_GAMEPAD_FAMILY_PLAYSTATION);
    CHECK(platform_api->test_step());
    // Play has focus from the start, its look hidden until the pad is used: the first press only shows it.
    CHECK(has_focus(game.menus.play));
    CHECK(!ui_api->is_focus_shown(game.ui));
    press(COG_GAMEPAD_DPAD_DOWN);
    CHECK(has_focus(game.menus.play));
    CHECK(ui_api->is_focus_shown(game.ui));
    press(COG_GAMEPAD_DPAD_DOWN);
    CHECK(has_focus(game.menus.open_settings));
    // South opens the settings, listing the controls by the pad's family's names, whose sliders left and right move a
    // step at a time.
    press(COG_GAMEPAD_SOUTH);
    CHECK_EQ_INT(MENU_SETTINGS, game.menu);
    CHECK(has_focus(game.menus.music.row));
    CHECK_EQ_STR("Stick or D-pad: walk\nCross: throw spark\nOptions: pause\nCircle: back", game.menus.controls_list);
    press(COG_GAMEPAD_DPAD_LEFT);
    CHECK_EQ_FLOAT(0.9f, game.menus.music.value, 1e-6f);
    press(COG_GAMEPAD_DPAD_DOWN);
    CHECK(has_focus(game.menus.sound.row));
    press(COG_GAMEPAD_DPAD_LEFT);
    press(COG_GAMEPAD_DPAD_LEFT);
    CHECK_EQ_FLOAT(0.8f, game.menus.sound.value, 1e-6f);
    CHECK_EQ_FLOAT(0.9f, game.menus.music.value, 1e-6f);
    // East goes back, Settings keeping the title's focus; Play plays.
    press(COG_GAMEPAD_EAST);
    CHECK_EQ_INT(MENU_TITLE, game.menu);
    CHECK(has_focus(game.menus.open_settings));
    press(COG_GAMEPAD_DPAD_UP);
    CHECK(has_focus(game.menus.play));
    press(COG_GAMEPAD_SOUTH);
    CHECK_EQ_INT(MENU_NONE, game.menu);
    // Start pauses, and start or east plays on.
    press(COG_GAMEPAD_START);
    CHECK_EQ_INT(MENU_PAUSE, game.menu);
    press(COG_GAMEPAD_START);
    CHECK_EQ_INT(MENU_NONE, game.menu);
    press(COG_GAMEPAD_START);
    CHECK_EQ_INT(MENU_PAUSE, game.menu);
    press(COG_GAMEPAD_EAST);
    CHECK_EQ_INT(MENU_NONE, game.menu);
    // Restart, the lamplighter walked away, lays the yard out again.
    platform_api->test_gamepad_axis(0, COG_GAMEPAD_LEFT_X, 1);
    for (int i = 0; i < 10; i++) CHECK(platform_api->test_step());
    platform_api->test_gamepad_axis(0, COG_GAMEPAD_LEFT_X, 0);
    CHECK(player_at().x > 0);
    press(COG_GAMEPAD_START);
    CHECK(has_focus(game.menus.resume));
    press(COG_GAMEPAD_DPAD_DOWN);
    CHECK(has_focus(game.menus.restart));
    press(COG_GAMEPAD_SOUTH);
    CHECK_EQ_INT(MENU_NONE, game.menu);
    CHECK_EQ_FLOAT(0, player_at().x, 0);
    // Quit to title.
    press(COG_GAMEPAD_START);
    press(COG_GAMEPAD_DPAD_DOWN);
    press(COG_GAMEPAD_DPAD_DOWN);
    CHECK(has_focus(game.menus.quit_to_title));
    press(COG_GAMEPAD_SOUTH);
    CHECK_EQ_INT(MENU_TITLE, game.menu);
    CHECK(has_focus(game.menus.play));
}

TEST_CHILD(wickwalk_menus_by_gamepad) {
    test_register_headless();
    test_get_apis();
    run_game(menus_by_gamepad);
}

TEST(the_title_pause_and_settings_menus_open_and_close_by_gamepad_presses) {
    struct test_child child;
    SPAWN(wickwalk_menus_by_gamepad, &child);
    check_child(&child);
}

static void resumes_without_acting(void) {
    CHECK(settle());
    platform_api->test_gamepad_connect(0, COG_GAMEPAD_FAMILY_UNKNOWN);
    CHECK(platform_api->test_step());
    // Paused by Esc, focus is on Resume, its look hidden: the first Enter shows it, the second plays on.
    tap_key(COG_KEY_ESCAPE);
    CHECK_EQ_INT(MENU_PAUSE, game.menu);
    CHECK(has_focus(game.menus.resume));
    CHECK(!ui_api->is_focus_shown(game.ui));
    tap_key(COG_KEY_ENTER);
    CHECK_EQ_INT(MENU_PAUSE, game.menu);
    tap_key(COG_KEY_ENTER);
    CHECK_EQ_INT(MENU_NONE, game.menu);
    CHECK(!game.closing);
    CHECK(!platform_api->is_window_fullscreen());
    CHECK_EQ_INT(0, game.spark_left);
    // Paused by start, south on Resume plays on, and throws no spark, though south throws one in play.
    press(COG_GAMEPAD_START);
    CHECK_EQ_INT(MENU_PAUSE, game.menu);
    CHECK(has_focus(game.menus.resume));
    CHECK(ui_api->is_focus_shown(game.ui));
    press(COG_GAMEPAD_SOUTH);
    CHECK_EQ_INT(MENU_NONE, game.menu);
    CHECK_EQ_INT(0, game.spark_left);
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(0, game.spark_left);
    press(COG_GAMEPAD_SOUTH);
    CHECK(game.spark_left > 0);
}

TEST_CHILD(wickwalk_resumes_without_acting) {
    test_register_headless();
    test_get_apis();
    run_game(resumes_without_acting);
}

TEST(resume_by_enter_or_the_south_button_does_not_also_act_in_play) {
    struct test_child child;
    SPAWN(wickwalk_resumes_without_acting, &child);
    check_child(&child);
}

static void sliders_and_taps(void) {
    CHECK(load_under_title());
    click(game.menus.open_settings);
    // A click at the music's track's left end silences it, and at its right end makes it whole.
    cog_rect track = ui_api->get_window_rect(game.ui, game.menus.music.track);
    CHECK(track.w > 0);
    click_at((cog_vec2){track.x + 1, track.y + track.h / 2});
    CHECK_EQ_FLOAT(0, game.menus.music.value, 0);
    click_at((cog_vec2){track.x + track.w - 1, track.y + track.h / 2});
    CHECK_EQ_FLOAT(1, game.menus.music.value, 0);
    // Its thumb dragged left by a quarter of the room it moves in: three quarters.
    cog_rect thumb = ui_api->get_window_rect(game.ui, game.menus.music.thumb);
    cog_vec2 grab = {thumb.x + thumb.w / 2, thumb.y + thumb.h / 2};
    float quarter = (track.w - thumb.w) / 4;
    platform_api->test_mouse_move(grab);
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
    CHECK(platform_api->test_step());
    platform_api->test_mouse_move((cog_vec2){grab.x - quarter, grab.y});
    CHECK(platform_api->test_step());
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
    CHECK(platform_api->test_step());
    CHECK_EQ_FLOAT(0.75f, game.menus.music.value, 1e-5f);
    // A tap on a menu is a click: Back, then Play.
    const cog_entity tapped[] = {game.menus.back, game.menus.play};
    for (size_t i = 0; i < sizeof tapped / sizeof tapped[0]; i++) {
        cog_rect rect = ui_api->get_window_rect(game.ui, tapped[i]);
        platform_api->test_touch_down(1, (cog_vec2){rect.x + rect.w / 2, rect.y + rect.h / 2});
        CHECK(platform_api->test_step());
        platform_api->test_touch_up(1);
        CHECK(platform_api->test_step());
    }
    CHECK_EQ_INT(MENU_NONE, game.menu);
}

TEST_CHILD(wickwalk_sliders_and_taps) {
    test_register_headless();
    test_get_apis();
    run_game(sliders_and_taps);
}

TEST(the_settings_sliders_move_by_a_click_on_the_track_and_a_drag_of_the_thumb_and_a_tap_clicks_a_menu) {
    struct test_child child;
    SPAWN(wickwalk_sliders_and_taps, &child);
    check_child(&child);
}

// ---- the first level played by an agent

#if !defined(__wasm__)
static uint16_t mcp_port;
static client agent;

// Calls a tool and gives its answer's object, or its error's text.
static const char *call_tool(const char *tool, const char *arguments) {
    bool has_failed;
    send_call(&agent, tool, arguments);
    return wait_for_answer(&agent) == 200 ? read_result(&agent, &has_failed) : "no answer";
}

// Runs the paused game an update at a time until the yard played is the level's called name, and gives the answer.
static const char *step_to_level(const char *name) {
    const char *answer;
    while (!strstr(answer = call_tool("wickwalk_yard", ""), name) && strcmp(answer, "no answer"))
        call_tool("platform_step", "\"updates\":1");
    return answer;
}

// The first place in an answer at or after what text begins with there, {-1, -1} for none.
static cog_vec2 read_place(const char *answer, const char *text) {
    cog_vec2 at = {-1, -1};
    const char *place = strstr(answer, text);
    if (place && (place = strstr(place, "\"x\":"))) sscanf(place, "\"x\":%f,\"y\":%f", &at.x, &at.y);
    return at;
}

// The game paused from the start and moved on by the agent's own steps, so each run plays alike. The agent reads the
// tools' answers alone, never the game's state.
static void played_by_agent(void) {
    // MCP listens from the first frame on.
    CHECK(platform_api->test_step() && open_client(&agent, mcp_port));
    CHECK(strstr(call_tool("platform_pause", ""), "\"is_paused\":true"));
    char arguments[256];
    // The title is laid out by the first update.
    const char *play = call_tool("ui_elements", "\"name\":\"play\"");
    CHECK(strstr(play, "\"is_reachable\":true"));
    const char *size = strstr(play, "\"width\"");
    cog_vec2 corner = read_place(play, "\"rect\"");
    cog_vec2 extent;
    CHECK(size && sscanf(size, "\"width\":%f,\"height\":%f", &extent.x, &extent.y) == 2);
    snprintf(arguments, sizeof arguments,
             "\"steps\":[{\"kind\":\"click\",\"x\":%g,\"y\":%g},{\"kind\":\"wait\",\"updates\":1}]",
             corner.x + extent.x / 2, corner.y + extent.y / 2);
    call_tool("platform_input", arguments);
    CHECK(strstr(call_tool("ui_elements", "\"name\":\"play\""), "\"count\":0"));

    // For each lantern in turn, the lamplighter walks toward it for a quarter of a second, 45 pixels, and throws a
    // spark at it, which lights it within a second.
    const char *yard = step_to_level("The Lantern Yard");
    for (int lit = 0; lit < LANTERNS; lit++) {
        const char *dark = strstr(yard, "\"is_lit\":false");
        CHECK(dark);
        while (*dark != '{') dark--;
        cog_vec2 from = read_place(yard, "\"lamplighter\""), target = read_place(dark, "{");
        bool is_left = target.x < from.x;
        const char *key = is_left ? "A" : "D";
        snprintf(arguments, sizeof arguments,
                 "\"steps\":[{\"kind\":\"key_down\",\"key\":\"%s\"},{\"kind\":\"wait\",\"updates\":15},"
                 "{\"kind\":\"key_up\",\"key\":\"%s\"},{\"kind\":\"click\",\"x\":%g,\"y\":%g},"
                 "{\"kind\":\"wait\",\"updates\":60}]", key, key, target.x, target.y);
        CHECK(strstr(call_tool("platform_input", arguments), "\"is_paused\":true"));
        yard = call_tool("wickwalk_yard", "");
        CHECK_EQ_FLOAT(is_left ? from.x - 45 : from.x + 45, read_place(yard, "\"lamplighter\"").x, 0.01);
        int count = 0;
        for (const char *at = yard; (at = strstr(at, "\"is_lit\":true")); at++) count++;
        CHECK_EQ_INT(lit + 1, count);
    }
    // The last one lit ends the level: the next yard comes, its lanterns dark.
    yard = step_to_level("The Mossy Court");
    CHECK(strstr(yard, "\"is_lit\":false") && !strstr(yard, "\"is_lit\":true"));
    close_socket(agent.socket);
}

// Composed as main() composes the game with GAME_MCP, but on headless and on a free port.
TEST_CHILD(wickwalk_played_by_agent) {
    test_register_headless();
    mcp_port = find_free_port();
    cog_mcp_builtin_register(mcp_port, "wickwalk", nullptr);
    cog_plugin_register_builtin_mcp_tools();
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN);
    yard_tool_register();
    run_game(played_by_agent);
}
#endif

TEST(an_agent_plays_the_first_level_from_the_title_to_its_end_by_mcps_tools_alone) {
#if defined(__wasm__)
    SKIP("a page cannot listen, so the web has no MCP");
#else
    struct test_child child;
    SPAWN(wickwalk_played_by_agent, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
#endif
}
