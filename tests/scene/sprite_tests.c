// Sprite nodes and material instance data (api.md, scene; architecture.md, Scene, Sprites and Instancing): instance
// data written at offsets and read back, a sprite's quad, material and CogSprite set, the material shared per atlas,
// and stale or 0 handles, in this process; then, each in a child stepping an offscreen cog_test_run, a sprite of four
// quadrants drawn through cog:shaders/sprite with nearest filtering at its pixel size, twice it and mirrored, a
// half-transparent sprite blended in linear space, and instance data cut to each material's instance component
// reaching a shader, all read back at probe pixels.

#include "core/core.h"
#include "gfx/gfx.h"
#include "gfx/images.h"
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
// yellow at its bottom right, with its pivot at pivot, inserted into atlas.
static cog_gfx_sprite quadrants_pivoted(cog_gfx_atlas atlas, cog_vec2 pivot) {
    static const uint8_t colors[4][4] = {RED_RGBA, GREEN_RGBA, BLUE_RGBA, YELLOW_RGBA};
    uint8_t pixels[16][16][4];
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) memcpy(pixels[y][x], colors[(y >= 8) * 2 + (x >= 8)], 4);
    return cog_gfx_atlas_insert(cog_new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){16, 16},
                                &(cog_gfx_sprite_desc){.pivot = pivot});
}

// The quadrants sprite, pivoted at its centre.
static cog_gfx_sprite quadrants(cog_gfx_atlas atlas) {
    return quadrants_pivoted(atlas, (cog_vec2){0, 0});
}

// ---- material instance data

TEST(instance_data_written_at_an_offset_starts_zeroed_and_later_writes_change_only_their_own_bytes) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    CHECK_EQ_UINT(0, cog_scene_node_instance_data(node).size);
    const uint8_t first[] = {1, 2, 3, 4}, second[] = {9, 9};
    cog_legacy_node_set_material_instance_data(node, 8, COG_BYTES(first));
    cog_bytes data = cog_scene_node_instance_data(node);
    const uint8_t after_first[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4};
    CHECK_EQ_UINT(sizeof after_first, data.size);
    CHECK(memcmp(after_first, data.ptr, data.size) == 0);
    cog_legacy_node_set_material_instance_data(node, 2, COG_BYTES(second));
    cog_legacy_node_set_material_instance_data(node, 9, COG_BYTES(second));
    data = cog_scene_node_instance_data(node);
    const uint8_t after_all[] = {0, 0, 9, 9, 0, 0, 0, 0, 1, 9, 9, 4};
    CHECK_EQ_UINT(sizeof after_all, data.size);
    CHECK(memcmp(after_all, data.ptr, data.size) == 0);
    // Nothing written changes nothing.
    cog_legacy_node_set_material_instance_data(node, 100, (cog_bytes){});
    CHECK_EQ_UINT(sizeof after_all, cog_scene_node_instance_data(node).size);
    cog_scene_destroy(scene);
}

TEST(instance_data_from_a_null_pointer_or_ending_past_4_gib_is_refused) {
    EXPECT_ERROR("cog_legacy_node_set_material_instance_data: data.ptr is NULL with a size of 4");
    EXPECT_ERROR("cog_legacy_node_set_material_instance_data: offset 4294967295 and data.size 4 end past 4 GiB");
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_material_instance_data(node, 0, (cog_bytes){nullptr, 4});
    const uint8_t bytes[] = {1, 2, 3, 4};
    cog_legacy_node_set_material_instance_data(node, UINT32_MAX, COG_BYTES(bytes));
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
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_sprite(node, sprite, (cog_vec2){0, 0});
    CHECK_EQ_UINT(cog_mesh_get("cog:meshes/quad").id, cog_legacy_node_get_mesh(node).id);
    CHECK(cog_legacy_node_get_material(node).id != 0);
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
    cog_legacy_node_set_sprite(node, sprite, (cog_vec2){32, 8});
    memcpy(&written, cog_scene_node_instance_data(node).ptr, sizeof written);
    CHECK_EQ_FLOAT(32, written.size.x, 0);
    CHECK_EQ_FLOAT(8, written.size.y, 0);
    cog_scene_destroy(scene);
    cog_gfx_atlas_destroy(atlas);
}

TEST(two_sprite_nodes_of_one_atlas_share_a_material_and_a_sprite_of_another_atlas_has_another) {
    cog_gfx_atlas first = make_atlas(), second = make_atlas();
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node a = cog_legacy_node_create(scene, (cog_legacy_node){}), b = cog_legacy_node_create(scene, (cog_legacy_node){}),
             c = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_sprite(a, quadrants(first), (cog_vec2){0, 0});
    cog_legacy_node_set_sprite(b, quadrants(first), (cog_vec2){0, 0});
    cog_legacy_node_set_sprite(c, quadrants(second), (cog_vec2){0, 0});
    CHECK(cog_legacy_node_get_material(a).id != 0);
    CHECK_EQ_UINT(cog_legacy_node_get_material(a).id, cog_legacy_node_get_material(b).id);
    CHECK(cog_legacy_node_get_material(c).id != 0);
    CHECK(cog_legacy_node_get_material(c).id != cog_legacy_node_get_material(a).id);
    // A second scene shares them too.
    cog_scene other = cog_scene_create(cog_world_create());
    cog_legacy_node d = cog_legacy_node_create(other, (cog_legacy_node){});
    cog_legacy_node_set_sprite(d, quadrants(second), (cog_vec2){0, 0});
    CHECK_EQ_UINT(cog_legacy_node_get_material(c).id, cog_legacy_node_get_material(d).id);
    cog_scene_destroy(other);
    cog_scene_destroy(scene);
    cog_gfx_atlas_destroy(first);
    cog_gfx_atlas_destroy(second);
}

TEST(a_nodes_own_material_is_kept_while_a_sprite_material_of_another_atlas_is_replaced) {
    cog_gfx_atlas first = make_atlas(), second = make_atlas();
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node custom = cog_legacy_node_create(scene, (cog_legacy_node){}), moved = cog_legacy_node_create(scene, (cog_legacy_node){}),
             reference = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_material own = cog_material_create(
        cog_new_resource_id(), &(cog_material_desc){.shader = cog_gfx_shader_get("cog:shaders/sprite"),
                                                    .instance_component = cog_scene_legacy_instance_component(COG_SPRITE_INSTANCE_SIZE + 16)});
    cog_legacy_node_set_material(custom, own);
    cog_legacy_node_set_sprite(custom, quadrants(first), (cog_vec2){0, 0});
    CHECK_EQ_UINT(own.id, cog_legacy_node_get_material(custom).id);
    CHECK_EQ_UINT(cog_mesh_get("cog:meshes/quad").id, cog_legacy_node_get_mesh(custom).id);
    CHECK_EQ_UINT(COG_SPRITE_INSTANCE_SIZE, cog_scene_node_instance_data(custom).size);
    cog_legacy_node_set_sprite(moved, quadrants(first), (cog_vec2){0, 0});
    cog_legacy_node_set_sprite(reference, quadrants(second), (cog_vec2){0, 0});
    cog_legacy_node_set_sprite(moved, quadrants(second), (cog_vec2){0, 0});
    CHECK_EQ_UINT(cog_legacy_node_get_material(reference).id, cog_legacy_node_get_material(moved).id);
    cog_scene_destroy(scene);
    cog_material_destroy(own);
    cog_gfx_atlas_destroy(first);
    cog_gfx_atlas_destroy(second);
}

TEST(a_stale_sprite_or_node_logs_the_stale_use_and_changes_nothing_and_handle_0_is_ignored_silently) {
    EXPECT_ERROR("cog_legacy_node_set_sprite: resource 0x");
    EXPECT_ERROR("cog_legacy_node_set_sprite: node 0x");
    cog_gfx_atlas atlas = make_atlas(), doomed = make_atlas();
    cog_gfx_sprite sprite = quadrants(atlas), stale = quadrants(doomed);
    cog_gfx_atlas_destroy(doomed);
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){}), bare = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_sprite(node, sprite, (cog_vec2){0, 0});
    cog_material material = cog_legacy_node_get_material(node);
    cog_scene_sprite before;
    memcpy(&before, cog_scene_node_instance_data(node).ptr, sizeof before);

    char expected[96];
    snprintf(expected, sizeof expected, "cog_legacy_node_set_sprite: resource 0x%016llx is stale",
             (unsigned long long)stale.id);
    cog_legacy_node_set_sprite(node, stale, (cog_vec2){5, 5});
    CHECK_EQ_STR(expected, cog_get_last_error());
    cog_legacy_node_set_sprite(bare, stale, (cog_vec2){5, 5});
    CHECK_EQ_UINT(0, cog_legacy_node_get_mesh(bare).id);
    CHECK_EQ_UINT(0, cog_legacy_node_get_material(bare).id);
    CHECK_EQ_UINT(0, cog_scene_node_instance_data(bare).size);

    cog_legacy_node gone = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_destroy(gone);
    snprintf(expected, sizeof expected, "cog_legacy_node_set_sprite: node 0x%016llx is stale", (unsigned long long)gone.id);
    cog_legacy_node_set_sprite(gone, sprite, (cog_vec2){0, 0});
    CHECK_EQ_STR(expected, cog_get_last_error());

    // Handle 0 logs nothing, which the harness would fail, and leaves the last error as it was.
    cog_legacy_node_set_sprite(node, (cog_gfx_sprite){}, (cog_vec2){5, 5});
    cog_legacy_node_set_sprite((cog_legacy_node){}, sprite, (cog_vec2){5, 5});
    CHECK_EQ_STR(expected, cog_get_last_error());
    CHECK_EQ_UINT(cog_mesh_get("cog:meshes/quad").id, cog_legacy_node_get_mesh(node).id);
    CHECK_EQ_UINT(material.id, cog_legacy_node_get_material(node).id);
    cog_bytes after = cog_scene_node_instance_data(node);
    CHECK_EQ_UINT(sizeof before, after.size);
    CHECK(memcmp(&before, after.ptr, sizeof before) == 0);
    cog_scene_destroy(scene);
    cog_gfx_atlas_destroy(atlas);
}

TEST(the_embedded_sprite_shader_is_there_with_nothing_loaded) {
    cog_scene_destroy(cog_scene_create(cog_world_create()));
    CHECK(cog_gfx_shader_get("cog:shaders/sprite").id != 0);
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_get_resource_state("cog:shaders/sprite"));
}

// ---- colour, custom fields, another atlas and waiting, with no device

// The colour field of node's CogSprite, as its instance data holds it.
static uint32_t color_of(cog_legacy_node node) {
    cog_bytes data = cog_scene_node_instance_data(node);
    cog_scene_sprite written = {};
    memcpy(&written, data.ptr, data.size < sizeof written ? data.size : sizeof written);
    return written.color;
}

TEST(a_sprite_never_given_a_colour_is_white_and_a_colour_set_before_or_after_it_is_kept_when_the_sprite_changes) {
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite first = quadrants(atlas), second = quadrants(atlas);
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node plain = cog_legacy_node_create(scene, (cog_legacy_node){}), after = cog_legacy_node_create(scene, (cog_legacy_node){}),
             before = cog_legacy_node_create(scene, (cog_legacy_node){});
    // Bytes R, G, B and A from the lowest, as unpack4x8unorm reads them.
    const uint32_t tint = 0x80402010;
    // A node whose custom fields were written first still starts white.
    const uint8_t custom[16] = {1};
    cog_legacy_node_set_material_instance_data(plain, COG_SPRITE_INSTANCE_SIZE, COG_BYTES(custom));
    cog_legacy_node_set_sprite(plain, first, (cog_vec2){0, 0});
    CHECK_EQ_UINT(0xffffffff, color_of(plain));
    cog_legacy_node_set_sprite(after, first, (cog_vec2){0, 0});
    cog_legacy_node_set_sprite_color(after, (cog_color){0x10, 0x20, 0x40, 0x80});
    CHECK_EQ_UINT(tint, color_of(after));
    cog_legacy_node_set_sprite_color(before, (cog_color){0x10, 0x20, 0x40, 0x80});
    cog_legacy_node_set_sprite(before, first, (cog_vec2){0, 0});
    CHECK_EQ_UINT(tint, color_of(before));
    cog_legacy_node_set_sprite(after, second, (cog_vec2){0, 0});
    cog_legacy_node_set_sprite(before, second, (cog_vec2){0, 0});
    CHECK_EQ_UINT(tint, color_of(after));
    CHECK_EQ_UINT(tint, color_of(before));
    CHECK_EQ_UINT(0xffffffff, color_of(plain));
    cog_scene_destroy(scene);
    cog_gfx_atlas_destroy(atlas);
}

TEST(a_custom_materials_fields_after_the_sprite_and_the_material_survive_a_change_of_sprite) {
    cog_gfx_atlas first = make_atlas(), second = make_atlas();
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_material own = cog_material_create(
        cog_new_resource_id(), &(cog_material_desc){.shader = cog_gfx_shader_get("cog:shaders/sprite"),
                                                    .instance_component = cog_scene_legacy_instance_component(COG_SPRITE_INSTANCE_SIZE + 16)});
    cog_legacy_node_set_material(node, own);
    cog_legacy_node_set_sprite(node, quadrants(first), (cog_vec2){0, 0});
    const uint8_t fields[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    cog_legacy_node_set_material_instance_data(node, COG_SPRITE_INSTANCE_SIZE, COG_BYTES(fields));
    cog_gfx_sprite other = quadrants(second);
    cog_legacy_node_set_sprite(node, other, (cog_vec2){32, 32});
    CHECK_EQ_UINT(own.id, cog_legacy_node_get_material(node).id);
    cog_bytes data = cog_scene_node_instance_data(node);
    CHECK_EQ_UINT(COG_SPRITE_INSTANCE_SIZE + sizeof fields, data.size);
    CHECK(memcmp(fields, (const uint8_t *)data.ptr + COG_SPRITE_INSTANCE_SIZE, sizeof fields) == 0);
    cog_scene_sprite written;
    memcpy(&written, data.ptr, sizeof written);
    CHECK_EQ_FLOAT(32, written.size.x, 0);
    CHECK_EQ_UINT(cog_gfx_sprite_get_info(other).layer, written.page);
    cog_scene_destroy(scene);
    cog_material_destroy(own);
    cog_gfx_atlas_destroy(first);
    cog_gfx_atlas_destroy(second);
}

TEST(a_sprite_of_another_atlas_takes_its_atlass_material_and_a_mesh_set_afterwards_replaces_only_the_quad) {
    cog_gfx_atlas first = make_atlas(), second = make_atlas();
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){}), reference = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_sprite(reference, quadrants(second), (cog_vec2){0, 0});
    cog_legacy_node_set_sprite(node, quadrants(first), (cog_vec2){0, 0});
    cog_material of_first = cog_legacy_node_get_material(node);
    cog_legacy_node_set_sprite(node, quadrants(second), (cog_vec2){20, 10});
    cog_material of_second = cog_legacy_node_get_material(node);
    CHECK(of_second.id != of_first.id);
    CHECK_EQ_UINT(cog_legacy_node_get_material(reference).id, of_second.id);
    cog_scene_sprite before;
    memcpy(&before, cog_scene_node_instance_data(node).ptr, sizeof before);
    cog_mesh plane = cog_mesh_get("cog:meshes/plane");
    cog_legacy_node_set_mesh(node, plane);
    CHECK_EQ_UINT(plane.id, cog_legacy_node_get_mesh(node).id);
    CHECK_EQ_UINT(of_second.id, cog_legacy_node_get_material(node).id);
    cog_bytes after = cog_scene_node_instance_data(node);
    CHECK_EQ_UINT(sizeof before, after.size);
    CHECK(memcmp(&before, after.ptr, sizeof before) == 0);
    cog_scene_destroy(scene);
    cog_gfx_atlas_destroy(first);
    cog_gfx_atlas_destroy(second);
}

TEST(a_sprite_colour_on_a_stale_node_logs_and_changes_nothing_and_handle_0_is_ignored_silently) {
    EXPECT_ERROR("cog_legacy_node_set_sprite_color: node 0x");
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node gone = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_destroy(gone);
    cog_legacy_node_set_sprite_color(gone, (cog_color){255, 0, 0, 255});
    char expected[96];
    snprintf(expected, sizeof expected, "cog_legacy_node_set_sprite_color: node 0x%016llx is stale",
             (unsigned long long)gone.id);
    CHECK_EQ_STR(expected, cog_get_last_error());
    cog_legacy_node_set_sprite_color((cog_legacy_node){}, (cog_color){255, 0, 0, 255});
    CHECK_EQ_STR(expected, cog_get_last_error());
    cog_scene_destroy(scene);
}

// Sets the node in payload a red colour, from a background job's item.
static bool color_node(void *payload, uint32_t) {
    cog_legacy_node_set_sprite_color(*(cog_legacy_node *)payload, (cog_color){255, 0, 0, 255});
    return true;
}

TEST(a_sprite_colour_from_a_background_job_does_nothing_and_logs_it) {
    EXPECT_ERROR("cog_legacy_node_set_sprite_color: scene and node calls do nothing in a background job");
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_job job = cog_job_run(color_node, &node, 1, COG_JOB_BACKGROUND);
    cog_job_wait(job);
    cog_job_release(job);
    CHECK_EQ_UINT(0, cog_scene_node_instance_data(node).size);
    CHECK(!cog_scene_get_record(node, COG_SCENE_SPRITE, "test"));
    cog_scene_destroy(scene);
}

TEST(a_sprite_whose_image_is_decoding_sets_nothing_yet_lets_the_nodes_mesh_go_and_its_node_waits_for_it) {
    __atomic_store_n(&cog_gfx_image_decodes_held, true, __ATOMIC_RELEASE);
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite decoding =
        cog_gfx_atlas_insert_image(cog_new_resource_id(), atlas, COG_BYTES(quadrants_jpg), nullptr);
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_sprite(node, decoding, (cog_vec2){0, 0});
    CHECK_EQ_UINT(0, cog_legacy_node_get_mesh(node).id);
    CHECK_EQ_UINT(0, cog_legacy_node_get_material(node).id);
    CHECK_EQ_UINT(0, cog_scene_node_instance_data(node).size);
    const cog_scene_sprite_node *record = cog_scene_get_record(node, COG_SCENE_SPRITE, "test");
    CHECK(record && record->waiting.id == decoding.id);
    // A placed sprite given next is set at once, and waits for nothing.
    cog_legacy_node_set_sprite(node, quadrants(atlas), (cog_vec2){0, 0});
    CHECK(!record->waiting.id);
    CHECK_EQ_UINT(cog_mesh_get("cog:meshes/quad").id, cog_legacy_node_get_mesh(node).id);
    // Given one decoding again, it lets its quad go, drawing nothing, and keeps its material and its colour.
    cog_material material = cog_legacy_node_get_material(node);
    cog_legacy_node_set_sprite_color(node, (cog_color){1, 2, 3, 4});
    cog_legacy_node_set_sprite(node, decoding, (cog_vec2){0, 0});
    CHECK_EQ_UINT(0, cog_legacy_node_get_mesh(node).id);
    CHECK_EQ_UINT(material.id, cog_legacy_node_get_material(node).id);
    CHECK_EQ_UINT(0x04030201, color_of(node));
    CHECK(record->waiting.id == decoding.id);
    // Gone before its decode is let go, so its item ends without reading the atlas destroyed next.
    cog_gfx_sprite_destroy(decoding);
    __atomic_store_n(&cog_gfx_image_decodes_held, false, __ATOMIC_RELEASE);
    cog_scene_destroy(scene);
    cog_gfx_atlas_destroy(atlas);
}

TEST(a_sprite_nodes_bounds_are_its_meshs_scaled_to_its_size_around_its_pivot) {
    cog_gfx_atlas atlas = make_atlas();
    uint8_t pixels[4 * 4 * 4] = {};
    cog_gfx_sprite sprite = cog_gfx_atlas_insert(cog_new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){4, 4},
                                                 &(cog_gfx_sprite_desc){.pivot = {0.5f, -0.5f}});
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){}), bare = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_sprite(node, sprite, (cog_vec2){20, -10});
    cog_box bounds = cog_scene_sprite_bounds(node, (cog_box){{-0.5f, -0.5f, 0}, {0.5f, 0.5f, 0}}, "test");
    // Its top right at the node, mirrored down by the negative height.
    CHECK_EQ_FLOAT(-20, bounds.min.x, 1e-5f);
    CHECK_EQ_FLOAT(0, bounds.max.x, 1e-5f);
    CHECK_EQ_FLOAT(-10, bounds.min.y, 1e-5f);
    CHECK_EQ_FLOAT(0, bounds.max.y, 1e-5f);
    // A node that is no sprite keeps its mesh's.
    cog_box mesh = {{-1, -2, -3}, {1, 2, 3}};
    bounds = cog_scene_sprite_bounds(bare, mesh, "test");
    CHECK(memcmp(&mesh, &bounds, sizeof mesh) == 0);
    cog_scene_destroy(scene);
    cog_gfx_atlas_destroy(atlas);
}

// ---- drawn offscreen, read back at probe pixels

#include "offscreen.h"

// ---- four quadrants at their pixel size, twice it, and mirrored

static void drawing_quadrants(void) {
    make_scene_clearing_to((cog_color){255, 0, 255, 255});
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_gfx_sprite sprite = quadrants(make_atlas());
    cog_legacy_node_set_sprite(node, sprite, (cog_vec2){0, 0});
    CHECK(settle_sprite(sprite));
    // 16 by 16 pixels about the origin: each quadrant's centre 4 pixels in from the middle.
    PROBE({AT(-4, 4), RED}, {AT(4, 4), GREEN}, {AT(-4, -4), BLUE}, {AT(4, -4), YELLOW}, {AT(-7, 7), RED},
          {AT(7, -7), YELLOW}, {AT(12, 0), MAGENTA}, {AT(0, 12), MAGENTA}, {AT(-12, -12), MAGENTA});
    cog_legacy_node_set_sprite(node, sprite, (cog_vec2){32, 32});
    PROBE({AT(-8, 8), RED}, {AT(8, 8), GREEN}, {AT(-8, -8), BLUE}, {AT(8, -8), YELLOW}, {AT(12, 4), GREEN},
          {AT(-15, -15), BLUE}, {AT(20, 0), MAGENTA}, {AT(0, -20), MAGENTA});
    cog_legacy_node_set_scale(node, (cog_vec3){-1, 1, 1});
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
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_sprite(node, sprite, (cog_vec2){40, 40});
    CHECK(settle_sprite(sprite));
    float alpha = 128 / 255.0f;
    // Red and blue are 1 in linear space too.
    uint8_t red = srgb_byte(alpha), blue = srgb_byte(1 - alpha);
    // In sRGB space, the halves would read 128 and 127.
    CHECK(red > 180 && blue > 180);
    PROBE({AT(0, 0), {blue, 0, red, 255}, 1}, {AT(15, -15), {blue, 0, red, 255}, 1}, {AT(30, 0), BLUE});
}

BODY(blending)

TEST_CHILD(sprite_blends) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_blending);
}

TEST(a_half_transparent_sprite_blends_over_the_clear_colour_in_linear_space_within_one_step_of_rounding) {
    struct test_child child;
    SPAWN(sprite_blends, &child);
    check_child(&child);
}

// ---- instance data cut to the size of each material's instance component, the rest reaching the shader

// Reads its node's instance data as a vec4f and draws its x, y and w as red, green and blue.
static const char instance_wgsl[] = "#include cog:wgsl/scene\n"
                                    "@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"
                                    "struct F { @builtin(position) p: vec4f, @location(0) @interpolate(flat) i: u32 }\n"
                                    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> F {\n"
                                    "    return F(scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0), i);\n"
                                    "}\n"
                                    "@fragment fn fs_color(f: F) -> @location(0) vec4f {\n"
                                    "    let c = instances[cog_slot(f.i)];\n"
                                    "    return vec4f(c.x, c.y, c.w, 1.0);\n"
                                    "}\n";

// Reads its node's instance data as three f32s, 12 bytes, and draws them as red, green and blue.
static const char three_wgsl[] = "#include cog:wgsl/scene\n"
                                 "struct Three { x: f32, y: f32, z: f32 }\n"
                                 "@group(0) @binding(2) var<storage> instances: array<Three>;\n"
                                 "struct F { @builtin(position) p: vec4f, @location(0) @interpolate(flat) i: u32 }\n"
                                 "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> F {\n"
                                 "    return F(scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0), i);\n"
                                 "}\n"
                                 "@fragment fn fs_color(f: F) -> @location(0) vec4f {\n"
                                 "    let c = instances[cog_slot(f.i)];\n"
                                 "    return vec4f(c.x, c.y, c.z, 1.0);\n"
                                 "}\n";

static void cutting_instance_data(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_shader shader = cog_gfx_shader_create(cog_new_resource_id(), instance_wgsl, nullptr, 0),
                   three = cog_gfx_shader_create(cog_new_resource_id(), three_wgsl, nullptr, 0);
    cog_material twelve = cog_material_create(
                     cog_new_resource_id(),
                     &(cog_material_desc){.shader = three,
                                          .instance_component = cog_scene_legacy_instance_component(12)}),
                 sixteen = cog_material_create(
                     cog_new_resource_id(),
                     &(cog_material_desc){.shader = shader,
                                          .instance_component = cog_scene_legacy_instance_component(16)});
    const float written[] = {1, 1, 0, 1}, zero = 0;
    // w lies past 12 bytes: dropped, so it reaches no slot, and blue reads z, 0.
    cog_legacy_node cut = square((cog_legacy_node){}, -225, 0, twelve);
    cog_legacy_node_set_material_instance_data(cut, 0, COG_BYTES(written));
    // All 16 reach the shader.
    cog_legacy_node whole = square((cog_legacy_node){}, -75, 0, sixteen);
    cog_legacy_node_set_material_instance_data(whole, 0, COG_BYTES(written));
    // Nothing written reads zero.
    square((cog_legacy_node){}, 75, 0, sixteen);
    // A later write at an offset changes only its own bytes: y.
    cog_legacy_node patched = square((cog_legacy_node){}, 225, 0, sixteen);
    cog_legacy_node_set_material_instance_data(patched, 0, COG_BYTES(written));
    cog_legacy_node_set_material_instance_data(patched, 4, COG_BYTES(zero));
    CHECK(settle_shader(shader) && settle_shader(three));
    PROBE({AT(-225, 0), YELLOW}, {AT(-75, 0), WHITE}, {AT(75, 0), BLACK}, {AT(225, 0), MAGENTA}, {AT(-150, 0), BLUE});
}

BODY(cutting_instance_data)

TEST_CHILD(cuts_instance_data) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_cutting_instance_data);
}

TEST(instance_data_past_a_materials_instance_component_is_dropped_and_the_rest_reaches_the_shader) {
    struct test_child child;
    SPAWN(cuts_instance_data, &child);
    check_child(&child);
}

// ---- pivots placing the sprite around its node, and culling by the sprite's own bounds

static void pivoting(void) {
    make_scene_clearing_to((cog_color){255, 0, 255, 255});
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite bottom = quadrants_pivoted(atlas, (cog_vec2){0, -0.5f}),
                   top_right = quadrants_pivoted(atlas, (cog_vec2){0.5f, 0.5f}),
                   right = quadrants_pivoted(atlas, (cog_vec2){0.5f, 0}),
                   far = quadrants_pivoted(atlas, (cog_vec2){0, 10});
    sprite_node(bottom, (cog_vec2){0, 0}, -100, 0);
    sprite_node(top_right, (cog_vec2){0, 0}, 100, 0);
    // Its node 5 past the target's right edge, the sprite reaching 11 into it.
    cog_legacy_node edge = sprite_node(right, (cog_vec2){0, 0}, target_width / 2 + 5, 0);
    // Its node in the middle, the sprite ten sizes below it, off the target.
    cog_legacy_node away = sprite_node(far, (cog_vec2){0, 0}, 0, 0);
    cog_scene_inspect(true);
    CHECK(settle_sprite(far));
    // The bottom centre at (-100, 0): the sprite spans -108 to -92 across and 0 to 16 up.
    PROBE({AT(-104, 12), RED}, {AT(-96, 12), GREEN}, {AT(-104, 4), BLUE}, {AT(-96, 4), YELLOW},
          {AT(-100, -4), MAGENTA}, {AT(-100, 20), MAGENTA},
          // The top right at (100, 0): it spans 84 to 100 across and -16 to 0 up.
          {AT(88, -4), RED}, {AT(96, -4), GREEN}, {AT(88, -12), BLUE}, {AT(96, -12), YELLOW}, {AT(104, -4), MAGENTA},
          {AT(96, 4), MAGENTA},
          // Its right half's left quarter shows at the edge.
          {AT(target_width / 2 - 2, 4), GREEN}, {AT(target_width / 2 - 2, -4), YELLOW}, {AT(0, 0), MAGENTA});
    const cog_scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(1, pass->culled_count);
    CHECK_EQ_UINT(away.id, cog_scene_entity_node(pass->culled[0]).id);
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK_EQ_UINT(3, pass->draws[0].instance_count);
    bool drawn = false;
    for (uint32_t i = 0; i < pass->draws[0].instance_count; i++) drawn |= cog_scene_entity_node(pass->draws[0].entities[i]).id == edge.id;
    CHECK(drawn);
}

BODY(pivoting)

TEST_CHILD(pivots) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_pivoting);
}

TEST(a_pivot_places_the_sprite_around_its_node_and_a_sprite_is_culled_by_where_it_draws_not_its_nodes_centre) {
    struct test_child child;
    SPAWN(pivots, &child);
    check_child(&child);
}

// ---- colours multiplying white sprites, white by default, kept when the sprite changes

// A 4 by 4 sprite of one colour, as the atlas's RGBA pixels take it, inserted into atlas.
static cog_gfx_sprite solid(cog_gfx_atlas atlas, uint8_t r, uint8_t g, uint8_t b) {
    uint8_t pixels[4 * 4][4];
    for (int i = 0; i < 16; i++) memcpy(pixels[i], (uint8_t[]){r, g, b, 255}, 4);
    return cog_gfx_atlas_insert(cog_new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){4, 4}, nullptr);
}

static void coloring(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite white = solid(atlas, 255, 255, 255), also_white = solid(atlas, 255, 255, 255);
    cog_vec2 size = {40, 40};
    cog_legacy_node red = sprite_node(white, size, -200, 0), plain = sprite_node(white, size, -100, 0),
             mixed = sprite_node(white, size, 0, 0), changed = sprite_node(white, size, 100, 0);
    cog_legacy_node_set_sprite_color(red, (cog_color){255, 0, 0, 255});
    cog_legacy_node_set_sprite_color(mixed, (cog_color){128, 64, 200, 255});
    cog_legacy_node_set_sprite_color(changed, (cog_color){0, 255, 0, 255});
    cog_legacy_node_set_sprite(changed, also_white, (cog_vec2){40, 40});
    CHECK(settle_sprite(also_white));
    // An sRGB colour times white reads back as itself.
    PROBE({AT(-200, 0), RED}, {AT(-100, 0), WHITE}, {AT(0, 0), {200, 64, 128, 255}, 1}, {AT(100, 0), GREEN},
          {AT(200, 0), BLACK});
}

BODY(coloring)

TEST_CHILD(colors) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_coloring);
}

TEST(a_colour_multiplies_a_white_sprite_one_never_given_a_colour_draws_white_and_a_change_of_sprite_keeps_it) {
    struct test_child child;
    SPAWN(colors, &child);
    check_child(&child);
}

// ---- a custom sprite material's own fields, kept with the material when the sprite changes

// Places each node's mesh as its CogSprite does, in the colour of its own field after it.
static const char custom_wgsl[] = "#include cog:wgsl/scene\n"
                                  "#include cog:wgsl/sprite\n"
                                  "struct Custom { sprite: CogSprite, tint: vec4f }\n"
                                  "@group(0) @binding(2) var<storage> instances: array<Custom>;\n"
                                  "struct F { @builtin(position) p: vec4f, @location(0) @interpolate(flat) i: u32 }\n"
                                  "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> F {\n"
                                  "    let at = cog_sprite_position(instances[cog_slot(i)].sprite, p);\n"
                                  "    return F(scene.projection * scene.view * cog_world(i) * vec4f(at, 1.0), i);\n"
                                  "}\n"
                                  "@fragment fn fs_color(f: F) -> @location(0) vec4f { return instances[cog_slot(f.i)].tint; }\n";

static void customizing(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_shader shader = cog_gfx_shader_create(cog_new_resource_id(), custom_wgsl, nullptr, 0);
    cog_material own = cog_material_create(
        cog_new_resource_id(),
        &(cog_material_desc){.shader = shader,
                             .instance_component = cog_scene_legacy_instance_component(COG_SPRITE_INSTANCE_SIZE + 16)});
    cog_gfx_sprite small = solid(make_atlas(), 255, 0, 0), large = quadrants(make_atlas());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_material(node, own);
    cog_legacy_node_set_sprite(node, small, (cog_vec2){0, 0});
    const float green[4] = {0, 1, 0, 1};
    cog_legacy_node_set_material_instance_data(node, COG_SPRITE_INSTANCE_SIZE, COG_BYTES(green));
    CHECK(settle_sprite(small) && settle_shader(shader));
    // 4 by 4 pixels about the origin.
    PROBE({AT(1, 1), GREEN}, {AT(-2, -1), GREEN}, {AT(4, 0), BLACK}, {AT(0, 6), BLACK});
    cog_legacy_node_set_sprite(node, large, (cog_vec2){0, 0});
    CHECK_EQ_UINT(own.id, cog_legacy_node_get_material(node).id);
    CHECK(settle_sprite(large));
    // 16 by 16 now, still green.
    PROBE({AT(1, 1), GREEN}, {AT(6, -6), GREEN}, {AT(-7, 7), GREEN}, {AT(10, 0), BLACK});
}

BODY(customizing)

TEST_CHILD(customizes) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_customizing);
}

TEST(a_custom_sprite_materials_own_fields_and_the_material_are_kept_when_the_sprite_changes_as_its_shader_shows) {
    struct test_child child;
    SPAWN(customizes, &child);
    check_child(&child);
}

// ---- a linear atlas blends a scaled-up checker's edges where a nearest one keeps them hard

// A 2 by 2 checker, black at its top left, inserted into an RGBA8_SRGB atlas sampled with filter.
static cog_gfx_sprite checker(cog_gfx_filter filter) {
    cog_gfx_atlas atlas = cog_gfx_atlas_create(
        cog_new_resource_id(),
        &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .filter = filter, .page_size = 64});
    const uint8_t pixels[2][2][4] = {{{0, 0, 0, 255}, {255, 255, 255, 255}}, {{255, 255, 255, 255}, {0, 0, 0, 255}}};
    return cog_gfx_atlas_insert(cog_new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){2, 2}, nullptr);
}

static void filtering(void) {
    make_scene_clearing_to((cog_color){255, 0, 255, 255});
    cog_gfx_sprite nearest = checker(COG_GFX_FILTER_NEAREST), linear = checker(COG_GFX_FILTER_LINEAR);
    cog_legacy_node a = cog_legacy_node_create(scene, (cog_legacy_node){}), b = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_sprite(a, nearest, (cog_vec2){64, 64});
    cog_legacy_node_set_sprite(b, linear, (cog_vec2){64, 64});
    cog_legacy_node_set_position(a, (cog_vec3){-100, 0, 0});
    cog_legacy_node_set_position(b, (cog_vec3){100, 0, 0});
    CHECK(settle_sprite(nearest) && settle_sprite(linear));
    // In the sprite's top quarter, rows read only its top texels. Across the middle, the 31st and 32nd columns of 64
    // sample 0.484375 and 0.515625 of the way from the black texel's centre to the white one's: linear blends them,
    // in linear space; nearest takes the nearer.
    uint8_t left = srgb_byte(31.0 / 64), right = srgb_byte(33.0 / 64);
    PROBE({AT(-101, 22), BLACK}, {AT(-100, 22), WHITE}, {AT(-120, 22), BLACK}, {AT(-80, 22), WHITE},
          {AT(99, 22), {left, left, left, 255}, 2}, {AT(100, 22), {right, right, right, 255}, 2},
          {AT(80, 22), BLACK}, {AT(120, 22), WHITE});
}

BODY(filtering)

TEST_CHILD(filters) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_filtering);
}

TEST(a_linear_atlas_blends_a_scaled_up_checkers_edges_where_a_nearest_one_keeps_them_hard) {
    struct test_child child;
    SPAWN(filters, &child);
    check_child(&child);
}

// ---- a thousand sprites of one atlas, on several pages, of several sizes and colours: one draw

// The grid of a thousand: 40 columns of 16 pixels by 25 rows of 8, filling the target from its top left.
constexpr int columns = 40, rows = 25;

// The centre of the cell in column and row, in world units.
#define CELL_X(column) (-target_width / 2 + 8 + 16 * (column))
#define CELL_Y(row) (target_height / 2 - 4 - 8 * (row))

// Each cell's sprite: red from its column, green from its row and blue full, of 2 to 4 pixels across and 2 or 3 down;
// and its node's colour, keeping red and green and halving blue in every other cell, in sRGB.
#define CELL_RED(column) ((uint8_t)((column) * 6))
#define CELL_GREEN(row) ((uint8_t)((row) * 10))
#define CELL_BLUE(column, row) ((uint8_t)(((column) + (row)) % 2 ? 128 : 255))

static void drawing_a_thousand(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_atlas atlas = make_atlas();
    static cog_legacy_node nodes[columns * rows];
    static probe_point points[columns * rows];
    cog_gfx_sprite last = {};
    uint32_t pages = 0;
    for (int row = 0; row < rows; row++) {
        for (int column = 0; column < columns; column++) {
            int i = row * columns + column;
            cog_size size = {2 + i % 3, 2 + i % 2};
            uint8_t pixels[4 * 3][4];
            for (int p = 0; p < size.w * size.h; p++)
                memcpy(pixels[p], (uint8_t[]){CELL_RED(column), CELL_GREEN(row), 255, 255}, 4);
            last = cog_gfx_atlas_insert(cog_new_resource_id(), atlas,
                                        (cog_bytes){pixels, (size_t)size.w * size.h * 4}, size, nullptr);
            uint32_t page = cog_gfx_sprite_get_info(last).layer;
            if (page + 1 > pages) pages = page + 1;
            cog_legacy_node node = nodes[i] = cog_legacy_node_create(scene, (cog_legacy_node){});
            cog_legacy_node_set_sprite(node, last, (cog_vec2){10 + 2 * (i % 3), 4 + 2 * (i % 2)});
            cog_legacy_node_set_sprite_color(node, (cog_color){255, 255, CELL_BLUE(column, row), 255});
            cog_legacy_node_set_position(node, (cog_vec3){CELL_X(column), CELL_Y(row), 0});
            points[i] = (probe_point){AT(CELL_X(column), CELL_Y(row)),
                                      {CELL_BLUE(column, row), CELL_GREEN(row), CELL_RED(column), 255},
                                      1};
        }
    }
    CHECK(pages >= 3);
    cog_scene_inspect(true);
    CHECK(settle_sprite(last));
    CHECK(probe_check(points, columns * rows, __FILE__, __LINE__));
    const cog_scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK_EQ_UINT(0, pass->culled_count);
    const cog_scene_inspected_draw *draw = &pass->draws[0];
    CHECK_EQ_UINT(cog_mesh_get("cog:meshes/quad").id, draw->mesh.id);
    CHECK_EQ_UINT(cog_legacy_node_get_material(nodes[0]).id, draw->material.id);
    CHECK_EQ_UINT(columns * rows, draw->instance_count);
    for (int i = 0; i < columns * rows; i++) CHECK_EQ_UINT(nodes[i].id, cog_scene_entity_node(draw->entities[i]).id);
}

BODY(drawing_a_thousand)

TEST_CHILD(sprite_draws_a_thousand) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_drawing_a_thousand);
}

TEST(a_thousand_sprites_of_one_atlas_on_several_pages_sizes_and_colours_are_one_draw_each_showing_its_own_sprite) {
    struct test_child child;
    SPAWN(sprite_draws_a_thousand, &child);
    check_child(&child);
}

// ---- a sprite whose image is still decoding: nothing, then its pixel size once READY, with no further call

static void waiting(void) {
    make_scene_clearing_to((cog_color){255, 0, 255, 255});
    __atomic_store_n(&cog_gfx_image_decodes_held, true, __ATOMIC_RELEASE);
    cog_gfx_sprite sprite =
        cog_gfx_atlas_insert_image(cog_new_resource_id(), make_atlas(), COG_BYTES(quadrants_jpg), nullptr);
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_sprite(node, sprite, (cog_vec2){0, 0});
    CHECK(settle_shader(cog_gfx_shader_get("cog:shaders/sprite")));
    for (int i = 0; i < 3; i++) CHECK(cog_test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_gfx_sprite_get_state(sprite));
    PROBE({AT(-4, 4), MAGENTA}, {AT(4, -4), MAGENTA}, {AT(0, 0), MAGENTA});
    CHECK_EQ_UINT(0, cog_legacy_node_get_mesh(node).id);
    __atomic_store_n(&cog_gfx_image_decodes_held, false, __ATOMIC_RELEASE);
    while (cog_gfx_sprite_get_state(sprite) == COG_RESOURCE_PENDING) CHECK(cog_test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_sprite_get_state(sprite));
    // 16 by 16 about the origin, the JPEG's quadrants within what its compression gives.
    PROBE({AT(-4, 4), RED, jpeg_tolerance}, {AT(4, 4), GREEN, jpeg_tolerance}, {AT(-4, -4), BLUE, jpeg_tolerance},
          {AT(4, -4), WHITE, jpeg_tolerance}, {AT(10, 0), MAGENTA}, {AT(0, -10), MAGENTA});
}

BODY(waiting)

TEST_CHILD(waits) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_waiting);
}

TEST(a_sprite_still_decoding_draws_nothing_then_draws_at_its_pixel_size_in_the_first_frame_after_it_reads_ready) {
    struct test_child child;
    SPAWN(waits, &child);
    check_child(&child);
}
