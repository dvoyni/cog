// The sprites and flipbooks example: one window, a pixel-perfect orthographic camera, and one atlas whose sprites are
// all made from pixels in code, so it reads no files. Everything is pixel art at a whole-number zoom, as large as fits
// the window. It is drawn by the default render, since it sets no render callback of its own. What to look for:
//
// - A crowd of 40 critters across the top, each tinted its own colour, walking left or right and mirrored to face the
//   way it walks (a negative node scale), turning at the window's sides. Their pixels stay square and sharp.
// - A 9-slice panel at the left, stretched to a wide size and a tall one: its rounded corners, their light rivets and
//   its gold frame keep their pixel size in both, and only its edges and middle stretch.
// - A grass and dirt tile wrapped along the ground strip at the bottom, repeating at its own pixel size with no seam.
// - At the right, three critters and a runner under a custom sprite material, a dissolve: each crumbles away pixel by
//   pixel behind a glowing orange edge and comes back, at its own pace. The runner shows that a custom material plays a
//   flipbook unchanged.
// - A runner on the ground strip playing a run cycle, a flipbook of 8 frames of uneven durations and sizes, standing on
//   its feet in each. Its speed eases from 0.4 to 1.6 times and back every 8 seconds, its legs and its pace along the
//   strip together, and it turns at the strip's ends. Each time a foot lands, frames 0 and 4, the log reads
//   "run cycle: foot down, frame <n> at <s> s into the cycle, speed <x>".
// - Every node above but the dissolving ones shares the atlas's sprite material, the runner too, so they draw as one
//   instanced draw; the four dissolving ones share theirs, and draw as a second.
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

// Updates per second; each moves the scene on by one step of 1/RATE seconds.
enum { RATE = 60 };

// The world in art pixels, +Y up, the origin at the window's centre; the zoom makes it as large as fits the window.
enum { VIEW_WIDTH = 400, VIEW_HEIGHT = 225 };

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
    return cog_gfx_atlas_insert(res, atlas, (cog_bytes){c.pixels, (size_t)(c.w * c.h) * sizeof(cog_color)},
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
    return insert(cog_new_resource_id(), c, desc);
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

// A 24 by 24 panel whose 6-pixel border keeps its size: a dark outline with rounded corners, a gold frame with a light
// rivet in each corner, and a deep blue middle.
static cog_gfx_sprite make_panel(void) {
    enum { SIZE = 24, LAST = SIZE - 1 };
    static const cog_color outline = {36, 26, 54, 255}, gold = {232, 176, 56, 255}, rivet = {255, 244, 208, 255},
                           middle = {40, 54, 112, 235};
    cog_color pixels[SIZE * SIZE] = {};
    canvas c = {pixels, SIZE, SIZE};
    for (int y = 0; y < SIZE; y++)
        for (int x = 0; x < SIZE; x++) {
            int from_x = x < LAST - x ? x : LAST - x, from_y = y < LAST - y ? y : LAST - y;
            int edge = from_x < from_y ? from_x : from_y;
            if (from_x + from_y == 0) continue;   // the rounded corner's outer pixel, left clear
            plot(c, x, y, from_x + from_y == 1                                  ? outline
                          : from_x >= 1 && from_x <= 2 && from_y >= 1 && from_y <= 2 ? rivet
                          : edge == 0 || edge == 3                                ? outline
                          : edge < 3                                              ? gold
                                                                                  : middle);
        }
    return insert(cog_new_resource_id(), c, &(cog_gfx_sprite_desc){.nine_slice = {6, 6, 6, 6}});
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
static void load_run_sheet(void *, cog_resource res, const char *, cog_bytes, bool) {
    cog_gfx_sprite frames[RUN_FRAMES];
    for (int i = 0; i < RUN_FRAMES; i++) {
        char sub_id[64];
        snprintf(sub_id, sizeof sub_id, RUN_SHEET "#frame/%d", i);
        frames[i] = insert_run_frame(cog_resource_id(sub_id), i);
    }
    cog_animation_create_flipbook(res, frames, RUN_FRAMES, run_durations, 0);
}

// ---- the dissolve: a custom sprite material extending the sprite with a field of its own

// CogSprite followed by how far the sprite has crumbled: below 0 whole, 1 and above gone. Each of the sprite's pixels
// goes once the amount passes its own noise, the ones about to go glowing, so the edge moves across the sprite.
static const char dissolve_wgsl[] =
    "#include cog:wgsl/scene\n"
    "#include cog:wgsl/sprite\n"
    "struct Dissolve { sprite: CogSprite, amount: f32 }\n"
    "@group(0) @binding(2) var<storage> instances: array<Dissolve>;\n"
    "@group(1) @binding(0) var atlas_texture: texture_2d_array<f32>;\n"
    "@group(1) @binding(1) var atlas_sampler: sampler;\n"
    "struct Fragment {\n"
    "    @builtin(position) position: vec4f,\n"
    "    @location(0) uv: vec2f,\n"
    "    @location(1) @interpolate(flat) instance: u32,\n"
    "}\n"
    "@vertex fn vs_color(@builtin(instance_index) instance: u32, @location(0) position: vec3f,\n"
    "                    @location(2) uv: vec2f) -> Fragment {\n"
    "    let at = cog_sprite_position(instances[cog_slot(instance)].sprite, position);\n"
    "    return Fragment(scene.projection * scene.view * cog_world(instance) * vec4f(at, 1.0), uv, instance);\n"
    "}\n"
    "fn noise(pixel: vec2f) -> f32 {\n"
    "    return fract(sin(dot(floor(pixel), vec2f(12.9898, 78.233))) * 43758.5453);\n"
    "}\n"
    "@fragment fn fs_color(in: Fragment) -> @location(0) vec4f {\n"
    "    let dissolve = instances[cog_slot(in.instance)];\n"
    "    let color = cog_sprite_sample(dissolve.sprite, in.uv, atlas_texture, atlas_sampler)\n"
    "              * cog_sprite_color(dissolve.sprite);\n"
    "    let shown = cog_sprite_frame(dissolve.sprite);\n"
    "    let pixel = cog_sprite_pixel(shown, in.uv, shown.uv.zw * vec2f(textureDimensions(atlas_texture))).xy;\n"
    "    let n = noise(pixel);\n"
    "    if n < dissolve.amount { discard; }\n"
    "    if n < dissolve.amount + 0.12 { return vec4f(1.0, 0.35, 0.05, color.a); }\n"
    "    return color;\n"
    "}\n";

// The dissolve's own field, after the sprite's part of the instance data, padded as WGSL lays out Dissolve.
typedef struct dissolve_fields {
    float amount;
    float padding[3];
} dissolve_fields;

// ---- the scene

static cog_legacy_node stage;   // scaled by the zoom; everything else is under it
static int zoom;

// Something walking along X and turning at either end of its way: its node, its place in art pixels, and its direction,
// 1 walking right and -1 left.
typedef struct walker {
    cog_legacy_node node;
    float x, y, direction;
} walker;

// The crowd's walkers and their speeds, in art pixels a second; they turn at the view's sides.
enum { CROWD = 40, CROWD_TURN = VIEW_WIDTH / 2 - 8 };
static struct {
    walker walker;
    float speed;
} crowd[CROWD];

enum { DISSOLVING = 4 };
static cog_legacy_node dissolving[DISSOLVING];

static cog_animation run;
// The runner runs on the ground strip's top, turning short of its ends.
enum { RUNNER_TURN = 180, GROUND_TOP = -76 };
static walker runner = {.y = GROUND_TOP, .direction = 1};
static uint32_t runner_frame;   // the frame shown at the last update
static float seconds;           // the updates' time

// A sprite node under stage at x, y, drawing sprite at size ({0, 0} its pixel size), under material unless {0}.
static cog_legacy_node sprite_node(cog_gfx_sprite sprite, cog_vec2 size, float x, float y, cog_material material) {
    cog_legacy_node node = cog_legacy_node_create(cog_legacy_node_get_scene(stage), stage);
    if (material.id) cog_legacy_node_set_material(node, material);   // before the sprite, so the sprite keeps it
    cog_legacy_node_set_sprite(node, sprite, size);
    cog_legacy_node_set_position(node, (cog_vec3){x, y, 0});
    return node;
}

// Faces a walker the way it walks, mirrored by a negative scale walking left.
static void face(const walker *w) {
    cog_legacy_node_set_scale(w->node, (cog_vec3){w->direction, 1, 1});
}

// Moves a walker on by pixels, turning it where it passes turn either side of the middle, and places its node on a whole
// art pixel.
static void walk(walker *w, float pixels, float turn) {
    w->x += w->direction * pixels;
    if (fabsf(w->x) > turn) {
        w->x = copysignf(turn, w->x);
        w->direction = -w->direction;
        face(w);
    }
    cog_legacy_node_set_position(w->node, (cog_vec3){roundf(w->x), w->y, 0});
}

static void update(void *) {
    const float step = 1.0f / RATE;
    seconds += step;

    // The largest whole zoom at which the view fits the window, so every art pixel is a square of screen pixels.
    cog_size window = cog_get_window_size();
    int fits = (int)fminf((float)window.w / VIEW_WIDTH, (float)window.h / VIEW_HEIGHT);
    if (fits < 1) fits = 1;
    if (fits != zoom) {
        zoom = fits;
        cog_legacy_node_set_scale(stage, (cog_vec3){(float)zoom, (float)zoom, 1});
    }

    // The crowd walks, turning at the sides, placed on whole art pixels.
    for (int i = 0; i < CROWD; i++) walk(&crowd[i].walker, crowd[i].speed * step, CROWD_TURN);

    // The dissolving ones crumble and come back, each at its own pace.
    for (int i = 0; i < DISSOLVING; i++) {
        float wave = 0.5f - 0.5f * cosf(seconds * (0.9f + 0.25f * (float)i) + (float)i);
        dissolve_fields fields = {1.2f * wave - 0.15f, {}};
        cog_legacy_node_set_material_instance_data(dissolving[i], COG_SPRITE_INSTANCE_SIZE, COG_BYTES(fields));
    }

    // The runner's speed eases between 0.4 and 1.6 every 8 seconds; its legs and its pace keep together.
    float speed = 1 + 0.6f * sinf(6.2831853f * seconds / 8);
    cog_legacy_node_set_animation_speed(runner.node, speed);
    walk(&runner, 70 * speed * step, RUNNER_TURN);

    // Footfalls, from the frame shown at this update's time into the cycle: 0 until the run cycle is ready.
    float time = cog_legacy_node_get_animation_time(runner.node);
    uint32_t frame = cog_animation_get_flipbook_frame(run, time);
    if (frame != runner_frame && (frame == FOOT_DOWN_A || frame == FOOT_DOWN_B))
        cog_log(COG_LOG_INFO, "run cycle: foot down, frame %u at %.3f s into the cycle, speed %.2f", frame, time, speed);
    runner_frame = frame;
}

int main(void) {
    cog_set_window_title("cog: sprites and flipbooks");
    cog_set_update_rate(RATE, 0);

    atlas = cog_gfx_atlas_create(cog_new_resource_id(), &(cog_gfx_atlas_desc){
        .format = COG_GFX_FORMAT_RGBA8_SRGB, .filter = COG_GFX_FILTER_NEAREST});
    cog_gfx_sprite critter = make_critter(), panel = make_panel(), ground = make_ground();

    // The sheet's loader, then its first frame and its animation by id, while they still load.
    cog_on_resource_request(RUN_SHEET, false, load_run_sheet, nullptr);
    cog_gfx_sprite standing = cog_gfx_sprite_get(RUN_SHEET "#frame/0");
    run = cog_animation_get(RUN_SHEET);

    // One unit is one screen pixel, the origin at the window's centre, +Y up; the stage scales art pixels by the zoom.
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node_set_camera(cog_legacy_node_create(scene, (cog_legacy_node){}),
                        &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = {30, 34, 52, 255}});
    stage = cog_legacy_node_create(scene, (cog_legacy_node){});

    // Nodes at one depth draw in the order they were made, and a run of one material is one draw: so the crowd, the
    // panels, the ground and the runner, all of the atlas's sprite material, come first and draw as one, and the
    // dissolving ones last, as another.
    static const cog_color tints[] = {{255, 120, 120, 255}, {255, 200, 90, 255}, {140, 230, 120, 255},
                                      {110, 200, 255, 255}, {200, 140, 255, 255}, {255, 255, 255, 255}};
    cog_rng rng = cog_rng_seed(1569);
    for (int i = 0; i < CROWD; i++) {
        walker *w = &crowd[i].walker;
        w->x = (float)cog_rng_range(&rng, -CROWD_TURN, CROWD_TURN);
        w->y = (float)cog_rng_range(&rng, 30, 100);
        w->direction = cog_rng_range(&rng, 0, 1) ? 1 : -1;
        crowd[i].speed = (float)cog_rng_range(&rng, 10, 36);
        w->node = sprite_node(critter, (cog_vec2){0, 0}, w->x, w->y, (cog_material){});
        cog_legacy_node_set_sprite_color(w->node, tints[i % (sizeof tints / sizeof tints[0])]);
        face(w);
    }

    sprite_node(panel, (cog_vec2){128, 40}, -120, -14, (cog_material){});
    sprite_node(panel, (cog_vec2){48, 72}, -20, -14, (cog_material){});
    sprite_node(ground, (cog_vec2){384, 8}, 0, -80, (cog_material){});

    // The runner stands on the ground strip's top, showing its first frame once placed, then the run cycle once ready.
    runner.node = sprite_node(standing, (cog_vec2){0, 0}, runner.x, runner.y, (cog_material){});
    cog_legacy_node_play_animation(runner.node, run, true, 0);

    // The dissolve binds the atlas itself, as a custom sprite material does.
    cog_material dissolve = cog_material_create(cog_new_resource_id(), &(cog_material_desc){
        .shader = cog_gfx_shader_create(cog_new_resource_id(), dissolve_wgsl, nullptr, 0),
        .blend = COG_GFX_BLEND_ALPHA, .no_depth_write = true,
        .instance_component = cog_component_register("dissolve", COG_SPRITE_INSTANCE_SIZE + sizeof(dissolve_fields))});
    cog_material_set_binding(dissolve, "atlas_texture", (cog_gfx_bind){.texture = cog_gfx_atlas_get_texture(atlas)});
    cog_material_set_binding(dissolve, "atlas_sampler",
                             (cog_gfx_bind){.sampler = cog_gfx_sampler_get("cog:samplers/nearest_clamp")});
    for (int i = 0; i < DISSOLVING - 1; i++) {
        dissolving[i] = sprite_node(critter, (cog_vec2){0, 0}, 80 + 32 * (float)i, -10, dissolve);
        cog_legacy_node_set_sprite_color(dissolving[i], tints[i + 2]);
    }
    dissolving[DISSOLVING - 1] = sprite_node(standing, (cog_vec2){0, 0}, 176, -20, dissolve);
    cog_legacy_node_play_animation(dissolving[DISSOLVING - 1], run, true, 0);

    cog_on_update(update, nullptr);
    cog_run();
    return 0;
}
