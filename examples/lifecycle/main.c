// The lifecycle and device loss example: a window that shows and logs each event of the app's life, and loses its GPU
// device every five seconds through platform_api->test_lose_device, which a game would rather bind to a debug key. Its pixels
// are all made in code, so it reads no files, and it is drawn by the default render, since it sets no render callback
// of its own. What to try:
//
// - Watch a loss every five seconds: the count at the bottom rises, the frame of the loss is skipped, and everything
//   on screen comes back as it was, with no error in the log:
//   - a texture of a managed id, made by the example's own loader, which the engine reloads into the same handle,
//     with the yellow band the example writes over it after loading, written again after each loss and never
//     overwritten by the reload;
//   - an unmanaged texture, which the example creates again into its handle after each loss;
//   - two managed sprites in the example's atlas, which come back through their ids;
//   - an unmanaged sprite in the same atlas, which the example refills with gfx_api->sprite_update;
//   - every line of text, which its font rasterizes again.
// - Close the window: the request is logged and shown, and the example keeps running. Close it again: it saves and
//   quits.
// - Change focus to another app and back, minimize the window and restore it, and resize it: each is logged and shown.
// - Simulate a memory warning, on macOS with `sudo memory_pressure -S -l warn`: low memory is logged and shown.
// - On the phones and the web, send the app to the background and bring it back: it saves as it is suspended, and
//   logs the resume.
//
// It keeps the count of losses and of updates run in a component of its own, on one entity of its world, and saves
// them from there to lifecycle.txt in its save folder: the count of losses and of seconds run.

#include <cog.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static const cog_core_api *core_api; // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition
static const cog_fs_api *fs_api;             // got right after the composition
static const cog_gfx_api *gfx_api;           // got right after the composition
static const cog_ecs_api *ecs_api;           // got right after the composition
static const cog_scene_api *scene_api;       // got right after the composition

// Names the save folder, so a shipped game never changes it.
#define APP_NAME "cog-example-lifecycle"

// Updates per second, and the updates between two losses.
enum { RATE = 60, LOSS_EVERY = 5 * RATE };

// Each texture and sprite is SIZE by SIZE pixels, drawn SHOWN pixels wide.
enum { SIZE = 32, SHOWN = 160 };

static const cog_color background = {20, 22, 34, 255}, yellow = {250, 210, 40, 255}, white = {255, 255, 255, 255};

static cog_world world;
static cog_scene scene;
static cog_gfx_font font;
static cog_gfx_text status, last_event;   // each shown by an entity
static const cog_gfx_text_style status_style = {.size = 28};

// The run so far, the game's own component, on the one entity run_entity.
typedef struct run_counts {
    uint32_t losses, updates;
} run_counts;
static cog_component run;
static cog_entity run_entity;

static unsigned closes;
static bool minimized;

// The run's counts; writing stamps them, as any write does.
static const run_counts *read_counts(void) {
    return ecs_api->entity_read(world, run_entity, run);
}

static run_counts *write_counts(void) {
    return ecs_api->entity_write(world, run_entity, run);
}

// ---- pixels drawn in code

typedef cog_color image[SIZE][SIZE];

// A checkerboard of 4-pixel squares of a and b.
static void checker(image pixels, cog_color a, cog_color b) {
    for (int y = 0; y < SIZE; y++)
        for (int x = 0; x < SIZE; x++) pixels[y][x] = (x / 4 + y / 4) % 2 ? b : a;
}

// A disc of color on clear pixels, its rim a darker shade, with a clear hole of radius inner: the gems and the ring.
static void disc(image pixels, cog_color color, float inner) {
    memset(pixels, 0, sizeof(image));
    const float centre = SIZE / 2.0f - 0.5f, outer = SIZE / 2.0f - 1;
    for (int y = 0; y < SIZE; y++)
        for (int x = 0; x < SIZE; x++) {
            float dx = (float)x - centre, dy = (float)y - centre, d2 = dx * dx + dy * dy;
            if (d2 > outer * outer || d2 < inner * inner) continue;
            bool rim = d2 > (outer - 2) * (outer - 2) || (inner > 0 && d2 < (inner + 2) * (inner + 2));
            pixels[y][x] = rim ? (cog_color){color.r / 2, color.g / 2, color.b / 2, 255} : color;
        }
}

// A checkerboard texture of a and b, created into res.
static cog_gfx_texture create_checker(cog_resource res, cog_color a, cog_color b) {
    image pixels;
    checker(pixels, a, b);
    return gfx_api->texture_create(res, &(cog_gfx_texture_desc){
        .format = COG_GFX_FORMAT_RGBA8_SRGB, .size = {SIZE, SIZE}, .data = COG_BYTES(pixels)});   // copied
}

// ---- the managed texture and sprites, made by the example's own loaders

// The atlas every sprite is in, sampled nearest for pixel art. Unmanaged: an atlas keeps its layout and its sprites
// through a loss, and its pages are made again by cog.
static cog_gfx_atlas atlas;

// gen/checker: a blue checkerboard. A loader never writes game state, and on a reload makes its resource again, the
// same, into the same handle.
static void load_checker(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    create_checker(res, (cog_color){40, 90, 200, 255}, (cog_color){150, 190, 250, 255});
}

// gen/gems/<name>: a gem of the colour its name gives, inserted into the atlas. Its insert after a loss refills the
// sprite cog kept.
static void load_gem(void *, cog_resource res, const char *id, cog_bytes, cog_bytes, bool) {
    image pixels;
    disc(pixels, strcmp(id, "gen/gems/ruby") == 0 ? (cog_color){220, 40, 60, 255} : (cog_color){40, 200, 110, 255}, 0);
    gfx_api->atlas_insert(res, atlas, COG_BYTES(pixels), (cog_size){SIZE, SIZE}, nullptr);   // copied
}

// ---- what the example makes again after a loss

static cog_gfx_texture managed_texture;
static cog_resource unmanaged_res;   // the unmanaged texture's handle, created into again after a loss
static cog_gfx_sprite unmanaged_sprite;
static image ring;                   // the unmanaged sprite's pixels: a white ring

// The yellow band written over the managed texture after loading: a change cog loses with the device.
static void write_band(void) {
    cog_color band[8][SIZE];
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < SIZE; x++) band[y][x] = yellow;
    gfx_api->texture_update(managed_texture, &(cog_gfx_texture_region){.y = 12, .size = {SIZE, 8}},
                            COG_BYTES(band));   // copied
}

// The unmanaged texture: an orange checkerboard.
static cog_gfx_texture create_unmanaged_texture(void) {
    return create_checker(unmanaged_res, (cog_color){200, 90, 30, 255}, (cog_color){250, 190, 120, 255});
}

// ---- events

// Logs what happened and shows it on screen.
[[gnu::format(printf, 1, 2)]] static void note(const char *fmt, ...) {
    char text[128];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    core_api->log(COG_LOG_INFO, "%s", text);
    gfx_api->text_update(last_event, text, &status_style);
}

static void show_status(void) {
    char text[64];
    snprintf(text, sizeof text, "devices lost: %u", read_counts()->losses);
    gfx_api->text_update(status, text, &status_style);
}

// The save: the count of losses and of seconds run, read from the world. The write copies its data, and goes on after
// its file is closed; suspending and quitting wait for it.
static void save(void) {
    const run_counts *saved = read_counts();
    char text[64];
    int length = snprintf(text, sizeof text, "losses %u\nseconds %u\n", saved->losses, saved->updates / RATE);
    fs_api->close(fs_api->write("saves/lifecycle.txt", (cog_bytes){text, (size_t)length}));
}

static void on_close(void *) {
    if (++closes == 1) {
        note("close requested: close again to save and quit");
        return;
    }
    save();
    note("closed again: saved, quitting");
    platform_api->quit();
}

static void on_resize(void *, cog_size size) {
    note("resized to %d by %d", size.w, size.h);
}

static void on_focus(void *, bool focused) {
    note(focused ? "focus gained" : "focus lost");
}

static void on_suspend(void *) {
    save();
    note("suspended: saved");
}

static void on_resume(void *) {
    note("resumed");
}

static void on_low_memory(void *) {
    note("low memory: a game frees its caches here");
}

// Managed resources reload by themselves. What the example made unmanaged, and what it changed after loading, it
// makes again here.
static void on_gfx_lost(void *) {
    write_counts()->losses++;
    create_unmanaged_texture();
    write_band();
    gfx_api->sprite_update(unmanaged_sprite, COG_BYTES(ring));   // copied
    show_status();
    note("device lost and made again: loss %u", read_counts()->losses);
}

static void update(void *) {
    // Minimizing is state, not an event: its change is seen here.
    if (platform_api->is_window_minimized() != minimized) {
        minimized = !minimized;
        note(minimized ? "minimized" : "restored");
    }
    if (++write_counts()->updates % LOSS_EVERY == 0) platform_api->test_lose_device();
    scene_api->update(scene);
}

// ---- the scene

// A text shown by an entity in color, centred at (x, y); the entity is alive once buffer is drained.
static cog_gfx_text text_at(cog_command_buffer buffer, float x, float y, const char *string, float size,
                            cog_color color) {
    cog_transform transform = {{x, y, 0}, cog_quat_identity(), {1, 1, 1}};
    cog_gfx_text_style style = {.size = size};
    cog_text text = {.text = gfx_api->text_create(core_api->new_resource_id(), font, string, &style), .color = color};
    ecs_api->command_buffer_create_entities(buffer, 1,
                                            (const cog_component[]){scene_api->transform_component(), scene_api->text_component()},
                                            (const void *const[]){&transform, &text}, 2, nullptr);
    return text.text;
}

// The place of an item at x of the row, scaled by scale, its label put under it through buffer.
static cog_transform item(cog_command_buffer buffer, float x, float scale, const char *label) {
    text_at(buffer, x, 40 - SHOWN / 2.0f - 24, label, 20, white);
    return (cog_transform){{x, 40, 0}, cog_quat_identity(), {scale, scale, 1}};
}

// An entity at x showing texture on a quad SHOWN pixels wide, unlit and sampled nearest; alive once buffer is drained.
static void texture_item(cog_command_buffer buffer, float x, const char *label, cog_gfx_texture texture) {
    cog_material material = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){
        .shader = gfx_api->shader_get("cog:shaders/unlit")});
    scene_api->material_set_binding(material, "base_color_texture", (cog_gfx_bind){.texture = texture});
    scene_api->material_set_binding(material, "material_sampler",
                             (cog_gfx_bind){.sampler = gfx_api->sampler_get("cog:samplers/nearest_clamp")});
    cog_transform transform = item(buffer, x, SHOWN, label);
    cog_mesh quad = scene_api->mesh_get("cog:meshes/quad");
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(), scene_api->material_component()},
        (const void *const[]){&transform, &quad, &material}, 3, nullptr);
}

// An entity at x showing sprite SHOWN pixels wide; alive once buffer is drained.
static void sprite_item(cog_command_buffer buffer, float x, const char *label, cog_gfx_sprite sprite) {
    cog_transform transform = item(buffer, x, 1, label);
    cog_sprite shown = {sprite, {SHOWN, SHOWN}, {255, 255, 255, 255}};
    ecs_api->command_buffer_create_entities(buffer, 1,
                                            (const cog_component[]){scene_api->transform_component(), scene_api->sprite_component()},
                                            (const void *const[]){&transform, &shown}, 2, nullptr);
}

int main(void) {
    cog_plugin_register_builtins();
    cog_decoder_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    fs_api = cog_fs_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    platform_api->set_window_title("cog: the lifecycle and device loss");
    platform_api->set_update_rate(RATE, 0);
    fs_api->mount_read_write(fs_api->rw_create_disk(APP_NAME, ""), "saves/", 0);
    font = gfx_api->font_get("cog:fonts/default");

    // One unit is one pixel, the origin at the window's centre, +Y up. The camera, the items, the texts and the run's
    // counts are entities, made through one command buffer and alive once it is drained.
    world = ecs_api->world_create();
    scene = scene_api->create(world);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_transform origin = {{0, 0, 0}, cog_quat_identity(), {1, 1, 1}};
    cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = background};
    ecs_api->command_buffer_create_entities(buffer, 1,
                                            (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                                            (const void *const[]){&origin, &camera}, 2, nullptr);
    run = ecs_api->component_register("lifecycle.run", sizeof(run_counts));
    ecs_api->command_buffer_create_entities(buffer, 1, &run, nullptr, 1, &run_entity);   // zeroed

    atlas = gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){
        .format = COG_GFX_FORMAT_RGBA8_SRGB, .filter = COG_GFX_FILTER_NEAREST});
    core_api->loader_register("gen/checker", 0, load_checker, nullptr);
    core_api->loader_register("gen/gems/*", 0, load_gem, nullptr);

    // The managed texture, and the band written over it: cog holds the write until the texture has loaded, and
    // applies it after the loader's data.
    managed_texture = gfx_api->texture_get("gen/checker");
    write_band();
    texture_item(buffer, -480, "managed texture", managed_texture);

    unmanaged_res = core_api->new_resource_id();
    texture_item(buffer, -240, "unmanaged texture", create_unmanaged_texture());

    sprite_item(buffer, 0, "managed sprite", gfx_api->sprite_get("gen/gems/ruby"));
    sprite_item(buffer, 240, "managed sprite", gfx_api->sprite_get("gen/gems/emerald"));

    disc(ring, (cog_color){235, 235, 245, 255}, SIZE / 4.0f);
    unmanaged_sprite = gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(ring), (cog_size){SIZE, SIZE},
                                             nullptr);   // copied
    sprite_item(buffer, 480, "unmanaged sprite", unmanaged_sprite);

    text_at(buffer, 0, 260, "the device is lost every 5 seconds; close the window twice to quit", 24, white);
    status = text_at(buffer, 0, -180, "", status_style.size, yellow);
    last_event = text_at(buffer, 0, -240, "", status_style.size, white);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    show_status();
    note("started");

    platform_api->on_window_close(on_close, nullptr);
    platform_api->on_window_resize(on_resize, nullptr);
    platform_api->on_window_focus(on_focus, nullptr);
    platform_api->on_app_suspend(on_suspend, nullptr);
    platform_api->on_app_resume(on_resume, nullptr);
    platform_api->on_app_low_memory(on_low_memory, nullptr);
    gfx_api->on_lost(on_gfx_lost, nullptr);
    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
