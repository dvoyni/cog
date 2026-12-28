// Things hung on joints (architecture.md, Skeletal animation, Joints asked for, hung on and turned): at each
// COG_SCENE_UPDATE_HOOK, so before world transforms, the cog_transform of every entity with a cog_joint_bind is made
// its joint's place, in view or not.
//
// A place is worked out in the character's space, from its pose and what stands between it and the entity, never from
// a world transform, so the order of the entities does not matter, whatever hangs on what. Only the pose of a character
// with a joint turned in the world's space follows its place there, so that character, and what stands above it, are
// put at the joints they hang on first.
//
// A place is compared with what the cog_transform holds, and written only where it differs, so one that stands still is
// stamped by nothing, and nothing is kept for it.

#include "ecs/api.h"
#include "scene/api.h"
#include "skeletal_anim/builtin/skeletal_anim.h"
#include "cog.h"
#include "core/api.h"
#include "core/matrix_split.h"

#include <string.h>

static const char call[] = "scene_api->update";

// ---- the entities of each world

typedef struct bound_query {
    cog_world world;
    cog_query query; // the world's own, which goes with it
} bound_query;

// The terms of a bound_query's query.
enum { BOUND_JOINT, BOUND_TRANSFORM, BOUND_NODE, BOUND_TERM_COUNT };

static struct {
    bound_query *items;
    uint32_t count, capacity;
} bound_queries;

// The query of world's entities that hang on joints, made at world's first update, in the place of a world's that is
// gone where there is one.
static cog_query get_query(cog_world world) {
    bound_query *place = nullptr;
    for (uint32_t i = 0; i < bound_queries.count; i++) {
        if (bound_queries.items[i].world.id == world.id) return bound_queries.items[i].query;
        if (!ecs_api->world_head(bound_queries.items[i].world, nullptr)) place = &bound_queries.items[i];
    }
    if (!place) {
        if (bound_queries.count == bound_queries.capacity) {
            bound_queries.capacity = bound_queries.capacity ? bound_queries.capacity * 2 : 4;
            bound_queries.items =
                core_api->realloc(bound_queries.items, bound_queries.capacity * sizeof *bound_queries.items);
        }
        place = &bound_queries.items[bound_queries.count++];
    }
    const cog_term terms[BOUND_TERM_COUNT] = {
        [BOUND_JOINT] = {skeletal_anim_components.joint_bind, COG_TERM_READONLY},
        [BOUND_TRANSFORM] = {scene_api->transform_component(), COG_TERM_READONLY},
        [BOUND_NODE] = {scene_api->node_component(), COG_TERM_READONLY},
    };
    *place = (bound_query){world, ecs_api->query_create(world, terms, BOUND_TERM_COUNT)};
    return place->query;
}

// ---- joints that are not there

typedef struct missing_joint {
    cog_skeleton skeleton;
    const char *name; // a cog_joint_bind's, so it lasts
} missing_joint;

static struct {
    missing_joint *items;
    uint32_t count, capacity;
} warned_joints;

// Warns that skeleton, character's, has no joint of that name, which entity hangs on, once for each skeleton and name.
static void warn_of_missing_joint(cog_skeleton skeleton, const char *name, cog_entity character, cog_entity entity) {
    for (uint32_t i = 0; i < warned_joints.count; i++)
        if (warned_joints.items[i].skeleton.id == skeleton.id && strcmp(warned_joints.items[i].name, name) == 0) return;
    if (warned_joints.count == warned_joints.capacity) {
        warned_joints.capacity = warned_joints.capacity ? warned_joints.capacity * 2 : 4;
        warned_joints.items =
            core_api->realloc(warned_joints.items, warned_joints.capacity * sizeof *warned_joints.items);
    }
    warned_joints.items[warned_joints.count++] = (missing_joint){skeleton, name};
    core_api->log(COG_LOG_WARN, "skeletal_anim: the skeleton of entity %u has no joint \"%s\", so entity %u, bound to "
                                "it, stands at the character's place", character.index, name, entity.index);
}

// ---- where one stands

// A cog_joint_bind's joint's name, "", which no joint has, for none.
static const char *get_name(const cog_joint_bind *bind) {
    return bind->joint ? bind->joint : "";
}

// What stands above an entity that hangs on a joint.
typedef struct ancestry {
    cog_entity character;       // the nearest with a skeleton
    cog_skeleton skeleton;      // the character's
    bool has_world_turn;        // whether a joint of the character's is turned in the world's space
    const cog_joint_bind *bind; // of the nearest entity below the character that hangs on a joint too, NULL for none
    bool is_apart;              // whether entities that hang on none stand between, with places of their own
    cog_mat4 between;           // and those places, one after another
} ancestry;

// Finds what stands above an entity whose parent is parent. False where no character is above it.
static bool find_ancestry(const cog_world_head *world, cog_entity parent, ancestry *found) {
    const cog_component transform = scene_api->transform_component(), node = scene_api->node_component();
    *found = (ancestry){.between = cog_mat4_identity()};
    for (const cog_record *row = cog_world_record(world, parent); row;) {
        const cog_skeleton *skeleton = cog_record_value(row, skeletal_anim_components.skeleton);
        if (skeleton && skeleton->id) {
            found->character = parent;
            found->skeleton = *skeleton;
            found->has_world_turn =
                skeletal_anim_has_world_turn(cog_record_value(row, skeletal_anim_components.joint_turns));
            return true;
        }
        const cog_transform *place = cog_record_value(row, transform);
        if (place && !found->bind) {
            found->bind = cog_record_value(row, skeletal_anim_components.joint_bind);
            if (!found->bind) {
                found->is_apart = true;
                found->between =
                    cog_mat4_mul(cog_mat4_trs(place->position, place->rotation, place->scale), found->between);
            }
        }
        const cog_node *links = cog_record_value(row, node);
        parent = links ? links->parent : (cog_entity){};
        row = cog_world_record(world, parent);
    }
    return false;
}

// Where entity, with above above it, stands for bind, in its parent's space. False where it is to be left as it is,
// while the character's skeleton is not ready.
static bool find_place(cog_scene scene, cog_entity entity, const ancestry *above, const cog_joint_bind *bind,
                       cog_transform *place) {
    skeletal_anim_character character;
    if (!skeletal_anim_find_character(scene, above->character, call, &character)) return false;
    const skeletal_anim_skeleton *skeleton = character.skeleton;
    const char *name = get_name(bind);
    const uint32_t joint = skeletal_anim_find_joint(skeleton, name);
    if (joint == skeletal_anim_no_joint) warn_of_missing_joint(above->skeleton, name, above->character, entity);
    // The joint that parent is at, or hangs below, none being the character's own place.
    const uint32_t joint_above =
        above->bind ? skeletal_anim_find_joint(skeleton, get_name(above->bind)) : skeletal_anim_no_joint;

    const skeletal_anim_pose pose = skeletal_anim_get_pose(&character);
    if (joint != skeletal_anim_no_joint && !above->is_apart && skeleton->parents[joint] == joint_above) {
        *place = skeletal_anim_get_place(pose.places, joint);
        return true;
    }
    cog_mat4 matrix =
        joint == skeletal_anim_no_joint ? cog_mat4_identity() : skeletal_anim_get_joint_matrix(&pose, joint);
    if (above->is_apart || joint_above != skeletal_anim_no_joint) {
        cog_mat4 parent_matrix = above->between;
        if (joint_above != skeletal_anim_no_joint)
            parent_matrix = cog_mat4_mul(skeletal_anim_get_joint_matrix(&pose, joint_above), parent_matrix);
        matrix = cog_mat4_mul(cog_mat4_invert(parent_matrix), matrix);
    }
    const cog_matrix_parts parts = cog_matrix_split(matrix.m);
    *place = (cog_transform){parts.position, parts.rotation, parts.scale};
    return true;
}

// An entity that hangs on a joint, as its row has it.
typedef struct bound_entity {
    cog_entity entity, parent;
    const cog_joint_bind *bind;
    const cog_transform *transform;
} bound_entity;

// Puts bound, with above above it, at its joint.
static void put_at_joint(cog_scene scene, cog_world world, const bound_entity *bound, const ancestry *above) {
    cog_transform place;
    if (!find_place(scene, bound->entity, above, bound->bind, &place)) return;
    // By their bytes, of floats alone, so that not even a NaN is written again.
    if (memcmp(&place, bound->transform, sizeof place) == 0) return;
    *(cog_transform *)ecs_api->entity_write(world, bound->entity, scene_api->transform_component()) = place;
}

// Finds the nearest entity, from entity up, that hangs on a joint. False for none.
static bool find_bound(const cog_world_head *world, cog_entity entity, bound_entity *found) {
    const cog_component transform = scene_api->transform_component(), node = scene_api->node_component();
    for (;;) {
        const cog_record *row = cog_world_record(world, entity);
        const cog_node *links = cog_record_value(row, node);
        if (!links) return false;
        *found = (bound_entity){entity, links->parent, cog_record_value(row, skeletal_anim_components.joint_bind),
                                cog_record_value(row, transform)};
        if (found->bind && found->transform) return true;
        entity = links->parent;
    }
}

// Puts all that hangs on joints, from entity up, at them, the top one first, so that entity's place in the world is
// right.
static void settle_place(cog_scene scene, cog_world handle, const cog_world_head *world, cog_entity entity) {
    bound_entity bound;
    if (!find_bound(world, entity, &bound)) return;
    settle_place(scene, handle, world, bound.parent);
    ancestry above;
    if (find_ancestry(world, bound.parent, &above)) put_at_joint(scene, handle, &bound, &above);
}

void skeletal_anim_place_bound(void *, void *data) {
    const cog_scene scene = ((const cog_scene_update_data *)data)->scene;
    const cog_world handle = scene_api->get_world(scene, call);
    if (!handle.id) return;
    uint32_t chunk_count;
    const cog_chunk *chunks = ecs_api->query_chunks(get_query(handle), &chunk_count);
    if (!chunk_count) return;
    const cog_world_head *world = ecs_api->world_head(handle, call);
    // What a buffer gave for a parent may be below the node itself until the tree is settled. It moves no row.
    scene_api->tree_settle(scene_api->get_tree(scene, call), world);
    for (uint32_t i = 0; i < chunk_count; i++) {
        const cog_entity *entities = cog_chunk_ids(&chunks[i]);
        const cog_joint_bind *binds = cog_chunk_column(&chunks[i], BOUND_JOINT);
        const cog_transform *transforms = cog_chunk_column(&chunks[i], BOUND_TRANSFORM);
        const cog_node *nodes = cog_chunk_column(&chunks[i], BOUND_NODE);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            ancestry above;
            if (!find_ancestry(world, nodes[row].parent, &above)) continue;
            if (above.has_world_turn) settle_place(scene, handle, world, above.character);
            put_at_joint(scene, handle,
                         &(bound_entity){entities[row], nodes[row].parent, &binds[row], &transforms[row]}, &above);
        }
    }
}
