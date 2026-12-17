// The lifecycle and device loss example: a window that shows and logs each event of the app's life, and loses its GPU
// device every five seconds through cog_test_lose_device, which a game would rather bind to a debug key. Its pixels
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
//   - an unmanaged sprite in the same atlas, which the example refills with cog_gfx_sprite_update;
//   - every line of text, which its font rasterizes again.
// - Close the window: the request is logged and shown, and the example keeps running. Close it again: it saves and
//   quits.
// - Change focus to another app and back, minimize the window and restore it, and resize it: each is logged and shown.
// - Simulate a memory warning, on macOS with `sudo memory_pressure -S -l warn`: low memory is logged and shown.
// - On the phones and the web, send the app to the background and bring it back: it saves as it is suspended, and
//   logs the resume.
//
// It saves to lifecycle.txt in its save folder: the count of losses and of seconds run.

#include <cog.h>
#include <cog_test.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// Names the save folder, so a shipped game never changes it.
#define APP_NAME "cog-example-lifecycle"

// Updates per second, and the updates between two losses.
enum { RATE = 60, LOSS_EVERY = 5 * RATE };

// Each texture and sprite is SIZE by SIZE pixels, drawn SHOWN pixels wide.
enum { SIZE = 32, SHOWN = 160 };

static const cog_color background = {20, 22, 34, 255}, yellow = {250, 210, 40, 255};

static cog_scene scene;
static cog_gfx_font font;
static cog_legacy_node status, last_event;
static const cog_gfx_text_style status_style = {.size = 28};

static unsigned losses, updates, closes;
static bool minimized;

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
    return cog_gfx_texture_create(res, &(cog_gfx_texture_desc){
        .format = COG_GFX_FORMAT_RGBA8_SRGB, .size = {SIZE, SIZE}, .data = COG_BYTES(pixels)});   // copied
}

// ---- the managed texture and sprites, made by the example's own loaders

// The atlas every sprite is in, sampled nearest for pixel art. Unmanaged: an atlas keeps its layout and its sprites
// through a loss, and its pages are made again by cog.
static cog_gfx_atlas atlas;

// gen/checker: a blue checkerboard. A loader never writes game state, and on a reload makes its resource again, the
// same, into the same handle.
static void load_checker(void *, cog_resource res, const char *, cog_bytes, bool) {
    create_checker(res, (cog_color){40, 90, 200, 255}, (cog_color){150, 190, 250, 255});
}

// gen/gems/<name>: a gem of the colour its name gives, inserted into the atlas. Its insert after a loss refills the
// sprite cog kept.
static void load_gem(void *, cog_resource res, const char *id, cog_bytes, bool) {
    image pixels;
    disc(pixels, strcmp(id, "gen/gems/ruby") == 0 ? (cog_color){220, 40, 60, 255} : (cog_color){40, 200, 110, 255}, 0);
    cog_gfx_atlas_insert(res, atlas, COG_BYTES(pixels), (cog_size){SIZE, SIZE}, nullptr);   // copied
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
    cog_gfx_texture_update(managed_texture, &(cog_gfx_texture_region){.y = 12, .size = {SIZE, 8}},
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
    cog_log(COG_LOG_INFO, "%s", text);
    cog_legacy_node_set_text(last_event, font, text, &status_style);
}

static void show_status(void) {
    char text[64];
    snprintf(text, sizeof text, "devices lost: %u", losses);
    cog_legacy_node_set_text(status, font, text, &status_style);
}

// The save: the count of losses and of seconds run. The write copies its data, and goes on after its file is closed;
// suspending and quitting wait for it.
static void save(void) {
    char text[64];
    int length = snprintf(text, sizeof text, "losses %u\nseconds %u\n", losses, updates / RATE);
    cog_file_close(cog_file_write("saves/lifecycle.txt", (cog_bytes){text, (size_t)length}));
}

static void on_close(void *) {
    if (++closes == 1) {
        note("close requested: close again to save and quit");
        return;
    }
    save();
    note("closed again: saved, quitting");
    cog_quit();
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
    losses++;
    create_unmanaged_texture();
    write_band();
    cog_gfx_sprite_update(unmanaged_sprite, COG_BYTES(ring));   // copied
    show_status();
    note("device lost and made again: loss %u", losses);
}

static void update(void *) {
    // Minimizing is state, not an event: its change is seen here.
    if (cog_is_window_minimized() != minimized) {
        minimized = !minimized;
        note(minimized ? "minimized" : "restored");
    }
    if (++updates % LOSS_EVERY == 0) cog_test_lose_device();
}

// ---- the scene

// A text node at (x, y), centred there.
static cog_legacy_node text_at(float x, float y, const char *text, float size) {
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_text(node, font, text, &(cog_gfx_text_style){.size = size});
    cog_legacy_node_set_position(node, (cog_vec3){x, y, 0});
    return node;
}

// A node at x of the row, its label under it.
static cog_legacy_node item(float x, const char *label) {
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_position(node, (cog_vec3){x, 40, 0});
    text_at(x, 40 - SHOWN / 2.0f - 24, label, 20);
    return node;
}

// A quad showing texture, unlit and sampled nearest.
static void show_texture(cog_legacy_node node, cog_gfx_texture texture) {
    cog_material material = cog_material_create(cog_new_resource_id(), &(cog_material_desc){
        .shader = cog_gfx_shader_get("cog:shaders/unlit")});
    cog_material_set_binding(material, "base_color_texture", (cog_gfx_bind){.texture = texture});
    cog_material_set_binding(material, "material_sampler",
                             (cog_gfx_bind){.sampler = cog_gfx_sampler_get("cog:samplers/nearest_clamp")});
    cog_legacy_node_set_mesh(node, cog_mesh_get("cog:meshes/quad"));
    cog_legacy_node_set_material(node, material);
    cog_legacy_node_set_scale(node, (cog_vec3){SHOWN, SHOWN, 1});
}

int main(void) {
    cog_set_window_title("cog: the lifecycle and device loss");
    cog_set_update_rate(RATE, 0);
    cog_fs_mount_read_write(cog_fs_rw_create_disk(APP_NAME, ""), "saves/", 0);
    font = cog_gfx_font_get("cog:fonts/default");

    // One unit is one pixel, the origin at the window's centre, +Y up.
    scene = cog_scene_create(cog_world_create());
    cog_legacy_node_set_camera(cog_legacy_node_create(scene, (cog_legacy_node){}),
                        &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = background});

    atlas = cog_gfx_atlas_create(cog_new_resource_id(), &(cog_gfx_atlas_desc){
        .format = COG_GFX_FORMAT_RGBA8_SRGB, .filter = COG_GFX_FILTER_NEAREST});
    cog_on_resource_request("gen/checker", false, load_checker, nullptr);
    cog_on_resource_request("gen/gems/*", false, load_gem, nullptr);

    // The managed texture, and the band written over it: cog holds the write until the texture has loaded, and
    // applies it after the loader's data.
    managed_texture = cog_gfx_texture_get("gen/checker");
    write_band();
    show_texture(item(-480, "managed texture"), managed_texture);

    unmanaged_res = cog_new_resource_id();
    show_texture(item(-240, "unmanaged texture"), create_unmanaged_texture());

    cog_legacy_node_set_sprite(item(0, "managed sprite"), cog_gfx_sprite_get("gen/gems/ruby"), (cog_vec2){SHOWN, SHOWN});
    cog_legacy_node_set_sprite(item(240, "managed sprite"), cog_gfx_sprite_get("gen/gems/emerald"),
                        (cog_vec2){SHOWN, SHOWN});

    disc(ring, (cog_color){235, 235, 245, 255}, SIZE / 4.0f);
    unmanaged_sprite = cog_gfx_atlas_insert(cog_new_resource_id(), atlas, COG_BYTES(ring), (cog_size){SIZE, SIZE},
                                            nullptr);   // copied
    cog_legacy_node_set_sprite(item(480, "unmanaged sprite"), unmanaged_sprite, (cog_vec2){SHOWN, SHOWN});

    text_at(0, 260, "the device is lost every 5 seconds; close the window twice to quit", 24);
    status = text_at(0, -180, "", status_style.size);
    show_status();
    cog_legacy_node_set_text_color(status, yellow);
    last_event = text_at(0, -240, "", status_style.size);
    note("started");

    cog_on_window_close(on_close, nullptr);
    cog_on_window_resize(on_resize, nullptr);
    cog_on_window_focus(on_focus, nullptr);
    cog_on_app_suspend(on_suspend, nullptr);
    cog_on_app_resume(on_resume, nullptr);
    cog_on_app_low_memory(on_low_memory, nullptr);
    cog_on_gfx_lost(on_gfx_lost, nullptr);
    cog_on_update(update, nullptr);
    cog_run();
    return 0;
}
