// Skinned meshes drawn (architecture.md, Skeletal animation, Skins and When a pose is made): at each
// COG_SCENE_DRAW_HOOK, so for each view once it has chosen what it shows, every mesh with a cog_skin among those is
// given its joints' matrices, by the pose of the character it stands below.
//
// The characters are gathered first, by one thread, each with its pose prepared and the skins that its meshes have, and
// then each is worked out by itself, touching nothing of another's, a crowd on several threads: its pose once, and from
// it the matrices of each skin once, which the meshes with that skin share. A mesh given its matrices for a view has
// them for the frame's later ones, so those only add what no view before them showed.

#include "ecs/api.h"
#include "scene/api.h"
#include "skeletal_anim/builtin/skeletal_anim.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

static const char call[] = "scene_api->draw";

constexpr uint32_t none = UINT32_MAX;

// ---- skins that do not fit

typedef struct unfit_skin {
    cog_skin skin;
    cog_skeleton skeleton; // {0} for none
} unfit_skin;

static struct {
    unfit_skin *items;
    uint32_t count, capacity;
} warned_skins;

// Warns that skin, entity's, does not fit skeleton, character's, or has none above it where that is {0}, once for each
// skin and skeleton.
static void warn_of_unfit_skin(cog_skin skin, cog_entity entity, cog_skeleton skeleton, cog_entity character) {
    for (uint32_t i = 0; i < warned_skins.count; i++)
        if (warned_skins.items[i].skin.id == skin.id && warned_skins.items[i].skeleton.id == skeleton.id) return;
    if (warned_skins.count == warned_skins.capacity) {
        warned_skins.capacity = warned_skins.capacity ? warned_skins.capacity * 2 : 4;
        warned_skins.items = core_api->realloc(warned_skins.items, warned_skins.capacity * sizeof *warned_skins.items);
    }
    warned_skins.items[warned_skins.count++] = (unfit_skin){skin, skeleton};
    if (skeleton.id)
        core_api->log(COG_LOG_WARN, "skeletal_anim: the skin of entity %u does not fit the skeleton of entity %u, "
                                    "which it is below, so its mesh is drawn in its bind pose",
                      entity.index, character.index);
    else
        core_api->log(COG_LOG_WARN, "skeletal_anim: entity %u has a skin and no skeleton at or above it, so its mesh "
                                    "is drawn in its bind pose", entity.index);
}

// ---- what a view shows

// A mesh to be given matrices.
typedef struct shown_mesh {
    uint32_t index; // among the view's entities
    const skeletal_anim_skin *skin;
    const skeletal_anim_match *match; // NULL for a skin of the character's own skeleton
    cog_entity character;
    uint32_t shown_skin; // which of the shown skins is its character's of its skin
} shown_mesh;

// A skin that meshes of one character have.
typedef struct shown_skin {
    const skeletal_anim_skin *skin;
    const skeletal_anim_match *match; // as its meshes'
    uint32_t first_matrix;            // among the view's
    uint32_t next;                    // the next of the character's, or none
} shown_skin;

typedef struct shown_character {
    skeletal_anim_kept_pose *kept;      // its pose, to be worked out, or NULL in its rest pose
    const skeletal_anim_matrix *joints; // the matrices of either
    uint32_t first_skin;
} shown_character;

typedef struct shown_view {
    shown_mesh *meshes;
    shown_character *characters;
    shown_skin *skins;
    uint32_t mesh_count, character_count, skin_count, matrix_count;
    cog_joint_matrix *matrices; // of all the skins
} shown_view;

// The nearest entity with a skeleton at entity or above it, and its skeleton, {0} for none.
static cog_entity find_character_above(const cog_world_head *world, cog_entity entity, cog_skeleton *skeleton) {
    for (const cog_record *row; (row = cog_world_record(world, entity)); entity = skeletal_anim_get_parent(row)) {
        *skeleton = skeletal_anim_get_skeleton(row);
        if (skeleton->id) return entity;
    }
    *skeleton = (cog_skeleton){};
    return (cog_entity){};
}

// Lists the meshes of draw that have a skin, no matrices yet and a character that the skin fits.
static void list_meshes(const cog_scene_draw_data *draw, const cog_world_head *world, shown_view *view) {
    for (uint32_t i = 0; i < draw->entity_count; i++) {
        if (draw->first_joints[i]) continue;
        const cog_entity entity = draw->entities[i];
        const cog_skin *held = cog_record_value(cog_world_record(world, entity), skeletal_anim_components.skin);
        const skeletal_anim_skin *skin = held && held->id ? skeletal_anim_read_skin(*held, call) : nullptr;
        if (!skin) continue;
        cog_skeleton skeleton;
        const cog_entity character = find_character_above(world, entity, &skeleton);
        const bool is_own = skeleton.id == skin->skeleton.id;
        const skeletal_anim_match *match = nullptr;
        if (skeleton.id && !is_own) {
            const skeletal_anim_skeleton *object = skeletal_anim_read_skeleton(skeleton, call);
            if (!object) continue;
            match = skeletal_anim_match_skin(object, skeleton, skin->skeleton);
        }
        if (is_own || match) view->meshes[view->mesh_count++] = (shown_mesh){i, skin, match, character, none};
        else warn_of_unfit_skin(*held, entity, skeleton, character);
    }
}

// The shown skin of character that is mesh's, added where it is not there yet.
static uint32_t find_shown_skin(shown_view *view, shown_character *character, const shown_mesh *mesh) {
    for (uint32_t i = character->first_skin; i != none; i = view->skins[i].next)
        if (view->skins[i].skin == mesh->skin) return i;
    view->skins[view->skin_count] = (shown_skin){mesh->skin, mesh->match, view->matrix_count, character->first_skin};
    view->matrix_count += mesh->skin->joint_count;
    return character->first_skin = view->skin_count++;
}

// Fills the characters of the meshes listed and their skins. What it works with is arena's.
static void gather_characters(cog_scene scene, const cog_world_head *world, shown_view *view, cog_arena *arena) {
    // By an entity's index, which of the characters it is, counted from 1, or 0.
    uint32_t *numbers = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, world->next_index);
    memset(numbers, 0, world->next_index * sizeof *numbers);
    for (uint32_t i = 0; i < view->mesh_count; i++) {
        shown_mesh *mesh = &view->meshes[i];
        uint32_t *number = &numbers[mesh->character.index];
        if (!*number) {
            shown_character *added = &view->characters[view->character_count];
            skeletal_anim_character character;
            if (!skeletal_anim_find_character(scene, mesh->character, call, &character)) continue;
            skeletal_anim_kept_pose *kept = skeletal_anim_prepare_pose(&character);
            *added = (shown_character){kept, kept ? kept->matrices : character.skeleton->rest.matrices, none};
            *number = ++view->character_count;
        }
        mesh->shown_skin = find_shown_skin(view, &view->characters[*number - 1], mesh);
    }
}

// Works out the matrices of one of character's skins, one of another skeleton by its joints matched, at matrices.
static void work_out_shown_skin(const shown_character *character, const shown_skin *shown,
                                cog_joint_matrix *matrices) {
    const skeletal_anim_skin *skin = shown->skin;
    if (!shown->match) {
        skeletal_anim_work_out_skin(character->joints, skin->joints, skin->inverse_binds, skin->joint_count, matrices);
        return;
    }
    const skeletal_anim_skeleton *source = shown->match->source;
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    skeletal_anim_matrix *fitted = COG_ARENA_ALLOC_ARRAY(arena, skeletal_anim_matrix, source->joint_count);
    skeletal_anim_fit_matrices(character->joints, shown->match->joints, source->parents, source->rest.places,
                               source->joint_count, fitted);
    skeletal_anim_work_out_skin(fitted, skin->joints, skin->inverse_binds, skin->joint_count, matrices);
    core_api->arena_reset_to(arena, mark);
}

// Works out the matrices of one character's skins, each into its place among the view's.
static void work_out_character(const shown_view *view, const shown_character *character) {
    if (character->kept) skeletal_anim_work_out_pose(character->kept);
    for (uint32_t i = character->first_skin; i != none; i = view->skins[i].next)
        work_out_shown_skin(character, &view->skins[i], &view->matrices[view->skins[i].first_matrix]);
}

static void work_out_characters(void *payload, uint32_t first, uint32_t end) {
    const shown_view *view = payload;
    for (uint32_t i = first; i < end; i++) work_out_character(view, &view->characters[i]);
}

// Works out what was gathered, and tells each mesh where its matrices begin.
static void give_matrices(const cog_scene_draw_data *draw, shown_view *view) {
    uint32_t first;
    view->matrices = scene_api->joint_matrices_add(draw->scene, view->matrix_count, &first);
    skeletal_anim_split_characters(view->character_count, work_out_characters, view);
    for (uint32_t i = 0; i < view->mesh_count; i++) {
        const shown_mesh *mesh = &view->meshes[i];
        if (mesh->shown_skin != none)
            draw->first_joints[mesh->index] = first + view->skins[mesh->shown_skin].first_matrix;
    }
}

void skeletal_anim_give_joints(void *, void *data) {
    const cog_scene_draw_data *draw = data;
    const cog_world_head *world = ecs_api->world_head(scene_api->get_world(draw->scene, call), call);
    if (!world) return;
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    shown_view view = {.meshes = COG_ARENA_ALLOC_ARRAY(arena, shown_mesh, draw->entity_count)};
    list_meshes(draw, world, &view);
    if (view.mesh_count) {
        const double began = skeletal_anim_begin_posing();
        view.characters = COG_ARENA_ALLOC_ARRAY(arena, shown_character, view.mesh_count);
        view.skins = COG_ARENA_ALLOC_ARRAY(arena, shown_skin, view.mesh_count);
        gather_characters(draw->scene, world, &view, arena);
        if (view.matrix_count) give_matrices(draw, &view);
        skeletal_anim_end_posing(began);
    }
    core_api->arena_reset_to(arena, mark);
}
