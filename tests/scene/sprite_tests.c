// Sprite nodes and material instance data (api.md, scene; architecture.md, Scene, Sprites and Instancing): instance
// data written at offsets and read back, a sprite's quad, material and CogSprite set, the material shared per atlas,
// and stale or 0 handles, in this process; then, each in a child stepping an offscreen cog_test_run, a sprite of four
// quadrants drawn through cog:shaders/sprite with nearest filtering at its pixel size, twice it and mirrored, a
// half-transparent sprite blended in linear space, and instance data cut to each material's instance_size reaching a
// shader, all read back at probe pixels.

#include "core/core.h"
#include "gfx/gfx.h"
#include "scene/scene.h"
#include "cog.h"
#include "cog_test.h"
#include "probe.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

// An atlas of RGBA8_SRGB pages of 64 pixels, sampled with nearest filtering.
static cog_gfx_atlas make_atlas(void) {
    return cog_gfx_atlas_create(cog_new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB,
                                                                             .filter = COG_GFX_FILTER_NEAREST,
                                                                             .page_size = 64});
}

// Red, green, blue and yellow, as the atlas's RGBA pixels take them.
#define RED_RGBA {255, 0, 0, 255}
#define GREEN_RGBA {0, 255, 0, 255}
#define BLUE_RGBA {0, 0, 255, 255}
#define YELLOW_RGBA {255, 255, 0, 255}

// A 16 by 16 sprite of four 8 by 8 quadrants, red at its top left, green at its top right, blue at its bottom left and
// yellow at its bottom right, inserted into atlas.
static cog_gfx_sprite quadrants(cog_gfx_atlas atlas) {
    static const uint8_t colors[4][4] = {RED_RGBA, GREEN_RGBA, BLUE_RGBA, YELLOW_RGBA};
    uint8_t pixels[16][16][4];
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) memcpy(pixels[y][x], colors[(y >= 8) * 2 + (x >= 8)], 4);
    return cog_gfx_atlas_insert(cog_new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){16, 16}, nullptr);
}

// ---- material instance data

TEST(instance_data_written_at_an_offset_starts_zeroed_and_later_writes_change_only_their_own_bytes) {
    cog_scene scene = cog_scene_create();
    cog_node node = cog_node_create(scene, (cog_node){});
    CHECK_EQ_UINT(0, cog_scene_node_instance_data(node).size);
    const uint8_t first[] = {1, 2, 3, 4}, second[] = {9, 9};
    cog_node_set_material_instance_data(node, 8, COG_BYTES(first));
    cog_bytes data = cog_scene_node_instance_data(node);
    const uint8_t after_first[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4};
    CHECK_EQ_UINT(sizeof after_first, data.size);
    CHECK(memcmp(after_first, data.ptr, data.size) == 0);
    cog_node_set_material_instance_data(node, 2, COG_BYTES(second));
    cog_node_set_material_instance_data(node, 9, COG_BYTES(second));
    data = cog_scene_node_instance_data(node);
    const uint8_t after_all[] = {0, 0, 9, 9, 0, 0, 0, 0, 1, 9, 9, 4};
    CHECK_EQ_UINT(sizeof after_all, data.size);
    CHECK(memcmp(after_all, data.ptr, data.size) == 0);
    // Nothing written changes nothing.
    cog_node_set_material_instance_data(node, 100, (cog_bytes){});
    CHECK_EQ_UINT(sizeof after_all, cog_scene_node_instance_data(node).size);
    cog_scene_destroy(scene);
}

TEST(instance_data_from_a_null_pointer_or_ending_past_4_gib_is_refused) {
    EXPECT_ERROR("cog_node_set_material_instance_data: data.ptr is NULL with a size of 4");
    EXPECT_ERROR("cog_node_set_material_instance_data: offset 4294967295 and data.size 4 end past 4 GiB");
    cog_scene scene = cog_scene_create();
    cog_node node = cog_node_create(scene, (cog_node){});
    cog_node_set_material_instance_data(node, 0, (cog_bytes){nullptr, 4});
    const uint8_t bytes[] = {1, 2, 3, 4};
    cog_node_set_material_instance_data(node, UINT32_MAX, COG_BYTES(bytes));
    CHECK_EQ_UINT(0, cog_scene_node_instance_data(node).size);
    cog_scene_destroy(scene);
}

// ---- sprites set, with no device

TEST(a_sprite_sets_the_quad_the_sprite_material_and_its_cog_sprite_at_offset_0_its_pixel_size_for_size_0) {
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite_desc desc = {.pivot = {0, -0.5f}, .nine_slice = {1, 2, 3, 4}};
    uint8_t pixels[4 * 6 * 4] = {};
    cog_gfx_sprite sprite =
        cog_gfx_atlas_insert(cog_new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){4, 6}, &desc);
    cog_gfx_sprite_info info = cog_gfx_sprite_get_info(sprite);
    cog_scene scene = cog_scene_create();
    cog_node node = cog_node_create(scene, (cog_node){});
    cog_node_set_sprite(node, sprite, (cog_vec2){0, 0});
    CHECK_EQ_UINT(cog_mesh_get("cog:meshes/quad").id, cog_node_get_mesh(node).id);
    CHECK(cog_node_get_material(node).id != 0);
    cog_bytes data = cog_scene_node_instance_data(node);
    CHECK_EQ_UINT(COG_SPRITE_INSTANCE_SIZE, data.size);
    cog_scene_sprite written;
    memcpy(&written, data.ptr, sizeof written);
    CHECK(memcmp(&info.uv, &written.uv, sizeof info.uv) == 0);
    CHECK(memcmp(&desc.nine_slice, &written.nine_slice, sizeof desc.nine_slice) == 0);
    CHECK_EQ_FLOAT(4, written.size.x, 0);
    CHECK_EQ_FLOAT(6, written.size.y, 0);
    CHECK_EQ_FLOAT(0, written.pivot.x, 0);
    CHECK_EQ_FLOAT(-0.5f, written.pivot.y, 0);
    CHECK_EQ_UINT(info.layer, written.page);
    CHECK_EQ_UINT(0xffffffff, written.color);
    // A size given is kept.
    cog_node_set_sprite(node, sprite, (cog_vec2){32, 8});
    memcpy(&written, cog_scene_node_instance_data(node).ptr, sizeof written);
    CHECK_EQ_FLOAT(32, written.size.x, 0);
    CHECK_EQ_FLOAT(8, written.size.y, 0);
    cog_scene_destroy(scene);
    cog_gfx_atlas_destroy(atlas);
}

TEST(two_sprite_nodes_of_one_atlas_share_a_material_and_a_sprite_of_another_atlas_has_another) {
    cog_gfx_atlas first = make_atlas(), second = make_atlas();
    cog_scene scene = cog_scene_create();
    cog_node a = cog_node_create(scene, (cog_node){}), b = cog_node_create(scene, (cog_node){}),
             c = cog_node_create(scene, (cog_node){});
    cog_node_set_sprite(a, quadrants(first), (cog_vec2){0, 0});
    cog_node_set_sprite(b, quadrants(first), (cog_vec2){0, 0});
    cog_node_set_sprite(c, quadrants(second), (cog_vec2){0, 0});
    CHECK(cog_node_get_material(a).id != 0);
    CHECK_EQ_UINT(cog_node_get_material(a).id, cog_node_get_material(b).id);
    CHECK(cog_node_get_material(c).id != 0);
    CHECK(cog_node_get_material(c).id != cog_node_get_material(a).id);
    // A second scene shares them too.
    cog_scene other = cog_scene_create();
    cog_node d = cog_node_create(other, (cog_node){});
    cog_node_set_sprite(d, quadrants(second), (cog_vec2){0, 0});
    CHECK_EQ_UINT(cog_node_get_material(c).id, cog_node_get_material(d).id);
    cog_scene_destroy(other);
    cog_scene_destroy(scene);
    cog_gfx_atlas_destroy(first);
    cog_gfx_atlas_destroy(second);
}

TEST(a_nodes_own_material_is_kept_while_a_sprite_material_of_another_atlas_is_replaced) {
    cog_gfx_atlas first = make_atlas(), second = make_atlas();
    cog_scene scene = cog_scene_create();
    cog_node custom = cog_node_create(scene, (cog_node){}), moved = cog_node_create(scene, (cog_node){}),
             reference = cog_node_create(scene, (cog_node){});
    cog_material own = cog_material_create(
        cog_new_resource_id(), &(cog_material_desc){.shader = cog_gfx_shader_get("cog:shaders/sprite"),
                                                    .instance_size = COG_SPRITE_INSTANCE_SIZE + 16});
    cog_node_set_material(custom, own);
    cog_node_set_sprite(custom, quadrants(first), (cog_vec2){0, 0});
    CHECK_EQ_UINT(own.id, cog_node_get_material(custom).id);
    CHECK_EQ_UINT(cog_mesh_get("cog:meshes/quad").id, cog_node_get_mesh(custom).id);
    CHECK_EQ_UINT(COG_SPRITE_INSTANCE_SIZE, cog_scene_node_instance_data(custom).size);
    cog_node_set_sprite(moved, quadrants(first), (cog_vec2){0, 0});
    cog_node_set_sprite(reference, quadrants(second), (cog_vec2){0, 0});
    cog_node_set_sprite(moved, quadrants(second), (cog_vec2){0, 0});
    CHECK_EQ_UINT(cog_node_get_material(reference).id, cog_node_get_material(moved).id);
    cog_scene_destroy(scene);
    cog_material_destroy(own);
    cog_gfx_atlas_destroy(first);
    cog_gfx_atlas_destroy(second);
}

TEST(a_stale_sprite_or_node_logs_the_stale_use_and_changes_nothing_and_handle_0_is_ignored_silently) {
    EXPECT_ERROR("cog_node_set_sprite: resource 0x");
    EXPECT_ERROR("cog_node_set_sprite: node 0x");
    cog_gfx_atlas atlas = make_atlas(), doomed = make_atlas();
    cog_gfx_sprite sprite = quadrants(atlas), stale = quadrants(doomed);
    cog_gfx_atlas_destroy(doomed);
    cog_scene scene = cog_scene_create();
    cog_node node = cog_node_create(scene, (cog_node){}), bare = cog_node_create(scene, (cog_node){});
    cog_node_set_sprite(node, sprite, (cog_vec2){0, 0});
    cog_material material = cog_node_get_material(node);
    cog_scene_sprite before;
    memcpy(&before, cog_scene_node_instance_data(node).ptr, sizeof before);

    char expected[96];
    snprintf(expected, sizeof expected, "cog_node_set_sprite: resource 0x%016llx is stale",
             (unsigned long long)stale.id);
    cog_node_set_sprite(node, stale, (cog_vec2){5, 5});
    CHECK_EQ_STR(expected, cog_get_last_error());
    cog_node_set_sprite(bare, stale, (cog_vec2){5, 5});
    CHECK_EQ_UINT(0, cog_node_get_mesh(bare).id);
    CHECK_EQ_UINT(0, cog_node_get_material(bare).id);
    CHECK_EQ_UINT(0, cog_scene_node_instance_data(bare).size);

    cog_node gone = cog_node_create(scene, (cog_node){});
    cog_node_destroy(gone);
    snprintf(expected, sizeof expected, "cog_node_set_sprite: node 0x%016llx is stale", (unsigned long long)gone.id);
    cog_node_set_sprite(gone, sprite, (cog_vec2){0, 0});
    CHECK_EQ_STR(expected, cog_get_last_error());

    // Handle 0 logs nothing, which the harness would fail, and leaves the last error as it was.
    cog_node_set_sprite(node, (cog_gfx_sprite){}, (cog_vec2){5, 5});
    cog_node_set_sprite((cog_node){}, sprite, (cog_vec2){5, 5});
    CHECK_EQ_STR(expected, cog_get_last_error());
    CHECK_EQ_UINT(cog_mesh_get("cog:meshes/quad").id, cog_node_get_mesh(node).id);
    CHECK_EQ_UINT(material.id, cog_node_get_material(node).id);
    cog_bytes after = cog_scene_node_instance_data(node);
    CHECK_EQ_UINT(sizeof before, after.size);
    CHECK(memcmp(&before, after.ptr, sizeof before) == 0);
    cog_scene_destroy(scene);
    cog_gfx_atlas_destroy(atlas);
}

TEST(the_embedded_sprite_shader_is_there_with_nothing_loaded) {
    cog_scene_destroy(cog_scene_create());
    CHECK(cog_gfx_shader_get("cog:shaders/sprite").id != 0);
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_get_resource_state("cog:shaders/sprite"));
}

#if TARGET_OS_OSX

// ---- drawn offscreen, read back at probe pixels

#include "gfx/resources.h"
#include "offscreen.h"

// Steps until sprite is ready, then until cog:shaders/sprite is, then once more, so its materials are too.
static bool settle(cog_gfx_sprite sprite) {
    while (state_of(sprite.id, &cog_gfx_sprite_resource) == COG_RESOURCE_PENDING)
        if (!cog_test_step()) return false;
    return settle_shader(cog_gfx_shader_get("cog:shaders/sprite"));
}

// ---- four quadrants at their pixel size, twice it, and mirrored

static void drawing_quadrants(void) {
    make_scene_clearing_to((cog_color){255, 0, 255, 255});
    cog_node node = cog_node_create(scene, (cog_node){});
    cog_gfx_sprite sprite = quadrants(make_atlas());
    cog_node_set_sprite(node, sprite, (cog_vec2){0, 0});
    CHECK(settle(sprite));
    // 16 by 16 pixels about the origin: each quadrant's centre 4 pixels in from the middle.
    PROBE({AT(-4, 4), RED}, {AT(4, 4), GREEN}, {AT(-4, -4), BLUE}, {AT(4, -4), YELLOW}, {AT(-7, 7), RED},
          {AT(7, -7), YELLOW}, {AT(12, 0), MAGENTA}, {AT(0, 12), MAGENTA}, {AT(-12, -12), MAGENTA});
    cog_node_set_sprite(node, sprite, (cog_vec2){32, 32});
    PROBE({AT(-8, 8), RED}, {AT(8, 8), GREEN}, {AT(-8, -8), BLUE}, {AT(8, -8), YELLOW}, {AT(12, 4), GREEN},
          {AT(-15, -15), BLUE}, {AT(20, 0), MAGENTA}, {AT(0, -20), MAGENTA});
    cog_node_set_scale(node, (cog_vec3){-1, 1, 1});
    PROBE({AT(-8, 8), GREEN}, {AT(8, 8), RED}, {AT(-8, -8), YELLOW}, {AT(8, -8), BLUE}, {AT(20, 0), MAGENTA});
}

BODY(drawing_quadrants)

TEST_CHILD(draws_quadrants) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_drawing_quadrants);
}

TEST(a_sprite_of_four_quadrants_reads_each_at_its_centre_at_its_pixel_size_twice_as_large_at_32_and_mirrored_by_scale) {
    struct test_child child;
    SPAWN(draws_quadrants, &child);
    check_child(&child);
}

// ---- half-transparent over the clear colour, blended in linear space

static void blending(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    // Red at half alpha, over blue.
    uint8_t pixels[4][4][4];
    for (int i = 0; i < 16; i++) memcpy(pixels[i / 4][i % 4], (uint8_t[]){255, 0, 0, 128}, 4);
    cog_gfx_sprite sprite =
        cog_gfx_atlas_insert(cog_new_resource_id(), make_atlas(), COG_BYTES(pixels), (cog_size){4, 4}, nullptr);
    cog_node node = cog_node_create(scene, (cog_node){});
    cog_node_set_sprite(node, sprite, (cog_vec2){40, 40});
    CHECK(settle(sprite));
    float alpha = 128 / 255.0f;
    // Red and blue are 1 in linear space too.
    uint8_t red = srgb_byte(alpha), blue = srgb_byte(1 - alpha);
    // In sRGB space, the halves would read 128 and 127.
    CHECK(red > 180 && blue > 180);
    PROBE({AT(0, 0), {blue, 0, red, 255}, 1}, {AT(15, -15), {blue, 0, red, 255}, 1}, {AT(30, 0), BLUE});
}

BODY(blending)

TEST_CHILD(blends) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_blending);
}

TEST(a_half_transparent_sprite_blends_over_the_clear_colour_in_linear_space_within_one_step_of_rounding) {
    struct test_child child;
    SPAWN(blends, &child);
    check_child(&child);
}

// ---- instance data cut to each material's instance_size, the rest reaching the shader

// Reads its node's instance data as a vec4f and draws its x, y and w as red, green and blue.
static const char instance_wgsl[] = "#include cog:wgsl/scene\n"
                                    "@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"
                                    "struct F { @builtin(position) p: vec4f, @location(0) @interpolate(flat) i: u32 }\n"
                                    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> F {\n"
                                    "    return F(scene.projection * scene.view * nodes[i].world * vec4f(p, 1.0), i);\n"
                                    "}\n"
                                    "@fragment fn fs_color(f: F) -> @location(0) vec4f {\n"
                                    "    let c = instances[f.i];\n"
                                    "    return vec4f(c.x, c.y, c.w, 1.0);\n"
                                    "}\n";

static void cutting_instance_data(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_shader shader = cog_gfx_shader_create(cog_new_resource_id(), instance_wgsl, nullptr, 0);
    cog_material twelve = cog_material_create(cog_new_resource_id(),
                                              &(cog_material_desc){.shader = shader, .instance_size = 12}),
                 sixteen = cog_material_create(cog_new_resource_id(),
                                               &(cog_material_desc){.shader = shader, .instance_size = 16});
    const float written[] = {1, 1, 0, 1}, zero = 0;
    // w lies past 12 bytes: dropped, so blue reads 0.
    cog_node cut = square((cog_node){}, -225, 0, twelve);
    cog_node_set_material_instance_data(cut, 0, COG_BYTES(written));
    // All 16 reach the shader.
    cog_node whole = square((cog_node){}, -75, 0, sixteen);
    cog_node_set_material_instance_data(whole, 0, COG_BYTES(written));
    // Nothing written reads zero.
    square((cog_node){}, 75, 0, sixteen);
    // A later write at an offset changes only its own bytes: y.
    cog_node patched = square((cog_node){}, 225, 0, sixteen);
    cog_node_set_material_instance_data(patched, 0, COG_BYTES(written));
    cog_node_set_material_instance_data(patched, 4, COG_BYTES(zero));
    CHECK(settle_shader(shader));
    PROBE({AT(-225, 0), YELLOW}, {AT(-75, 0), WHITE}, {AT(75, 0), BLACK}, {AT(225, 0), MAGENTA}, {AT(-150, 0), BLUE});
}

BODY(cutting_instance_data)

TEST_CHILD(cuts_instance_data) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_cutting_instance_data);
}

TEST(instance_data_past_a_materials_instance_size_is_dropped_and_the_rest_reaches_the_shader) {
    struct test_child child;
    SPAWN(cuts_instance_data, &child);
    check_child(&child);
}

#endif
