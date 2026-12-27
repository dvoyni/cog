// Sprites of a design size (api.md, scene and Atlases; architecture.md, Scene, Sprites, and Graphics (gfx), Atlases),
// each in a child stepping an offscreen cog_test_run and read back: a 9-slice, a wrapped sprite and a wrapped 9-slice
// of an image packed at half its design size drawn as the image packed whole is, pixel for pixel; a wrapped one
// filtered linearly, with no seam; a custom shader's cog_sprite_pixel and cog_sprite_design_size, a flipbook's frame
// among them; and an image's SDF lining up with its art at its default size.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <string.h>

#include "offscreen.h"

// The clear colour, which no art here holds.
static const cog_color navy = {0, 0, 96, 255};

static uint8_t target[target_width * target_height * 4];

static cog_gfx_atlas make_atlas(cog_gfx_format format, cog_gfx_filter filter) {
    return gfx_api->atlas_create(core_api->new_resource_id(),
                                 &(cog_gfx_atlas_desc){.format = format, .filter = filter, .page_size = 256});
}

// The art, at x, y of its design pixels, of design by design: a red border at its left and right and a green one at its
// top and bottom, of insets, and inside white, but for a blue bar down its middle fifth and a black one across it.
static void paint(uint8_t rgba[4], float x, float y, cog_size design, cog_insets insets) {
    float across = (x - insets.left) / ((float)design.w - insets.left - insets.right),
          down = (y - insets.top) / ((float)design.h - insets.top - insets.bottom);
    const uint8_t *color = across < 0 || across >= 1       ? (const uint8_t[]){255, 0, 0, 255}
                           : down < 0 || down >= 1         ? (const uint8_t[]){0, 255, 0, 255}
                           : across >= 0.4f && across < 0.6f ? (const uint8_t[]){0, 0, 255, 255}
                           : down >= 0.4f && down < 0.6f   ? (const uint8_t[]){0, 0, 0, 255}
                                                           : (const uint8_t[]){255, 255, 255, 255};
    memcpy(rgba, color, 4);
}

// The art packed at size, each of its pixels the art's at its centre, and drawn at scale times it, inserted into atlas
// with flags, and its insets as its 9-slice where sliced.
static cog_gfx_sprite pack(cog_gfx_atlas atlas, cog_size size, int32_t scale, cog_insets insets, uint32_t flags,
                           bool sliced) {
    static uint8_t pixels[128 * 128][4];
    for (int32_t y = 0; y < size.h; y++)
        for (int32_t x = 0; x < size.w; x++)
            paint(pixels[y * size.w + x], ((float)x + 0.5f) * (float)scale, ((float)y + 0.5f) * (float)scale,
                  (cog_size){size.w * scale, size.h * scale}, insets);
    return gfx_api->atlas_insert(core_api->new_resource_id(), atlas,
                                 (cog_bytes){pixels, (size_t)size.w * (size_t)size.h * 4}, size,
                                 &(cog_gfx_sprite_desc){.flags = flags,
                                                        .nine_slice = sliced ? insets : (cog_insets){},
                                                        .scale = (float)scale});
}

// The three ways to stretch: 9-slice, wrapped, and both.
static const struct {
    uint32_t flags;
    bool sliced;
} ways[] = {{0, true}, {COG_GFX_SPRITE_WRAP, false}, {COG_GFX_SPRITE_WRAP, true}};

// The rows' and columns' centres on the target, +Y down, for the ways and for the whole and the half.
static const int32_t rows[] = {34, 100, 166}, columns[] = {160, 480};

static void halving(void) {
    make_scene_clearing_to(navy);
    cog_gfx_atlas atlas = make_atlas(COG_GFX_FORMAT_RGBA8_SRGB, COG_GFX_FILTER_NEAREST);
    // The whole at the left and the half at the right, a row for each way. The art's borders and its bars all start on
    // even pixels, so the half holds the whole's picture.
    static const cog_size sizes[] = {{42, 18}, {21, 9}};
    cog_gfx_sprite last = {};
    for (int way = 0; way < 3; way++)
        for (int half = 0; half < 2; half++) {
            last = pack(atlas, sizes[half], half + 1, (cog_insets){6, 4, 6, 4}, ways[way].flags, ways[way].sliced);
            sprite_entity(scene_world, last, (cog_vec2){200, 60}, (float)(columns[half] - target_width / 2),
                          (float)(target_height / 2 - rows[way]));
        }
    CHECK(settle_sprite(last) && read_whole_target(target));
    for (int way = 0; way < 3; way++) {
        for (int32_t y = rows[way] - 32; y < rows[way] + 32; y++)
            CHECK(!memcmp(pixel_in(target, columns[0] - 104, y), pixel_in(target, columns[1] - 104, y), 208 * 4));
        // Something is drawn there: its left border, from its left side.
        CHECK(!memcmp(pixel_in(target, columns[1] - 100, rows[way]), (const uint8_t[4])RED, 4));
        CHECK(memcmp(pixel_in(target, columns[1] - 101, rows[way]), (const uint8_t[4])RED, 4));
    }
}

BODY(halving)

TEST_CHILD(halves) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_halving);
}

TEST(a_9_slice_a_wrapped_and_a_wrapped_9_slice_sprite_at_half_their_design_size_draw_as_the_whole_ones_do) {
    struct test_child child;
    SPAWN(halves, &child);
    check_child(&child);
}

// ---- a wrapped sprite at half its design size, filtered linearly: its seams read its opposite edges

static void wrapping_linearly(void) {
    make_scene_clearing_to(navy);
    cog_gfx_sprite sprite = pack(make_atlas(COG_GFX_FORMAT_RGBA8_SRGB, COG_GFX_FILTER_LINEAR), (cog_size){51, 11}, 2,
                                 (cog_insets){10, 4, 10, 4}, COG_GFX_SPRITE_WRAP, false);
    // Three times its design size, its top left at 100, 50 of the target.
    sprite_entity(scene_world, sprite, (cog_vec2){306, 66}, 100 + 153 - 320, 100 - 50 - 33);
    CHECK(settle_sprite(sprite) && read_whole_target(target));
    for (int32_t seam = 1; seam < 3; seam++) {
        // Its red sides meet, and its green top and bottom, with nothing else between.
        for (int32_t i = -8; i < 8; i++)
            CHECK(!memcmp(pixel_in(target, 100 + seam * 102 + i, 60), (const uint8_t[4])RED, 4));
        for (int32_t i = -2; i < 2; i++)
            CHECK(!memcmp(pixel_in(target, 125, 50 + seam * 22 + i), (const uint8_t[4])GREEN, 4));
    }
}

BODY(wrapping_linearly)

TEST_CHILD(wraps_linearly) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_wrapping_linearly);
}

TEST(a_wrapped_sprite_at_half_its_design_size_filtered_linearly_has_no_seam) {
    struct test_child child;
    SPAWN(wraps_linearly, &child);
    check_child(&child);
}

// ---- a custom shader: its sprite's design size and the design pixel at each point, a flipbook's frame's too

// The sprite's design size in red and green, and the design pixel's x in blue, in 255ths.
static const char measure_wgsl[] =
    "#include cog:wgsl/scene\n"
    "#include cog:wgsl/sprite\n"
    "struct F { @builtin(position) p: vec4f, @location(0) uv: vec2f, @location(1) @interpolate(flat) i: u32 }\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f, @location(2) uv: vec2f) -> F {\n"
    "    let at = cog_sprite_position(i, p);\n"
    "    return F(scene.projection * scene.view * cog_world(i) * vec4f(at, 1.0), uv, i);\n"
    "}\n"
    "@fragment fn fs_color(f: F) -> @location(0) vec4f {\n"
    "    let shown = cog_sprite_frame(f.i);\n"
    "    let sampled = cog_sprite_sample(f.i, f.uv);\n"
    "    let pixel = floor(cog_sprite_pixel(shown, f.uv).x);\n"
    "    return vec4f(vec3f(cog_sprite_design_size(shown), pixel) / 255.0, sampled.a);\n"
    "}\n";

// Checks that the 3 repeats, or the 1, of a sprite of design, its left side at left of the target, read its design size
// and count its design pixels from 0 again at each.
static void check_measured(int32_t left, int32_t y, cog_size design, int32_t repeats) {
    for (int32_t x = 0; x < design.w * repeats; x++) {
        const uint8_t expected[4] = {srgb_byte(x % design.w / 255.0), srgb_byte(design.h / 255.0),
                                     srgb_byte(design.w / 255.0), 255};
        CHECK(probe_near(pixel_in(target, left + x, y), expected, 1));
    }
    CHECK(pixel_in(target, left + design.w * repeats, y)[2] == 0);
    CHECK(pixel_in(target, left - 1, y)[2] == 0);
}

static void measuring(void) {
    make_scene_clearing_to(navy);
    cog_gfx_atlas atlas = make_atlas(COG_GFX_FORMAT_RGBA8_SRGB, COG_GFX_FILTER_NEAREST);
    const cog_size design = {102, 22}, framed = {60, 30};
    const cog_insets none = {};
    cog_gfx_sprite whole = pack(atlas, design, 1, none, COG_GFX_SPRITE_WRAP, false),
                   half = pack(atlas, (cog_size){51, 11}, 2, none, COG_GFX_SPRITE_WRAP, false),
                   frame = pack(atlas, (cog_size){30, 15}, 2, none, 0, false);
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), measure_wgsl, nullptr, 0);
    cog_material material = scene_api->material_create(
        core_api->new_resource_id(),
        &(cog_material_desc){.shader = shader, .blend = COG_GFX_BLEND_ALPHA, .no_depth_write = true});
    // The whole and the half three times as wide, from 8 and 328 of the target, and an entity of the half playing the
    // frame, each at its design size, from 290.
    cog_entity entities[] = {sprite_entity(scene_world, whole, (cog_vec2){306, 22}, 8 + 153 - 320, 50),
                             sprite_entity(scene_world, half, (cog_vec2){306, 22}, 328 + 153 - 320, 50),
                             sprite_entity(scene_world, half, (cog_vec2){0, 0}, 0, -50)};
    for (int i = 0; i < 3; i++) put(scene_world, entities[i], scene_api->material_component(), &material);
    cog_animation run = scene_api->animation_create_flipbook(core_api->new_resource_id(), &frame, 1, nullptr, 1);
    scene_api->animation_play(scene, entities[2], run, true, 0);
    CHECK(settle_sprite(frame) && settle_shader(shader) && read_whole_target(target));
    check_measured(8, 50, design, 3);
    check_measured(328, 50, design, 3);
    check_measured(290, 150, framed, 1);
}

BODY(measuring)

TEST_CHILD(measures) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_measuring);
}

TEST(a_custom_shader_reads_the_design_size_and_design_pixel_of_a_sprite_and_of_a_flipbooks_frame) {
    struct test_child child;
    SPAWN(measures, &child);
    check_child(&child);
}

// ---- an image's SDF, at twice its art's scale: over its art, both at their default size

static void lining_a_field_up(void) {
    make_scene_clearing_to(navy);
    // Art of 32 by 16 pixels at a scale of 2, opaque but for 4 pixels all round, and a field reaching 4 of its pixels, 8
    // design pixels.
    static uint8_t art[16][32][4];
    for (int y = 4; y < 12; y++)
        for (int x = 4; x < 28; x++) memset(art[y][x], 255, 4);
    float spread = 4;
    cog_size size = {};
    void *pixels = gfx_api->image_make_sdf(&spread, art[0][0], (cog_size){32, 16}, &size);
    CHECK(pixels);
    cog_gfx_sprite field = gfx_api->atlas_insert(
        core_api->new_resource_id(), make_atlas(COG_GFX_FORMAT_R8, COG_GFX_FILTER_LINEAR),
        (cog_bytes){pixels, (size_t)(size.w * size.h)}, size, &(cog_gfx_sprite_desc){.scale = 2 * 2});
    core_api->free(pixels);
    cog_gfx_sprite drawn = gfx_api->atlas_insert(core_api->new_resource_id(),
                                                 make_atlas(COG_GFX_FORMAT_RGBA8_SRGB, COG_GFX_FILTER_NEAREST),
                                                 COG_BYTES(art), (cog_size){32, 16},
                                                 &(cog_gfx_sprite_desc){.scale = 2});
    sprite_entity(scene_world, drawn, (cog_vec2){0, 0}, -100, 0);
    sprite_entity(scene_world, field, (cog_vec2){0, 0}, 100, 0);
    CHECK(settle_sprite(drawn) && settle_sprite(field) && read_whole_target(target));
    // The 3 pixels each side of the art's edge, at both ends of a row and a column of its opaque part, 48 by 16 about
    // the entity: white inside it, and the field above its edge's half there and below it outside.
    const uint8_t edge = srgb_byte(128 / 255.0);
    for (int32_t past = -3; past < 3; past++) {
        bool inside = past < 0;
        int32_t x = 24 + past, y = 8 + past;
        const int32_t points[][2] = {{x, 0}, {-1 - x, 0}, {0, y}, {0, -1 - y}};
        for (int i = 0; i < 4; i++) {
            const uint8_t *shown = pixel_in(target, 220 + points[i][0], 100 + points[i][1]),
                          *reached = pixel_in(target, 420 + points[i][0], 100 + points[i][1]);
            CHECK(!memcmp(shown, (const uint8_t[4])WHITE, 4) == inside);
            CHECK(inside ? reached[2] > edge : reached[2] < edge);
        }
    }
    // It reaches 8 design pixels past the art's sides, and no further.
    CHECK(pixel_in(target, 420 + 39, 100)[0] == 0 && pixel_in(target, 420 + 40, 100)[0] != 0);
    CHECK(pixel_in(target, 420 - 40, 100)[0] == 0 && pixel_in(target, 420 - 41, 100)[0] != 0);
}

BODY(lining_a_field_up)

TEST_CHILD(lines_a_field_up) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_lining_a_field_up);
}

TEST(a_field_at_twice_its_arts_scale_lines_up_with_its_art) {
    struct test_child child;
    SPAWN(lines_a_field_up, &child);
    check_child(&child);
}
