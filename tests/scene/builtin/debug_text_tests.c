// Debug text (api.md, scene; architecture.md, Scene, Debug drawing): a NULL text refused, scene 0 ignored and a stale
// scene logged, from a job too, in this process; then, each in a child stepping an offscreen cog_test_run, an overlay
// drawn in its colour from its target pixel at 16 pixels per em and twice as large at a window scale of 2, world text
// at its position's pixel and of one size near and far, faint behind an opaque entity, the shapes' lifetimes, overlays
// placed in the target's pixels under a camera's viewport and kept to the debug layers, text from a job item whose
// buffer was freed at once, and text without the default font registered.

#include "gfx/builtin/gfx.h"
#include "platform/builtin/platform.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const cog_color white = {255, 255, 255, 255};

TEST(debug_text_given_a_null_text_does_nothing_sets_the_last_error_and_logs_it) {
    EXPECT_ERROR("scene_api->debug_text: text is NULL");
    EXPECT_ERROR("scene_api->debug_text_2d: text is NULL");
    cog_scene scene = scene_api->create(ecs_api->world_create());
    scene_api->debug_text(scene, (cog_vec3){0, 0, 0}, nullptr, white, 0);
    CHECK_EQ_STR("scene_api->debug_text: text is NULL", core_api->get_last_error());
    scene_api->debug_text_2d(scene, (cog_vec2){0, 0}, nullptr, white, 0);
    CHECK_EQ_STR("scene_api->debug_text_2d: text is NULL", core_api->get_last_error());
    scene_api->destroy(scene);
}

TEST(debug_text_on_scene_0_logs_nothing_and_keeps_the_last_error_even_with_a_null_text) {
    char before[256];
    snprintf(before, sizeof before, "%s", core_api->get_last_error());
    scene_api->debug_text((cog_scene){}, (cog_vec3){0, 0, 0}, "text", white, 0);
    scene_api->debug_text_2d((cog_scene){}, (cog_vec2){0, 0}, "text", white, 0);
    scene_api->debug_text((cog_scene){}, (cog_vec3){0, 0, 0}, nullptr, white, 0);
    scene_api->debug_text_2d((cog_scene){}, (cog_vec2){0, 0}, nullptr, white, 0);
    CHECK_EQ_STR(before, core_api->get_last_error());
}

static cog_scene stale;

// Writes both texts on the stale scene, from a job.
static bool write_on_stale(void *, uint32_t) {
    scene_api->debug_text(stale, (cog_vec3){0, 0, 0}, "text", white, 0);
    scene_api->debug_text_2d(stale, (cog_vec2){0, 0}, "text", white, 0);
    return true;
}

TEST(debug_text_on_a_stale_scene_is_logged_from_the_main_thread_and_from_jobs) {
    EXPECT_ERROR("scene_api->debug_text: scene 0x");
    EXPECT_ERROR("scene_api->debug_text_2d: scene 0x");
    stale = scene_api->create(ecs_api->world_create());
    scene_api->destroy(stale);
    write_on_stale(nullptr, 0);
    CHECK(strstr(core_api->get_last_error(), "scene_api->debug_text_2d: scene 0x"));
    CHECK(strstr(core_api->get_last_error(), " is stale"));
    for (int priority = 0; priority < 2; priority++) {
        cog_job job = core_api->job_run(write_on_stale, nullptr, 1, priority ? COG_JOB_BACKGROUND : COG_JOB_HIGH);
        core_api->job_wait(job);
        core_api->job_release(job);
    }
}

TEST(debug_text_with_seconds_not_a_finite_number_at_least_0_is_refused) {
    EXPECT_ERROR("scene_api->debug_text_2d: seconds is -1, not a finite number at least 0");
    cog_scene scene = scene_api->create(ecs_api->world_create());
    scene_api->debug_text_2d(scene, (cog_vec2){0, 0}, "text", white, -1);
    CHECK_EQ_STR("scene_api->debug_text_2d: seconds is -1, not a finite number at least 0", core_api->get_last_error());
    scene_api->destroy(scene);
}

#include "offscreen.h"

// ---- what the children share: a scene of a camera over black, the target read whole, and where the default font's
// glyphs land

static void set_camera(cog_camera camera) {
    camera.clear_color = (cog_color){0, 0, 0, 255};
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
}

static void make_debug_scene(cog_camera camera) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    set_camera(camera);
}

static const cog_camera orthographic = {.projection = COG_CAMERA_ORTHOGRAPHIC};

// The target as the last read drew it, its B, G, R and A bytes row by row from its top left.
static uint8_t drawn[target_width * target_height * 4];

// Steps until the next render's read of the target has landed, and keeps it in drawn.
static bool read_target(void) {
    if (!probe_step_until_read(__FILE__, __LINE__)) return false;
    cog_bytes data = gfx_api->readback_get_data(probe.readback);
    bool whole = data.size == sizeof drawn;
    if (whole) memcpy(drawn, data.ptr, sizeof drawn);
    gfx_api->readback_close(probe.readback);
    probe = (typeof(probe)){};
    return test_check(whole, __FILE__, __LINE__, "the whole target was read");
}

static const uint8_t *pixel_at(int32_t x, int32_t y) {
    return drawn + ((size_t)y * target_width + (size_t)x) * 4;
}

// A box of target pixels, from x0, y0 up to but not including x1, y1; empty where x1 is not past x0.
typedef struct box {
    int32_t x0, y0, x1, y1;
} box;

static const box whole_target = {0, 0, target_width, target_height};

// The box around the pixels inside area that drawn holds other than black: empty if none.
static box ink_in(box area) {
    box ink = {INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN};
    for (int32_t y = area.y0; y < area.y1; y++)
        for (int32_t x = area.x0; x < area.x1; x++) {
            const uint8_t *p = pixel_at(x, y);
            if (!p[0] && !p[1] && !p[2]) continue;
            ink = (box){x < ink.x0 ? x : ink.x0, y < ink.y0 ? y : ink.y0, x >= ink.x1 ? x + 1 : ink.x1,
                        y >= ink.y1 ? y + 1 : ink.y1};
        }
    return ink.x1 > ink.x0 ? ink : (box){};
}

static bool inside(box inner, box outer) {
    return inner.x0 >= outer.x0 && inner.y0 >= outer.y0 && inner.x1 <= outer.x1 && inner.y1 <= outer.y1;
}

// Debug text's em size at scale 1.
constexpr float em = 16;

// The default font's layout of text at size, its block's top left at the origin.
static uint32_t lay_out(const char *text, float size, cog_gfx_text_glyph *glyphs, uint32_t max) {
    cog_gfx_text_style style = {.size = size, .pivot = {-0.5f, 0.5f}};
    return gfx_api->font_layout_text(gfx_api->font_get("cog:fonts/default"), text, &style, glyphs, max);
}

// The target pixels the glyph quads of text at size cover with its top left at anchor, a target pixel: the box ink
// drawn for it must lie in.
static box quads_of(const char *text, float size, cog_vec2 anchor) {
    cog_gfx_text_glyph glyphs[16];
    uint32_t count = lay_out(text, size, glyphs, 16);
    float x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
    for (uint32_t i = 0; i < count; i++) {
        cog_rect r = glyphs[i].rect;
        x0 = fminf(x0, r.x), x1 = fmaxf(x1, r.x + r.w);
        y0 = fminf(y0, -(r.y + r.h)), y1 = fmaxf(y1, -r.y);
    }
    return (box){(int32_t)floorf(anchor.x + x0), (int32_t)floorf(anchor.y + y0), (int32_t)ceilf(anchor.x + x1),
                 (int32_t)ceilf(anchor.y + y1)};
}

// The coverage of the default font's glyph for codepoint at its raster size, 32, padded as SDF pads it, its rows from
// its top: drawn at 32 pixels to the em it lies pixel for pixel on its rect.
static cog_gfx_glyph_raster coverage_of(uint32_t codepoint) {
    cog_gfx_font_face how = cog_gfx_font_get_face(gfx_api->font_get("cog:fonts/default"));
    return cog_gfx_face_coverage(how.face, cog_gfx_face_glyph_index(how.face, codepoint), how.raster_size,
                                 cog_gfx_sdf_padding(how.spread));
}

// An H's points, as target pixels: the middle of its left stem and of the gap between its stems, a quarter of the way
// down its box, above its crossbar.
typedef struct h_points {
    int32_t stem[2], gap[2];
} h_points;

// The points of the index'th character, an H, of text at size pixels to the em, with its top left at anchor, a target
// pixel.
static h_points h_points_of(const char *text, uint32_t index, float size, cog_vec2 anchor) {
    cog_gfx_text_glyph glyphs[16];
    uint32_t count = lay_out(text, size, glyphs, 16);
    if (index >= count) return (h_points){};
    cog_rect rect = glyphs[index].rect;
    cog_gfx_glyph_raster raster = coverage_of('H');
    int32_t row = raster.size.h / 4, first = 0, last, second;
    const uint8_t *line = raster.pixels + (size_t)row * (size_t)raster.size.w;
    while (first < raster.size.w && line[first] < 128) first++;
    for (last = first; last + 1 < raster.size.w && line[last + 1] >= 128;) last++;
    for (second = last + 1; second < raster.size.w && line[second] < 128;) second++;
    core_api->free(raster.pixels);
    float scale = size / cog_gfx_font_get_face(gfx_api->font_get("cog:fonts/default")).raster_size;
    float x = anchor.x + rect.x, y = floorf(anchor.y - (rect.y + rect.h) + scale * ((float)row + 0.5f));
    return (h_points){{(int32_t)floorf(x + scale * (float)(first + last + 1) / 2), (int32_t)y},
                      {(int32_t)floorf(x + scale * (float)(last + second + 1) / 2), (int32_t)y}};
}

#define AT_POINT(p) (p)[0], (p)[1]

// Steps until "cog:shaders/debug", its text variant and the glyphs of text are ready, so the next render draws it.
static bool settle_text(const char *text) {
    if (!settle_shader(gfx_api->shader_get("cog:shaders/debug")) || !settle_shader(scene_debug_text_shader()))
        return false;
    cog_gfx_text_glyph glyphs[16];
    uint32_t count = lay_out(text, em, glyphs, 16);
    for (uint32_t i = 0; i < count; i++)
        while (glyphs[i].sprite.id && gfx_api->sprite_get_state(glyphs[i].sprite) == COG_RESOURCE_PENDING)
            if (!platform_api->test_step()) return false;
    return true;
}

// Injects the window's scale and steps until an update has taken it, so the renders from then on draw at it.
static bool scale_window(float scale) {
    platform_api->test_window_scale(scale);
    while (platform_api->get_window_scale() != scale)
        if (!platform_api->test_step()) return false;
    return true;
}

static const cog_color green = {0, 255, 0, 255}, blue = {0, 0, 255, 255};

// The updates run so far: the update callbacks are the children's own.
static uint32_t updates_seen;

// ---- an overlay in its colour from its target pixel at 16 pixels per em, twice as large at scale 2

static const cog_vec2 overlay_at = {100, 60};

static void write_overlay(void *) {
    scene_api->debug_text_2d(scene, overlay_at, "HH", green, 0);
}

static void drawing_overlays(void) {
    make_debug_scene(orthographic);
    CHECK(settle_text("HH"));
    CHECK(read_target());
    // At 16 pixels to the em, its ink inside the quads layout gives it, green and nothing else, its stems as wide as
    // 16 pixels make them, and nothing between them.
    box small = ink_in(whole_target);
    CHECK(small.x1 > small.x0);
    CHECK(inside(small, quads_of("HH", em, overlay_at)));
    for (int32_t y = small.y0; y < small.y1; y++)
        for (int32_t x = small.x0; x < small.x1; x++) CHECK(!pixel_at(x, y)[0] && !pixel_at(x, y)[2]);
    h_points h = h_points_of("HH", 1, em, overlay_at);
    CHECK(pixel_at(AT_POINT(h.stem))[1] >= 128);
    CHECK(!pixel_at(AT_POINT(h.gap))[1]);
    // At scale 2, 32 pixels to the em: twice as large from the same pixel, and its stems all green.
    CHECK(scale_window(2));
    CHECK(read_target());
    box large = ink_in(whole_target);
    CHECK(inside(large, quads_of("HH", 2 * em, overlay_at)));
    CHECK(abs((large.x1 - large.x0) - 2 * (small.x1 - small.x0)) <= 2);
    CHECK(abs((large.y1 - large.y0) - 2 * (small.y1 - small.y0)) <= 2);
    CHECK(abs((large.x0 - (int32_t)overlay_at.x) - 2 * (small.x0 - (int32_t)overlay_at.x)) <= 1);
    CHECK(abs((large.y0 - (int32_t)overlay_at.y) - 2 * (small.y0 - (int32_t)overlay_at.y)) <= 1);
    for (uint32_t i = 0; i < 2; i++) {
        h = h_points_of("HH", i, 2 * em, overlay_at);
        PROBE({AT_POINT(h.stem), GREEN, 8}, {AT_POINT(h.gap), BLACK, 8});
    }
}

BODY(drawing_overlays)

TEST_CHILD(draws_overlays) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_update(write_overlay, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_overlays);
}

TEST(an_overlay_draws_in_its_colour_from_its_target_pixel_at_16_pixels_per_em_and_twice_as_large_at_scale_2) {
    struct test_child child;
    SPAWN(draws_overlays, &child);
    check_child(&child);
}

// ---- world text at its position's target pixel, of one size near and far

// Where the next update writes "H" in the world: at x, y, -1 seen orthographically, then near and far in perspective.
static cog_vec3 world_at;

static void write_in_world(void *) {
    scene_api->debug_text(scene, world_at, "H", green, 0);
}

// The target pixel of position as pass draws it.
static cog_vec2 pixel_of(const scene_inspected_pass *pass, cog_vec3 position) {
    cog_mat4 m = cog_mat4_mul(pass->projection, pass->view);
    float clip[4];
    for (int row = 0; row < 4; row++)
        clip[row] = m.m[row] * position.x + m.m[4 + row] * position.y + m.m[8 + row] * position.z + m.m[12 + row];
    return (cog_vec2){(clip[0] / clip[3] + 1) / 2 * target_width, (1 - clip[1] / clip[3]) / 2 * target_height};
}

static void drawing_in_the_world(void) {
    make_debug_scene(orthographic);
    CHECK(settle_text("H"));
    CHECK(scale_window(2));
    // Orthographic, one unit a pixel: its top left on the pixel AT(x, y).
    world_at = (cog_vec3){-100, 40, -1};
    h_points h = h_points_of("H", 0, 2 * em, (cog_vec2){AT(-100, 40)});
    PROBE({AT_POINT(h.stem), GREEN, 8}, {AT_POINT(h.gap), BLACK, 8});
    // In perspective, a position near and one 4 times as far along the same ray: the same box at the same pixel.
    set_camera((cog_camera){.projection = COG_CAMERA_PERSPECTIVE});
    scene_inspect(true);
    world_at = (cog_vec3){-20, 10, -50};
    CHECK(read_target());
    box near = ink_in(whole_target);
    const scene_inspected_pass *pass = passes_drawn(1);
    if (!pass) return;
    cog_vec2 pixel = pixel_of(pass, world_at);
    CHECK(near.x1 > near.x0);
    CHECK(inside(near, quads_of("H", 2 * em, pixel)));
    world_at = (cog_vec3){-80, 40, -200};
    CHECK(read_target());
    box far = ink_in(whole_target);
    CHECK(abs(far.x0 - near.x0) <= 1 && abs(far.x1 - near.x1) <= 1);
    CHECK(abs(far.y0 - near.y0) <= 1 && abs(far.y1 - near.y1) <= 1);
}

BODY(drawing_in_the_world)

TEST_CHILD(draws_in_the_world) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_update(write_in_world, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_in_the_world);
}

TEST(world_text_draws_at_its_positions_target_pixel_and_the_same_size_near_and_far) {
    struct test_child child;
    SPAWN(draws_in_the_world, &child);
    check_child(&child);
}

// ---- world text behind an opaque entity: faint where hidden

static void write_behind(void *) {
    // Behind the cube, whose faces span z -55 to -45 and x -50 to 50: its first H over the cube, its third past it.
    scene_api->debug_text(scene, (cog_vec3){30, 40, -80}, "HHH", white, 0);
}

static void drawing_hidden_text(void) {
    make_debug_scene(orthographic);
    // Drawn opaque black, by a shader of its instance data's colour.
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), colored_wgsl, nullptr, 0);
    const cog_transform transform = {{0, 0, -50}, cog_quat_identity(), {100, 100, 10}};
    const cog_mesh cube = scene_api->mesh_get("cog:meshes/cube");
    const cog_material material = scene_api->material_create(
        core_api->new_resource_id(), &(cog_material_desc){.shader = shader, .instance_component = sized_component(16)});
    const float black[4] = {0, 0, 0, 1};
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(), scene_api->material_component(),
                                        sized_component(16)},
                (const void *const[]){&transform, &cube, &material, black}, 4);
    CHECK(settle_text("HHH"));
    CHECK(settle_shader(shader));
    CHECK(scale_window(2));
    cog_vec2 anchor = {AT(30, 40)};
    h_points first = h_points_of("HHH", 0, 2 * em, anchor), third = h_points_of("HHH", 2, 2 * em, anchor);
    CHECK(first.stem[0] < AT(50, 0) - 2 && third.stem[0] > AT(50, 0) + 2);
    // A share of 0.3 of white over the black cube, all of it past the cube.
    uint8_t faint = srgb_byte(0.3);
    PROBE({AT_POINT(first.stem), {faint, faint, faint, 255}, 8}, {AT_POINT(third.stem), WHITE, 8});
}

BODY(drawing_hidden_text)

TEST_CHILD(draws_hidden_text) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_update(write_behind, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_hidden_text);
}

TEST(world_text_behind_an_opaque_entity_is_drawn_faint_there_and_whole_past_it) {
    struct test_child child;
    SPAWN(draws_hidden_text, &child);
    check_child(&child);
}

// ---- the shapes' lifetimes: the renders between two updates show the same text, the next update clears it, and
// seconds keep it

// What the next update writes, once each: a green overlay at the left, and a blue one at the right for seconds.
static bool write_green;
static float blue_seconds = -1;

static const box left_half = {0, 0, target_width / 2, target_height};
static const box right_half = {target_width / 2, 0, target_width, target_height};

static void write_once(void *) {
    updates_seen++;
    if (write_green) scene_api->debug_text_2d(scene, (cog_vec2){100, 60}, "H", green, 0);
    if (blue_seconds >= 0) scene_api->debug_text_2d(scene, (cog_vec2){420, 60}, "H", blue, blue_seconds);
    write_green = false;
    blue_seconds = -1;
}

// Whether the next render draws ink in the left half where green is set, and in the right half where blue is.
static bool shows(bool green_shown, bool blue_shown) {
    if (!read_target()) return false;
    bool left = ink_in(left_half).x1 > 0, right = ink_in(right_half).x1 > 0;
    char message[64];
    snprintf(message, sizeof message, "green %s and blue %s", left ? "shown" : "gone", right ? "shown" : "gone");
    return test_check(left == green_shown && right == blue_shown, __FILE__, __LINE__, message);
}

static void keeping_between_updates(void) {
    make_debug_scene(orthographic);
    CHECK(settle_text("H"));
    // A text written first makes the pipeline the overlays draw with, which the web's device answers some frames later.
    write_green = true;
    for (uint32_t before = updates_seen; updates_seen == before;)
        if (!platform_api->test_step()) return;
    CHECK(settle_answers());
    // Steps until a step runs an update, so the steps from then on run one every other step, from the second.
    for (uint32_t before = updates_seen; updates_seen == before;)
        if (!platform_api->test_step()) return;
    CHECK(platform_api->test_step());
    uint32_t first = updates_seen;
    // At 30 updates on 60 steps a second, an update runs every other step: both renders after it show its text, and
    // the next clears it. A text given 0.1 seconds stays through the next two updates, until the third.
    write_green = true;
    blue_seconds = 0.1f;
    CHECK(shows(true, true));
    CHECK_EQ_UINT(first + 1, updates_seen);
    CHECK(shows(true, true));
    CHECK(shows(false, true));
    CHECK_EQ_UINT(first + 2, updates_seen);
    CHECK(shows(false, true));
    CHECK(shows(false, true));
    CHECK(shows(false, true));
    CHECK(shows(false, false));
    CHECK_EQ_UINT(first + 4, updates_seen);
}

BODY(keeping_between_updates)

TEST_CHILD(text_keeps_between_updates) {
    test_register_builtins();
    test_get_apis();
    platform_api->set_update_rate(30, 0);
    platform_api->on_update(write_once, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_keeping_between_updates);
}

TEST(debug_text_shows_in_both_renders_of_its_update_is_cleared_by_the_next_and_seconds_keep_it) {
    struct test_child child;
    SPAWN(text_keeps_between_updates, &child);
    check_child(&child);
}

// ---- overlays in the target's pixels under a camera's viewport, and kept to the debug layers

static void write_in_viewport(void *) {
    scene_api->debug_text_2d(scene, (cog_vec2){400, 60}, "H", green, 0);
}

static void placing_in_the_target(void) {
    // The camera draws in the target's right half.
    cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .viewport = {0.5f, 0, 0.5f, 1}, .layers = 4};
    make_debug_scene(camera);
    CHECK(settle_text("H"));
    CHECK(read_target());
    box ink = ink_in(whole_target);
    CHECK(ink.x1 > ink.x0);
    CHECK(inside(ink, quads_of("H", em, (cog_vec2){400, 60})));
    // A camera sharing no bit with the debug layers draws none.
    scene_api->set_debug_layers(scene, 2);
    uint64_t draws = scene_debug_draws();
    CHECK(read_target());
    CHECK_EQ_INT(0, ink_in(whole_target).x1);
    CHECK_EQ_UINT(draws, scene_debug_draws());
    camera.layers = 2 | 4;
    set_camera(camera);
    CHECK(read_target());
    CHECK(ink_in(whole_target).x1 > 0);
}

BODY(placing_in_the_target)

TEST_CHILD(places_in_the_target) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_update(write_in_viewport, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_placing_in_the_target);
}

TEST(overlays_are_placed_in_the_targets_pixels_under_a_viewport_and_drawn_only_by_cameras_sharing_a_debug_layer) {
    struct test_child child;
    SPAWN(places_in_the_target, &child);
    check_child(&child);
}

// ---- text from a job item, its buffer freed right after the call

static bool write_from_item(void *, uint32_t) {
    char *text = core_api->alloc(2);
    memcpy(text, "H", 2);
    scene_api->debug_text_2d(scene, (cog_vec2){100, 60}, text, green, 0);
    memset(text, 0, 2);
    core_api->free(text);
    return true;
}

static void write_from_job(void *) {
    cog_job job = core_api->job_run(write_from_item, nullptr, 1, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
}

static void drawing_from_a_job(void) {
    make_debug_scene(orthographic);
    CHECK(settle_text("H"));
    CHECK(read_target());
    box ink = ink_in(whole_target);
    CHECK(ink.x1 > ink.x0);
    CHECK(inside(ink, quads_of("H", em, (cog_vec2){100, 60})));
}

BODY(drawing_from_a_job)

TEST_CHILD(draws_from_a_job) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_update(write_from_job, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_from_a_job);
}

TEST(text_written_from_a_job_item_whose_buffer_is_freed_right_after_the_call_still_draws) {
    struct test_child child;
    SPAWN(draws_from_a_job, &child);
    check_child(&child);
}

// ---- without the default font registered

// Text over the whole target, and a line across its middle.
static void write_beside_a_line(void *) {
    scene_api->debug_text_2d(scene, (cog_vec2){100, 60}, "HH", green, 0);
    scene_api->debug_text(scene, (cog_vec3){-100, 40, -1}, "H", green, 0);
    scene_api->debug_line(scene, (cog_vec3){-50, 0.5f, -1}, (cog_vec3){50, 0.5f, -1}, blue, 0);
}

static void drawing_without_the_font(void) {
    make_debug_scene(orthographic);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/debug")));
    CHECK(read_target());
    // The line alone, one pixel high.
    box ink = ink_in(whole_target);
    CHECK(ink.x1 > ink.x0);
    CHECK_EQ_INT(1, ink.y1 - ink.y0);
    CHECK(pixel_at(target_width / 2, ink.y0)[0] >= 128);
}

BODY(drawing_without_the_font)

TEST_CHILD(draws_without_the_font) {
    cog_core_builtin_register();
    cog_platform_builtin_register();
    cog_gfx_builtin_register();
    cog_audio_headless_register();
    cog_ecs_builtin_register();
    cog_scene_builtin_register();
    test_get_apis();
    platform_api->on_update(write_beside_a_line, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_without_the_font);
}

TEST(without_the_default_font_registered_debug_text_draws_nothing_logged_once_with_the_call_and_shapes_still_draw) {
    struct test_child child;
    SPAWN(draws_without_the_font, &child);
    CHECK_EQ_STR("ERROR: \"cog:fonts/default\": font: it is not registered: call cog_gfx_default_font_register\n",
                 after_version(&child));
    CHECK_EQ_INT(0, child.exit_code);
}
