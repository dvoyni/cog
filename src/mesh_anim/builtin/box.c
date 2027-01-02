// The boxes of what moves by its vertices, a skinned mesh or one with morph targets (architecture.md, Skeletal
// animation, Boxes, and Morph targets, Boxes that grow): at each COG_SCENE_UPDATE_HOOK, so before scene works out
// bounds, the cog_local_bounds of each holds what its character plays and what its targets do to it, in view or not,
// since whether it is in view goes by it.
//
// A character's box joins the boxes of the motions that show, and of the rest pose where that does, with margins, and
// needs no pose. A mesh that no character's pose bends has its mesh's own box, which it shares until a target is on.
// Targets grow either (morph_box.c).
//
// Beside it, in a component of this file's own, each mesh keeps when it was worked out and until when it stands, so
// that one that stays as it is is passed over by a look at a few versions. What a character plays changes by the
// versions of its components, by the clock while something fades, and by a resource made ready or destroyed; what the
// targets do by the same, by the versions of the weights above the mesh, and with the mesh, which may get ready long
// after its entity was made. The skin's box is kept there too, so a weight that changes does not have it worked out
// again.
//
// A mesh with targets and no skin tells nothing of them by its entity's components, so those with none of this file's
// are looked at where scene has not found their mesh ready yet or their mesh changed, and all of them once after such a
// mesh was made or destroyed.

#include "ecs/api.h"
#include "mesh_anim/builtin/mesh_anim.h"
#include "scene/api.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <string.h>

static const char call[] = "scene_api->update";

// ---- what has every box worked out again

static uint32_t pose_box_changes; // atomic

void mesh_anim_tell_boxes_outdated(void) {
    __atomic_add_fetch(&pose_box_changes, 1, __ATOMIC_RELEASE);
}

// ---- the meshes of a world

typedef enum mesh_kind {
    KIND_SKINNED,
    KIND_MORPHED, // without a skin, found to have targets
    KIND_UNKNOWN, // without a skin, and not found to have any
    // Of the unknown, those that may turn out to have some:
    KIND_NOT_READY, // the mesh is not, as far as scene knows, or the entity is new
    KIND_CHANGED,   // the mesh is ready, and another than before
    KIND_COUNT,
} mesh_kind;

// The terms of their queries.
enum { MESH_SKIN, MESH_MESH, MESH_BOX, MESH_STATE, MESH_BOUNDS, MESH_TERM_COUNT };

static mesh_anim_world_queries mesh_queries[KIND_COUNT];

static mesh_anim_world_query *find_query(cog_world world, mesh_kind kind) {
    constexpr uint32_t with = COG_TERM_READONLY, perhaps = COG_TERM_READONLY | COG_TERM_OPTIONAL;
    // The state is written in place and nobody asks when, so it is not stamped either.
    static const uint32_t flags[KIND_COUNT][MESH_TERM_COUNT] = {
        [KIND_SKINNED] = {with, perhaps, perhaps, perhaps, perhaps},
        [KIND_MORPHED] = {COG_TERM_WITHOUT, perhaps, perhaps, with, perhaps},
        [KIND_NOT_READY] = {COG_TERM_WITHOUT, with, perhaps, COG_TERM_WITHOUT, COG_TERM_WITHOUT},
        [KIND_CHANGED] = {COG_TERM_WITHOUT, with | COG_TERM_CHANGED, perhaps, COG_TERM_WITHOUT, with},
        [KIND_UNKNOWN] = {COG_TERM_WITHOUT, with, perhaps, COG_TERM_WITHOUT, perhaps},
    };
    const cog_term terms[MESH_TERM_COUNT] = {
        [MESH_SKIN] = {mesh_anim_components.skin, flags[kind][MESH_SKIN]},
        [MESH_MESH] = {scene_api->mesh_component(), flags[kind][MESH_MESH]},
        [MESH_BOX] = {scene_api->local_bounds_component(), flags[kind][MESH_BOX]},
        [MESH_STATE] = {mesh_anim_components.box_state, flags[kind][MESH_STATE]},
        [MESH_BOUNDS] = {scene_api->bounds_component(), flags[kind][MESH_BOUNDS]},
    };
    return mesh_anim_find_world_query(&mesh_queries[kind], world, terms, MESH_TERM_COUNT);
}

// ---- what a character's boxes are made of

typedef struct moving_character {
    mesh_anim_character character; // its skeleton NULL while that is not there
    mesh_anim_steady_until until;
    uint32_t showing_count;  // none while its skeleton is not there
    uint32_t on_joint_count; // the first of them, which play on its joints
    mesh_anim_showing showing[COG_MOTION_MAX_PLAYING];
    bool is_rest_showing;
    mesh_anim_turn_list turns;
} moving_character;

// Whether the rest pose shows on the whole body through count of showing, or beside them, rounding aside.
static bool is_rest_showing(const mesh_anim_showing *showing, uint32_t count) {
    float weight = 0;
    for (uint32_t i = 0; i < count && showing[i].body_part == mesh_anim_no_joint; i++) weight += showing[i].weight;
    return weight < 1 - 1e-4f;
}

static cog_box grow_alike(cog_box box, float margin) {
    const cog_vec3 grown = {margin, margin, margin};
    return (cog_box){cog_vec3_sub(box.min, grown), cog_vec3_add(box.max, grown)};
}

// The box of worn on moving, empty for a skin that no vertex follows. While several poses are mixed it is box_margin of
// the character's height larger on each side: at 0.15, by the research, a body leaves it by over 1% of its height in
// 0.35% of moments, and in 2% with one on a part of it.
static mesh_anim_worn_box work_out_worn_box(const moving_character *moving, const mesh_anim_worn_skin *worn,
                                            float box_margin) {
    mesh_anim_worn_box all = mesh_anim_get_motion_box(worn, nullptr, nullptr);
    if (mesh_anim_is_empty_box(&all.box)) return all;
    if (!moving->is_rest_showing) all = (mesh_anim_worn_box){.box = mesh_anim_empty_box};
    for (uint32_t i = 0; i < moving->on_joint_count; i++) {
        const mesh_anim_worn_box of_motion =
            mesh_anim_get_motion_box(worn, moving->showing[i].motion, moving->showing[i].match);
        all = (mesh_anim_worn_box){mesh_anim_join_boxes(&all.box, &of_motion.box),
                                   fmaxf(all.stretch, of_motion.stretch)};
    }
    const uint32_t pose_count = moving->on_joint_count + moving->is_rest_showing;
    float margin = pose_count > 1 ? box_margin * mesh_anim_get_height(worn) : 0;
    for (uint32_t i = 0; i < moving->turns.count; i++)
        margin += mesh_anim_get_swing(worn, &moving->turns.turns[i]);
    all.box = grow_alike(all.box, margin);
    return all;
}

// ---- each mesh's

typedef struct boxed_mesh {
    cog_entity entity;
    const cog_skin *skin;         // NULL for none
    cog_mesh mesh;                // {0} for none
    const cog_local_bounds *held; // NULL for none
    mesh_anim_box_state *state;   // NULL for none yet
} boxed_mesh;

// What an update works with.
typedef struct box_update {
    cog_scene scene;
    cog_world handle;
    const cog_world_head *world;
    bool is_tree_settled;
    float box_margin; // the game's
    mesh_anim_box_state now; // what a box worked out in it is told by, but for until and what is the mesh's
    moving_character moving; // the last mesh's character, as those of one stand beside one another as a rule
    cog_mesh mesh;           // the last read, as a crowd's are the same, and its targets
    const mesh_anim_morph_mesh *morphs;
    cog_command_buffer changes; // {0} until there is one
} box_update;

static void find_moving(const box_update *update, cog_entity entity, moving_character *moving) {
    const cog_skeleton skeleton = mesh_anim_get_skeleton(cog_world_record(update->world, entity));
    cog_resource_state state;
    moving->character = (mesh_anim_character){
        update->handle, entity, skeleton, mesh_anim_read_skeleton_state(skeleton, nullptr, &state, nullptr),
        update->now.time};
    moving->until = (mesh_anim_steady_until){INFINITY, INFINITY};
    moving->showing_count = moving->on_joint_count = 0;
    if (!moving->character.skeleton) return;
    moving->showing_count = mesh_anim_list_showing(&moving->character, moving->showing);
    moving->on_joint_count = mesh_anim_count_on_joints(moving->showing, moving->showing_count);
    moving->is_rest_showing = is_rest_showing(moving->showing, moving->on_joint_count);
    moving->until = mesh_anim_get_steady_until(&moving->character);
    mesh_anim_list_turns(&moving->character, &moving->turns);
}

static uint64_t get_later(uint64_t a, uint64_t b) {
    return a > b ? a : b;
}

// What an entity's box follows from at it and above, as far as its character.
typedef struct above_mesh {
    cog_entity character; // the nearest, {0} for none
    // The last at which was written:
    uint64_t pose_version;    // which one that is, or what it plays or turns
    uint64_t weights_version; // a weight that the game gives
} above_mesh;

static above_mesh find_above(const cog_world_head *world, cog_entity entity) {
    const cog_component node = scene_api->node_component();
    const cog_component held[] = {mesh_anim_components.skeleton, mesh_anim_components.motion_state,
                                  mesh_anim_components.joint_turns};
    above_mesh above = {};
    for (const cog_record *row; (row = cog_world_record(world, entity)); entity = mesh_anim_get_parent(row)) {
        above.pose_version = get_later(above.pose_version, cog_record_version(row, node));
        for (int i = 0; i < 3; i++)
            above.pose_version = get_later(above.pose_version, cog_record_version(row, held[i]));
        above.weights_version =
            get_later(above.weights_version, cog_record_version(row, mesh_anim_components.morph_weights));
        if (mesh_anim_get_skeleton(row).id) {
            above.character = entity;
            break;
        }
    }
    return above;
}

// Whether what state was worked out of, last written at version, is as it was.
static bool is_settled(const mesh_anim_box_state *state, const mesh_anim_box_state *now, uint64_t version) {
    return version <= state->version && state->pose_box_changes == now->pose_box_changes &&
           (now->time == state->time || (now->time > state->time && now->time < state->until));
}

static const mesh_anim_morph_mesh *read_morphs(box_update *update, cog_mesh mesh) {
    if (update->mesh.id != mesh.id) {
        update->mesh = mesh;
        update->morphs = mesh_anim_read_morph_mesh(mesh);
    }
    return update->morphs;
}

static cog_command_buffer get_changes(box_update *update) {
    if (!update->changes.id) update->changes = ecs_api->world_get_command_buffer(update->handle);
    return update->changes;
}

// Gives mesh its state, and box where that is not NULL, each in its place or, where the mesh has none, both in one move
// of its row.
static void write_box(box_update *update, const boxed_mesh *mesh, const mesh_anim_box_state *state,
                      const cog_box *box) {
    cog_component added[2];
    const void *values[2];
    uint32_t added_count = 0;
    if (mesh->state) {
        *mesh->state = *state;
    } else {
        added[added_count] = mesh_anim_components.box_state;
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

static void remove_component(box_update *update, const boxed_mesh *mesh, cog_component component) {
    ecs_api->command_buffer_remove(get_changes(update), &mesh->entity, 1, component);
}

typedef enum wearing {
    WEARING_LATER, // not known while the skin, or the character's skeleton, is not there
    WEARING_NONE,  // no character's pose bends the mesh
    WEARING_FITS,
} wearing;

// Finds how the last mesh's character wears skin.
static wearing find_worn_skin(const moving_character *moving, cog_skin skin, mesh_anim_worn_skin *worn) {
    *worn = (mesh_anim_worn_skin){.skin = skin.id ? mesh_anim_read_skin(skin, call) : nullptr};
    // It says why the skeleton is not there.
    worn->skeleton = mesh_anim_read_skeleton(moving->character.skeleton_id, call);
    if (!worn->skeleton || !worn->skin) return WEARING_LATER;
    if (worn->skin->skeleton.id == moving->character.skeleton_id.id) return WEARING_FITS;
    worn->match = mesh_anim_match_skin(worn->skeleton, moving->character.skeleton_id, worn->skin->skeleton);
    return worn->match ? WEARING_FITS : WEARING_NONE;
}

// Works out the box of skin on moving, NULL for no character, leaving it as it was for WEARING_LATER.
static wearing update_worn(const moving_character *moving, cog_skin skin, float box_margin, mesh_anim_worn_box *box) {
    mesh_anim_worn_skin worn;
    const wearing found = moving ? find_worn_skin(moving, skin, &worn) : WEARING_NONE;
    if (found == WEARING_NONE) box->box = mesh_anim_empty_box;
    if (found == WEARING_FITS) *box = work_out_worn_box(moving, &worn, box_margin);
    return found;
}

// Works out the box of mesh on character, {0} for none, its skin's only where is_pose_settled is false. A mesh that no
// character's pose bends stands in its bind pose, so it has its own, and none here until a target of it is on.
static void update_mesh(box_update *update, const boxed_mesh *mesh, cog_entity character, bool is_pose_settled) {
    const mesh_anim_box_state *before = mesh->state;
    // A box that this file did not write stays, as a game gives a mesh whose vertices its own shader moves.
    const bool is_written = before && (before->has_targets || !mesh_anim_is_empty_box(&before->worn.box));
    const mesh_anim_morph_mesh *morphs = read_morphs(update, mesh->mesh);
    const bool is_worn_due = mesh->skin && !is_pose_settled;
    const moving_character *moving = nullptr; // while the box needs none too
    if (character.index && (is_worn_due || morphs)) {
        if (!cog_entity_equal(character, update->moving.character.entity))
            find_moving(update, character, &update->moving);
        moving = &update->moving;
    }
    mesh_anim_box_state state = update->now;
    state.has_targets = morphs;
    state.until = is_pose_settled ? before->until : INFINITY;
    if (moving) state.until = morphs ? moving->until.on_all : moving->until.on_joints;
    state.worn = mesh->skin && before ? before->worn : (mesh_anim_worn_box){.box = mesh_anim_empty_box};
    const bool is_unworn =
        is_worn_due && update_worn(moving, *mesh->skin, update->box_margin, &state.worn) == WEARING_NONE;
    mesh_anim_morph_growth growth = {};
    if (morphs)
        growth = mesh_anim_work_out_morph_growth(update->world, mesh->entity, morphs,
                                                 moving ? moving->showing : nullptr,
                                                 moving ? moving->showing_count : 0);
    cog_box box = state.worn.box;
    if (!mesh_anim_is_empty_box(&box)) {
        box = grow_alike(box, growth.distance * state.worn.stretch);
    } else if (growth.is_any_on || (morphs && mesh->held)) {
        const cog_box own = scene_api->mesh_get_bounds(mesh->mesh);
        box = (cog_box){cog_vec3_add(own.min, growth.sides.min), cog_vec3_add(own.max, growth.sides.max)};
    }
    const bool has_box = !mesh_anim_is_empty_box(&box);
    if (mesh->skin || morphs) write_box(update, mesh, &state, has_box ? &box : nullptr);
    else remove_component(update, mesh, mesh_anim_components.box_state);
    if (!has_box && mesh->held && (is_unworn || is_written))
        remove_component(update, mesh, scene_api->local_bounds_component());
}

float mesh_anim_get_worn_stretch(const cog_record *row) {
    const mesh_anim_box_state *state = cog_record_value(row, mesh_anim_components.box_state);
    return state && !mesh_anim_is_empty_box(&state->worn.box) ? state->worn.stretch : 1;
}

// What a buffer gave for a parent may be below the node itself until the tree is settled. It moves no row.
static void settle_tree(box_update *update) {
    if (update->is_tree_settled) return;
    scene_api->tree_settle(scene_api->get_tree(update->scene, call), update->world);
    update->is_tree_settled = true;
}

static void update_chunk(box_update *update, const cog_chunk *chunk) {
    const cog_entity *entities = cog_chunk_ids(chunk);
    const cog_skin *skins = cog_chunk_column(chunk, MESH_SKIN);
    const cog_mesh *meshes = cog_chunk_column(chunk, MESH_MESH);
    const cog_local_bounds *boxes = cog_chunk_column(chunk, MESH_BOX);
    mesh_anim_box_state *states = cog_chunk_column(chunk, MESH_STATE);
    // Scene gives bounds to an entity once its mesh is ready, which moves its row.
    const bool is_ready = cog_chunk_column(chunk, MESH_BOUNDS);
    const cog_record *first = cog_world_record(update->world, entities[0]);
    const uint64_t skins_version = cog_record_version(first, mesh_anim_components.skin);
    const uint64_t meshes_version = cog_record_version(first, scene_api->mesh_component());
    for (uint32_t row = 0; row < chunk->count; row++) {
        const cog_mesh mesh = meshes ? meshes[row] : (cog_mesh){};
        if (!skins && !states && !read_morphs(update, mesh)) continue;
        settle_tree(update);
        const above_mesh above = find_above(update->world, entities[row]);
        mesh_anim_box_state *state = states ? &states[row] : nullptr;
        const bool is_pose_settled =
            state && is_settled(state, &update->now, get_later(above.pose_version, skins_version));
        if (is_pose_settled && is_ready && meshes_version <= state->version &&
            state->morph_mesh_changes == update->now.morph_mesh_changes &&
            (!state->has_targets || above.weights_version <= state->version))
            continue;
        update_mesh(update,
                    &(boxed_mesh){entities[row], skins ? &skins[row] : nullptr, mesh, boxes ? &boxes[row] : nullptr,
                                  state},
                    above.character, is_pose_settled);
    }
}

static void update_kind(box_update *update, mesh_kind kind) {
    uint32_t chunk_count;
    const cog_chunk *chunks = ecs_api->query_chunks(find_query(update->handle, kind)->query, &chunk_count);
    for (uint32_t i = 0; i < chunk_count; i++) update_chunk(update, &chunks[i]);
}

void mesh_anim_update_boxes(void *, void *data) {
    const cog_scene scene = ((const cog_scene_update_data *)data)->scene;
    const cog_world handle = scene_api->get_world(scene, call);
    if (!handle.id) return;
    const cog_world_head *world = ecs_api->world_head(handle, call);
    if (!world) return;
    box_update update = {.scene = scene,
                         .handle = handle,
                         .world = world,
                         .now = {.version = cog_world_version(world),
                                 .time = scene_api->get_time(scene),
                                 .pose_box_changes = __atomic_load_n(&pose_box_changes, __ATOMIC_ACQUIRE),
                                 .morph_mesh_changes = mesh_anim_count_morph_mesh_changes()}};
    // After the changes were counted, so that one set meanwhile counts at the next update at the latest.
    update.box_margin = mesh_anim_get_settings().box_margin;
    update_kind(&update, KIND_SKINNED);
    update_kind(&update, KIND_MORPHED);
    uint32_t *seen_changes = &find_query(handle, KIND_UNKNOWN)->seen_changes;
    if (*seen_changes != update.now.morph_mesh_changes) {
        *seen_changes = update.now.morph_mesh_changes;
        update_kind(&update, KIND_UNKNOWN);
    } else {
        update_kind(&update, KIND_NOT_READY);
        update_kind(&update, KIND_CHANGED);
    }
    if (!update.changes.id) return;
    ecs_api->command_buffer_apply(update.changes, call);
    ecs_api->command_buffer_discard(update.changes);
}
