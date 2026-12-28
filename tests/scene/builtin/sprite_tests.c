// Sprite entities and instance components (api.md, scene; architecture.md, Scene, Sprites and Instancing): what an
// update derives from cog_sprite, the quad, the one sprite material, cog_sprite_data and the atlas it binds, and takes
// away with it, a material of the entity's own staying; thousands changed at once; a sprite still decoding, stale or 0
// sprites, the built-in white sprite, and what scene gave told from the game's own, in this process; then, each in a
// child stepping an offscreen cog_test_run, a sprite of four quadrants drawn through cog:shaders/sprite with nearest
// filtering at its pixel size, twice it and mirrored, a half-transparent sprite blended in linear space, an entity's
// instance component of each size reaching a shader, pivots, colours, a custom sprite material, filtering, a thousand
// sprites given cog_sprite in one buffer drawn in one batch after one update, a sprite still decoding, and the built-in
// white sprite drawn red at its size, all read back at probe pixels.

#include "gfx/builtin/gfx.h"
#include "gfx/images.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "scene/entities.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include "offscreen.h"

#include <stdio.h>
#include <string.h>

// An atlas of RGBA8_SRGB pages of 64 pixels, sampled with nearest filtering.
static cog_gfx_atlas make_atlas(void) {
    return gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB,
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
    return gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){16, 16},
                                 &(cog_gfx_sprite_desc){.pivot = pivot});
}

// The quadrants sprite, pivoted at its centre.
static cog_gfx_sprite quadrants(cog_gfx_atlas atlas) {
    return quadrants_pivoted(atlas, (cog_vec2){0, 0});
}

// ---- sprites derived by an update, with no device

// entity's cog_sprite_data in world, NULL for none.
static const cog_sprite_data *data_of(cog_world world, cog_entity entity) {
    return ecs_api->entity_read(world, entity, scene_api->sprite_data_component());
}

TEST(an_update_gives_a_sprite_entity_the_quad_the_sprite_material_and_its_cog_sprite_data_its_design_size_for_size_0) {
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite_desc desc = {.pivot = {0, -0.5f}, .nine_slice = {1, 2, 3, 4}, .scale = 2};
    uint8_t pixels[4 * 6 * 4] = {};
    cog_gfx_sprite sprite =
        gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){4, 6}, &desc);
    cog_gfx_sprite_info info = gfx_api->sprite_get_info(sprite);
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_entity entity = sprite_entity(world, sprite, (cog_vec2){0, 0}, 0, 0);
    // Nothing is derived before the update.
    CHECK_EQ_UINT(0, mesh_of(world, entity).id);
    scene_api->update(scene);
    CHECK_EQ_UINT(scene_api->mesh_get("cog:meshes/quad").id, mesh_of(world, entity).id);
    CHECK(material_of(world, entity).id != 0);
    const cog_sprite_data *data = data_of(world, entity);
    CHECK(data);
    CHECK(memcmp(&info.uv, &data->uv, sizeof info.uv) == 0);
    CHECK(memcmp(&desc.nine_slice, &data->nine_slice, sizeof desc.nine_slice) == 0);
    CHECK_EQ_FLOAT(8, data->size.x, 0);
    CHECK_EQ_FLOAT(12, data->size.y, 0);
    CHECK_EQ_UINT(8, data->design_size[0]);
    CHECK_EQ_UINT(12, data->design_size[1]);
    CHECK_EQ_FLOAT(0, data->pivot.x, 0);
    CHECK_EQ_FLOAT(-0.5f, data->pivot.y, 0);
    CHECK_EQ_UINT(info.layer, data->page);
    CHECK_EQ_UINT(scene_sprite_design_size, data->flags);
    CHECK(memcmp(&(cog_color){255, 255, 255, 255}, &data->color, sizeof data->color) == 0);
    // A size given is kept, at the next update.
    write_sprite(world, entity, sprite, (cog_vec2){32, 8});
    scene_api->update(scene);
    data = data_of(world, entity);
    CHECK_EQ_FLOAT(32, data->size.x, 0);
    CHECK_EQ_FLOAT(8, data->size.y, 0);
    CHECK_EQ_UINT(0, data->flags);
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
    gfx_api->atlas_destroy(atlas);
}

// The texture of the atlas scene binds in group 3 for entity's batch, 0 for none.
static uint64_t bound_texture(cog_world world, cog_entity entity) {
    const scene_atlas *atlas = ecs_api->entity_read(world, entity, scene_components.atlas);
    return atlas ? atlas->texture.id : 0;
}

TEST(sprite_entities_of_any_atlas_share_scenes_one_sprite_material_and_each_is_given_its_sprites_atlas) {
    cog_gfx_atlas first = make_atlas(), second = make_atlas();
    cog_world world = ecs_api->world_create(), other_world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world), other = scene_api->create(other_world);
    cog_entity one = sprite_entity(world, quadrants(first), (cog_vec2){0, 0}, 0, 0),
               two = sprite_entity(world, quadrants(first), (cog_vec2){0, 0}, 0, 0),
               three = sprite_entity(world, quadrants(second), (cog_vec2){0, 0}, 0, 0);
    // A second scene shares the material too.
    cog_entity elsewhere = sprite_entity(other_world, quadrants(second), (cog_vec2){0, 0}, 0, 0);
    scene_api->update(scene);
    scene_api->update(other);
    cog_material material = material_of(world, one);
    CHECK(material.id != 0);
    CHECK_EQ_UINT(material.id, material_of(world, two).id);
    CHECK_EQ_UINT(material.id, material_of(world, three).id);
    CHECK_EQ_UINT(material.id, material_of(other_world, elsewhere).id);
    uint64_t first_texture = gfx_api->atlas_get_texture(first).id, second_texture = gfx_api->atlas_get_texture(second).id;
    CHECK_EQ_UINT(first_texture, bound_texture(world, one));
    CHECK_EQ_UINT(first_texture, bound_texture(world, two));
    CHECK_EQ_UINT(second_texture, bound_texture(world, three));
    CHECK_EQ_UINT(second_texture, bound_texture(other_world, elsewhere));
    // Sampled with the atlas's nearest filter.
    const scene_atlas *bound = ecs_api->entity_read(world, one, scene_components.atlas);
    CHECK_EQ_UINT(gfx_api->sampler_get("cog:samplers/nearest_clamp").id, bound->sampler.id);
    scene_api->destroy(other);
    ecs_api->world_destroy(other_world);
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
    gfx_api->atlas_destroy(first);
    gfx_api->atlas_destroy(second);
}

TEST(an_entitys_own_material_stays_and_its_sprite_moved_to_another_atlas_is_given_that_atlas_as_the_others_are) {
    cog_gfx_atlas first = make_atlas(), second = make_atlas();
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_material own = scene_api->material_create(core_api->new_resource_id(),
                                           &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/sprite")});
    cog_entity custom = sprite_entity(world, quadrants(first), (cog_vec2){0, 0}, 0, 0),
               moved = sprite_entity(world, quadrants(first), (cog_vec2){0, 0}, 0, 0),
               reference = sprite_entity(world, quadrants(second), (cog_vec2){0, 0}, 0, 0);
    change_component(world, custom, scene_api->material_component(), &own, true);
    scene_api->update(scene);
    CHECK_EQ_UINT(own.id, material_of(world, custom).id);
    CHECK_EQ_UINT(scene_api->mesh_get("cog:meshes/quad").id, mesh_of(world, custom).id);
    CHECK(data_of(world, custom));
    CHECK_EQ_UINT(gfx_api->atlas_get_texture(first).id, bound_texture(world, custom));
    write_sprite(world, moved, quadrants(second), (cog_vec2){0, 0});
    write_sprite(world, custom, quadrants(second), (cog_vec2){0, 0});
    scene_api->update(scene);
    CHECK_EQ_UINT(material_of(world, reference).id, material_of(world, moved).id);
    CHECK_EQ_UINT(bound_texture(world, reference), bound_texture(world, moved));
    CHECK_EQ_UINT(own.id, material_of(world, custom).id);
    CHECK_EQ_UINT(bound_texture(world, reference), bound_texture(world, custom));
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
    scene_api->material_destroy(own);
    gfx_api->atlas_destroy(first);
    gfx_api->atlas_destroy(second);
}

TEST(removing_cog_sprite_removes_the_quad_the_sprite_material_and_cog_sprite_data_and_a_custom_material_stays) {
    cog_gfx_atlas atlas = make_atlas();
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_material own = scene_api->material_create(core_api->new_resource_id(),
                                           &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/sprite")});
    cog_entity plain = sprite_entity(world, quadrants(atlas), (cog_vec2){0, 0}, 0, 0),
               custom = sprite_entity(world, quadrants(atlas), (cog_vec2){0, 0}, 0, 0),
               kept = sprite_entity(world, quadrants(atlas), (cog_vec2){0, 0}, 0, 0),
               destroyed = sprite_entity(world, quadrants(atlas), (cog_vec2){0, 0}, 0, 0);
    change_component(world, custom, scene_api->material_component(), &own, true);
    scene_api->update(scene);
    cog_material sprite_material = material_of(world, plain);
    CHECK(sprite_material.id && sprite_material.id != own.id);
    change_component(world, plain, scene_api->sprite_component(), nullptr, false);
    change_component(world, custom, scene_api->sprite_component(), nullptr, false);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, &destroyed, 1);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    // What scene derived stays until the update.
    CHECK_EQ_UINT(sprite_material.id, material_of(world, plain).id);
    scene_api->update(scene);
    CHECK_EQ_UINT(0, mesh_of(world, plain).id);
    CHECK_EQ_UINT(0, material_of(world, plain).id);
    CHECK(!data_of(world, plain));
    CHECK_EQ_UINT(0, bound_texture(world, plain));
    CHECK_EQ_UINT(0, mesh_of(world, custom).id);
    CHECK_EQ_UINT(own.id, material_of(world, custom).id);
    CHECK(!data_of(world, custom));
    // Its transform stays; and the sprite entity left alone keeps all it had.
    CHECK(ecs_api->entity_read(world, plain, scene_api->transform_component()));
    CHECK_EQ_UINT(scene_api->mesh_get("cog:meshes/quad").id, mesh_of(world, kept).id);
    CHECK_EQ_UINT(sprite_material.id, material_of(world, kept).id);
    CHECK(data_of(world, kept));
    // Given cog_sprite again, it draws again.
    change_component(world, plain, scene_api->sprite_component(),
                     &(cog_sprite){quadrants(atlas), {0, 0}, {255, 255, 255, 255}}, true);
    scene_api->update(scene);
    CHECK_EQ_UINT(sprite_material.id, material_of(world, plain).id);
    CHECK(data_of(world, plain));
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
    scene_api->material_destroy(own);
    gfx_api->atlas_destroy(atlas);
}

TEST(scene_tells_the_mesh_and_the_material_it_gave_a_sprite_entity_from_the_games_own) {
    cog_gfx_atlas atlas = make_atlas();
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_mesh quad = scene_api->mesh_get("cog:meshes/quad"), cube = scene_api->mesh_get("cog:meshes/cube");
    cog_material own = scene_api->material_create(core_api->new_resource_id(),
                                           &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/sprite")});
    cog_entity plain = sprite_entity(world, quadrants(atlas), (cog_vec2){0, 0}, 0, 0),
               custom = sprite_entity(world, quadrants(atlas), (cog_vec2){0, 0}, 0, 0),
               game = sprite_entity(world, quadrants(atlas), (cog_vec2){0, 0}, 0, 0);
    change_component(world, custom, scene_api->material_component(), &own, true);
    // The quad, by the game, on an entity showing no sprite.
    change_component(world, game, scene_api->sprite_component(), nullptr, false);
    change_component(world, game, scene_api->mesh_component(), &quad, true);
    change_component(world, game, scene_api->material_component(), &own, true);
    scene_api->update(scene);
    CHECK(is_mesh_derived(world, plain) && is_material_derived(world, plain));
    CHECK(!ecs_api->component_is_derived(world, plain, scene_api->sprite_component()));
    CHECK(is_mesh_derived(world, custom) && !is_material_derived(world, custom));
    CHECK(!is_mesh_derived(world, game) && !is_material_derived(world, game));
    // A mesh the game sets on a sprite entity.
    put(world, custom, scene_api->mesh_component(), &cube);
    scene_api->update(scene);
    CHECK(!is_mesh_derived(world, custom));
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
    scene_api->material_destroy(own);
    gfx_api->atlas_destroy(atlas);
}

TEST(a_stale_sprite_fails_the_update_and_like_sprite_0_leaves_its_entity_nothing_scene_derived) {
    EXPECT_ERROR("scene_api->update: resource 0x");
    cog_gfx_atlas atlas = make_atlas(), doomed = make_atlas();
    cog_gfx_sprite sprite = quadrants(atlas), stale = quadrants(doomed);
    gfx_api->atlas_destroy(doomed);
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_entity staled = sprite_entity(world, sprite, (cog_vec2){0, 0}, 0, 0),
               zeroed = sprite_entity(world, sprite, (cog_vec2){0, 0}, 0, 0),
               never = sprite_entity(world, stale, (cog_vec2){0, 0}, 0, 0);
    scene_api->update(scene);
    CHECK(data_of(world, staled) && data_of(world, zeroed));
    char expected[96];
    snprintf(expected, sizeof expected, "scene_api->update: resource 0x%016llx is stale", (unsigned long long)stale.id);
    CHECK_EQ_STR(expected, core_api->get_last_error());
    CHECK_EQ_UINT(0, mesh_of(world, never).id);
    CHECK(!data_of(world, never));
    write_sprite(world, staled, stale, (cog_vec2){0, 0});
    write_sprite(world, zeroed, (cog_gfx_sprite){}, (cog_vec2){0, 0});
    scene_api->update(scene);
    CHECK_EQ_STR(expected, core_api->get_last_error());
    for (int i = 0; i < 2; i++) {
        cog_entity entity = i ? zeroed : staled;
        CHECK_EQ_UINT(0, mesh_of(world, entity).id);
        CHECK_EQ_UINT(0, material_of(world, entity).id);
        CHECK(!data_of(world, entity));
    }
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
    gfx_api->atlas_destroy(atlas);
}

TEST(a_mesh_set_on_a_sprite_entity_holds_until_its_cog_sprite_next_changes) {
    cog_gfx_atlas atlas = make_atlas();
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_entity entity = sprite_entity(world, quadrants(atlas), (cog_vec2){0, 0}, 0, 0);
    scene_api->update(scene);
    cog_mesh plane = scene_api->mesh_get("cog:meshes/plane");
    *(cog_mesh *)ecs_api->entity_write(world, entity, scene_api->mesh_component()) = plane;
    scene_api->update(scene);
    CHECK_EQ_UINT(plane.id, mesh_of(world, entity).id);
    write_sprite_color(world, entity, (cog_color){255, 0, 0, 255});
    scene_api->update(scene);
    CHECK_EQ_UINT(scene_api->mesh_get("cog:meshes/quad").id, mesh_of(world, entity).id);
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
    gfx_api->atlas_destroy(atlas);
}

TEST(a_sprite_whose_image_is_decoding_leaves_its_entity_no_mesh_and_keeps_its_material_while_it_waits) {
    __atomic_store_n(&cog_gfx_image_decodes_held, true, __ATOMIC_RELEASE);
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite decoding =
        gfx_api->atlas_insert_image(core_api->new_resource_id(), atlas, COG_BYTES(quadrants_jpg), nullptr);
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_entity entity = sprite_entity(world, decoding, (cog_vec2){0, 0}, 0, 0);
    scene_api->update(scene);
    CHECK_EQ_UINT(0, mesh_of(world, entity).id);
    CHECK_EQ_UINT(0, material_of(world, entity).id);
    CHECK(!data_of(world, entity));
    // A placed sprite given next is derived at the next update.
    write_sprite(world, entity, quadrants(atlas), (cog_vec2){0, 0});
    scene_api->update(scene);
    CHECK_EQ_UINT(scene_api->mesh_get("cog:meshes/quad").id, mesh_of(world, entity).id);
    // Given one decoding again, it lets its quad go, drawing nothing, and keeps its material.
    cog_material material = material_of(world, entity);
    write_sprite(world, entity, decoding, (cog_vec2){0, 0});
    scene_api->update(scene);
    scene_api->update(scene);
    CHECK_EQ_UINT(0, mesh_of(world, entity).id);
    CHECK_EQ_UINT(material.id, material_of(world, entity).id);
    // Gone before its decode is let go, so its item ends without reading the atlas destroyed next.
    gfx_api->sprite_destroy(decoding);
    __atomic_store_n(&cog_gfx_image_decodes_held, false, __ATOMIC_RELEASE);
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
    gfx_api->atlas_destroy(atlas);
}

// More than one thread's share of chunks, each holding some tens of these entities.
constexpr int crowd_size = 5000;

static void check_no_chunk(cog_query changed) {
    uint32_t count;
    ecs_api->query_chunks(changed, &count);
    CHECK_EQ_UINT(0, count);
}

TEST(thousands_of_sprites_changed_at_once_each_show_their_own_beside_one_waiting_and_stamp_only_what_changed) {
    __atomic_store_n(&cog_gfx_image_decodes_held, true, __ATOMIC_RELEASE);
    cog_gfx_atlas atlas = make_atlas(), other = make_atlas();
    cog_gfx_sprite shown[] = {quadrants(atlas), quadrants_pivoted(other, (cog_vec2){0, -0.5f})};
    cog_gfx_sprite decoding =
        gfx_api->atlas_insert_image(core_api->new_resource_id(), atlas, COG_BYTES(quadrants_jpg), nullptr);
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    static cog_transform transforms[crowd_size];
    static cog_sprite sprites[crowd_size];
    static cog_entity crowd[crowd_size];
    for (int i = 0; i < crowd_size; i++) {
        transforms[i] = (cog_transform){{0, 0, 0}, cog_quat_identity(), {1, 1, 1}};
        sprites[i] = (cog_sprite){shown[0], {0, 0}, {255, 255, 255, 255}};
    }
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(
        buffer, crowd_size, (cog_component[]){scene_api->transform_component(), scene_api->sprite_component()},
        (const void *[]){transforms, sprites}, 2, crowd);
    drain(world, buffer);
    const cog_term meshes = {scene_api->mesh_component(), COG_TERM_READONLY | COG_TERM_CHANGED},
                   materials = {scene_api->material_component(), COG_TERM_READONLY | COG_TERM_CHANGED},
                   data = {scene_api->sprite_data_component(), COG_TERM_READONLY | COG_TERM_CHANGED};
    cog_query mesh_changed = ecs_api->query_create(world, &meshes, 1),
              material_changed = ecs_api->query_create(world, &materials, 1),
              data_changed = ecs_api->query_create(world, &data, 1);
    scene_api->update(scene);
    uint32_t count;
    ecs_api->query_chunks(mesh_changed, &count);
    CHECK(count > 0);
    ecs_api->query_chunks(material_changed, &count);
    ecs_api->query_chunks(data_changed, &count);

    // Each of another colour, and every other one of another sprite, atlas and size.
    for (int i = 0; i < crowd_size; i++) {
        cog_sprite *sprite = ecs_api->entity_write(world, crowd[i], scene_api->sprite_component());
        *sprite = (cog_sprite){shown[i % 2], {i % 2 ? 7.0f : 0.0f, 0}, {(uint8_t)i, (uint8_t)(i >> 8), 0, 255}};
    }
    scene_api->update(scene);
    cog_gfx_texture textures[] = {scene_atlas_of(atlas, "test").texture, scene_atlas_of(other, "test").texture};
    for (int i = 0; i < crowd_size; i++) {
        const cog_sprite_data *own = data_of(world, crowd[i]);
        CHECK_EQ_INT((uint8_t)i, own->color.r);
        CHECK_EQ_INT((uint8_t)(i >> 8), own->color.g);
        CHECK_EQ_FLOAT(i % 2 ? 7 : 16, own->size.x, 0);
        CHECK_EQ_FLOAT(i % 2 ? -0.5f : 0, own->pivot.y, 0);
        CHECK_EQ_UINT(i % 2 ? 0 : scene_sprite_design_size, own->flags & scene_sprite_design_size);
        const scene_atlas *bound = ecs_api->entity_read(world, crowd[i], scene_components.atlas);
        CHECK_EQ_UINT(textures[i % 2].id, bound->texture.id);
    }
    check_no_chunk(mesh_changed);
    check_no_chunk(material_changed);
    ecs_api->query_chunks(data_changed, &count);
    CHECK(count > 64);
    // Still, it stamps nothing.
    scene_api->update(scene);
    check_no_chunk(data_changed);

    // Among neighbours that fade, one given a sprite still decoding draws nothing, and one given none loses its data.
    for (int i = 0; i < crowd_size; i++) {
        cog_sprite *sprite = ecs_api->entity_write(world, crowd[i], scene_api->sprite_component());
        sprite->color.a = 128;
        if (i == 1000) sprite->sprite = decoding;
        if (i == 2000) sprite->sprite = (cog_gfx_sprite){};
    }
    scene_api->update(scene);
    CHECK_EQ_UINT(0, mesh_of(world, crowd[1000]).id);
    CHECK(!data_of(world, crowd[2000]));
    for (int i = 0; i < crowd_size; i++)
        if (i != 1000 && i != 2000) CHECK_EQ_INT(128, data_of(world, crowd[i])->color.a);
    gfx_api->sprite_destroy(decoding);
    __atomic_store_n(&cog_gfx_image_decodes_held, false, __ATOMIC_RELEASE);
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
    gfx_api->atlas_destroy(atlas);
    gfx_api->atlas_destroy(other);
}

TEST(a_sprite_entitys_bounds_are_its_meshs_scaled_to_its_size_around_its_pivot) {
    cog_gfx_atlas atlas = make_atlas();
    uint8_t pixels[4 * 4 * 4] = {};
    cog_gfx_sprite sprite = gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){4, 4},
                                                  &(cog_gfx_sprite_desc){.pivot = {0.5f, -0.5f}});
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_entity entity = sprite_entity(world, sprite, (cog_vec2){20, -10}, 100, 50);
    scene_api->update(scene);
    cog_box bounds = scene_sprite_bounds(data_of(world, entity), nullptr,
                                         (cog_box){{-0.5f, -0.5f, 0}, {0.5f, 0.5f, 0}}, "test");
    // Its top right at the entity, mirrored down by the negative height.
    CHECK_EQ_FLOAT(-20, bounds.min.x, 1e-5f);
    CHECK_EQ_FLOAT(0, bounds.max.x, 1e-5f);
    CHECK_EQ_FLOAT(-10, bounds.min.y, 1e-5f);
    CHECK_EQ_FLOAT(0, bounds.max.y, 1e-5f);
    // Its cog_bounds, once the quad is ready, are those at its world transform.
    const cog_bounds *derived = ecs_api->entity_read(world, entity, scene_api->bounds_component());
    if (derived) {
        CHECK_EQ_FLOAT(80, derived->box.min.x, 1e-4f);
        CHECK_EQ_FLOAT(100, derived->box.max.x, 1e-4f);
        CHECK_EQ_FLOAT(40, derived->box.min.y, 1e-4f);
        CHECK_EQ_FLOAT(50, derived->box.max.y, 1e-4f);
    }
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
    gfx_api->atlas_destroy(atlas);
}

// Read through its handle, since a cog: id reads READY by its id alone: held, and pending, as this process has no
// device to compile it on.
TEST(the_embedded_sprite_shader_is_there_with_nothing_loaded) {
    scene_api->destroy(scene_api->create(ecs_api->world_create()));
    CHECK(gfx_api->shader_get("cog:shaders/sprite").id != 0);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->shader_get_state(gfx_api->shader_get("cog:shaders/sprite")));
}

TEST(the_white_sprite_is_placed_with_nothing_loaded_and_an_entity_given_it_is_derived_at_the_first_update) {
    cog_gfx_sprite white = gfx_api->sprite_get("cog:sprites/white");
    CHECK(white.id != 0);
    CHECK_EQ_UINT(white.id, gfx_api->sprite_get("cog:sprites/white").id);
    cog_gfx_sprite_info info = gfx_api->sprite_get_info(white);
    CHECK_EQ_INT(1, info.size.w);
    CHECK_EQ_INT(1, info.size.h);
    CHECK(info.atlas.id != 0);
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_entity entity = sprite_entity(world, white, (cog_vec2){40, 20}, 0, 0);
    write_sprite_color(world, entity, (cog_color){255, 0, 0, 255});
    scene_api->update(scene);
    CHECK_EQ_UINT(scene_api->mesh_get("cog:meshes/quad").id, mesh_of(world, entity).id);
    const cog_sprite_data *data = data_of(world, entity);
    CHECK(data);
    CHECK_EQ_FLOAT(40, data->size.x, 0);
    CHECK_EQ_FLOAT(20, data->size.y, 0);
    CHECK(memcmp(&(cog_color){255, 0, 0, 255}, &data->color, sizeof data->color) == 0);
    CHECK_EQ_UINT(gfx_api->atlas_get_texture(info.atlas).id, bound_texture(world, entity));
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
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
    // Mirrored, it shares a draw with one that is not.
    sprite_entity(scene_world, sprite, (cog_vec2){32, 32}, 100, 0);
    scene_inspect(true);
    uint64_t made = scene_pipelines_made();
    PROBE({AT(-8, 8), GREEN}, {AT(92, 8), RED});
    CHECK_EQ_UINT(made, scene_pipelines_made());
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass && pass->draw_count == 1);
}

BODY(drawing_quadrants)

TEST_CHILD(draws_quadrants) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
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
        gfx_api->atlas_insert(core_api->new_resource_id(), make_atlas(), COG_BYTES(pixels), (cog_size){4, 4}, nullptr);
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
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_blending);
}

TEST(a_half_transparent_sprite_blends_over_the_clear_colour_in_linear_space_within_one_step_of_rounding) {
    struct test_child child;
    SPAWN(sprite_blends, &child);
    check_child(&child);
}

// ---- an entity's instance component reaching the shader, whatever its size, zero for one lacking it

// Reads its entity's instance component as a vec4f and draws its x, y and w as red, green and blue.
static const char instance_wgsl[] =
    "#include cog:wgsl/scene\n"
    "@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"
    "struct F { @builtin(position) p: vec4f, @location(0) @interpolate(flat) i: u32 }\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> F {\n"
    "    return F(scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0), i);\n"
    "}\n"
    "@fragment fn fs_color(f: F) -> @location(0) vec4f {\n"
    "    let c = instances[cog_slot(f.i)];\n"
    "    return vec4f(c.x, c.y, c.w, 1.0);\n"
    "}\n";

// Reads its entity's instance component as three f32s, 12 bytes, and draws them as red, green and blue.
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

static void reading_instance_components(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), instance_wgsl, nullptr, 0),
                   three = gfx_api->shader_create(core_api->new_resource_id(), three_wgsl, nullptr, 0);
    cog_material twelve = scene_api->material_create(
                     core_api->new_resource_id(),
                     &(cog_material_desc){.shader = three, .instance_component = sized_component(12)}),
                 sixteen = scene_api->material_create(
                     core_api->new_resource_id(),
                     &(cog_material_desc){.shader = shader, .instance_component = sized_component(16)});
    const float written[] = {1, 1, 0, 1};
    // 12 bytes, blue reading z, 0.
    put(scene_world, square((cog_entity){}, -225, 0, twelve), sized_component(12), written);
    // All 16.
    put(scene_world, square((cog_entity){}, -75, 0, sixteen), sized_component(16), written);
    // An entity lacking the component reads zero.
    square((cog_entity){}, 75, 0, sixteen);
    // A write in place reaches the shader: y.
    cog_entity patched = square((cog_entity){}, 225, 0, sixteen);
    put(scene_world, patched, sized_component(16), written);
    ((float *)ecs_api->entity_write(scene_world, patched, sized_component(16)))[1] = 0;
    CHECK(settle_shader(shader) && settle_shader(three));
    PROBE({AT(-225, 0), YELLOW}, {AT(-75, 0), WHITE}, {AT(75, 0), BLACK}, {AT(225, 0), MAGENTA}, {AT(-150, 0), BLUE});
}

BODY(reading_instance_components)

TEST_CHILD(reads_instance_components) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_reading_instance_components);
}

TEST(an_entitys_instance_component_of_12_or_16_bytes_reaches_the_shader_written_in_place_and_one_lacking_it_reads_0) {
    struct test_child child;
    SPAWN(reads_instance_components, &child);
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
    scene_inspect(true);
    CHECK(settle_sprite(far));
    // The bottom centre at (-100, 0): the sprite spans -108 to -92 across and 0 to 16 up.
    PROBE({AT(-104, 12), RED}, {AT(-96, 12), GREEN}, {AT(-104, 4), BLUE}, {AT(-96, 4), YELLOW},
          {AT(-100, -4), MAGENTA}, {AT(-100, 20), MAGENTA},
          // The top right at (100, 0): it spans 84 to 100 across and -16 to 0 up.
          {AT(88, -4), RED}, {AT(96, -4), GREEN}, {AT(88, -12), BLUE}, {AT(96, -12), YELLOW}, {AT(104, -4), MAGENTA},
          {AT(96, 4), MAGENTA},
          // Its right half's left quarter shows at the edge.
          {AT(target_width / 2 - 2, 4), GREEN}, {AT(target_width / 2 - 2, -4), YELLOW}, {AT(0, 0), MAGENTA});
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(1, pass->culled_count);
    CHECK_EQ_UINT(away.index, pass->culled[0].index);
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK_EQ_UINT(3, pass->draws[0].instance_count);
    bool drawn = false;
    for (uint32_t i = 0; i < pass->draws[0].instance_count; i++)
        drawn |= pass->draws[0].entities[i].index == edge.index;
    CHECK(drawn);
}

BODY(pivoting)

TEST_CHILD(pivots) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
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
    return gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){4, 4}, nullptr);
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
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_coloring);
}

TEST(a_colour_multiplies_a_white_sprite_white_draws_it_as_it_is_and_a_change_of_sprite_keeps_the_colour) {
    struct test_child child;
    SPAWN(colors, &child);
    check_child(&child);
}

// ---- the white sprite, a rectangle of its size in its colour

static void drawing_white(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_entity entity =
        sprite_entity(scene_world, gfx_api->sprite_get("cog:sprites/white"), (cog_vec2){40, 20}, 0, 0);
    write_sprite_color(scene_world, entity, (cog_color){255, 0, 0, 255});
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/sprite")));
    // 40 by 20 about the origin, red to its edges and nothing past them.
    PROBE({AT(0, 0), RED}, {AT(-19, 9), RED}, {AT(19, -9), RED}, {AT(-19, -9), RED}, {AT(19, 9), RED},
          {AT(-21, 0), BLACK}, {AT(21, 0), BLACK}, {AT(0, 11), BLACK}, {AT(0, -11), BLACK});
}

BODY(drawing_white)

TEST_CHILD(draws_white) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_white);
}

TEST(a_sprite_of_cog_sprites_white_in_red_draws_a_red_rectangle_of_its_size) {
    struct test_child child;
    SPAWN(draws_white, &child);
    check_child(&child);
}

// ---- a custom sprite material's own fields, kept with the material when the sprite changes

// Places each entity's mesh as its sprite does, in the colour of its own field, its instance component.
static const char custom_wgsl[] =
    "#include cog:wgsl/scene\n"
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
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), custom_wgsl, nullptr, 0);
    cog_material own = scene_api->material_create(
        core_api->new_resource_id(),
        &(cog_material_desc){.shader = shader, .instance_component = sized_component(16)});
    cog_gfx_sprite small = solid(make_atlas(), 255, 0, 0), large = quadrants(make_atlas());
    // An entity with its own field, given its material and cog_sprite through buffers.
    const float green[4] = {0, 1, 0, 1};
    cog_entity entity = make_entity((const cog_component[]){scene_api->transform_component(), sized_component(16)},
                                    (const void *const[]){&(cog_transform){.rotation.w = 1, .scale = {1, 1, 1}}, green},
                                    2);
    change_component(scene_world, entity, scene_api->material_component(), &own, true);
    change_component(scene_world, entity, scene_api->sprite_component(), &(cog_sprite){small, {0, 0}, {255, 255, 255, 255}},
                     true);
    CHECK(settle_sprite(small) && settle_shader(shader));
    // 4 by 4 pixels about the origin.
    PROBE({AT(1, 1), GREEN}, {AT(-2, -1), GREEN}, {AT(4, 0), BLACK}, {AT(0, 6), BLACK});
    write_sprite(scene_world, entity, large, (cog_vec2){0, 0});
    CHECK(settle_sprite(large));
    CHECK_EQ_UINT(own.id, material_of(scene_world, entity).id);
    // 16 by 16 now, still green.
    PROBE({AT(1, 1), GREEN}, {AT(6, -6), GREEN}, {AT(-7, 7), GREEN}, {AT(10, 0), BLACK});
}

BODY(customizing)

TEST_CHILD(customizes) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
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
    cog_gfx_atlas atlas = gfx_api->atlas_create(
        core_api->new_resource_id(),
        &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .filter = filter, .page_size = 64});
    const uint8_t pixels[2][2][4] = {{{0, 0, 0, 255}, {255, 255, 255, 255}}, {{255, 255, 255, 255}, {0, 0, 0, 255}}};
    return gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){2, 2}, nullptr);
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
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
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
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/sprite")));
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
            cog_gfx_sprite sprite = gfx_api->atlas_insert(
                core_api->new_resource_id(), atlas, (cog_bytes){pixels, (size_t)size.w * size.h * 4}, size, nullptr);
            uint32_t page = gfx_api->sprite_get_info(sprite).layer;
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
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_create_entities(buffer, columns * rows, (const cog_component[]){scene_api->transform_component()},
                                            (const void *[]){transforms}, 1, entities);
    ecs_api->world_submit(scene_world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(scene_world));
    buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_add(buffer, entities, columns * rows, scene_api->sprite_component(), sprites);
    ecs_api->world_submit(scene_world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(scene_world));
    // One update gives every one of them what it draws with.
    scene_api->update(scene);
    cog_mesh quad = scene_api->mesh_get("cog:meshes/quad");
    for (int i = 0; i < columns * rows; i++) {
        const cog_mesh *mesh = ecs_api->entity_read(scene_world, entities[i], scene_api->mesh_component());
        CHECK(mesh && mesh->id == quad.id && ecs_api->entity_read(scene_world, entities[i], scene_api->sprite_data_component()));
    }
    scene_inspect(true);
    CHECK(probe_check(points, columns * rows, __FILE__, __LINE__));
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK_EQ_UINT(0, pass->culled_count);
    const scene_inspected_draw *draw = &pass->draws[0];
    CHECK_EQ_UINT(quad.id, draw->mesh.id);
    CHECK_EQ_UINT(((const cog_material *)ecs_api->entity_read(scene_world, entities[0], scene_api->material_component()))->id,
                  draw->material.id);
    CHECK_EQ_UINT(columns * rows, draw->instance_count);
    for (int i = 0; i < columns * rows; i++) CHECK_EQ_UINT(entities[i].index, draw->entities[i].index);
}

BODY(drawing_a_thousand)

TEST_CHILD(sprite_draws_a_thousand) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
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
        gfx_api->atlas_insert_image(core_api->new_resource_id(), make_atlas(), COG_BYTES(quadrants_jpg), nullptr);
    cog_entity entity = sprite_entity(scene_world, sprite, (cog_vec2){0, 0}, 0, 0);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/sprite")));
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->sprite_get_state(sprite));
    PROBE({AT(-4, 4), MAGENTA}, {AT(4, -4), MAGENTA}, {AT(0, 0), MAGENTA});
    CHECK(!ecs_api->entity_read(scene_world, entity, scene_api->mesh_component()));
    __atomic_store_n(&cog_gfx_image_decodes_held, false, __ATOMIC_RELEASE);
    while (gfx_api->sprite_get_state(sprite) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->sprite_get_state(sprite));
    // 16 by 16 about the origin, the JPEG's quadrants within what its compression gives.
    PROBE({AT(-4, 4), RED, jpeg_tolerance}, {AT(4, 4), GREEN, jpeg_tolerance}, {AT(-4, -4), BLUE, jpeg_tolerance},
          {AT(4, -4), WHITE, jpeg_tolerance}, {AT(10, 0), MAGENTA}, {AT(0, -10), MAGENTA});
}

BODY(waiting)

TEST_CHILD(waits) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_waiting);
}

TEST(a_sprite_still_decoding_draws_nothing_then_draws_at_its_pixel_size_in_the_first_frame_after_it_reads_ready) {
    struct test_child child;
    SPAWN(waits, &child);
    check_child(&child);
}
