// The sound example: a script eight seconds long, played on a loop, so it needs no input. Its sounds are WAV files
// made in code, so it reads no files. Closing the window, or Cmd-Q, ends it. Listen in headphones for:
// - the music: a loop of four chords (C, A minor, F, G), two seconds each, streamed on the music bus, with no gap or
//   click where the loop starts again;
// - the blips: short tones on the effects bus, four a second, each at its own pitch and from its own side;
// - at 2 s, the music fading to half over a second, and at 6 s fading back to full;
// - just after 4 s, between two blips, the effects bus paused for half a second: the two blips fired meanwhile wait,
//   and sound together, at once, as it resumes;
// - all the while, a buzzing hum circling your head once every four seconds: the orange disc on screen, going round
//   the blue disc, which is the camera and the listener. The hum is loud and fully in one ear as the disc passes
//   beside the blue one, and quiet and centred as it swings far above or below.
// Nothing clicks, and nothing is logged. The line at the bottom of the window says what the script is doing.

#include <cog.h>

#include <math.h>

enum {
    RATE = 48000,                       // the sounds' sample rate, the mix's
    UPDATES = 60,                       // updates per second, set in main
    SCRIPT = 8 * UPDATES,               // the script's length, in updates
    ORBIT = 4 * UPDATES,                // one turn of the hum round the listener
    BLIP_EVERY = UPDATES / 4,
    PAUSE_AT = 4 * UPDATES + BLIP_EVERY / 2,   // between two blips, since a pause cuts what plays at once
    RESUME_AT = PAUSE_AT + UPDATES / 2,
    CHORD_FRAMES = 2 * RATE,
    BLIP_FRAMES = RATE / 10,
    PATH_DOTS = 48,
};
static_assert(SCRIPT % ORBIT == 0, "the orbit starts again with the script");
static_assert(BLIP_FRAMES * UPDATES < BLIP_EVERY / 2 * RATE, "the blip has died away when the bus pauses");

static const float TAU = 6.2831853f;
static const cog_vec2 ORBIT_RADII = {80, 300};   // pixels: near beside the listener, far above and below it

static cog_scene scene;
static cog_bus music, effects;
static cog_sound blip;
static cog_legacy_node orbiter, caption;
static cog_rng rng;
static uint32_t step;   // updates since the start

// A sound from a WAV file of 16-bit mono samples at RATE, each sample(i) between -1 and 1.
static cog_sound make_sound(uint32_t frames, bool stream, float (*sample)(uint32_t i)) {
    struct wav {
        char riff[4]; uint32_t riff_size; char wave_fmt[8]; uint32_t fmt_size;
        uint16_t format, channels; uint32_t rate, byte_rate; uint16_t block_align, bits;
        char data[4]; uint32_t data_size; int16_t samples[];
    } *wav;
    uint32_t size = sizeof *wav + frames * 2;
    wav = cog_alloc(size);
    *wav = (struct wav){{'R', 'I', 'F', 'F'}, size - 8, {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '}, 16,
                        1, 1, RATE, RATE * 2, 2, 16, {'d', 'a', 't', 'a'}, frames * 2};   // PCM, mono
    for (uint32_t i = 0; i < frames; i++) wav->samples[i] = (int16_t)lrintf(32767 * sample(i));
    cog_sound sound = cog_sound_create(cog_new_resource_id(), (cog_bytes){wav, size}, stream);
    cog_free(wav);   // copied
    return sound;
}

// Four chords of two seconds, each rising from silence and falling back to it, so the loop's seam is silent.
static float music_sample(uint32_t i) {
    static const float chords[4][4] = {
        {130.81f, 261.63f, 329.63f, 392.00f},   // C
        {110.00f, 220.00f, 261.63f, 329.63f},   // A minor
        {87.31f, 174.61f, 220.00f, 261.63f},    // F
        {98.00f, 196.00f, 246.94f, 293.66f},    // G
    };
    const float *notes = chords[i / CHORD_FRAMES];
    float t = (float)(i % CHORD_FRAMES) / RATE, s = 0;
    for (int n = 0; n < 4; n++) s += sinf(TAU * notes[n] * t) + 0.3f * sinf(2 * TAU * notes[n] * t);
    float attack = fminf(1, t / 0.05f), release = fminf(1, (2 - t) / 0.3f);
    return 0.12f * s * attack * release * (1 - 0.3f * t / 2);
}

// A tenth of a second at 880 Hz, dying away to silence.
static float blip_sample(uint32_t i) {
    float t = (float)i / RATE;
    float envelope = fminf(1, t / 0.003f) * expf(-40 * t) * (1 - (float)i / BLIP_FRAMES);
    return 0.5f * envelope * (sinf(TAU * 880 * t) + 0.2f * sinf(3 * TAU * 880 * t));
}

// A 110 Hz buzz throbbing six times a second; half a second holds whole periods of both, so it loops without a seam.
static float hum_sample(uint32_t i) {
    float t = (float)i / RATE, s = 0;
    for (int k = 1; k <= 6; k++) s += sinf(TAU * 110 * k * t) / k;
    return 0.18f * s * (0.6f + 0.4f * sinf(TAU * 6 * t));
}

// A disc of the color on transparent pixels, its edge smoothed over a pixel.
static cog_gfx_sprite make_disc(cog_gfx_atlas atlas, cog_color color) {
    enum { SIZE = 32 };
    cog_color pixels[SIZE][SIZE];
    for (int y = 0; y < SIZE; y++)
        for (int x = 0; x < SIZE; x++) {
            float d = hypotf(x + 0.5f - SIZE / 2.0f, y + 0.5f - SIZE / 2.0f);
            float coverage = cog_clamp(SIZE / 2.0f - d, 0, 1);
            pixels[y][x] = (cog_color){color.r, color.g, color.b, (uint8_t)(color.a * coverage)};
        }
    return cog_gfx_atlas_insert(cog_new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){SIZE, SIZE}, nullptr);
}

// Where the hum is, turns of the orbit from its start beside the listener's right.
static cog_vec3 orbit_position(float turns) {
    float angle = TAU * turns;
    return (cog_vec3){ORBIT_RADII.x * cosf(angle), ORBIT_RADII.y * sinf(angle), 0};
}

static void say(const char *text) {
    cog_legacy_node_set_text(caption, cog_gfx_font_get("cog:fonts/default"), text, &(cog_gfx_text_style){.size = 28});
}

// One step of the script, at a fixed sixtieth of a second, so it keeps time however fast the frames come.
static void update(void *) {
    uint32_t at = step++ % SCRIPT;
    switch (at) {
    case 0 * UPDATES: say("music, blips and the circling hum"); break;
    case 2 * UPDATES: cog_bus_set_volume(music, 0.5f, 1); say("music fading to half"); break;
    case PAUSE_AT: cog_bus_set_paused(effects, true); say("effects paused"); break;
    case RESUME_AT: cog_bus_set_paused(effects, false); say("effects resumed"); break;
    case 6 * UPDATES: cog_bus_set_volume(music, 1, 1); say("music fading back to full"); break;
    }
    // Blips fired while their bus is paused wait at their first sample until it resumes.
    if (at % BLIP_EVERY == 0) {
        static const float pitches[] = {1, 9 / 8.0f, 5 / 4.0f, 3 / 2.0f, 5 / 3.0f, 2};   // a major pentatonic scale
        int32_t last = (int32_t)(sizeof pitches / sizeof *pitches) - 1;
        cog_sound_play(blip, &(cog_voice_desc){
            .bus = effects, .volume = 0.5f, .pitch = pitches[cog_rng_range(&rng, 0, last)],
            .pan = cog_lerp(-0.8f, 0.8f, cog_rng_float(&rng))});
    }
    cog_legacy_node_set_position(orbiter, orbit_position((float)(at % ORBIT) / ORBIT));
}

// Rendering the scene moves the hum after its node, and the listener after the camera.
static void render(void *, cog_gfx_texture target) {
    cog_scene_render_forward(scene, target);
}

int main(void) {
    cog_set_window_title("cog: sound");
    cog_set_update_rate(UPDATES, 0);
    rng = cog_rng_seed(1580);
    music = cog_bus_create((cog_bus){0});
    effects = cog_bus_create((cog_bus){0});
    blip = make_sound(BLIP_FRAMES, false, blip_sample);

    // One unit is one pixel, the origin at the window's centre, +Y up. The camera is the listener.
    scene = cog_scene_create(cog_world_create());
    cog_legacy_node camera = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_camera(camera, &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = {24, 24, 40, 255}});
    cog_legacy_node_set_sound_listener(camera, true);

    cog_gfx_atlas atlas = cog_gfx_atlas_create(cog_new_resource_id(), &(cog_gfx_atlas_desc){
        .format = COG_GFX_FORMAT_RGBA8_SRGB, .filter = COG_GFX_FILTER_LINEAR});
    cog_gfx_sprite dot = make_disc(atlas, (cog_color){90, 90, 120, 255});
    for (uint32_t i = 0; i < PATH_DOTS; i++) {
        cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
        cog_legacy_node_set_sprite(node, dot, (cog_vec2){8, 8});
        cog_legacy_node_set_position(node, orbit_position((float)i / PATH_DOTS));
    }
    cog_legacy_node listener = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_sprite(listener, make_disc(atlas, (cog_color){80, 160, 255, 255}), (cog_vec2){40, 40});
    orbiter = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_sprite(orbiter, make_disc(atlas, (cog_color){255, 150, 40, 255}), (cog_vec2){32, 32});
    cog_legacy_node_set_position(orbiter, orbit_position(0));
    caption = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_position(caption, (cog_vec3){0, -330, 0});

    // The loops start at once: each voice starts once its sound is ready. Falloff is clamped from 60 pixels out.
    cog_sound_play(make_sound(4 * CHORD_FRAMES, true, music_sample),
                   &(cog_voice_desc){.bus = music, .volume = 0.5f, .loop = true});
    cog_voice hum = cog_sound_play(make_sound(RATE / 2, false, hum_sample), &(cog_voice_desc){
        .loop = true, .spatial = true, .position = orbit_position(0), .min_distance = 60, .max_distance = 2000});
    cog_legacy_node_set_sound_emitter(orbiter, hum);

    cog_on_update(update, nullptr);
    cog_on_render(render, nullptr);
    cog_run();
    return 0;
}
