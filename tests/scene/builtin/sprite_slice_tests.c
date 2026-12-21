// 9-slice and wrapped sprites, and custom sprite materials (api.md, scene and Resources; architecture.md, Scene,
// Sprites, and Graphics (gfx), Atlases), each in a child stepping an offscreen cog_test_run and read back at probe
// pixels: a 9-slice sprite at four times its pixel size keeping its corners, one smaller than its borders shrinking
// them, and one that also wraps repeating its middle; a wrapped sprite repeating three times, its seams reading its
// own edges with linear filtering and with mips; plain, 9-slice and wrapped sprites of one atlas in one draw; a
// dissolve material including cog:wgsl/sprite, with no binding of its own, drawing both kinds in one draw; and that
// material drawing sprites of two atlases, each from its own, in a draw per atlas.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <string.h>

#include "offscreen.h"

// Colours as the target reads them, in BGRA order, beside offscreen.h's.
#define GREY {128, 128, 128, 255}
#define ORANGE {0, 128, 255, 255}
#define NAVY {96, 0, 0, 255}

// The clear colour, which NAVY reads.
static const cog_color navy = {0, 0, 96, 255};

// An atlas of RGBA8_SRGB pages of 64 pixels, sampled with filter, with mips levels.
static cog_gfx_atlas make_atlas(cog_gfx_filter filter, uint32_t mips) {
    return gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB,
                                                                              .filter = filter,
                                                                              .page_size = 64,
                                                                              .mips = mips});
}

// A 12 by 12 frame of nine 4 by 4 slices, inserted into atlas with flags and borders of 4: red, green and blue along
// its top, yellow, its centre and cyan across its middle, and black, grey and orange along its bottom. Its centre's
// left two columns are white and its right two magenta, so a stretched centre reads white then magenta, and a
// repeated one alternates them.
static cog_gfx_sprite frame(cog_gfx_atlas atlas, uint32_t flags) {
    static const uint8_t slices[3][3][4] = {{{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}},
                                            {{255, 255, 0, 255}, {/* the centre's, below */}, {0, 255, 255, 255}},
                                            {{0, 0, 0, 255}, {128, 128, 128, 255}, {255, 128, 0, 255}}};
    static const uint8_t white[4] = {255, 255, 255, 255}, magenta[4] = {255, 0, 255, 255};
    uint8_t pixels[12][12][4];
    for (int y = 0; y < 12; y++)
        for (int x = 0; x < 12; x++)
            memcpy(pixels[y][x], y / 4 == 1 && x / 4 == 1 ? (x < 6 ? white : magenta) : slices[y / 4][x / 4], 4);
    return gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){12, 12},
                                 &(cog_gfx_sprite_desc){.flags = flags, .nine_slice = {4, 4, 4, 4}});
}

// An 8 by 8 sprite of four 4 by 4 quadrants, red at its top left, green at its top right, blue at its bottom left and
// yellow at its bottom right, inserted into atlas with flags.
static cog_gfx_sprite quadrants(cog_gfx_atlas atlas, uint32_t flags) {
    static const uint8_t colors[4][4] = {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}, {255, 255, 0, 255}};
    uint8_t pixels[8][8][4];
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++) memcpy(pixels[y][x], colors[(y >= 4) * 2 + (x >= 4)], 4);
    return gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){8, 8},
                                 &(cog_gfx_sprite_desc){.flags = flags});
}

// ---- 9-slice: corners at their pixel size, shrunk below the borders, and a middle that repeats when it wraps

static void slicing(void) {
    make_scene_clearing_to(navy);
    cog_gfx_atlas atlas = make_atlas(COG_GFX_FILTER_NEAREST, 0);
    cog_gfx_sprite sliced = frame(atlas, 0), tiled = frame(atlas, COG_GFX_SPRITE_WRAP);
    // 48 by 48 about the origin: its corners 4 pixels in from each edge, its middle from -20 to 20.
    sprite_entity(scene_world, sliced, (cog_vec2){48, 48}, 0, 0);
    // 4 wide, less than its borders' 8: each 2 wide, with no centre; from -102 to -98.
    sprite_entity(scene_world, sliced, (cog_vec2){4, 48}, -100, 0);
    // 28 by 28 from 136 to 164: its centre's 4 columns repeated 5 times at their pixel size between its corners.
    sprite_entity(scene_world, tiled, (cog_vec2){28, 28}, 150, 0);
    CHECK(settle_sprite(tiled));
    // AT(x, y) reads the pixel whose centre is at x + 0.5, y - 0.5.
    PROBE({AT(-24, 24), RED}, {AT(-21, 21), RED}, {AT(-20, 21), GREEN}, {AT(19, 21), GREEN}, {AT(20, 21), BLUE},
          {AT(23, 21), BLUE}, {AT(-21, 20), YELLOW}, {AT(-21, -19), YELLOW}, {AT(20, 20), CYAN}, {AT(20, -19), CYAN},
          {AT(-21, -20), BLACK}, {AT(-24, -23), BLACK}, {AT(-20, -20), GREY, 1}, {AT(19, -23), GREY, 1},
          {AT(20, -20), ORANGE, 1}, {AT(23, -23), ORANGE, 1},
          // The centre stretched four times: its white half to the middle, then magenta.
          {AT(-20, 20), WHITE}, {AT(-1, -19), WHITE}, {AT(0, 20), MAGENTA}, {AT(19, -19), MAGENTA},
          {AT(24, 0), NAVY}, {AT(0, 25), NAVY}, {AT(-25, 0), NAVY}, {AT(0, -24), NAVY},
          // Shrunk: half of each border across, red, yellow and black on the left, blue, cyan and orange on the right.
          {AT(-102, 23), RED}, {AT(-101, 0), YELLOW}, {AT(-101, -23), BLACK}, {AT(-100, 23), BLUE},
          {AT(-99, 0), CYAN}, {AT(-100, -23), ORANGE, 1}, {AT(-103, 0), NAVY}, {AT(-98, 0), NAVY},
          // Wrapped: corners and borders kept, the centre alternating white and magenta every 2 pixels.
          {AT(136, 14), RED}, {AT(163, 14), BLUE}, {AT(136, -13), BLACK}, {AT(163, -13), ORANGE, 1},
          {AT(139, 0), YELLOW}, {AT(140, 0), WHITE}, {AT(141, 0), WHITE}, {AT(142, 0), MAGENTA},
          {AT(144, 0), WHITE}, {AT(150, 0), MAGENTA}, {AT(156, 0), WHITE}, {AT(159, 0), MAGENTA},
          {AT(160, 0), CYAN}, {AT(150, 11), GREEN}, {AT(150, 10), MAGENTA}, {AT(150, 14), GREEN},
          {AT(150, -13), GREY, 1}, {AT(164, 0), NAVY});
}

BODY(slicing)

TEST_CHILD(slices) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_slicing);
}

TEST(a_9_slice_sprite_keeps_corners_at_four_times_its_size_shrinks_them_below_its_borders_and_repeats_its_middle_wrapped) {
    struct test_child child;
    SPAWN(slices, &child);
    check_child(&child);
}

// ---- wrapped: three repeats whose seams read the sprite's own edges, with linear filtering and with mips

// Probes the 24 by 24 quadrants node of wrapping() whose left edge is at x and top at 13: its 3 by 3 repeats, a
// pixel each side of its seams reading the edges there, its top halves red then green, the left halves of its rows
// blue then red. A 2 by 2 quad of pixels at the seams straddles them, as x is odd. Each repeat's pixel sits on a
// texel's centre beside a texel of another colour, which an adapter's filter may reach by a step of its sub-texel
// precision, so each reads within that step of its colour.
#define PROBE_REPEATS(x, within)                                                                                       \
    PROBE({AT((x) + 3, 11), RED, within}, {AT((x) + 11, 11), RED, within}, {AT((x) + 19, 11), RED, within},            \
          {AT((x) + 3, 3), RED, within}, {AT((x) + 3, -5), RED, within}, {AT((x) + 23, -10), YELLOW, within},          \
          {AT((x) + 7, 11), GREEN, within}, {AT((x) + 8, 11), RED, within}, {AT((x) + 15, 11), GREEN, within},         \
          {AT((x) + 16, 11), RED, within}, {AT((x) + 1, 6), BLUE, within}, {AT((x) + 1, 5), RED, within},              \
          {AT((x) + 1, -2), BLUE, within}, {AT((x) + 1, -3), RED, within}, {AT((x) + 15, -2), YELLOW, within},         \
          {AT((x) + 16, -3), RED, within}, {AT((x) + 24, 11), NAVY}, {AT((x) + 1, 14), NAVY})

static void wrapping(void) {
    make_scene_clearing_to(navy);
    cog_gfx_sprite linear = quadrants(make_atlas(COG_GFX_FILTER_LINEAR, 0), COG_GFX_SPRITE_WRAP),
                   mipped = quadrants(make_atlas(COG_GFX_FILTER_LINEAR, 3), COG_GFX_SPRITE_WRAP);
    // Three times their pixel size, their texels on the target's pixels: left edges at -111 and 49.
    sprite_entity(scene_world, linear, (cog_vec2){24, 24}, -99, 1);
    sprite_entity(scene_world, mipped, (cog_vec2){24, 24}, 61, 1);
    // Half a pixel to the right, so a pixel at a seam samples on it: left edges at -211.5 and 148.5.
    sprite_entity(scene_world, linear, (cog_vec2){24, 24}, -199.5f, 1);
    sprite_entity(scene_world, mipped, (cog_vec2){24, 24}, 160.5f, 1);
    CHECK(settle_sprite(mipped) && settle_sprite(linear));
    // A step of 8-bit sub-texel precision, D3D12's least, 1/256 of a neighbour in linear space: WARP reads 13 of green
    // in red beside a seam, where the sRGB curve is steepest.
    uint8_t sub_texel_step = srgb_byte(1.0 / 256);
    PROBE_REPEATS(-111, sub_texel_step);
    PROBE_REPEATS(49, sub_texel_step);
    // On a seam, the padding filled from the opposite edge gives half of each edge, in linear space.
    uint8_t half = srgb_byte(0.5);
    PROBE({AT(-205, 11), GREEN}, {AT(-204, 11), {0, half, half, 255}, 2}, {AT(-203, 11), RED},
          {AT(155, 11), GREEN}, {AT(156, 11), {0, half, half, 255}, 2}, {AT(157, 11), RED});
}

BODY(wrapping)

TEST_CHILD(wraps) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_wrapping);
}

TEST(a_wrapped_sprite_at_three_times_its_size_repeats_three_times_its_seams_reading_its_edges_linear_and_with_mips) {
    struct test_child child;
    SPAWN(wraps, &child);
    check_child(&child);
}

// ---- plain, 9-slice and wrapped sprites of one atlas, tinted differently: one draw

// A 12 by 12 white sprite, inserted into atlas with desc.
static cog_gfx_sprite white(cog_gfx_atlas atlas, cog_gfx_sprite_desc desc) {
    uint8_t pixels[12 * 12][4];
    memset(pixels, 255, sizeof pixels);
    return gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){12, 12}, &desc);
}

static void batching(void) {
    make_scene_clearing_to(navy);
    cog_gfx_atlas atlas = make_atlas(COG_GFX_FILTER_LINEAR, 0);
    cog_gfx_sprite last = white(atlas, (cog_gfx_sprite_desc){.flags = COG_GFX_SPRITE_WRAP, .nine_slice = {4, 4, 4, 4}});
    cog_vec2 size = {40, 40};
    cog_entity plain = sprite_entity(scene_world, white(atlas, (cog_gfx_sprite_desc){}), size, -150, 0),
               sliced = sprite_entity(scene_world, white(atlas, (cog_gfx_sprite_desc){.nine_slice = {4, 4, 4, 4}}),
                                      size, -50, 0),
               wrapped = sprite_entity(scene_world, white(atlas, (cog_gfx_sprite_desc){.flags = COG_GFX_SPRITE_WRAP}),
                                       size, 50, 0),
               both = sprite_entity(scene_world, last, size, 150, 0);
    write_sprite_color(scene_world, plain, (cog_color){255, 0, 0, 255});
    write_sprite_color(scene_world, sliced, (cog_color){0, 255, 0, 255});
    write_sprite_color(scene_world, wrapped, (cog_color){255, 255, 0, 255});
    write_sprite_color(scene_world, both, (cog_color){0, 255, 255, 255});
    scene_inspect(true);
    CHECK(settle_sprite(last));
    PROBE({AT(-150, 0), RED}, {AT(-169, 19), RED}, {AT(-50, 0), GREEN}, {AT(-69, 19), GREEN}, {AT(50, 0), YELLOW},
          {AT(31, 19), YELLOW}, {AT(150, 0), CYAN}, {AT(131, 19), CYAN}, {AT(100, 0), NAVY});
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK_EQ_UINT(4, pass->draws[0].instance_count);
    CHECK_EQ_UINT(((const cog_material *)ecs_api->entity_read(scene_world, plain, scene_api->material_component()))->id,
                  pass->draws[0].material.id);
}

BODY(batching)

TEST_CHILD(batches) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_batching);
}

TEST(plain_9_slice_and_wrapped_sprites_of_one_atlas_tinted_differently_are_one_draw) {
    struct test_child child;
    SPAWN(batches, &child);
    check_child(&child);
}

// ---- a dissolve material including cog:wgsl/sprite: slices and repeats intact, its own field applied, one draw

// Draws each entity's sprite as cog:shaders/sprite does, from the sprite's data and the atlas scene binds in group 3,
// with no binding of its own, dissolving the part of its quad left of the threshold its own component, its material's
// instance component, holds.
static const char dissolve_wgsl[] =
    "#include cog:wgsl/scene\n"
    "#include cog:wgsl/sprite\n"
    "struct Dissolve { threshold: f32 }\n"
    "@group(0) @binding(2) var<storage> instances: array<Dissolve>;\n"
    "struct F { @builtin(position) p: vec4f, @location(0) uv: vec2f, @location(1) @interpolate(flat) i: u32 }\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f, @location(2) uv: vec2f) -> F {\n"
    "    let at = cog_sprite_position(i, p);\n"
    "    return F(scene.projection * scene.view * cog_world(i) * vec4f(at, 1.0), uv, i);\n"
    "}\n"
    "@fragment fn fs_color(f: F) -> @location(0) vec4f {\n"
    "    let color = cog_sprite_sample(f.i, f.uv) * cog_sprite_color(cog_sprite(f.i));\n"
    "    if f.uv.x < instances[cog_slot(f.i)].threshold { discard; }\n"
    "    return color;\n"
    "}\n";

// The dissolve's own component: how far across its sprite, 0..1, it is gone.
static cog_component threshold_component(void) {
    static cog_component component;
    if (!component) component = ecs_api->component_register("sprite_slice_tests:threshold", sizeof(float));
    return component;
}

// The dissolve material, of shader, blending as scene's sprite material does, with no binding set.
static cog_material dissolve_material(cog_gfx_shader shader) {
    cog_material_desc desc = {.shader = shader,
                              .blend = COG_GFX_BLEND_ALPHA,
                              .no_depth_write = true,
                              .instance_component = threshold_component()};
    return scene_api->material_create(core_api->new_resource_id(), &desc);
}

static void dissolving(void) {
    make_scene_clearing_to(navy);
    cog_gfx_atlas atlas = make_atlas(COG_GFX_FILTER_NEAREST, 0);
    cog_gfx_sprite sliced = frame(atlas, 0), wrapped = quadrants(atlas, COG_GFX_SPRITE_WRAP);
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), dissolve_wgsl, nullptr, 0);
    cog_material dissolve = dissolve_material(shader);
    // The frame 48 by 48 from -124 to -76, its left quarter dissolved; the quadrants 24 by 24 from 88 to 112, top at
    // 13, the left half dissolved.
    // Entities given their sprite, then their material and their own thresholds in one buffer.
    cog_entity entities[] = {sprite_entity(scene_world, sliced, (cog_vec2){48, 48}, -100, 0),
                             sprite_entity(scene_world, wrapped, (cog_vec2){24, 24}, 100, 1)};
    const cog_material materials[] = {dissolve, dissolve};
    const float thresholds[] = {0.25f, 0.5f};
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_add(buffer, entities, 2, scene_api->material_component(), materials);
    ecs_api->command_buffer_add(buffer, entities, 2, threshold_component(), thresholds);
    ecs_api->world_submit(scene_world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(scene_world));
    scene_inspect(true);
    CHECK(settle_sprite(wrapped) && settle_shader(shader));
    // The frame: gone up to 12 pixels in, its corners, edges and stretched centre past it.
    PROBE({AT(-124, 23), NAVY}, {AT(-113, 0), NAVY}, {AT(-112, 0), WHITE}, {AT(-101, 0), WHITE},
          {AT(-100, 0), MAGENTA}, {AT(-81, 0), MAGENTA}, {AT(-81, 21), GREEN}, {AT(-80, 21), BLUE},
          {AT(-80, 0), CYAN}, {AT(-80, -20), ORANGE, 1}, {AT(-81, -20), GREY, 1},
          // The quadrants: gone up to 12 pixels in, then its second repeat's right half and its third whole.
          {AT(99, 11), NAVY}, {AT(100, 11), GREEN}, {AT(103, 11), GREEN}, {AT(104, 11), RED}, {AT(108, 11), GREEN},
          {AT(104, -10), BLUE}, {AT(111, -10), YELLOW}, {AT(112, 0), NAVY});
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK_EQ_UINT(dissolve.id, pass->draws[0].material.id);
    CHECK_EQ_UINT(2, pass->draws[0].instance_count);
}

BODY(dissolving)

TEST_CHILD(dissolves) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_dissolving);
}

TEST(a_dissolve_material_reading_the_sprites_data_and_its_own_keeps_slices_and_repeats_applies_its_field_in_one_draw) {
    struct test_child child;
    SPAWN(dissolves, &child);
    check_child(&child);
}

// ---- sprites of two atlases with one custom material: each drawn from its own atlas, a draw per atlas

static void two_atlases(void) {
    make_scene_clearing_to(navy);
    cog_gfx_atlas first = make_atlas(COG_GFX_FILTER_NEAREST, 0), second = make_atlas(COG_GFX_FILTER_NEAREST, 0);
    cog_gfx_sprite sliced = frame(first, 0), quarters = quadrants(second, 0);
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), dissolve_wgsl, nullptr, 0);
    cog_material dissolve = dissolve_material(shader);
    // Outside the tree, so drawn in the order made: the first atlas's two frames, 48 by 48 about -150 and -50, then
    // the second's two quadrants, 24 by 24 about 50 and 150; none has a threshold, so nothing dissolves.
    cog_entity entities[] = {sprite_entity(scene_world, sliced, (cog_vec2){48, 48}, -150, 0),
                             sprite_entity(scene_world, sliced, (cog_vec2){48, 48}, -50, 0),
                             sprite_entity(scene_world, quarters, (cog_vec2){24, 24}, 50, 0),
                             sprite_entity(scene_world, quarters, (cog_vec2){24, 24}, 150, 0)};
    const cog_material materials[] = {dissolve, dissolve, dissolve, dissolve};
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_add(buffer, entities, 4, scene_api->material_component(), materials);
    ecs_api->world_submit(scene_world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(scene_world));
    scene_inspect(true);
    CHECK(settle_sprite(sliced) && settle_sprite(quarters) && settle_shader(shader));
    PROBE({AT(-174, 24), RED}, {AT(-170, 21), GREEN}, {AT(-130, 20), CYAN}, {AT(-170, 20), WHITE},
          {AT(-150, 20), MAGENTA}, {AT(-74, 24), RED}, {AT(-50, 20), MAGENTA}, {AT(40, 10), RED}, {AT(52, 10), GREEN},
          {AT(40, -2), BLUE}, {AT(52, -2), YELLOW}, {AT(140, 10), RED}, {AT(152, -2), YELLOW}, {AT(0, 0), NAVY});
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(2, pass->draw_count);
    for (uint32_t i = 0; i < pass->draw_count; i++) {
        CHECK_EQ_UINT(dissolve.id, pass->draws[i].material.id);
        CHECK_EQ_UINT(2, pass->draws[i].instance_count);
        CHECK_EQ_UINT(entities[2 * i].index, pass->draws[i].entities[0].index);
    }
}

BODY(two_atlases)

TEST_CHILD(draws_two_atlases) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_two_atlases);
}

TEST(sprites_of_two_atlases_with_one_custom_material_draw_each_from_its_own_atlas_in_a_draw_per_atlas) {
    struct test_child child;
    SPAWN(draws_two_atlases, &child);
    check_child(&child);
}
