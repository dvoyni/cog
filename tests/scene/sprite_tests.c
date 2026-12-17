// Sprite entities and material instance data (api.md, scene; architecture.md, Scene, Sprites and Instancing): instance
// data written at offsets and read back; what an update derives from cog_sprite, the quad, the material shared per
// atlas and cog_sprite_data, and takes away with it, a material of the entity's own staying; a sprite still decoding,
// stale or 0 sprites, and the legacy sprite nodes over cog_sprite, in this process; then, each in a child stepping an
// offscreen cog_test_run, a sprite of four quadrants drawn through cog:shaders/sprite with nearest filtering at its
// pixel size, twice it and mirrored, a half-transparent sprite blended in linear space, instance data cut to each
// material's instance component reaching a shader, pivots, colours, a custom sprite material, filtering, a thousand sprites
// given cog_sprite in one buffer drawn in one batch after one update, and a sprite still decoding, all read back at
// probe pixels.

#include "core/core.h"
#include "gfx/gfx.h"
#include "gfx/images.h"
#include "scene/scene.h"
#include "cog.h"
#include "cog_test.h"
#include "probe.h"
#include "run.h"
#include "test.h"

#include "offscreen.h"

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

// ---- sprites derived by an update, with no device

// What entity of world carries: its mesh and material, {0} for none, and its cog_sprite_data, NULL for none.
static cog_mesh mesh_of(cog_world world, cog_entity entity) {
    const cog_mesh *mesh = cog_entity_read(world, entity, COG_MESH);
    return mesh ? *mesh : (cog_mesh){};
}

static cog_material material_of(cog_world world, cog_entity entity) {
    const cog_material *material = cog_entity_read(world, entity, COG_MATERIAL);
    return material ? *material : (cog_material){};
}

static const cog_sprite_data *data_of(cog_world world, cog_entity entity) {
    return cog_entity_read(world, entity, COG_SPRITE_DATA);
}

TEST(an_update_gives_a_sprite_entity_the_quad_its_atlass_material_and_its_cog_sprite_data_its_pixel_size_for_size_0) {
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite_desc desc = {.pivot = {0, -0.5f}, .nine_slice = {1, 2, 3, 4}};
    uint8_t pixels[4 * 6 * 4] = {};
    cog_gfx_sprite sprite =
        cog_gfx_atlas_insert(cog_new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){4, 6}, &desc);
    cog_gfx_sprite_info info = cog_gfx_sprite_get_info(sprite);
    cog_world world = cog_world_create();
    cog_scene scene = cog_scene_create(world);
    cog_entity entity = sprite_entity(world, sprite, (cog_vec2){0, 0}, 0, 0);
    // Nothing is derived before the update.
    CHECK_EQ_UINT(0, mesh_of(world, entity).id);
    cog_scene_update(scene);
    CHECK_EQ_UINT(cog_mesh_get("cog:meshes/quad").id, mesh_of(world, entity).id);
    CHECK(material_of(world, entity).id != 0);
    const cog_sprite_data *data = data_of(world, entity);
    CHECK(data);
    CHECK(memcmp(&info.uv, &data->uv, sizeof info.uv) == 0);
    CHECK(memcmp(&desc.nine_slice, &data->nine_slice, sizeof desc.nine_slice) == 0);
    CHECK_EQ_FLOAT(4, data->size.x, 0);
    CHECK_EQ_FLOAT(6, data->size.y, 0);
    CHECK_EQ_FLOAT(0, data->pivot.x, 0);
    CHECK_EQ_FLOAT(-0.5f, data->pivot.y, 0);
    CHECK_EQ_UINT(info.layer, data->page);
    CHECK_EQ_UINT(cog_scene_sprite_pixel_size, data->flags);
    CHECK(memcmp(&(cog_color){255, 255, 255, 255}, &data->color, sizeof data->color) == 0);
    // A size given is kept, at the next update.
    write_sprite(world, entity, sprite, (cog_vec2){32, 8});
    cog_scene_update(scene);
    data = data_of(world, entity);
    CHECK_EQ_FLOAT(32, data->size.x, 0);
    CHECK_EQ_FLOAT(8, data->size.y, 0);
    CHECK_EQ_UINT(0, data->flags);
    cog_world_destroy(world);
    cog_gfx_atlas_destroy(atlas);
}

TEST(sprite_entities_of_one_atlas_share_a_material_and_a_sprite_of_another_atlas_has_another) {
    cog_gfx_atlas first = make_atlas(), second = make_atlas();
    cog_world world = cog_world_create(), other_world = cog_world_create();
    cog_scene scene = cog_scene_create(world), other = cog_scene_create(other_world);
    cog_entity one = sprite_entity(world, quadrants(first), (cog_vec2){0, 0}, 0, 0),
               two = sprite_entity(world, quadrants(first), (cog_vec2){0, 0}, 0, 0),
               three = sprite_entity(world, quadrants(second), (cog_vec2){0, 0}, 0, 0);
    // A second scene shares them too.
    cog_entity elsewhere = sprite_entity(other_world, quadrants(second), (cog_vec2){0, 0}, 0, 0);
    cog_scene_update(scene);
    cog_scene_update(other);
    CHECK(material_of(world, one).id != 0);
    CHECK_EQ_UINT(material_of(world, one).id, material_of(world, two).id);
    CHECK(material_of(world, three).id != 0);
    CHECK(material_of(world, three).id != material_of(world, one).id);
    CHECK_EQ_UINT(material_of(world, three).id, material_of(other_world, elsewhere).id);
    cog_world_destroy(other_world);
    cog_world_destroy(world);
    cog_gfx_atlas_destroy(first);
    cog_gfx_atlas_destroy(second);
}

TEST(an_entitys_own_material_stays_while_a_sprite_material_of_another_atlas_is_replaced) {
    cog_gfx_atlas first = make_atlas(), second = make_atlas();
    cog_world world = cog_world_create();
    cog_scene scene = cog_scene_create(world);
    cog_material own = cog_material_create(cog_new_resource_id(),
                                           &(cog_material_desc){.shader = cog_gfx_shader_get("cog:shaders/sprite")});
    cog_entity custom = sprite_entity(world, quadrants(first), (cog_vec2){0, 0}, 0, 0),
               moved = sprite_entity(world, quadrants(first), (cog_vec2){0, 0}, 0, 0),
               reference = sprite_entity(world, quadrants(second), (cog_vec2){0, 0}, 0, 0);
    change_component(world, custom, COG_MATERIAL, &own, true);
    cog_scene_update(scene);
    CHECK_EQ_UINT(own.id, material_of(world, custom).id);
    CHECK_EQ_UINT(cog_mesh_get("cog:meshes/quad").id, mesh_of(world, custom).id);
    CHECK(data_of(world, custom));
    write_sprite(world, moved, quadrants(second), (cog_vec2){0, 0});
    cog_scene_update(scene);
    CHECK_EQ_UINT(material_of(world, reference).id, material_of(world, moved).id);
    cog_world_destroy(world);
    cog_material_destroy(own);
    cog_gfx_atlas_destroy(first);
    cog_gfx_atlas_destroy(second);
}

TEST(removing_cog_sprite_removes_the_quad_the_sprite_material_and_cog_sprite_data_and_a_custom_material_stays) {
    cog_gfx_atlas atlas = make_atlas();
    cog_world world = cog_world_create();
    cog_scene scene = cog_scene_create(world);
    cog_material own = cog_material_create(cog_new_resource_id(),
                                           &(cog_material_desc){.shader = cog_gfx_shader_get("cog:shaders/sprite")});
    cog_entity plain = sprite_entity(world, quadrants(atlas), (cog_vec2){0, 0}, 0, 0),
               custom = sprite_entity(world, quadrants(atlas), (cog_vec2){0, 0}, 0, 0),
               kept = sprite_entity(world, quadrants(atlas), (cog_vec2){0, 0}, 0, 0),
               destroyed = sprite_entity(world, quadrants(atlas), (cog_vec2){0, 0}, 0, 0);
    change_component(world, custom, COG_MATERIAL, &own, true);
    cog_scene_update(scene);
    cog_material sprite_material = material_of(world, plain);
    CHECK(sprite_material.id && sprite_material.id != own.id);
    change_component(world, plain, COG_SPRITE, nullptr, false);
    change_component(world, custom, COG_SPRITE, nullptr, false);
    cog_command_buffer buffer = cog_world_get_command_buffer(world);
    cog_command_buffer_destroy_entities(buffer, &destroyed, 1);
    cog_world_submit(world, buffer);
    cog_world_drain_buffers(world);
    // What scene derived stays until the update.
    CHECK_EQ_UINT(sprite_material.id, material_of(world, plain).id);
    cog_scene_update(scene);
    CHECK_EQ_UINT(0, mesh_of(world, plain).id);
    CHECK_EQ_UINT(0, material_of(world, plain).id);
    CHECK(!data_of(world, plain));
    CHECK_EQ_UINT(0, mesh_of(world, custom).id);
    CHECK_EQ_UINT(own.id, material_of(world, custom).id);
    CHECK(!data_of(world, custom));
    // Its transform stays; and the sprite entity left alone keeps all it had.
    CHECK(cog_entity_read(world, plain, COG_TRANSFORM));
    CHECK_EQ_UINT(cog_mesh_get("cog:meshes/quad").id, mesh_of(world, kept).id);
    CHECK_EQ_UINT(sprite_material.id, material_of(world, kept).id);
    CHECK(data_of(world, kept));
    // Given cog_sprite again, it draws again.
    change_component(world, plain, COG_SPRITE, &(cog_sprite){quadrants(atlas), {0, 0}, {255, 255, 255, 255}}, true);
    cog_scene_update(scene);
    CHECK_EQ_UINT(sprite_material.id, material_of(world, plain).id);
    CHECK(data_of(world, plain));
    cog_world_destroy(world);
    cog_material_destroy(own);
    cog_gfx_atlas_destroy(atlas);
}

TEST(a_stale_sprite_fails_the_update_and_like_sprite_0_leaves_its_entity_nothing_scene_derived) {
    EXPECT_ERROR("cog_scene_update: resource 0x");
    cog_gfx_atlas atlas = make_atlas(), doomed = make_atlas();
    cog_gfx_sprite sprite = quadrants(atlas), stale = quadrants(doomed);
    cog_gfx_atlas_destroy(doomed);
    cog_world world = cog_world_create();
    cog_scene scene = cog_scene_create(world);
    cog_entity staled = sprite_entity(world, sprite, (cog_vec2){0, 0}, 0, 0),
               zeroed = sprite_entity(world, sprite, (cog_vec2){0, 0}, 0, 0),
               never = sprite_entity(world, stale, (cog_vec2){0, 0}, 0, 0);
    cog_scene_update(scene);
    CHECK(data_of(world, staled) && data_of(world, zeroed));
    char expected[96];
    snprintf(expected, sizeof expected, "cog_scene_update: resource 0x%016llx is stale", (unsigned long long)stale.id);
    CHECK_EQ_STR(expected, cog_get_last_error());
    CHECK_EQ_UINT(0, mesh_of(world, never).id);
    CHECK(!data_of(world, never));
    write_sprite(world, staled, stale, (cog_vec2){0, 0});
    write_sprite(world, zeroed, (cog_gfx_sprite){}, (cog_vec2){0, 0});
    cog_scene_update(scene);
    CHECK_EQ_STR(expected, cog_get_last_error());
    for (int i = 0; i < 2; i++) {
        cog_entity entity = i ? zeroed : staled;
        CHECK_EQ_UINT(0, mesh_of(world, entity).id);
        CHECK_EQ_UINT(0, material_of(world, entity).id);
        CHECK(!data_of(world, entity));
    }
    cog_world_destroy(world);
    cog_gfx_atlas_destroy(atlas);
}

TEST(a_mesh_set_on_a_sprite_entity_holds_until_its_cog_sprite_next_changes) {
    cog_gfx_atlas atlas = make_atlas();
    cog_world world = cog_world_create();
    cog_scene scene = cog_scene_create(world);
    cog_entity entity = sprite_entity(world, quadrants(atlas), (cog_vec2){0, 0}, 0, 0);
    cog_scene_update(scene);
    cog_mesh plane = cog_mesh_get("cog:meshes/plane");
    *(cog_mesh *)cog_entity_write(world, entity, COG_MESH) = plane;
    cog_scene_update(scene);
    CHECK_EQ_UINT(plane.id, mesh_of(world, entity).id);
    write_sprite_color(world, entity, (cog_color){255, 0, 0, 255});
    cog_scene_update(scene);
    CHECK_EQ_UINT(cog_mesh_get("cog:meshes/quad").id, mesh_of(world, entity).id);
    cog_world_destroy(world);
    cog_gfx_atlas_destroy(atlas);
}

TEST(a_sprite_whose_image_is_decoding_leaves_its_entity_no_mesh_and_keeps_its_material_while_it_waits) {
    __atomic_store_n(&cog_gfx_image_decodes_held, true, __ATOMIC_RELEASE);
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite decoding =
        cog_gfx_atlas_insert_image(cog_new_resource_id(), atlas, COG_BYTES(quadrants_jpg), nullptr);
    cog_world world = cog_world_create();
    cog_scene scene = cog_scene_create(world);
    cog_entity entity = sprite_entity(world, decoding, (cog_vec2){0, 0}, 0, 0);
    cog_scene_update(scene);
    CHECK_EQ_UINT(0, mesh_of(world, entity).id);
    CHECK_EQ_UINT(0, material_of(world, entity).id);
    CHECK(!data_of(world, entity));
    // A placed sprite given next is derived at the next update.
    write_sprite(world, entity, quadrants(atlas), (cog_vec2){0, 0});
    cog_scene_update(scene);
    CHECK_EQ_UINT(cog_mesh_get("cog:meshes/quad").id, mesh_of(world, entity).id);
    // Given one decoding again, it lets its quad go, drawing nothing, and keeps its material.
    cog_material material = material_of(world, entity);
    write_sprite(world, entity, decoding, (cog_vec2){0, 0});
    cog_scene_update(scene);
    cog_scene_update(scene);
    CHECK_EQ_UINT(0, mesh_of(world, entity).id);
    CHECK_EQ_UINT(material.id, material_of(world, entity).id);
    // Gone before its decode is let go, so its item ends without reading the atlas destroyed next.
    cog_gfx_sprite_destroy(decoding);
    __atomic_store_n(&cog_gfx_image_decodes_held, false, __ATOMIC_RELEASE);
    cog_world_destroy(world);
    cog_gfx_atlas_destroy(atlas);
}

TEST(a_sprite_entitys_bounds_are_its_meshs_scaled_to_its_size_around_its_pivot) {
    cog_gfx_atlas atlas = make_atlas();
    uint8_t pixels[4 * 4 * 4] = {};
    cog_gfx_sprite sprite = cog_gfx_atlas_insert(cog_new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){4, 4},
                                                 &(cog_gfx_sprite_desc){.pivot = {0.5f, -0.5f}});
    cog_world world = cog_world_create();
    cog_scene scene = cog_scene_create(world);
    cog_entity entity = sprite_entity(world, sprite, (cog_vec2){20, -10}, 100, 50);
    cog_scene_update(scene);
    cog_box bounds = cog_scene_sprite_bounds(data_of(world, entity), nullptr,
                                             (cog_box){{-0.5f, -0.5f, 0}, {0.5f, 0.5f, 0}}, "test");
    // Its top right at the entity, mirrored down by the negative height.
    CHECK_EQ_FLOAT(-20, bounds.min.x, 1e-5f);
    CHECK_EQ_FLOAT(0, bounds.max.x, 1e-5f);
    CHECK_EQ_FLOAT(-10, bounds.min.y, 1e-5f);
    CHECK_EQ_FLOAT(0, bounds.max.y, 1e-5f);
    // Its cog_bounds, once the quad is ready, are those at its world transform.
    const cog_bounds *derived = cog_entity_read(world, entity, COG_BOUNDS);
    if (derived) {
        CHECK_EQ_FLOAT(80, derived->box.min.x, 1e-4f);
        CHECK_EQ_FLOAT(100, derived->box.max.x, 1e-4f);
        CHECK_EQ_FLOAT(40, derived->box.min.y, 1e-4f);
        CHECK_EQ_FLOAT(50, derived->box.max.y, 1e-4f);
    }
    cog_world_destroy(world);
    cog_gfx_atlas_destroy(atlas);
}

TEST(the_embedded_sprite_shader_is_there_with_nothing_loaded) {
    cog_scene_destroy(cog_scene_create(cog_world_create()));
    CHECK(cog_gfx_shader_get("cog:shaders/sprite").id != 0);
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_get_resource_state("cog:shaders/sprite"));
}

// ---- legacy sprite nodes, writing cog_sprite, with no device

// node's cog_sprite, zero where it has none.
static cog_sprite sprite_of(cog_legacy_node node) {
    const cog_sprite *sprite = cog_scene_node_read(node, COG_SPRITE);
    return sprite ? *sprite : (cog_sprite){};
}

TEST(a_legacy_sprite_node_writes_its_cog_sprite_white_until_given_a_colour_kept_when_the_sprite_changes) {
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite first = quadrants(atlas), second = quadrants(atlas);
    cog_world world = cog_world_create();
    cog_scene scene = cog_scene_create(world);
    cog_legacy_node plain = cog_legacy_node_create(scene, (cog_legacy_node){}),
                    after = cog_legacy_node_create(scene, (cog_legacy_node){}),
                    before = cog_legacy_node_create(scene, (cog_legacy_node){});
    const cog_color tint = {0x10, 0x20, 0x40, 0x80}, white = {255, 255, 255, 255};
    cog_legacy_node_set_sprite(plain, first, (cog_vec2){3, 4});
    cog_sprite written = sprite_of(plain);
    CHECK_EQ_UINT(first.id, written.sprite.id);
    CHECK_EQ_FLOAT(3, written.size.x, 0);
    CHECK_EQ_FLOAT(4, written.size.y, 0);
    CHECK(memcmp(&white, &written.color, sizeof white) == 0);
    cog_legacy_node_set_sprite(after, first, (cog_vec2){0, 0});
    cog_legacy_node_set_sprite_color(after, tint);
    cog_legacy_node_set_sprite_color(before, tint);
    cog_legacy_node_set_sprite(before, first, (cog_vec2){0, 0});
    cog_legacy_node_set_sprite(after, second, (cog_vec2){0, 0});
    cog_legacy_node_set_sprite(before, second, (cog_vec2){0, 0});
    for (int i = 0; i < 2; i++) {
        written = sprite_of(i ? before : after);
        CHECK_EQ_UINT(second.id, written.sprite.id);
        CHECK(memcmp(&tint, &written.color, sizeof tint) == 0);
    }
    // The update derives the rest, as for any entity.
    cog_scene_update(scene);
    CHECK_EQ_UINT(cog_mesh_get("cog:meshes/quad").id, cog_legacy_node_get_mesh(plain).id);
    CHECK(memcmp(&tint, &data_of(world, cog_scene_node_entity(after))->color, sizeof tint) == 0);
    cog_world_destroy(world);
    cog_gfx_atlas_destroy(atlas);
}

TEST(a_stale_sprite_or_node_logs_the_stale_use_and_changes_nothing_and_handle_0_is_ignored_silently) {
    EXPECT_ERROR("cog_legacy_node_set_sprite: resource 0x");
    EXPECT_ERROR("cog_legacy_node_set_sprite: node 0x");
    cog_gfx_atlas atlas = make_atlas(), doomed = make_atlas();
    cog_gfx_sprite sprite = quadrants(atlas), stale = quadrants(doomed);
    cog_gfx_atlas_destroy(doomed);
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){}),
                    bare = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_sprite(node, sprite, (cog_vec2){0, 0});
    cog_sprite before = sprite_of(node);

    char expected[96];
    snprintf(expected, sizeof expected, "cog_legacy_node_set_sprite: resource 0x%016llx is stale",
             (unsigned long long)stale.id);
    cog_legacy_node_set_sprite(node, stale, (cog_vec2){5, 5});
    CHECK_EQ_STR(expected, cog_get_last_error());
    cog_legacy_node_set_sprite(bare, stale, (cog_vec2){5, 5});
    CHECK(!cog_scene_node_read(bare, COG_SPRITE));

    cog_legacy_node gone = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_destroy(gone);
    snprintf(expected, sizeof expected, "cog_legacy_node_set_sprite: node 0x%016llx is stale",
             (unsigned long long)gone.id);
    cog_legacy_node_set_sprite(gone, sprite, (cog_vec2){0, 0});
    CHECK_EQ_STR(expected, cog_get_last_error());

    // Handle 0 logs nothing, which the harness would fail, and leaves the last error as it was.
    cog_legacy_node_set_sprite(node, (cog_gfx_sprite){}, (cog_vec2){5, 5});
    cog_legacy_node_set_sprite((cog_legacy_node){}, sprite, (cog_vec2){5, 5});
    CHECK_EQ_STR(expected, cog_get_last_error());
    cog_sprite after = sprite_of(node);
    CHECK(memcmp(&before, &after, sizeof before) == 0);
    cog_scene_destroy(scene);
    cog_gfx_atlas_destroy(atlas);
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
    CHECK(!cog_scene_node_read(node, COG_SPRITE));
    cog_scene_destroy(scene);
}

// ---- drawn offscreen, read back at probe pixels


// ---- four quadrants at their pixel size, twice it, and mirrored

static void drawing_quadrants(void) {
    make_scene_clearing_to((cog_color){255, 0, 255, 255});
    cog_gfx_sprite sprite = quadrants(make_atlas());
    cog_entity entity = sprite_entity(scene_world, sprite, (cog_vec2){0, 0}, 0, 0);
    CHECK(settle_sprite(sprite));
    // 16 by 16 pixels about the origin: each quadrant's centre 4 pixels in from the middle.
    PROBE({AT(-4, 4), RED}, {AT(4, 4), GREEN}, {AT(-4, -4), BLUE}, {AT(4, -4), YELLOW}, {AT(-7, 7), RED},
          {AT(7, -7), YELLOW}, {AT(12, 0), MAGENTA}, {AT(0, 12), MAGENTA}, {AT(-12, -12), MAGENTA});
    write_sprite(scene_world, entity, sprite, (cog_vec2){32, 32});
    PROBE({AT(-8, 8), RED}, {AT(8, 8), GREEN}, {AT(-8, -8), BLUE}, {AT(8, -8), YELLOW}, {AT(12, 4), GREEN},
          {AT(-15, -15), BLUE}, {AT(20, 0), MAGENTA}, {AT(0, -20), MAGENTA});
    write_transform(scene_world, entity, 0, 0, (cog_vec3){-1, 1, 1});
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
    sprite_entity(scene_world, sprite, (cog_vec2){40, 40}, 0, 0);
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

// ---- pivots placing the sprite around its entity, and culling by the sprite's own bounds

static void pivoting(void) {
    make_scene_clearing_to((cog_color){255, 0, 255, 255});
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite bottom = quadrants_pivoted(atlas, (cog_vec2){0, -0.5f}),
                   top_right = quadrants_pivoted(atlas, (cog_vec2){0.5f, 0.5f}),
                   right = quadrants_pivoted(atlas, (cog_vec2){0.5f, 0}),
                   far = quadrants_pivoted(atlas, (cog_vec2){0, 10});
    sprite_entity(scene_world, bottom, (cog_vec2){0, 0}, -100, 0);
    sprite_entity(scene_world, top_right, (cog_vec2){0, 0}, 100, 0);
    // Its entity 5 past the target's right edge, the sprite reaching 11 into it.
    cog_entity edge = sprite_entity(scene_world, right, (cog_vec2){0, 0}, target_width / 2 + 5, 0);
    // Its entity in the middle, the sprite ten sizes below it, off the target.
    cog_entity away = sprite_entity(scene_world, far, (cog_vec2){0, 0}, 0, 0);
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
    CHECK_EQ_UINT(away.index, pass->culled[0].index);
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK_EQ_UINT(3, pass->draws[0].instance_count);
    bool drawn = false;
    for (uint32_t i = 0; i < pass->draws[0].instance_count; i++) drawn |= pass->draws[0].entities[i].index == edge.index;
    CHECK(drawn);
}

BODY(pivoting)

TEST_CHILD(pivots) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_pivoting);
}

TEST(a_pivot_places_the_sprite_around_its_entity_and_a_sprite_is_culled_by_where_it_draws_not_its_entitys_centre) {
    struct test_child child;
    SPAWN(pivots, &child);
    check_child(&child);
}

// ---- colours multiplying white sprites, kept when the sprite changes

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
    cog_entity red = sprite_entity(scene_world, white, size, -200, 0);
    sprite_entity(scene_world, white, size, -100, 0);
    cog_entity mixed = sprite_entity(scene_world, white, size, 0, 0),
               changed = sprite_entity(scene_world, white, size, 100, 0);
    write_sprite_color(scene_world, red, (cog_color){255, 0, 0, 255});
    write_sprite_color(scene_world, mixed, (cog_color){128, 64, 200, 255});
    write_sprite_color(scene_world, changed, (cog_color){0, 255, 0, 255});
    write_sprite(scene_world, changed, also_white, (cog_vec2){40, 40});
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

TEST(a_colour_multiplies_a_white_sprite_white_draws_it_as_it_is_and_a_change_of_sprite_keeps_the_colour) {
    struct test_child child;
    SPAWN(colors, &child);
    check_child(&child);
}

// ---- a custom sprite material's own fields, kept with the material when the sprite changes

// Places each entity's mesh as its sprite does, in the colour of its own field, its instance data.
static const char custom_wgsl[] = "#include cog:wgsl/scene\n"
                                  "#include cog:wgsl/sprite\n"
                                  "@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"
                                  "struct F { @builtin(position) p: vec4f, @location(0) @interpolate(flat) i: u32 }\n"
                                  "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> F {\n"
                                  "    let at = cog_sprite_position(i, p);\n"
                                  "    return F(scene.projection * scene.view * cog_world(i) * vec4f(at, 1.0), i);\n"
                                  "}\n"
                                  "@fragment fn fs_color(f: F) -> @location(0) vec4f { return instances[cog_slot(f.i)]; }\n";

static void customizing(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_shader shader = cog_gfx_shader_create(cog_new_resource_id(), custom_wgsl, nullptr, 0);
    cog_material own = cog_material_create(
        cog_new_resource_id(),
        &(cog_material_desc){.shader = shader, .instance_component = cog_scene_legacy_instance_component(16)});
    cog_gfx_sprite small = solid(make_atlas(), 255, 0, 0), large = quadrants(make_atlas());
    // A node's entity, for its instance data, given its material and cog_sprite through buffers.
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_entity entity = cog_scene_node_entity(node);
    change_component(scene_world, entity, COG_MATERIAL, &own, true);
    change_component(scene_world, entity, COG_SPRITE, &(cog_sprite){small, {0, 0}, {255, 255, 255, 255}}, true);
    const float green[4] = {0, 1, 0, 1};
    cog_legacy_node_set_material_instance_data(node, 0, COG_BYTES(green));
    CHECK(settle_sprite(small) && settle_shader(shader));
    // 4 by 4 pixels about the origin.
    PROBE({AT(1, 1), GREEN}, {AT(-2, -1), GREEN}, {AT(4, 0), BLACK}, {AT(0, 6), BLACK});
    write_sprite(scene_world, entity, large, (cog_vec2){0, 0});
    CHECK(settle_sprite(large));
    CHECK_EQ_UINT(own.id, cog_legacy_node_get_material(node).id);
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
    sprite_entity(scene_world, nearest, (cog_vec2){64, 64}, -100, 0);
    sprite_entity(scene_world, linear, (cog_vec2){64, 64}, 100, 0);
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

// ---- a thousand entities given cog_sprite in one buffer, of one atlas, on several pages, of several sizes and
// colours: one draw after one update

// The grid of a thousand: 40 columns of 16 pixels by 25 rows of 8, filling the target from its top left.
constexpr int columns = 40, rows = 25;

// The centre of the cell in column and row, in world units.
#define CELL_X(column) (-target_width / 2 + 8 + 16 * (column))
#define CELL_Y(row) (target_height / 2 - 4 - 8 * (row))

// Each cell's sprite: red from its column, green from its row and blue full, of 2 to 4 pixels across and 2 or 3 down;
// and its entity's colour, keeping red and green and halving blue in every other cell, in sRGB.
#define CELL_RED(column) ((uint8_t)((column) * 6))
#define CELL_GREEN(row) ((uint8_t)((row) * 10))
#define CELL_BLUE(column, row) ((uint8_t)(((column) + (row)) % 2 ? 128 : 255))

static void drawing_a_thousand(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    CHECK(settle_shader(cog_gfx_shader_get("cog:shaders/sprite")));
    cog_gfx_atlas atlas = make_atlas();
    static cog_entity entities[columns * rows];
    static cog_transform transforms[columns * rows];
    static cog_sprite sprites[columns * rows];
    static probe_point points[columns * rows];
    uint32_t pages = 0;
    for (int row = 0; row < rows; row++) {
        for (int column = 0; column < columns; column++) {
            int i = row * columns + column;
            cog_size size = {2 + i % 3, 2 + i % 2};
            uint8_t pixels[4 * 3][4];
            for (int p = 0; p < size.w * size.h; p++)
                memcpy(pixels[p], (uint8_t[]){CELL_RED(column), CELL_GREEN(row), 255, 255}, 4);
            cog_gfx_sprite sprite = cog_gfx_atlas_insert(cog_new_resource_id(), atlas,
                                                         (cog_bytes){pixels, (size_t)size.w * size.h * 4}, size, nullptr);
            uint32_t page = cog_gfx_sprite_get_info(sprite).layer;
            if (page + 1 > pages) pages = page + 1;
            transforms[i] = (cog_transform){{CELL_X(column), CELL_Y(row), 0}, cog_quat_identity(), {1, 1, 1}};
            sprites[i] = (cog_sprite){sprite,
                                      {10 + 2 * (i % 3), 4 + 2 * (i % 2)},
                                      {255, 255, CELL_BLUE(column, row), 255}};
            points[i] = (probe_point){AT(CELL_X(column), CELL_Y(row)),
                                      {CELL_BLUE(column, row), CELL_GREEN(row), CELL_RED(column), 255},
                                      1};
        }
    }
    CHECK(pages >= 3);
    // The entities first, then cog_sprite added to all of them in one buffer.
    cog_command_buffer buffer = cog_world_get_command_buffer(scene_world);
    cog_command_buffer_create_entities(buffer, columns * rows, (const cog_component[]){COG_TRANSFORM},
                                       (const void *[]){transforms}, 1, entities);
    cog_world_submit(scene_world, buffer);
    CHECK_EQ_UINT(0, cog_world_drain_buffers(scene_world));
    buffer = cog_world_get_command_buffer(scene_world);
    cog_command_buffer_add(buffer, entities, columns * rows, COG_SPRITE, sprites);
    cog_world_submit(scene_world, buffer);
    CHECK_EQ_UINT(0, cog_world_drain_buffers(scene_world));
    // One update gives every one of them what it draws with.
    cog_scene_update(scene);
    cog_mesh quad = cog_mesh_get("cog:meshes/quad");
    for (int i = 0; i < columns * rows; i++) {
        const cog_mesh *mesh = cog_entity_read(scene_world, entities[i], COG_MESH);
        CHECK(mesh && mesh->id == quad.id && cog_entity_read(scene_world, entities[i], COG_SPRITE_DATA));
    }
    cog_scene_inspect(true);
    CHECK(probe_check(points, columns * rows, __FILE__, __LINE__));
    const cog_scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK_EQ_UINT(0, pass->culled_count);
    const cog_scene_inspected_draw *draw = &pass->draws[0];
    CHECK_EQ_UINT(quad.id, draw->mesh.id);
    CHECK_EQ_UINT(((const cog_material *)cog_entity_read(scene_world, entities[0], COG_MATERIAL))->id,
                  draw->material.id);
    CHECK_EQ_UINT(columns * rows, draw->instance_count);
    for (int i = 0; i < columns * rows; i++) CHECK_EQ_UINT(entities[i].index, draw->entities[i].index);
}

BODY(drawing_a_thousand)

TEST_CHILD(sprite_draws_a_thousand) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_drawing_a_thousand);
}

TEST(a_thousand_entities_given_cog_sprite_in_one_buffer_draw_in_one_batch_after_one_update_each_showing_its_own_sprite) {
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
    cog_entity entity = sprite_entity(scene_world, sprite, (cog_vec2){0, 0}, 0, 0);
    CHECK(settle_shader(cog_gfx_shader_get("cog:shaders/sprite")));
    for (int i = 0; i < 3; i++) CHECK(cog_test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_gfx_sprite_get_state(sprite));
    PROBE({AT(-4, 4), MAGENTA}, {AT(4, -4), MAGENTA}, {AT(0, 0), MAGENTA});
    CHECK(!cog_entity_read(scene_world, entity, COG_MESH));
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
