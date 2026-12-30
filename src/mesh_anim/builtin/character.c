// Characters (architecture.md, Skeletal animation, A character): the skeleton of an entity, and how it stands.

#include "ecs/api.h"
#include "mesh_anim/builtin/mesh_anim.h"
#include "scene/api.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

cog_skeleton mesh_anim_get_skeleton(const cog_record *row) {
    const cog_skeleton *held = cog_record_value(row, mesh_anim_components.skeleton);
    return held ? *held : (cog_skeleton){};
}

cog_entity mesh_anim_get_parent(const cog_record *row) {
    const cog_node *links = cog_record_value(row, scene_api->node_component());
    return links ? links->parent : (cog_entity){};
}

cog_entity mesh_anim_find_character_above(const cog_world_head *world, cog_entity entity, cog_skeleton *skeleton) {
    for (const cog_record *row; (row = cog_world_record(world, entity)); entity = mesh_anim_get_parent(row)) {
        *skeleton = mesh_anim_get_skeleton(row);
        if (skeleton->id) return entity;
    }
    *skeleton = (cog_skeleton){};
    return (cog_entity){};
}

cog_world mesh_anim_find_world(cog_scene scene, cog_entity entity, const char *call) {
    const cog_world world = scene_api->get_world(scene, call);
    return world.id && ecs_api->entity_is_alive(world, entity) ? world : (cog_world){};
}

cog_skeleton mesh_anim_find_skeleton(cog_scene scene, cog_entity entity, const char *call, cog_world *world) {
    *world = mesh_anim_find_world(scene, entity, call);
    if (!world->id) return (cog_skeleton){};
    const cog_skeleton *held = ecs_api->entity_read(*world, entity, mesh_anim_components.skeleton);
    if (held && held->id) return *held;
    core_api->fail_at_call(call, "entity %u has no skeleton", entity.index);
    return (cog_skeleton){};
}

bool mesh_anim_find_character(cog_scene scene, cog_entity entity, const char *call,
                              mesh_anim_character *character) {
    cog_world world;
    const cog_skeleton held = mesh_anim_find_skeleton(scene, entity, call, &world);
    const mesh_anim_skeleton *skeleton = held.id ? mesh_anim_read_skeleton(held, call) : nullptr;
    if (!skeleton) return false;
    *character = (mesh_anim_character){world, entity, held, skeleton, scene_api->get_time(scene)};
    return true;
}

bool mesh_anim_find_character_joint(cog_scene scene, cog_entity entity, const char *name, const char *call,
                                    mesh_anim_character *character, uint32_t *joint) {
    if (!name) {
        core_api->fail_at_call(call, "joint is NULL");
        return false;
    }
    if (!mesh_anim_find_character(scene, entity, call, character)) return false;
    *joint = mesh_anim_find_joint(character->skeleton, name);
    if (*joint != mesh_anim_no_joint) return true;
    core_api->fail_at_call(call, "the skeleton of entity %u has no joint \"%s\"", entity.index, name);
    return false;
}

void mesh_anim_write_component(cog_world world, cog_entity entity, cog_component component, const void *value,
                               size_t size, const char *call) {
    void *held = ecs_api->entity_write(world, entity, component);
    if (held) {
        memcpy(held, value, size);
        return;
    }
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_add(buffer, &entity, 1, component, value);
    ecs_api->command_buffer_apply(buffer, call);
    ecs_api->command_buffer_discard(buffer);
}

// Whether kept is how character stands while count of showing show and turns are turned.
static bool is_pose_of(const mesh_anim_kept_pose *kept, const mesh_anim_character *character,
                       const mesh_anim_showing *showing, uint32_t count, const mesh_anim_turn_list *turns) {
    if (kept->skeleton != character->skeleton || kept->skeleton_id.id != character->skeleton_id.id ||
        kept->showing_count != count || !mesh_anim_is_same_turn_list(&kept->turns, turns))
        return false;
    for (uint32_t i = 0; i < count; i++)
        if (kept->showing[i].id != showing[i].id || kept->showing[i].motion != showing[i].motion ||
            kept->showing[i].match != showing[i].match || kept->showing[i].time != showing[i].time ||
            kept->showing[i].weight != showing[i].weight || kept->showing[i].body_part != showing[i].body_part)
            return false;
    return true;
}

// Fills places with where skeleton's joints stand while count of showing show, all on one body part, each in its
// parent's space: every motion a pose of its own, at rest where it moves nothing, joined by their weights, and below
// for what they leave.
static void work_out_layer(const mesh_anim_skeleton *skeleton, const mesh_anim_showing *showing,
                           uint32_t count, const mesh_anim_places *below, mesh_anim_places *places) {
    const mesh_anim_places *rest = skeleton->rest.places;
    const uint32_t group_count = (skeleton->joint_count + 3) / 4;
    if (!count || (count == 1 && showing->weight == 1)) {
        memcpy(places, rest, group_count * sizeof *places);
        if (count) mesh_anim_read_places(showing->motion, showing->time, showing->match, places);
        return;
    }
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    const mesh_anim_places *given[COG_MOTION_MAX_PLAYING + 1];
    float weights[COG_MOTION_MAX_PLAYING + 1], left = 1;
    for (uint32_t i = 0; i < count; i++) {
        mesh_anim_places *moved = COG_ARENA_ALLOC_ARRAY(arena, mesh_anim_places, group_count);
        memcpy(moved, rest, group_count * sizeof *moved);
        mesh_anim_read_places(showing[i].motion, showing[i].time, showing[i].match, moved);
        given[i] = moved;
        weights[i] = showing[i].weight;
        left -= weights[i];
    }
    given[count] = below;
    weights[count] = fmaxf(left, 0);
    mesh_anim_join_places(given, weights, count + 1, skeleton->joint_count, places);
    core_api->arena_reset_to(arena, mark);
}

// The same for all of showing, as mesh_anim_list_showing gives it: the whole body, then each part over what is
// there.
static void work_out_places(const mesh_anim_skeleton *skeleton, const mesh_anim_showing *showing,
                            uint32_t count, mesh_anim_places *places) {
    uint32_t first = 0;
    if (count && showing->body_part == mesh_anim_no_joint) first = mesh_anim_count_layer(showing, count);
    work_out_layer(skeleton, showing, first, skeleton->rest.places, places);
    if (first == count) return;
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    mesh_anim_places *layer = COG_ARENA_ALLOC_ARRAY(arena, mesh_anim_places, (skeleton->joint_count + 3) / 4);
    while (first < count) {
        const uint32_t layer_count = mesh_anim_count_layer(&showing[first], count - first);
        work_out_layer(skeleton, &showing[first], layer_count, places, layer);
        mesh_anim_put_body_part(skeleton->parents, skeleton->joint_count, showing[first].body_part, layer, places);
        first += layer_count;
    }
    core_api->arena_reset_to(arena, mark);
}

mesh_anim_kept_pose *mesh_anim_prepare_pose(const mesh_anim_character *character) {
    const mesh_anim_skeleton *skeleton = character->skeleton;
    mesh_anim_showing showing[COG_MOTION_MAX_PLAYING];
    const uint32_t count = mesh_anim_count_on_joints(showing, mesh_anim_list_showing(character, showing));
    mesh_anim_turn_list turns;
    mesh_anim_list_turns(character, &turns);
    if (!count && !turns.count) return nullptr;
    mesh_anim_kept_pose *kept =
        mesh_anim_get_kept_pose(character->world, character->entity, skeleton->joint_count);
    if (is_pose_of(kept, character, showing, count, &turns)) return kept;
    kept->is_worked_out = false;
    kept->skeleton = skeleton;
    kept->skeleton_id = character->skeleton_id;
    kept->showing_count = count;
    memcpy(kept->showing, showing, count * sizeof *showing);
    kept->turns = turns;
    mesh_anim_count_posed(skeleton->joint_count);
    return kept;
}

void mesh_anim_work_out_pose(mesh_anim_kept_pose *kept) {
    if (kept->is_worked_out) return;
    const mesh_anim_skeleton *skeleton = kept->skeleton;
    work_out_places(skeleton, kept->showing, kept->showing_count, kept->places);
    mesh_anim_turn_joints(&kept->turns, skeleton->parents, kept->places);
    mesh_anim_work_out_matrices(skeleton->parents, skeleton->joint_count, kept->places, kept->matrices);
    kept->is_worked_out = true;
}

mesh_anim_pose mesh_anim_get_pose(const mesh_anim_character *character) {
    mesh_anim_kept_pose *kept = mesh_anim_prepare_pose(character);
    if (!kept) return character->skeleton->rest;
    if (!kept->is_worked_out) {
        const double began = mesh_anim_begin_posing();
        mesh_anim_work_out_pose(kept);
        mesh_anim_end_posing(began);
    }
    return (mesh_anim_pose){kept->places, kept->matrices};
}
