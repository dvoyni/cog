// UI's proof (spec-v0.2.0.md, The proof) from C: Go's screen of 408 elements at 6986f91c
// (plugins/ui/docs/prototype-passes/cases/cost_test.go), a header over a list of rows, each an icon, a wrapping name and
// a count, with a tooltip under one, rebuilt as cog elements in the default font; the same screen with 1000 rows, its
// list a scroll area, still; and that list scrolled by the wheel. Each runs offscreen, one frame at a time, the game's
// update making the calls an update with UI makes, then FRAMES frames are measured: the calls into cog an update makes,
// ui_api->update's time, which gathers, lays out and writes back the whole tree each update, its mean and its least,
// layout's time alone, as Go's is measured, ui_layout over the items each update gathered, its mean and its least, and
// its least with each text's info stood in, as Go's text was, what each frame uploads to scene's mirror, the entities
// whose transforms it copies, their most, and the bytes over every column, and the whole frame's time, rendering
// included, but for layout's timing. Prints a row a scenario. Go's layout alone, of its stand-in text, took 56 µs for
// its 408 elements and 602 µs for 4008.

#include "layout.h"
#include "uploads.h"

#include <cog.h>

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static const cog_core_api *core_api; // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition
static const cog_gfx_api *gfx_api;           // got right after the composition
static const cog_ecs_api *ecs_api;           // got right after the composition
static const cog_scene_api *scene_api;       // got right after the composition
static const cog_ui_api *ui_api;             // got right after the composition

// The view, in pixels as Go's screenSize, and a unit of the camera a pixel.
enum { WIDTH = 1280, HEIGHT = 720, RATE = 60 };

// Frames measured a scenario, and those between two notches of the wheel while it scrolls.
enum { FRAMES = 240, NOTCH_FRAMES = 8 };

// The height a scrolling list is held to.
enum { LIST_HEIGHT = 600 };

typedef struct scenario {
    const char *name;
    uint32_t rows;
    bool scrolls;   // the list is a scroll area
    bool wheel;     // the wheel turns over it as the frames are measured
} scenario;

static const scenario scenarios[] = {
    {"screen", 100, false, false},
    {"list", 1000, true, false},
    {"list, wheel", 1000, true, true},
};

// Calls into cog at this update so far: every call the update makes goes through CALL.
static uint32_t calls;
#define CALL(...) (calls++, __VA_ARGS__)

static cog_world world;
static cog_scene scene;
static cog_ui ui;
static cog_gfx_font font;
static cog_gfx_atlas atlas;   // holding icon, the game's own, which it destroys
static cog_gfx_sprite icon;
static cog_gfx_text *texts;   // the game's own, which it destroys
static uint32_t text_count, element_count;

static double now(void) {
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

// What the measured updates added up to.
static struct {
    uint64_t calls;
    uint32_t most;
    double ui_seconds, ui_least;
    double layout_seconds, layout_least, stood_in_least;
    double probing; // the seconds timing layout took, which the frames' time leaves out
} measured;

// An update with UI, as cog.h orders it: the input, the game reacting to its interactions and draining its buffers,
// then layout and the scene.
static void update(void *payload) {
    (void)payload;
    calls = 0;
    CALL(ui_api->input(ui));
    uint32_t interaction_count;
    CALL(ui_api->get_interactions(ui, &interaction_count));
    CALL(ecs_api->world_drain_buffers(world));
    double start = now();
    CALL(ui_api->update(ui));
    double seconds = now() - start;
    CALL(scene_api->update(scene));
    measured.ui_seconds += seconds;
    if (seconds < measured.ui_least) measured.ui_least = seconds;
    measured.calls += calls;
    if (calls > measured.most) measured.most = calls;
    // Layout alone, timed again over what ui_api->update gathered: no call of the game's.
    double probe = now();
    layout_times layout = layout_measure(ui);
    measured.probing += now() - probe;
    measured.layout_seconds += layout.real;
    if (layout.real < measured.layout_least) measured.layout_least = layout.real;
    if (layout.stood_in < measured.stood_in_least) measured.stood_in_least = layout.stood_in;
}

// Go's Words: a text of exactly characters runes, of short words, into out.
static const char *words(char *out, uint32_t characters) {
    static const char source[] = "the quick brown fox jumps over the lazy dog and runs back to its den at dusk while "
                                 "crows watch from the old oak by the mill pond ";
    for (uint32_t i = 0; i < characters; i++) out[i] = source[i % (sizeof source - 1)];
    out[characters] = 0;
    if (characters > 0 && out[characters - 1] == ' ') out[characters - 1] = '.';
    return out;
}

static cog_gfx_text text_of(const char *string) {
    return texts[text_count++] =
               gfx_api->text_create(core_api->new_resource_id(), font, string, &(cog_gfx_text_style){.size = 20});
}

// Records an element under parent into buffer.
static cog_entity add(cog_command_buffer buffer, cog_entity parent, cog_ui_element element) {
    const cog_node node = {.parent = parent};
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, (const cog_component[]){scene_api->node_component(), ui_api->element_component()},
                                            (const void *const[]){&node, &element}, 2, &entity);
    element_count++;
    return entity;
}

// Go's screen with rows rows, as its declare builds it, under an orthographic camera of a unit a pixel.
static void screen_start(uint32_t rows, bool scrolls) {
    world = ecs_api->world_create();
    scene = scene_api->create(world);
    ui = ui_api->create(scene);
    texts = malloc((rows + 3) * sizeof *texts);
    text_count = element_count = 0;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    const cog_node top = {0};
    const cog_transform at = {{0, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}};
    const cog_camera view = {.projection = COG_CAMERA_ORTHOGRAPHIC};
    cog_entity camera;
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->node_component(), scene_api->transform_component(), scene_api->camera_component()},
        (const void *const[]){&top, &at, &view}, 3, &camera);

    cog_entity root = add(buffer, camera, (cog_ui_element){
        .flags = COG_UI_AUTO_SIZE | COG_UI_LEFT | COG_UI_TOP, .layout = COG_UI_VERTICAL, .align_x = COG_UI_STRETCH,
        .max_width = 300, .padding = {8, 8, 8, 8}, .edges = {10, 10, 0, 0}});
    cog_entity header = add(buffer, root, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL});
    add(buffer, header, (cog_ui_element){.text = text_of("Inventory"), .flags = COG_UI_AUTO_SIZE});
    add(buffer, header, (cog_ui_element){.stretch_x = 1, .stretch_y = 1});
    add(buffer, header, (cog_ui_element){.color = {90, 110, 160, 255}, .width = 24, .height = 24});
    cog_entity list = add(buffer, root, (cog_ui_element){
        .flags = COG_UI_AUTO_SIZE | (scrolls ? COG_UI_SCROLL_Y : 0), .layout = COG_UI_VERTICAL,
        .align_x = COG_UI_STRETCH, .gap_y = 2, .max_height = scrolls ? LIST_HEIGHT : 0});

    char string[128];
    cog_gfx_text count = text_of("x 12"), tip = text_of(words(string, 120));
    for (uint32_t i = 0; i < rows; i++) {
        cog_entity row = add(buffer, list, (cog_ui_element){
            .flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL, .align_y = COG_UI_CENTER, .gap_x = 8,
            .padding = {4, 4, 4, 4}});
        add(buffer, row, (cog_ui_element){.sprite = icon, .flags = COG_UI_AUTO_SIZE | COG_UI_KEEP_WIDTH});
        add(buffer, row,
            (cog_ui_element){.text = text_of(words(string, 10 + i % 40)), .flags = COG_UI_AUTO_SIZE | COG_UI_WRAP});
        add(buffer, row, (cog_ui_element){.text = count, .flags = COG_UI_AUTO_SIZE});
        if (i == 3) {
            cog_entity tooltip = add(buffer, row, (cog_ui_element){
                .flags = COG_UI_AUTO_SIZE | COG_UI_FLOATING | COG_UI_TOP, .layout = COG_UI_VERTICAL,
                .padding = {6, 6, 6, 6}, .max_width = 220, .edges_share = {0, 1, 0, 0}});
            add(buffer, tooltip, (cog_ui_element){.text = tip, .flags = COG_UI_AUTO_SIZE | COG_UI_WRAP});
        }
    }
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
}

static void screen_end(void) {
    ui_api->destroy(ui);
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
    for (uint32_t i = 0; i < text_count; i++) gfx_api->text_destroy(texts[i]);
    free(texts);
}

static bool texts_ready(void) {
    for (uint32_t i = 0; i < text_count; i++)
        if (gfx_api->text_get_state(texts[i]) != COG_RESOURCE_READY) return false;
    return true;
}

static int body(void *payload) {
    (void)payload;
    // A 32 by 32 white square, Go's icon.
    static cog_color pixels[32 * 32];
    for (int i = 0; i < 32 * 32; i++) pixels[i] = (cog_color){255, 255, 255, 255};
    atlas = gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){
        .format = COG_GFX_FORMAT_RGBA8_SRGB, .filter = COG_GFX_FILTER_NEAREST});
    icon = gfx_api->atlas_insert(core_api->new_resource_id(), atlas, (cog_bytes){pixels, sizeof pixels}, (cog_size){32, 32},
                                 NULL);
    font = gfx_api->font_get("cog:fonts/default");

    printf("%-6s %-12s %8s %14s %6s %12s %10s %10s %10s %14s %15s %6s %10s %10s\n", "side", "scenario", "elements",
           "calls a frame", "most", "ui update us", "least us", "layout us", "least us", "stood in least",
           "uploaded a frame", "most", "KiB", "frame ms");
    for (size_t i = 0; i < sizeof scenarios / sizeof *scenarios; i++) {
        const scenario *current = &scenarios[i];
        screen_start(current->rows, current->scrolls);
        platform_api->on_update(update, NULL);
        uploads_count(scene);
        // Until every text is laid out, then a second for layout and the mirror to settle.
        while (!texts_ready()) platform_api->test_step();
        for (int frame = 0; frame < RATE; frame++) platform_api->test_step();
        if (current->wheel) platform_api->test_mouse_move((cog_vec2){100, 300});
        measured.calls = measured.most = 0;
        measured.ui_seconds = 0;
        measured.ui_least = 1e9;
        measured.layout_seconds = measured.probing = 0;
        measured.layout_least = measured.stood_in_least = 1e9;
        uploads uploaded = {0};
        uint64_t uploaded_most = 0;
        uploads_take();
        double start = now();
        for (int frame = 0; frame < FRAMES; frame++) {
            if (current->wheel && frame % NOTCH_FRAMES == 0) platform_api->test_mouse_wheel((cog_vec2){0, -1});
            platform_api->test_step();
            uploads taken = uploads_take();
            uploaded.entities += taken.entities;
            uploaded.bytes += taken.bytes;
            if (taken.entities > uploaded_most) uploaded_most = taken.entities;
        }
        double frames = now() - start - measured.probing;
        uploads_count((cog_scene){0});
        platform_api->on_update(NULL, NULL);
        screen_end();
        printf("%-6s %-12s %8u %14.1f %6u %12.1f %10.1f %10.1f %10.1f %14.1f %15.1f %6llu %10.1f %10.3f\n", "C",
               current->name, element_count, (double)measured.calls / FRAMES, measured.most,
               1e6 * measured.ui_seconds / FRAMES, 1e6 * measured.ui_least, 1e6 * measured.layout_seconds / FRAMES,
               1e6 * measured.layout_least, 1e6 * measured.stood_in_least, (double)uploaded.entities / FRAMES,
               (unsigned long long)uploaded_most,
               (double)uploaded.bytes / 1024 / FRAMES, 1e3 * frames / FRAMES);
        fflush(stdout);
    }
    gfx_api->atlas_destroy(atlas);
    return 0;
}

int main(void) {
    cog_plugin_register_builtins();
    cog_decoder_register_builtins();
    layout_compose();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    ui_api = cog_ui_api_get();
    platform_api->set_update_rate(RATE, 0);
    return cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true, .size = {WIDTH, HEIGHT}}, body, NULL);
}
