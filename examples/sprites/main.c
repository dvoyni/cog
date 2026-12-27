// The sprites and flipbooks example, on the world, its frame shaped as a binding's: thousands of sprites moved by one
// query walk, spawned and despawned a wave at a time through one command buffer, one drain and one scene_api->update,
// whatever their number. One window, a pixel-perfect orthographic camera, and one atlas whose sprites are made from
// pixels in code, but for a panel and a star read from panel.png and star.png. Everything is pixel art at a whole-number
// zoom, as large as fits the window. It is drawn by the default render, since it sets no render callback of its own.
// What to look for:
//
// - Waves of 400 sparks, each tinted its own colour, bursting out from a point and drifting about the window above the
//   ground strip, bouncing off its sides. A new wave comes every 1.5 seconds and the oldest goes once 8 are out, so
//   about 3200 are on screen.
// - A crowd of 40 critters across the top, each tinted its own colour, walking left or right and mirrored to face the
//   way it walks (a negative scale), turning at the window's sides. Their pixels stay square and sharp.
// - At the top left, the calls this example made into cog at its last update, with the sprites alive: about ten,
//   whatever their number. Each wave also logs it: "wave <n>: <s> sprites, <c> calls into cog at the last update".
// - A 9-slice panel at the left, stretched to a wide size and a tall one: its rounded corners, their light rivets and
//   its gold frame keep their pixel size in both, and only its edges and middle stretch. Its image's traits,
//   panel.png.traits, say it is 9-slice, not the code.
// - A grass and dirt tile wrapped along the ground strip at the bottom, repeating at its own pixel size with no seam.
// - At the right, three critters and a runner under a custom sprite material, a dissolve: each crumbles away pixel by
//   pixel behind a glowing orange edge and comes back, at its own pace, the shader timing it from the scene's clock,
//   so the game writes nothing to them a frame. The runner shows that a custom material plays a flipbook unchanged.
//   The material binds no atlas: it samples the one scene binds in group 3, through cog_sprite_sample.
// - Between the panels and the dissolving critters, a gold star with a smooth blue halo around it, which swells and
//   shrinks, and a thin light line that keeps to the star's outline. The halo is a sprite of its own, the star's
//   distance field, made from star.png as it loads, under a material whose shader turns the field into distances.
//   The web ships the star at half its size, star.@web.png, with traits of the web's own that give it a scale of 2, so
//   it is as large there, in pixels twice as big, with the same code.
// - A runner on the ground strip playing a run cycle, a flipbook of 8 frames of uneven durations and sizes, standing on
//   its feet in each. Its speed eases from 0.4 to 1.6 times and back every 8 seconds, its legs and its pace along the
//   strip together, moved by the same walk as the sparks and the critters, and it turns at the strip's ends. Each time
//   a foot lands, frames 0 and 4, the log reads
//   "run cycle: foot down, frame <n> at <s> s into the cycle, speed <x>".
// - Every sprite above but the dissolving ones and the halo shares scene's sprite material and the atlas, the runner
//   too, so they draw as one instanced draw; the four dissolving ones share theirs, and draw as a second, and the halo,
//   behind them all, as a third.
// - No error in the log, even while the run cycle's frames still load.
//
// The run cycle is a sprite sheet: a container whose one loader, registered without reading a file, draws each frame,
// inserts it into the sub-id "gen/run.sheet#frame/<n>" and creates the flipbook animation into the sheet's own id. The
// game gets the first frame and the animation by id in main() while they still load, and never waits: the runners draw
// once they are ready. Closing the window, or Cmd-Q, ends it.

#include <cog.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const cog_core_api *core_api; // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition
static const cog_fs_api *fs_api;             // got right after the composition
static const cog_gfx_api *gfx_api;           // got right after the composition
static const cog_ecs_api *ecs_api;           // got right after the composition
static const cog_scene_api *scene_api;       // got right after the composition

// Updates per second; each moves the scene on by one step of 1/RATE seconds.
enum { RATE = 60 };

// The world in art pixels, +Y up, the origin at the window's centre; the zoom makes it as large as fits the window.
enum { VIEW_WIDTH = 400, VIEW_HEIGHT = 225 };

// White: a tint showing a sprite as it is.
static constexpr cog_color WHITE = {255, 255, 255, 255};

// ---- pixels drawn in code

// A canvas of w by h RGBA8 pixels, row by row from the top left: a cog_color is one.
typedef struct canvas {
    cog_color *pixels;
    int w, h;
} canvas;

static void plot(canvas c, int x, int y, cog_color color) {
    if (x >= 0 && y >= 0 && x < c.w && y < c.h) c.pixels[y * c.w + x] = color;
}

// A line from (x0, y0) to (x1, y1), both ends included.
static void line(canvas c, int x0, int y0, int x1, int y1, cog_color color) {
    int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, error = dx + dy;
    for (;;) {
        plot(c, x0, y0, color);
        if (x0 == x1 && y0 == y1) return;
        int twice = 2 * error;
        if (twice >= dy) {
            error += dy;
            x0 += sx;
        }
        if (twice <= dx) {
            error += dx;
            y0 += sy;
        }
    }
}

// The atlas every sprite is in, sampled nearest for pixel art.
static cog_gfx_atlas atlas;

// Inserts a canvas's pixels into res, described by desc.
static cog_gfx_sprite insert(cog_resource res, canvas c, const cog_gfx_sprite_desc *desc) {
    return gfx_api->atlas_insert(res, atlas, (cog_bytes){c.pixels, (size_t)(c.w * c.h) * sizeof(cog_color)},
                                 (cog_size){c.w, c.h}, desc);   // copied
}

// Inserts pixel art described by desc, one character a pixel: palette[i] for keys[i], clear for any other. Its rows
// are all as wide.
static cog_gfx_sprite insert_art(const char *const *rows, int h, const char *keys, const cog_color *palette,
                                 const cog_gfx_sprite_desc *desc) {
    cog_color pixels[32 * 32] = {};
    canvas c = {pixels, (int)strlen(rows[0]), h};
    for (int y = 0; y < h; y++)
        for (int x = 0; x < c.w; x++) {
            const char *key = strchr(keys, rows[y][x]);
            if (key) plot(c, x, y, palette[key - keys]);
        }
    return insert(core_api->new_resource_id(), c, desc);
}

#define ROWS(rows) rows, (int)(sizeof rows / sizeof rows[0])

// A round critter facing right, white so its tint colours it.
static cog_gfx_sprite make_critter(void) {
    static const char *const rows[] = {
        "..##............",
        "...##.######....",
        "....##########..",
        "..#############.",
        ".#########ww###.",
        ".#########wk####",
        "############>>>.",
        "#############>..",
        ".#############..",
        ".sssssssssssss..",
        "..sssssssssss...",
        "...ff.....ff....",
    };
    static const cog_color palette[] = {{240, 240, 240, 255}, {176, 176, 190, 255}, {255, 255, 255, 255},
                                        {20, 20, 30, 255},    {255, 214, 140, 255}, {90, 90, 104, 255}};
    return insert_art(ROWS(rows), "#swk>f", palette, nullptr);
}

// A 4 by 4 spark, white so its tint colours it.
static cog_gfx_sprite make_spark(void) {
    static const char *const rows[] = {".##.", "####", "####", ".##."};
    static const cog_color palette[] = {WHITE};
    return insert_art(ROWS(rows), "#", palette, nullptr);
}

// A 16 by 8 tile of grass over dirt whose ends meet, wrapped to repeat at its pixel size.
static cog_gfx_sprite make_ground(void) {
    static const char *const rows[] = {
        ".gg.ggg..gg.ggg.",
        "gggggggggggggggg",
        "GgGggGggGgggGggG",
        "dGddGddGdddGddGd",
        "dddddddddddddddd",
        "dddsSddddddddddd",
        "dddddddddddsSddd",
        "ddddddsSdddddddd",
    };
    static const cog_color palette[] = {{104, 190, 72, 255}, {56, 128, 52, 255}, {124, 82, 50, 255},
                                        {150, 108, 76, 255}, {88, 60, 40, 255}};
    return insert_art(ROWS(rows), "gGdsS", palette, &(cog_gfx_sprite_desc){.flags = COG_GFX_SPRITE_WRAP});
}

// ---- the run cycle: a sprite sheet, made by its loader

#define RUN_SHEET "gen/run.sheet"

// The run cycle's frames and their uneven durations, in seconds, as a tool such as Aseprite exports them. A foot lands
// at frames 0 and 4, where the legs spread widest; they pass each other at 2 and 6.
enum { RUN_FRAMES = 8, FOOT_DOWN_A = 0, FOOT_DOWN_B = 4 };
static const float run_durations[RUN_FRAMES] = {0.12f, 0.07f, 0.06f, 0.08f, 0.12f, 0.07f, 0.06f, 0.08f};

// A point length pixels from another, at angle radians from straight down, toward +X for a positive angle.
static void reach_out(int x, int y, float length, float angle, int *to_x, int *to_y) {
    *to_x = x + (int)lroundf(length * sinf(angle));
    *to_y = y + (int)lroundf(length * cosf(angle));
}

// A runner's leg: where its knee and foot are from its hip, swung by swing radians from straight down, forward
// positive, its knee bent by bend.
typedef struct leg {
    int knee_x, knee_y, foot_x, foot_y;
} leg;

static leg swing_leg(float swing, float bend) {
    enum { THIGH = 4, SHIN = 5 };
    leg l;
    reach_out(0, 0, THIGH, swing, &l.knee_x, &l.knee_y);
    reach_out(l.knee_x, l.knee_y, SHIN, swing - 1.2f * bend, &l.foot_x, &l.foot_y);
    return l;
}

// A runner's arm and leg on one side, near or far, from its hip and shoulder: the leg l, swung by swing, and the arm
// swinging against it.
static void draw_limbs(canvas c, bool near, int hip_x, int hip_y, int shoulder_y, float swing, leg l) {
    static const cog_color legs = {52, 72, 164, 255}, far_legs = {32, 42, 104, 255}, shirt = {222, 60, 60, 255},
                           far_shirt = {160, 40, 48, 255}, skin = {255, 204, 160, 255}, far_skin = {214, 160, 124, 255},
                           shoes = {40, 30, 30, 255};
    int knee_x = hip_x + l.knee_x, knee_y = hip_y + l.knee_y, foot_x = hip_x + l.foot_x, foot_y = hip_y + l.foot_y;
    line(c, hip_x, hip_y, knee_x, knee_y, near ? legs : far_legs);
    line(c, knee_x, knee_y, foot_x, foot_y, near ? legs : far_legs);
    plot(c, foot_x, foot_y, shoes);
    plot(c, foot_x + 1, foot_y, shoes);
    int elbow_x, elbow_y, hand_x, hand_y;
    float arm = -0.9f * swing;   // elbow back while the leg is forward, and the reverse
    reach_out(hip_x, shoulder_y, 2.5f, arm, &elbow_x, &elbow_y);
    reach_out(elbow_x, elbow_y, 2.5f, arm + 1.2f, &hand_x, &hand_y);
    line(c, hip_x, shoulder_y, elbow_x, elbow_y, near ? shirt : far_shirt);
    line(c, elbow_x, elbow_y, hand_x, hand_y, near ? skin : far_skin);
}

// Frame i of a runner facing right, 16 pixels wide and as tall as its legs reach: shorter where they spread, so the
// frames differ in size. Each stands on its bottom row, its pivot at its bottom centre.
static cog_gfx_sprite insert_run_frame(cog_resource res, int i) {
    enum { WIDTH = 16, TORSO = 5, HEAD = 4, HIP_X = 7 };
    static const cog_color skin = {255, 204, 160, 255}, hair = {92, 52, 30, 255}, shirt = {222, 60, 60, 255},
                           eye = {30, 30, 40, 255};
    float phase = 6.2831853f * (float)i / RUN_FRAMES;
    // The near leg's swing, the far one's opposite; a leg swinging forward lifts its foot by bending its knee. The
    // frame is as tall as the lower foot needs.
    float swing = 0.6f * cosf(phase);
    leg near = swing_leg(swing, fmaxf(0, -sinf(phase))), far = swing_leg(-swing, fmaxf(0, sinf(phase)));
    int below = near.foot_y > far.foot_y ? near.foot_y : far.foot_y;
    int height = HEAD + TORSO + below + 1, hip_y = height - 1 - below, shoulder_y = hip_y - TORSO + 1;
    cog_color pixels[32 * WIDTH] = {};
    canvas c = {pixels, WIDTH, height};
    // The far arm and leg first, then the body, then the near ones over it.
    draw_limbs(c, false, HIP_X, hip_y, shoulder_y, -swing, far);
    for (int y = shoulder_y - 1; y <= hip_y; y++) line(c, HIP_X - 1, y, HIP_X + 1, y, shirt);
    for (int y = 0; y < HEAD; y++) line(c, HIP_X - 1, y, HIP_X + 2, y, y == 0 ? hair : skin);
    plot(c, HIP_X - 1, 1, hair);
    plot(c, HIP_X + 2, 1, eye);
    draw_limbs(c, true, HIP_X, hip_y, shoulder_y, swing, near);
    return insert(res, c, &(cog_gfx_sprite_desc){.pivot = {0, -0.5f}});
}

// The sheet's loader: draws and inserts each frame into its sub-id, then creates the flipbook of them into the sheet's
// own handle, which waits until they are placed. On a reload after device loss, the same calls refill what was lost.
static void load_run_sheet(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    cog_gfx_sprite frames[RUN_FRAMES];
    for (int i = 0; i < RUN_FRAMES; i++) {
        char sub_id[64];
        snprintf(sub_id, sizeof sub_id, RUN_SHEET "#frame/%d", i);
        frames[i] = insert_run_frame(core_api->resource_id(sub_id), i);
    }
    scene_api->animation_create_flipbook(res, frames, RUN_FRAMES, run_durations, 0);
}

// ---- the panel: an image, its 9-slice in its traits

#define PANEL "panel.png"

// A loader of sprites: the image into the atlas, as its traits describe it. cog has none, since only a game knows its
// atlases.
static void load_sprite(void *, cog_resource res, const char *id, cog_bytes file, cog_bytes traits, bool) {
    cog_gfx_sprite_desc desc = {};
    if (gfx_api->sprite_read_traits(res, id, traits, &desc)) gfx_api->atlas_insert_image(res, atlas, file, &desc);
}

// ---- the star and its halo: an image, and its distance field made as it loads

#define STAR "star.png"
#define STAR_FIELD STAR "#field"

// How far the star's field reaches past it, in its design pixels, as much as its halo needs.
static const float HALO_SPREAD = 10;
// The same in its image's own pixels, fewer where the image is shrunk. Static, so it outlives the transform that reads
// it, whatever becomes of the sprite.
static float field_spread;

// The fields' atlas: distances in one channel, sampled linearly so they stay smooth between its pixels.
static cog_gfx_atlas fields;

// The star's loader: the image into the atlas, under its own id, and its distance field into the fields', under a
// sub-id, at twice the image's scale, since a field's pixel covers 2 by 2 of the image's. On a reload after device
// loss, the same calls refill both.
static void load_star(void *, cog_resource res, const char *id, cog_bytes file, cog_bytes traits, bool reload) {
    cog_gfx_sprite_desc desc = {.scale = 1};
    if (!gfx_api->sprite_read_traits(res, id, traits, &desc)) return;
    gfx_api->atlas_insert_image(res, atlas, file, &desc);
    // A transform may still be reading it at a reload, and it is the same then.
    if (!reload) field_spread = HALO_SPREAD / desc.scale;
    gfx_api->atlas_insert_image_transformed(core_api->resource_id(STAR_FIELD), fields, file, gfx_api->image_make_sdf,
                                            &field_spread, &(cog_gfx_sprite_desc){.scale = 2 * desc.scale});
}

// The halo: how far each of its fragments is from the star's outline, in the star's design pixels, read from its field;
// blue fading out from the outline to a reach that swells and shrinks, and a light line beside it. SPREAD is
// HALO_SPREAD.
static const char halo_wgsl[] =
    "#include cog:wgsl/scene\n"
    "#include cog:wgsl/sprite\n"
    "#const SPREAD=1\n"
    "struct Fragment {\n"
    "    @builtin(position) position: vec4f,\n"
    "    @location(0) uv: vec2f,\n"
    "    @location(1) @interpolate(flat) instance: u32,\n"
    "}\n"
    "@vertex fn vs_color(@builtin(instance_index) instance: u32, @location(0) position: vec3f,\n"
    "                    @location(2) uv: vec2f) -> Fragment {\n"
    "    let at = cog_sprite_position(instance, position);\n"
    "    return Fragment(scene.projection * scene.view * cog_world(instance) * vec4f(at, 1.0), uv, instance);\n"
    "}\n"
    "@fragment fn fs_color(in: Fragment) -> @location(0) vec4f {\n"
    "    // Above 0 inside the star, below 0 outside it.\n"
    "    let distance = (cog_sprite_sample(in.instance, in.uv).r * 255.0 / 128.0 - 1.0) * f32(SPREAD);\n"
    "    let reach = f32(SPREAD) * (0.75 + 0.2 * sin(scene.time * 2.0));\n"
    "    let glow = smoothstep(-reach, 0.0, distance);\n"
    "    let line = smoothstep(-1.75, -1.25, distance);\n"
    "    let tint = cog_sprite_color(cog_sprite(in.instance));\n"
    "    return vec4f(mix(tint.rgb, vec3f(0.8, 0.95, 1.0), line), tint.a * max(0.8 * glow, line));\n"
    "}\n";

// ---- the dissolve: a custom sprite material extending the sprite with fields of its own

// The dissolve's own fields, its instance component, as WGSL lays out Dissolve: the pace and phase of its crumbling,
// which the shader times from the scene's clock.
typedef struct dissolve_fields {
    float pace, phase;
} dissolve_fields;

// How far the sprite has crumbled, from its fields and the scene's time: below 0 whole, 1 and above gone. Each of the
// sprite's pixels goes once the amount passes its own noise, the ones about to go glowing, so the edge moves across the
// sprite.
static const char dissolve_wgsl[] =
    "#include cog:wgsl/scene\n"
    "#include cog:wgsl/sprite\n"
    "struct Dissolve { pace: f32, phase: f32 }\n"
    "@group(0) @binding(2) var<storage> instances: array<Dissolve>;\n"
    "struct Fragment {\n"
    "    @builtin(position) position: vec4f,\n"
    "    @location(0) uv: vec2f,\n"
    "    @location(1) @interpolate(flat) instance: u32,\n"
    "}\n"
    "@vertex fn vs_color(@builtin(instance_index) instance: u32, @location(0) position: vec3f,\n"
    "                    @location(2) uv: vec2f) -> Fragment {\n"
    "    let at = cog_sprite_position(instance, position);\n"
    "    return Fragment(scene.projection * scene.view * cog_world(instance) * vec4f(at, 1.0), uv, instance);\n"
    "}\n"
    "fn noise(pixel: vec2f) -> f32 {\n"
    "    return fract(sin(dot(floor(pixel), vec2f(12.9898, 78.233))) * 43758.5453);\n"
    "}\n"
    "@fragment fn fs_color(in: Fragment) -> @location(0) vec4f {\n"
    "    let dissolve = instances[cog_slot(in.instance)];\n"
    "    let amount = 1.2 * (0.5 - 0.5 * cos(scene.time * dissolve.pace + dissolve.phase)) - 0.15;\n"
    "    let color = cog_sprite_sample(in.instance, in.uv)\n"
    "              * cog_sprite_color(cog_sprite(in.instance));\n"
    "    let pixel = cog_sprite_pixel(cog_sprite_frame(in.instance), in.uv).xy;\n"
    "    let n = noise(pixel);\n"
    "    if n < amount { discard; }\n"
    "    if n < amount + 0.12 { return vec4f(1.0, 0.35, 0.05, color.a); }\n"
    "    return color;\n"
    "}\n";

// ---- the frame: every call into cog an update makes is counted, as a binding pays for each crossing of its border

static uint32_t calls;   // into cog at this update so far
#define CALL(...) (calls++, __VA_ARGS__)

// cog's random numbers are a call each, so the waves' many come from the example's own: xorshift32.
static uint32_t random_state = 1569;

static float random_between(float min, float max) {
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return min + (max - min) * (float)(random_state >> 8) / (float)(1u << 24);
}

static cog_world world;
static cog_scene scene;
static cog_entity camera;
static cog_size framed;   // the window's size the camera was last fitted to

// The game's own component: a velocity, in art pixels a second, on every walker: the sparks, the critters and the
// runner.
static cog_component velocity_component;
// The walk: each walker moved by its velocity, bouncing off the walkers' area's sides.
static cog_query walkers;

// The walkers' area, in art pixels: their centres stay between the view's sides and between the ground strip and the
// view's top. The critters and the runner, with no velocity along Y, only turn at its sides.
enum { GROUND_TOP = -76, WALK_SIDE = VIEW_WIDTH / 2 - 8, WALK_BOTTOM = GROUND_TOP + 6, WALK_TOP = VIEW_HEIGHT / 2 - 6 };

// Depths, back to front: the halo, the panels and the ground strip, the sparks, the critters, the star and the runner,
// then the dissolving ones, so the atlas's sprites are one run of a material and the dissolving ones another.
static const float GLOWING = -4, BACK = -3, DRIFTING = -2, WALKING = -1, FRONT = 0;

// A transform at x, y, z, mirrored for a negative x_scale.
static cog_transform placed(float x, float y, float z, float x_scale) {
    return (cog_transform){{x, y, z}, cog_quat_identity(), {x_scale, 1, 1}};
}

// The waves: WAVES of WAVE sparks at most, the newest replacing the oldest, one every WAVE_SECONDS.
enum { WAVE = 400, WAVES = 8 };
static const float WAVE_SECONDS = 1.5f;
static cog_entity waves[WAVES][WAVE];
static uint32_t wave_count;   // waves spawned
static cog_gfx_sprite spark;

static const cog_color tints[] = {{255, 120, 120, 255}, {255, 200, 90, 255}, {140, 230, 120, 255},
                                  {110, 200, 255, 255}, {200, 140, 255, 255}, WHITE};
enum { TINTS = sizeof tints / sizeof tints[0] };

// The sprites besides the waves: the crowd, the panels, the ground strip, the star, its halo, the runner and the
// dissolving ones.
enum { CROWD = 40, FIXED = CROWD + 10 };

// Records the next wave into buffer: WAVE sparks bursting out from one point, each its own way and tint, and the
// oldest wave's destruction where WAVES are out.
static void record_wave(cog_command_buffer buffer) {
    static cog_transform transforms[WAVE];
    static cog_sprite sprites[WAVE];
    static cog_vec2 velocities[WAVE];
    float x = random_between(-WALK_SIDE, WALK_SIDE), y = random_between(WALK_BOTTOM, WALK_TOP);
    for (int i = 0; i < WAVE; i++) {
        float angle = random_between(0, 6.2831853f), speed = random_between(10, 40);
        velocities[i] = (cog_vec2){speed * cosf(angle), speed * sinf(angle)};
        transforms[i] = placed(x, y, DRIFTING, 1);
        sprites[i] = (cog_sprite){spark, {0, 0}, tints[(int)random_between(0, TINTS)]};
    }
    cog_entity *wave = waves[wave_count % WAVES];
    if (wave_count >= WAVES) CALL(ecs_api->command_buffer_destroy_entities(buffer, wave, WAVE));
    const cog_component components[] = {scene_api->transform_component(), scene_api->sprite_component(), velocity_component};
    const void *const values[] = {transforms, sprites, velocities};
    CALL(ecs_api->command_buffer_create_entities(buffer, WAVE, components, values, 3, wave));
    wave_count++;
}

static cog_entity runner;
enum { RUNNER_PACE = 70 };   // art pixels a second at the run cycle's speed 1
static cog_animation run;
static uint32_t runner_frame;   // the frame shown at the last update
static float seconds;           // the updates' time

static void update(void *) {
    const float step = 1.0f / RATE;
    uint32_t last = calls;   // the last update's calls into cog
    calls = 0;
    seconds += step;

    // The largest whole zoom at which the view fits the window, so every art pixel is a square of screen pixels: the
    // camera shows the window's height over the zoom, in art pixels.
    cog_size window = CALL(platform_api->get_window_size());
    if (window.w != framed.w || window.h != framed.h) {
        framed = window;
        int zoom = (int)fminf((float)window.w / VIEW_WIDTH, (float)window.h / VIEW_HEIGHT);
        cog_camera *shown = CALL(ecs_api->entity_write(world, camera, scene_api->camera_component()));
        shown->height = (float)window.h / (float)(zoom < 1 ? 1 : zoom);
    }

    // The runner's speed eases between 0.4 and 1.6 every 8 seconds; its legs and its pace keep together.
    float speed = 1 + 0.6f * sinf(6.2831853f * seconds / 8);
    CALL(scene_api->animation_set_speed(scene, runner, speed));
    cog_vec2 *pace = CALL(ecs_api->entity_write(world, runner, velocity_component));
    pace->x = copysignf(RUNNER_PACE * speed, pace->x);

    // One walk moves every walker, turning the ones that pass a side of their area back, mirrored to face their way.
    uint32_t chunk_count;
    cog_chunk *chunks = CALL(ecs_api->query_chunks(walkers, &chunk_count));
    for (cog_chunk *chunk = chunks; chunk < chunks + chunk_count; chunk++) {
        cog_transform *transforms = cog_chunk_column(chunk, 0);
        cog_vec2 *velocities = cog_chunk_column(chunk, 1);
        for (uint32_t row = 0; row < chunk->count; row++) {
            cog_vec3 *at = &transforms[row].position;
            cog_vec2 *velocity = &velocities[row];
            at->x += velocity->x * step;
            at->y += velocity->y * step;
            if ((at->x < -WALK_SIDE && velocity->x < 0) || (at->x > WALK_SIDE && velocity->x > 0)) {
                velocity->x = -velocity->x;
                transforms[row].scale.x = velocity->x < 0 ? -1 : 1;
            }
            if ((at->y < WALK_BOTTOM && velocity->y < 0) || (at->y > WALK_TOP && velocity->y > 0))
                velocity->y = -velocity->y;
        }
    }

    // A wave through one buffer, now and then; one drain applies it, and one update derives what drawing needs.
    bool spawning = seconds >= WAVE_SECONDS * (float)wave_count;
    if (spawning) {
        cog_command_buffer buffer = CALL(ecs_api->world_get_command_buffer(world));
        record_wave(buffer);
        CALL(ecs_api->world_submit(world, buffer));
    }
    CALL(ecs_api->world_drain_buffers(world));
    CALL(scene_api->update(scene));

    // Footfalls, from the frame shown at this update's time into the cycle: 0 until the run cycle is ready.
    float time = CALL(scene_api->animation_get_time(scene, runner));
    uint32_t frame = CALL(scene_api->animation_get_flipbook_frame(run, time));
    if (frame != runner_frame && (frame == FOOT_DOWN_A || frame == FOOT_DOWN_B))
        CALL(core_api->log(COG_LOG_INFO, "run cycle: foot down, frame %u at %.3f s into the cycle, speed %.2f", frame, time,
                 speed));
    runner_frame = frame;

    // The count, shown and, once a wave, logged.
    uint32_t alive = FIXED + WAVE * (wave_count < WAVES ? wave_count : WAVES);
    char text[64];
    snprintf(text, sizeof text, "%u sprites, %u calls into cog an update", alive, last);
    CALL(scene_api->debug_text_2d(scene, (cog_vec2){8, 8}, text, WHITE, 0));
    if (spawning)
        CALL(core_api->log(COG_LOG_INFO, "wave %u: %u sprites, %u calls into cog at the last update", wave_count, alive, last));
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
    platform_api->set_window_title("cog: sprites and flipbooks");
    platform_api->set_update_rate(RATE, 0);

    atlas = gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){
        .format = COG_GFX_FORMAT_RGBA8_SRGB, .filter = COG_GFX_FILTER_NEAREST});
    fields = gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_R8});
    spark = make_spark();
    cog_gfx_sprite critter = make_critter(), ground = make_ground();

    // The sheet's loader, then its first frame and its animation by id, while they still load.
    core_api->loader_register(RUN_SHEET, 0, load_run_sheet, nullptr);
    cog_gfx_sprite standing = gfx_api->sprite_get(RUN_SHEET "#frame/0");
    run = scene_api->animation_get(RUN_SHEET);

    // The images and their traits, packed at build time from data/, the web's versions in the web's pack.
    fs_api->mount_read_only(fs_api->create_pack("data.pack"), "", 10);
    core_api->loader_register(PANEL, COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS, load_sprite, nullptr);
    cog_gfx_sprite panel = gfx_api->sprite_get(PANEL);
    // The star, and its field, which its loader makes with it.
    core_api->loader_register(STAR, COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS, load_star, nullptr);
    cog_gfx_sprite star = gfx_api->sprite_get(STAR), star_field = gfx_api->sprite_get(STAR_FIELD);

    world = ecs_api->world_create();
    scene = scene_api->create(world);
    velocity_component = ecs_api->component_register("velocity", sizeof(cog_vec2));
    walkers = ecs_api->query_create(world, (cog_term[]){{scene_api->transform_component(), 0}, {velocity_component, 0}}, 2);

    // The dissolve binds nothing: scene binds each sprite's atlas in group 3, which cog:wgsl/sprite reads.
    cog_component dissolve_component = ecs_api->component_register("dissolve", sizeof(dissolve_fields));
    cog_material dissolve = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){
        .shader = gfx_api->shader_create(core_api->new_resource_id(), dissolve_wgsl, nullptr, 0),
        .blend = COG_GFX_BLEND_ALPHA, .no_depth_write = true, .instance_component = dissolve_component});

    char spread_define[32];
    snprintf(spread_define, sizeof spread_define, "SPREAD=%d", (int)HALO_SPREAD);
    cog_material halo = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){
        .shader = gfx_api->shader_create(core_api->new_resource_id(), halo_wgsl, (const char *[]){spread_define}, 1),
        .blend = COG_GFX_BLEND_ALPHA, .no_depth_write = true});

    // Everything but the waves, through one buffer. One unit is one art pixel, the origin at the window's centre, +Y up,
    // once the first update gives the camera its height.
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_camera view = {.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = {30, 34, 52, 255}};
    ecs_api->command_buffer_create_entities(buffer, 1, (cog_component[]){scene_api->camera_component()}, (const void *[]){&view}, 1,
                                            &camera);

    // The panels and the ground strip, behind the rest, and the star.
    cog_transform transforms[] = {placed(-120, -14, BACK, 1), placed(-20, -14, BACK, 1), placed(0, -80, BACK, 1),
                                  placed(36, -28, WALKING, 1)};
    cog_sprite sprites[] = {{panel, {128, 40}, WHITE},
                            {panel, {48, 72}, WHITE},
                            {ground, {VIEW_WIDTH, 8}, WHITE},
                            {star, {0, 0}, WHITE}};
    ecs_api->command_buffer_create_entities(buffer, 4, (cog_component[]){scene_api->transform_component(), scene_api->sprite_component()},
                                            (const void *[]){transforms, sprites}, 2, nullptr);

    // The star's halo, behind it: the field at its own design size, which is the star's and the spread past every side,
    // and, both pivots at their centres, in the same place.
    cog_transform halo_transform = placed(36, -28, GLOWING, 1);
    cog_sprite halo_sprite = {star_field, {0, 0}, {70, 150, 255, 255}};
    ecs_api->command_buffer_create_entities(
        buffer, 1, (cog_component[]){scene_api->transform_component(), scene_api->sprite_component(), scene_api->material_component()},
        (const void *[]){&halo_transform, &halo_sprite, &halo}, 3, nullptr);

    // The crowd walks across the top, each critter its own way, at its own pace.
    cog_transform crowd_transforms[CROWD];
    cog_sprite crowd_sprites[CROWD];
    cog_vec2 crowd_velocities[CROWD];
    for (int i = 0; i < CROWD; i++) {
        float speed = random_between(10, 36) * (random_between(0, 1) < 0.5f ? -1 : 1);
        crowd_velocities[i] = (cog_vec2){speed, 0};
        crowd_transforms[i] =
            placed(random_between(-WALK_SIDE, WALK_SIDE), random_between(30, 100), WALKING, speed < 0 ? -1 : 1);
        crowd_sprites[i] = (cog_sprite){critter, {0, 0}, tints[i % TINTS]};
    }
    ecs_api->command_buffer_create_entities(
        buffer, CROWD, (cog_component[]){scene_api->transform_component(), scene_api->sprite_component(), velocity_component},
        (const void *[]){crowd_transforms, crowd_sprites, crowd_velocities}, 3, nullptr);

    // The runner stands on the ground strip's top, showing its first frame once placed, then the run cycle once ready,
    // walked by the walk at the run cycle's pace.
    cog_transform runner_transform = placed(0, GROUND_TOP, WALKING, 1);
    cog_sprite runner_sprite = {standing, {0, 0}, WHITE};
    cog_vec2 runner_velocity = {RUNNER_PACE, 0};
    ecs_api->command_buffer_create_entities(
        buffer, 1, (cog_component[]){scene_api->transform_component(), scene_api->sprite_component(), velocity_component},
        (const void *[]){&runner_transform, &runner_sprite, &runner_velocity}, 3, &runner);

    // The dissolving ones, in front: three critters and a runner, each crumbling at its own pace.
    enum { DISSOLVING = 4 };
    cog_transform dissolving_transforms[DISSOLVING];
    cog_sprite dissolving_sprites[DISSOLVING];
    cog_material materials[DISSOLVING];
    dissolve_fields fields[DISSOLVING];
    for (int i = 0; i < DISSOLVING; i++) {
        bool running = i == DISSOLVING - 1;
        dissolving_transforms[i] = placed(running ? 176 : 80 + 32 * (float)i, running ? -20 : -10, FRONT, 1);
        dissolving_sprites[i] = (cog_sprite){running ? standing : critter, {0, 0},
                                             running ? WHITE : tints[i + 2]};
        materials[i] = dissolve;
        fields[i] = (dissolve_fields){0.9f + 0.25f * (float)i, (float)i};
    }
    cog_entity dissolving[DISSOLVING];
    ecs_api->command_buffer_create_entities(buffer, DISSOLVING,
                                            (cog_component[]){scene_api->transform_component(), scene_api->sprite_component(),
                                                         scene_api->material_component(), dissolve_component},
                                       (const void *[]){dissolving_transforms, dissolving_sprites, materials, fields},
                                       4, dissolving);

    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    scene_api->animation_play(scene, runner, run, true, 0);
    scene_api->animation_play(scene, dissolving[DISSOLVING - 1], run, true, 0);

    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
