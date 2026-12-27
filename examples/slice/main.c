// The thin slice's example: a window showing a sprite and a line of text, each an entity of one scene's world, and a
// short tone played once as it starts. Its sprite's pixels and its sound's WAV file are made in code, so it reads no
// files. Closing the window, or Cmd-Q, ends it.

#include <cog.h>

#include <math.h>
#include <string.h>

static const cog_core_api *core_api; // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition
static const cog_gfx_api *gfx_api;           // got right after the composition
static const cog_audio_api *audio_api;       // got right after the composition
static const cog_ecs_api *ecs_api;           // got right after the composition
static const cog_scene_api *scene_api;       // got right after the composition

static cog_scene scene;

// A 440 Hz tone, fading out over a fifth of a second, as a WAV file of 16-bit mono samples at 48 kHz.
enum { RATE = 48000, FRAMES = RATE / 5 };

static cog_sound make_tone(void) {
    struct {
        char riff[4]; uint32_t riff_size; char wave_fmt[8]; uint32_t fmt_size;
        uint16_t format, channels; uint32_t rate, byte_rate; uint16_t block_align, bits;
        char data[4]; uint32_t data_size; int16_t samples[FRAMES];
    } wav = {{'R', 'I', 'F', 'F'}, sizeof wav - 8, {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '}, 16,
             1, 1, RATE, RATE * 2, 2, 16, {'d', 'a', 't', 'a'}, FRAMES * 2, {}};   // PCM, mono
    for (int i = 0; i < FRAMES; i++)
        wav.samples[i] = (int16_t)(8000 * (1 - (float)i / FRAMES) * sinf(6.2831853f * 440 * i / RATE));
    return audio_api->sound_create(core_api->new_resource_id(), COG_BYTES(wav), nullptr);   // copied
}

// A 16 by 16 checkerboard of 4-pixel squares, inserted into an atlas sampled for pixel art.
static cog_gfx_sprite make_sprite(void) {
    static const uint8_t colors[2][4] = {{0, 160, 200, 255}, {255, 160, 0, 255}};
    static uint8_t pixels[16][16][4];
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) memcpy(pixels[y][x], colors[(x / 4 + y / 4) % 2], 4);
    cog_gfx_atlas atlas = gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){
        .format = COG_GFX_FORMAT_RGBA8_SRGB, .filter = COG_GFX_FILTER_NEAREST});
    return gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){16, 16}, nullptr);
}

// The scene derives what drawing needs from its entities once an update; the default render draws it.
static void update(void *) {
    scene_api->update(scene);
}

int main(void) {
    cog_plugin_register_builtins();
    cog_decoder_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    gfx_api = cog_gfx_api_get();
    audio_api = cog_audio_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    platform_api->set_window_title("cog: the thin slice");
    audio_api->sound_play(make_tone(), nullptr);   // starts once the tone is decoded

    // One unit is one pixel, the origin at the window's centre, +Y up. The camera, the sprite and the text are
    // entities, made through one command buffer and alive once it is drained.
    cog_world world = ecs_api->world_create();
    scene = scene_api->create(world);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_transform origin = {{0, 0, 0}, cog_quat_identity(), {1, 1, 1}};
    cog_transform above = {{0, 80, 0}, cog_quat_identity(), {1, 1, 1}};
    cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = {24, 24, 40, 255}};
    cog_transform below = {{0, -60, 0}, cog_quat_identity(), {1, 1, 1}};
    cog_sprite sprite = {make_sprite(), {128, 128}, {255, 255, 255, 255}};
    cog_text text = {.text = gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"),
                                                  "Hello from cog", &(cog_gfx_text_style){.size = 48}),
                     .color = {255, 255, 255, 255}};
    ecs_api->command_buffer_create_entities(buffer, 1,
                                            (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                                            (const void *const[]){&origin, &camera}, 2, nullptr);
    ecs_api->command_buffer_create_entities(buffer, 1,
                                            (const cog_component[]){scene_api->transform_component(), scene_api->sprite_component()},
                                            (const void *const[]){&above, &sprite}, 2, nullptr);
    ecs_api->command_buffer_create_entities(buffer, 1,
                                            (const cog_component[]){scene_api->transform_component(), scene_api->text_component()},
                                            (const void *const[]){&below, &text}, 2, nullptr);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);

    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
