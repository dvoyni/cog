// A scene over a world (api.md, scene; architecture.md, Scene, Scenes and updates): one scene per world, the legacy
// nodes stored as its entities under a root of the world's tree, their attachments as scene's components, a scene
// destroyed leaving its world's entities, and a world destroyed destroying its scene.

#include "core/core.h"
#include "scene/scene.h"
#include "cog.h"
#include "test.h"

#include <stdio.h>

static bool same(cog_entity a, cog_entity b) {
    return a.index == b.index && a.generation == b.generation;
}

TEST(a_legacy_nodes_transform_and_visibility_read_through_its_world_match_its_getters) {
    cog_world world = cog_world_create();
    cog_scene scene = cog_scene_create(world);
    cog_legacy_node parent = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node node = cog_legacy_node_create(scene, parent);
    cog_entity entity = cog_scene_node_entity(node);
    CHECK(cog_entity_is_alive(world, entity));
    const cog_transform *fresh = cog_entity_read(world, entity, COG_TRANSFORM);
    CHECK(fresh);
    CHECK_EQ_FLOAT(1, fresh->scale.x, 0);
    CHECK_EQ_FLOAT(1, fresh->rotation.w, 0);
    cog_quat turn = cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, 0.5f);
    cog_legacy_node_set_transform(node, (cog_vec3){1, 2, 3}, turn, (cog_vec3){4, 5, 6});
    cog_legacy_node_set_position(node, (cog_vec3){7, 8, 9});
    const cog_transform *t = cog_entity_read(world, entity, COG_TRANSFORM);
    cog_vec3 position = cog_legacy_node_get_position(node), scale = cog_legacy_node_get_scale(node);
    cog_quat rotation = cog_legacy_node_get_rotation(node);
    CHECK_EQ_FLOAT(7, t->position.x, 0);
    CHECK_EQ_FLOAT(position.x, t->position.x, 0);
    CHECK_EQ_FLOAT(position.y, t->position.y, 0);
    CHECK_EQ_FLOAT(position.z, t->position.z, 0);
    CHECK_EQ_FLOAT(rotation.y, t->rotation.y, 0);
    CHECK_EQ_FLOAT(rotation.w, t->rotation.w, 0);
    CHECK_EQ_FLOAT(scale.z, t->scale.z, 0);
    cog_legacy_node_set_visible(node, false);
    cog_legacy_node_set_layers(node, 6);
    const cog_visibility *v = cog_entity_read(world, entity, COG_VISIBILITY);
    CHECK(!v->visible);
    CHECK_EQ_UINT(6, v->layers);
    // Its links are its world's tree: its parent's, and the root's, a root of the world.
    CHECK(same(cog_scene_node_entity(parent), cog_node_get_parent(world, entity)));
    cog_entity root = cog_scene_node_entity(cog_scene_get_root(scene));
    CHECK(same(root, cog_node_get_parent(world, cog_scene_node_entity(parent))));
    CHECK(same(root, cog_world_first_root(world)));
    cog_world_destroy(world);
}

TEST(a_legacy_nodes_attachments_are_its_components) {
    cog_world world = cog_world_create();
    cog_scene scene = cog_scene_create(world);
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_entity entity = cog_scene_node_entity(node);
    cog_legacy_node_set_camera(node, &(cog_camera){.order = 3, .layers = 5});
    cog_legacy_node_set_light(node, &(cog_light){.type = COG_LIGHT_SPOT, .range = 4});
    cog_legacy_node_set_material(node, (cog_material){77});
    cog_legacy_node_set_sound_emitter(node, (cog_voice){9});
    const cog_camera *camera = cog_entity_read(world, entity, COG_CAMERA);
    CHECK_EQ_PTR(camera, cog_legacy_node_get_camera(node));
    CHECK_EQ_INT(3, camera->order);
    CHECK_EQ_UINT(5, camera->layers);
    const cog_light *light = cog_entity_read(world, entity, COG_LIGHT);
    CHECK_EQ_PTR(light, cog_legacy_node_get_light(node));
    CHECK_EQ_FLOAT(4, light->range, 0);
    CHECK_EQ_UINT(77, ((const cog_material *)cog_entity_read(world, entity, COG_MATERIAL))->id);
    CHECK_EQ_UINT(9, ((const cog_sound_emitter *)cog_entity_read(world, entity, COG_SOUND_EMITTER))->voice.id);
    // Removing each removes its component.
    cog_legacy_node_set_camera(node, nullptr);
    cog_legacy_node_set_light(node, nullptr);
    cog_legacy_node_set_material(node, (cog_material){});
    cog_legacy_node_set_sound_emitter(node, (cog_voice){});
    CHECK(!cog_entity_read(world, entity, COG_CAMERA));
    CHECK(!cog_entity_read(world, entity, COG_LIGHT));
    CHECK(!cog_entity_read(world, entity, COG_MATERIAL));
    CHECK(!cog_entity_read(world, entity, COG_SOUND_EMITTER));
    CHECK(cog_entity_read(world, entity, COG_TRANSFORM));
    cog_world_destroy(world);
}

TEST(destroying_a_legacy_node_destroys_its_subtrees_entities) {
    cog_world world = cog_world_create();
    cog_scene scene = cog_scene_create(world);
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node child = cog_legacy_node_create(scene, node);
    cog_legacy_node kept = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_destroy(node);
    CHECK(!cog_entity_is_alive(world, cog_scene_node_entity(node)));
    CHECK(!cog_entity_is_alive(world, cog_scene_node_entity(child)));
    CHECK(cog_entity_is_alive(world, cog_scene_node_entity(kept)));
    cog_entity root = cog_scene_node_entity(cog_scene_get_root(scene));
    CHECK(same(cog_scene_node_entity(kept), cog_node_get_first_child(world, root)));
    cog_world_destroy(world);
}

TEST(destroying_a_scene_leaves_its_worlds_entities_and_a_new_scene_may_be_made_over_it) {
    cog_world world = cog_world_create();
    cog_scene scene = cog_scene_create(world);
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_position(node, (cog_vec3){1, 2, 3});
    cog_legacy_node_set_camera(node, &(cog_camera){.order = 2});
    cog_entity root = cog_scene_node_entity(cog_scene_get_root(scene)), entity = cog_scene_node_entity(node);
    cog_scene_destroy(scene);
    CHECK(!cog_legacy_node_is_valid(node));
    CHECK(cog_entity_is_alive(world, root));
    CHECK(cog_entity_is_alive(world, entity));
    CHECK_EQ_FLOAT(2, ((const cog_transform *)cog_entity_read(world, entity, COG_TRANSFORM))->position.y, 0);
    CHECK_EQ_INT(2, ((const cog_camera *)cog_entity_read(world, entity, COG_CAMERA))->order);
    CHECK(same(root, cog_node_get_parent(world, entity)));
    cog_scene again = cog_scene_create(world);
    CHECK(again.id);
    CHECK(cog_scene_is_live(again, nullptr));
    cog_world_destroy(world);
}

TEST(destroying_a_world_destroys_its_scene_and_makes_its_nodes_stale) {
    cog_world world = cog_world_create();
    cog_scene scene = cog_scene_create(world);
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_world_destroy(world);
    CHECK(!cog_scene_is_live(scene, nullptr));
    CHECK(!cog_legacy_node_is_valid(node));
    cog_world other = cog_world_create();
    CHECK(cog_scene_create(other).id);
    cog_world_destroy(other);
}

TEST(a_second_scene_over_a_world_is_refused_and_logged_and_handle_0_is_ignored_silently) {
    cog_world world = cog_world_create();
    cog_scene scene = cog_scene_create(world);
    char expected[160];
    snprintf(expected, sizeof expected, "cog_scene_create: world 0x%016llx has a scene already, scene 0x%016llx",
             (unsigned long long)world.id, (unsigned long long)scene.id);
    EXPECT_ERROR(expected);
    CHECK_EQ_UINT(0, cog_scene_create(world).id);
    CHECK_EQ_STR(expected, cog_get_last_error());
    CHECK_EQ_UINT(0, cog_scene_create((cog_world){}).id);
    cog_scene_update((cog_scene){});
    CHECK_EQ_STR(expected, cog_get_last_error());
    cog_world_destroy(world);
}

TEST(an_update_settles_nodes_a_buffer_of_the_games_made_under_a_legacy_node) {
    cog_world world = cog_world_create();
    cog_scene scene = cog_scene_create(world);
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_command_buffer buffer = cog_world_get_command_buffer(world);
    cog_component components[] = {COG_NODE};
    cog_node links = {.parent = cog_scene_node_entity(node)};
    cog_entity child;
    cog_command_buffer_create_entities(buffer, 1, components, (const void *const[]){&links}, 1, &child);
    cog_world_submit(world, buffer);
    cog_world_drain_buffers(world);
    cog_scene_update(scene);
    const cog_node *read = cog_entity_read(world, cog_scene_node_entity(node), COG_NODE);
    CHECK(same(child, read->first_child));
    cog_world_destroy(world);
}
