// A character's box (architecture.md, Skeletal animation, Boxes): at each COG_SCENE_UPDATE_HOOK, so before scene works
// out bounds, the cog_local_bounds of every skinned mesh holds what its character plays, in view or not, since whether
// a character is in view goes by it.
//
// It joins the boxes of the motions that show, and of the rest pose where that does, with margins, and needs no pose.
// Beside it, in a component of this file's own, each mesh keeps when it was worked out and until when it stands, so
// that one whose character plays on is passed over by a look at a few versions. What a character plays changes by the
// versions of its components, by the clock while something fades, and by a resource made ready or destroyed.

#include "ecs/api.h"
#include "scene/api.h"
#include "skeletal_anim/builtin/skeletal_anim.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <string.h>

static const char call[] = "scene_api->update";

// How much a box is grown on each side while several poses are mixed, of the character's height: by the research a body
// then leaves it by over 1% of its height in 0.35% of moments, and in 2% with one on a part of it.
constexpr float mixed_margin = 0.15f;

// ---- resources that change

static uint32_t resource_changes; // an atomic

void skeletal_anim_tell_resource_changed(void) {
    __atomic_add_fetch(&resource_changes, 1, __ATOMIC_RELEASE);
}

// ---- the skinned meshes of a world

// The terms of the query of a world's skinned meshes.
enum { SKINNED_SKIN, SKINNED_BOX, SKINNED_STATE, SKINNED_TERM_COUNT };

static cog_query get_query(cog_world world) {
    static skeletal_anim_world_queries made;
    // The state is written in place and nobody asks when, so it is not stamped either.
    const cog_term terms[SKINNED_TERM_COUNT] = {
        [SKINNED_SKIN] = {skeletal_anim_components.skin, COG_TERM_READONLY},
        [SKINNED_BOX] = {scene_api->local_bounds_component(), COG_TERM_READONLY | COG_TERM_OPTIONAL},
        [SKINNED_STATE] = {skeletal_anim_components.box_state, COG_TERM_READONLY | COG_TERM_OPTIONAL},
    };
    return skeletal_anim_get_world_query(&made, world, terms, SKINNED_TERM_COUNT);
}

// ---- what a character's boxes are made of

typedef struct moving_character {
    skeletal_anim_character character;
    bool is_there; // whether its skeleton is
    double until;  // the scene's time from which something else may show, though nothing is written
    uint32_t showing_count;
    skeletal_anim_showing showing[COG_MOTION_MAX_PLAYING];
    bool is_rest_showing;
    skeletal_anim_turn_list turns;
} moving_character;

// Whether the rest pose shows on the whole body through count of showing, or beside them, rounding aside.
static bool is_rest_showing(const skeletal_anim_showing *showing, uint32_t count) {
    float weight = 0;
    for (uint32_t i = 0; i < count && showing[i].body_part == skeletal_anim_no_joint; i++) weight += showing[i].weight;
    return weight < 1 - 1e-4f;
}

static void find_moving(cog_scene scene, cog_entity entity, moving_character *moving) {
    moving->is_there = skeletal_anim_find_character(scene, entity, call, &moving->character);
    moving->character.entity = entity;
    if (!moving->is_there) return;
    moving->showing_count = skeletal_anim_list_showing(&moving->character, moving->showing);
    moving->is_rest_showing = is_rest_showing(moving->showing, moving->showing_count);
    moving->until = skeletal_anim_get_steady_until(&moving->character);
    skeletal_anim_list_turns(&moving->character, &moving->turns);
}

// The box of worn on moving, empty for a skin that no vertex follows.
static cog_box work_out_box(const moving_character *moving, const skeletal_anim_worn_skin *worn) {
    cog_box box = skeletal_anim_get_motion_box(worn, nullptr, nullptr);
    if (skeletal_anim_is_empty_box(&box)) return box;
    for (uint32_t i = 0; i < moving->showing_count; i++) {
        const cog_box of_motion =
            skeletal_anim_get_motion_box(worn, moving->showing[i].motion, moving->showing[i].match);
        box = i || moving->is_rest_showing ? skeletal_anim_join_boxes(&box, &of_motion) : of_motion;
    }
    const uint32_t pose_count = moving->showing_count + moving->is_rest_showing;
    float margin = pose_count > 1 ? mixed_margin * skeletal_anim_get_height(worn) : 0;
    for (uint32_t i = 0; i < moving->turns.count; i++)
        margin += skeletal_anim_get_swing(worn, &moving->turns.turns[i]);
    const cog_vec3 grown = {margin, margin, margin};
    return (cog_box){cog_vec3_sub(box.min, grown), cog_vec3_add(box.max, grown)};
}

// ---- each mesh's

typedef struct skinned_mesh {
    cog_entity entity;
    cog_skin skin;
    const cog_local_bounds *held;   // NULL for none
    skeletal_anim_box_state *state; // NULL for none yet
} skinned_mesh;

// What an update works with.
typedef struct box_update {
    cog_scene scene;
    cog_world handle;
    skeletal_anim_box_state now; // what a box worked out in it is told by, but for until
    moving_character moving;     // the last mesh's character, as those of one stand beside one another as a rule
    cog_command_buffer changes;  // {0} until there is one
} box_update;

static uint64_t get_later(uint64_t a, uint64_t b) {
    return a > b ? a : b;
}

// The nearest character at entity or above it, {0} for none, and in *version the last at which which one that is, or
// what it plays or turns, was written.
static cog_entity find_character_above(const cog_world_head *world, cog_entity entity, uint64_t *version) {
    const cog_component node = scene_api->node_component();
    const cog_component held[] = {skeletal_anim_components.skeleton, skeletal_anim_components.motion_state,
                                  skeletal_anim_components.joint_turns};
    *version = 0;
    for (const cog_record *row; (row = cog_world_record(world, entity)); entity = skeletal_anim_get_parent(row)) {
        *version = get_later(*version, cog_record_version(row, node));
        for (int i = 0; i < 3; i++) *version = get_later(*version, cog_record_version(row, held[i]));
        if (skeletal_anim_get_skeleton(row).id) return entity;
    }
    return (cog_entity){};
}

// Whether what state was worked out of, last written at version, is as it was.
static bool is_settled(const skeletal_anim_box_state *state, const skeletal_anim_box_state *now, uint64_t version) {
    return version <= state->version && state->resource_changes == now->resource_changes &&
           (now->time == state->time || (now->time > state->time && now->time < state->until));
}

static cog_command_buffer get_changes(box_update *update) {
    if (!update->changes.id) update->changes = ecs_api->world_get_command_buffer(update->handle);
    return update->changes;
}

// Gives mesh its state, and box where that is not NULL, each in its place or, where the mesh has none, both in one move
// of its row.
static void write_box(box_update *update, const skinned_mesh *mesh, const skeletal_anim_box_state *state,
                      const cog_box *box) {
    cog_component added[2];
    const void *values[2];
    uint32_t added_count = 0;
    if (mesh->state) {
        *mesh->state = *state;
    } else {
        added[added_count] = skeletal_anim_components.box_state;
        values[added_count++] = state;
    }
    const cog_component local_bounds = scene_api->local_bounds_component();
    if (box && !mesh->held) {
        added[added_count] = local_bounds;
        values[added_count++] = box;
    } else if (box && memcmp(mesh->held, box, sizeof *box) != 0) {
        ((cog_local_bounds *)ecs_api->entity_write(update->handle, mesh->entity, local_bounds))->box = *box;
    }
    if (added_count)
        ecs_api->command_buffer_add_components(get_changes(update), &mesh->entity, 1, added, values, added_count);
}

typedef enum wearing {
    WEARING_LATER, // not known while the skin, or the character's skeleton, is not there
    WEARING_NONE,  // no character's pose bends the mesh
    WEARING_FITS,
} wearing;

// Finds how the last mesh's character wears skin.
static wearing find_worn_skin(const moving_character *moving, cog_skin skin, skeletal_anim_worn_skin *worn) {
    *worn = (skeletal_anim_worn_skin){.skin = skin.id ? skeletal_anim_read_skin(skin, call) : nullptr};
    if (!moving->is_there || !worn->skin) return WEARING_LATER;
    worn->skeleton = moving->character.skeleton;
    if (worn->skin->skeleton.id == moving->character.skeleton_id.id) return WEARING_FITS;
    worn->match = skeletal_anim_match_skin(worn->skeleton, moving->character.skeleton_id, worn->skin->skeleton);
    return worn->match ? WEARING_FITS : WEARING_NONE;
}

// Works out the box of mesh on character, {0} for none. A mesh that no character's pose bends stands in its bind pose,
// so it is left with its own bounds.
static void update_mesh(box_update *update, const skinned_mesh *mesh, cog_entity character) {
    moving_character *moving = &update->moving;
    skeletal_anim_box_state state = update->now;
    skeletal_anim_worn_skin worn;
    wearing found = WEARING_NONE;
    if (character.index) {
        if (!cog_entity_equal(character, moving->character.entity)) find_moving(update->scene, character, moving);
        found = find_worn_skin(moving, mesh->skin, &worn);
    }
    if (found == WEARING_FITS) {
        const cog_box box = work_out_box(moving, &worn);
        state.until = moving->until;
        write_box(update, mesh, &state, skeletal_anim_is_empty_box(&box) ? nullptr : &box);
        return;
    }
    state.until = INFINITY;
    write_box(update, mesh, &state, nullptr);
    if (found == WEARING_NONE && mesh->held)
        ecs_api->command_buffer_remove(get_changes(update), &mesh->entity, 1, scene_api->local_bounds_component());
}

void skeletal_anim_update_boxes(void *, void *data) {
    const cog_scene scene = ((const cog_scene_update_data *)data)->scene;
    const cog_world handle = scene_api->get_world(scene, call);
    if (!handle.id) return;
    uint32_t chunk_count;
    const cog_chunk *chunks = ecs_api->query_chunks(get_query(handle), &chunk_count);
    if (!chunk_count) return;
    const cog_world_head *world = ecs_api->world_head(handle, call);
    // What a buffer gave for a parent may be below the node itself until the tree is settled. It moves no row.
    scene_api->tree_settle(scene_api->get_tree(scene, call), world);
    box_update update = {.scene = scene,
                         .handle = handle,
                         .now = {.version = cog_world_version(world),
                                 .time = scene_api->get_time(scene),
                                 .resource_changes = __atomic_load_n(&resource_changes, __ATOMIC_ACQUIRE)}};
    for (uint32_t i = 0; i < chunk_count; i++) {
        const cog_entity *entities = cog_chunk_ids(&chunks[i]);
        const cog_skin *skins = cog_chunk_column(&chunks[i], SKINNED_SKIN);
        const cog_local_bounds *boxes = cog_chunk_column(&chunks[i], SKINNED_BOX);
        skeletal_anim_box_state *states = cog_chunk_column(&chunks[i], SKINNED_STATE);
        const uint64_t skins_version =
            cog_record_version(cog_world_record(world, entities[0]), skeletal_anim_components.skin);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            uint64_t version;
            const cog_entity character = find_character_above(world, entities[row], &version);
            if (states && is_settled(&states[row], &update.now, get_later(version, skins_version))) continue;
            update_mesh(&update,
                        &(skinned_mesh){entities[row], skins[row], boxes ? &boxes[row] : nullptr,
                                        states ? &states[row] : nullptr},
                        character);
        }
    }
    if (!update.changes.id) return;
    ecs_api->command_buffer_apply(update.changes, call);
    ecs_api->command_buffer_discard(update.changes);
}
