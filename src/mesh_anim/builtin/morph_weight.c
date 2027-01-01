// The weights of morph targets (architecture.md, Morph targets, Whose weight a mesh takes): those the game gives by
// their names, kept in cog_morph_weights on any entity, and what a mesh shows of them, of its character's motions,
// which morph_play.c reads, and of its own defaults.
//
// A mesh looks its targets up as it is asked, from its own entity up to its character, so nothing is told to it as
// weights, clothes or parents change.
//
// A name that no mesh below has is warned of as a view shows them, once they are all there. Which names were looked for
// is kept beside the weights, in a component of this file's own, so a name costs one look, whatever its weight does.

#include "ecs/api.h"
#include "mesh_anim/builtin/mesh_anim.h"
#include "scene/api.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <string.h>

static_assert(COG_MORPH_MAX_WEIGHTS == 64, "mesh_anim_checked_names has a bit for each");

// ---- the weights that reach an entity

// The nearest cog_morph_weights from *entity up, as far as a mesh there looks, and in *entity where to look on from.
// NULL when there is no more.
static const cog_morph_weights *find_weights(const cog_world_head *world, cog_entity *entity) {
    for (const cog_record *row; (row = cog_world_record(world, *entity));) {
        const cog_morph_weights *held = cog_record_value(row, mesh_anim_components.morph_weights);
        *entity = mesh_anim_get_skeleton(row).id ? (cog_entity){} : mesh_anim_get_parent(row);
        if (held) return held;
    }
    return nullptr;
}

// The place of held that gives target a weight, or COG_MORPH_MAX_WEIGHTS.
static uint32_t find_place(const cog_morph_weights *held, const char *target) {
    uint32_t place = 0;
    while (place < COG_MORPH_MAX_WEIGHTS &&
           (!held->weights[place].target || strcmp(held->weights[place].target, target) != 0))
        place++;
    return place;
}

uint32_t mesh_anim_read_given_weights(const cog_world_head *world, cog_entity entity,
                                      const mesh_anim_morph_mesh *morphs, bool *is_given, float *weights) {
    uint32_t given_count = 0;
    cog_entity above = entity;
    for (const cog_morph_weights *held; (held = find_weights(world, &above));) {
        for (uint32_t place = 0; place < COG_MORPH_MAX_WEIGHTS; place++) {
            if (!held->weights[place].target) continue;
            const uint32_t target = mesh_anim_find_morph_target(morphs, held->weights[place].target);
            if (target == mesh_anim_no_target || is_given[target]) continue;
            is_given[target] = true;
            weights[target] = held->weights[place].weight;
            given_count++;
        }
    }
    return given_count;
}

uint32_t mesh_anim_work_out_morph_weights(const cog_world_head *world, cog_entity entity,
                                          const mesh_anim_morph_mesh *morphs, const mesh_anim_showing *showing,
                                          uint32_t showing_count, float *weights) {
    for (uint32_t i = 0; i < morphs->target_count; i++) weights[i] = morphs->targets[i].default_weight;
    bool is_given[COG_MORPH_MAX_TARGETS] = {};
    const uint32_t given_count = mesh_anim_read_given_weights(world, entity, morphs, is_given, weights);
    if (given_count < morphs->target_count) mesh_anim_play_morphs(showing, showing_count, morphs, is_given, weights);
    uint32_t on_count = 0;
    for (uint32_t i = 0; i < morphs->target_count; i++) on_count += weights[i] != 0;
    return on_count;
}

// ---- the meshes that take theirs from an entity

static const cog_node *get_links(const cog_world_head *world, cog_entity entity) {
    return cog_record_value(cog_world_record(world, entity), scene_api->node_component());
}

// The entity after at in tree order, among top and those below it whose meshes take their weights from top or through
// it: those with no skeleton at them or between. {0} after the last; the first is top itself. The tree is settled.
static cog_entity find_next_taker(const cog_world_head *world, cog_entity top, cog_entity at) {
    const cog_node *links = get_links(world, at);
    cog_entity next = links ? links->first_child : (cog_entity){};
    for (;;) {
        if (next.index) {
            if (!mesh_anim_get_skeleton(cog_world_record(world, next)).id) return next;
            next = get_links(world, next)->next_sibling;
        } else {
            if (cog_entity_equal(at, top)) return (cog_entity){};
            links = get_links(world, at);
            next = links->next_sibling;
            at = links->parent;
        }
    }
}

// The targets of the mesh on entity, NULL for one without, or not READY, and for none.
static const mesh_anim_morph_mesh *read_mesh(const cog_world_head *world, cog_entity entity) {
    const cog_mesh *mesh = cog_record_value(cog_world_record(world, entity), scene_api->mesh_component());
    return mesh ? mesh_anim_read_morph_mesh(*mesh) : nullptr;
}

// Finds what target shows by itself on the first mesh with it that takes its weights from entity or through it. False,
// *weight as it was, where none has it.
static bool find_default_weight(const cog_world_head *world, cog_entity entity, const char *target, float *weight) {
    for (cog_entity at = entity; at.index; at = find_next_taker(world, entity, at)) {
        const mesh_anim_morph_mesh *morphs = read_mesh(world, at);
        const uint32_t found = morphs ? mesh_anim_find_morph_target(morphs, target) : mesh_anim_no_target;
        if (found == mesh_anim_no_target) continue;
        *weight = morphs->targets[found].default_weight;
        return true;
    }
    return false;
}

// ---- the calls

// The head of the world that mesh_anim_find_world gives, NULL for none, with its tree settled.
static const cog_world_head *settle_world(cog_scene scene, cog_entity entity, const char *call) {
    const cog_world_head *world = ecs_api->world_head(mesh_anim_find_world(scene, entity, call), nullptr);
    if (world) scene_api->tree_settle(scene_api->get_tree(scene, call), world);
    return world;
}

bool mesh_anim_morph_set_weight(cog_scene scene, cog_entity entity, const char *target, float weight) {
    static const char call[] = "mesh_anim_api->morph_set_weight";
    if (!target) {
        core_api->fail_at_call(call, "target is NULL");
        return false;
    }
    if (!isfinite(weight)) {
        core_api->fail_at_call(call, "the weight of \"%s\" is not a finite number", target);
        return false;
    }
    const cog_world world = mesh_anim_find_world(scene, entity, call);
    if (!world.id) return false;
    const cog_component component = mesh_anim_components.morph_weights;
    const cog_morph_weights *held = ecs_api->entity_read(world, entity, component);
    if (!held) {
        const cog_morph_weights weights = {.weights = {{core_api->string_keep(target), weight}}};
        mesh_anim_write_component(world, entity, component, &weights, sizeof weights, call);
        return true;
    }
    uint32_t place = find_place(held, target);
    const bool is_new = place == COG_MORPH_MAX_WEIGHTS;
    if (is_new)
        for (place = 0; place < COG_MORPH_MAX_WEIGHTS && held->weights[place].target;) place++;
    if (place == COG_MORPH_MAX_WEIGHTS) {
        core_api->fail_at_call(call, "entity %u has weights for %d targets already, the most there may be, and none "
                                     "for \"%s\"", entity.index, COG_MORPH_MAX_WEIGHTS, target);
        return false;
    }
    cog_morph_weight *written = &((cog_morph_weights *)ecs_api->entity_write(world, entity, component))->weights[place];
    written->weight = weight;
    if (!is_new) return true;
    written->target = core_api->string_keep(target);
    mesh_anim_checked_names *checked = ecs_api->entity_write(world, entity, mesh_anim_components.checked_names);
    if (checked) checked->places &= ~(1ull << place);
    return true;
}

bool mesh_anim_morph_clear_weight(cog_scene scene, cog_entity entity, const char *target) {
    const cog_world world = mesh_anim_find_world(scene, entity, "mesh_anim_api->morph_clear_weight");
    if (!world.id) return false;
    const cog_component component = mesh_anim_components.morph_weights;
    const cog_morph_weights *held = ecs_api->entity_read(world, entity, component);
    if (!held || (target && find_place(held, target) == COG_MORPH_MAX_WEIGHTS)) return true;
    // Each of its places, as a game that writes them itself may have given it two.
    cog_morph_weight *places = ((cog_morph_weights *)ecs_api->entity_write(world, entity, component))->weights;
    for (uint32_t i = 0; i < COG_MORPH_MAX_WEIGHTS; i++)
        if (!target || (places[i].target && strcmp(places[i].target, target) == 0)) places[i] = (cog_morph_weight){};
    return true;
}

bool mesh_anim_morph_get_weight(cog_scene scene, cog_entity entity, const char *target, float *weight) {
    static const char call[] = "mesh_anim_api->morph_get_weight";
    if (weight) *weight = 0;
    if (!target || !weight) {
        core_api->fail_at_call(call, "%s is NULL", target ? "weight" : "target");
        return false;
    }
    const cog_world_head *world = settle_world(scene, entity, call);
    if (!world) return false;
    cog_entity above = entity;
    for (const cog_morph_weights *held; (held = find_weights(world, &above));) {
        const uint32_t place = find_place(held, target);
        if (place == COG_MORPH_MAX_WEIGHTS) continue;
        *weight = held->weights[place].weight;
        return true;
    }
    const bool has_default = find_default_weight(world, entity, target, weight);
    // The motions as on a mesh of that target alone.
    const mesh_anim_named_target name = {target, 0};
    const mesh_anim_morph_mesh alone = {.target_count = 1, .names = &name};
    mesh_anim_showing showing[COG_MOTION_MAX_PLAYING];
    const uint32_t count = mesh_anim_list_showing_above(scene, world, entity, showing);
    return mesh_anim_play_morphs(showing, count, &alone, &(bool){false}, weight) || has_default;
}

uint32_t mesh_anim_morph_get_targets(cog_scene scene, cog_entity entity, const char **names, uint32_t capacity) {
    static const char call[] = "mesh_anim_api->morph_get_targets";
    if (capacity && !names) {
        core_api->fail_at_call(call, "names is NULL, and capacity is not 0");
        return 0;
    }
    const cog_world_head *world = settle_world(scene, entity, call);
    if (!world) return 0;
    uint32_t most = 0; // names there may be
    for (cog_entity at = entity; at.index; at = find_next_taker(world, entity, at)) {
        const mesh_anim_morph_mesh *morphs = read_mesh(world, at);
        if (morphs) most += morphs->target_count;
    }
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    const char **found = COG_ARENA_ALLOC_ARRAY(arena, const char *, most);
    uint32_t count = 0;
    for (cog_entity at = entity; at.index; at = find_next_taker(world, entity, at)) {
        const mesh_anim_morph_mesh *morphs = read_mesh(world, at);
        for (uint32_t i = 0; morphs && i < morphs->target_count; i++) {
            // Kept strings are one pointer where they are equal.
            uint32_t before = 0;
            while (before < count && found[before] != morphs->targets[i].name) before++;
            if (before == count) found[count++] = morphs->targets[i].name;
        }
    }
    for (uint32_t i = 0; i < count && i < capacity; i++) names[i] = found[i];
    core_api->arena_reset_to(arena, mark);
    return count;
}

// ---- names that no mesh has

typedef struct missing_target {
    uint64_t world;
    cog_entity entity;
    const char *name; // a cog_morph_weight's, so it lasts
} missing_target;

static struct {
    missing_target *items;
    uint32_t count, capacity;
} warned_targets;

// Warns that no mesh of entity's has a target of that name, once for the two, though it is let go and given again.
static void warn_of_missing_target(uint64_t world, cog_entity entity, const char *name) {
    for (uint32_t i = 0; i < warned_targets.count; i++) {
        const missing_target *warned = &warned_targets.items[i];
        if (warned->world == world && cog_entity_equal(warned->entity, entity) && strcmp(warned->name, name) == 0)
            return;
    }
    if (warned_targets.count == warned_targets.capacity) {
        warned_targets.capacity = warned_targets.capacity ? warned_targets.capacity * 2 : 4;
        warned_targets.items =
            core_api->realloc(warned_targets.items, warned_targets.capacity * sizeof *warned_targets.items);
    }
    warned_targets.items[warned_targets.count++] = (missing_target){world, entity, name};
    core_api->log(COG_LOG_WARN, "mesh_anim: entity %u has a weight for the morph target \"%s\", which no mesh at it "
                                "or below has", entity.index, name);
}

void mesh_anim_watch_morph_names(void *, void *data) {
    static mesh_anim_world_queries made;
    static const char call[] = "scene_api->update";
    const cog_world handle = scene_api->get_world(((const cog_scene_update_data *)data)->scene, call);
    if (!handle.id) return;
    const cog_term terms[] = {{mesh_anim_components.morph_weights, COG_TERM_READONLY},
                              {mesh_anim_components.checked_names, COG_TERM_WITHOUT}};
    uint32_t chunk_count;
    const cog_chunk *chunks =
        ecs_api->query_chunks(mesh_anim_get_world_query(&made, handle, terms, 2), &chunk_count);
    if (!chunk_count) return;
    const cog_command_buffer changes = ecs_api->world_get_command_buffer(handle);
    for (uint32_t i = 0; i < chunk_count; i++)
        ecs_api->command_buffer_add(changes, cog_chunk_ids(&chunks[i]), chunks[i].count,
                                    mesh_anim_components.checked_names, nullptr);
    ecs_api->command_buffer_apply(changes, call);
    ecs_api->command_buffer_discard(changes);
}

// What a view shows.
typedef struct shown_entities {
    const cog_scene_draw_data *draw;
    const cog_world_head *world;
    uint64_t world_id;
    bool *is_shown; // by an entity's index, the thread's arena's; NULL until it is asked for
} shown_entities;

static bool is_entity_shown(shown_entities *shown, cog_entity entity) {
    if (!shown->is_shown) {
        shown->is_shown = COG_ARENA_ALLOC_ARRAY(core_api->get_thread_arena(), bool, shown->world->next_index);
        memset(shown->is_shown, 0, shown->world->next_index * sizeof *shown->is_shown);
        for (uint32_t i = 0; i < shown->draw->entity_count; i++)
            shown->is_shown[shown->draw->entities[i].index] = true;
    }
    return shown->is_shown[entity.index];
}

// The places of held, entity's, that are not among checked and whose names no mesh there now has, and in *is_ready
// whether there is a mesh and every one is.
static uint64_t find_missing_names(const cog_world_head *world, cog_entity entity, const cog_morph_weights *held,
                                   uint64_t checked, bool *is_ready) {
    uint64_t missing = 0;
    for (uint32_t place = 0; place < COG_MORPH_MAX_WEIGHTS; place++)
        if (held->weights[place].target) missing |= 1ull << place;
    missing &= ~checked;
    bool has_mesh = false, is_loading = false;
    for (cog_entity at = entity; missing && at.index; at = find_next_taker(world, entity, at)) {
        const cog_record *row = cog_world_record(world, at);
        const cog_mesh *mesh = cog_record_value(row, scene_api->mesh_component());
        if (!mesh || !mesh->id) continue;
        has_mesh = true;
        // Each update gives bounds to the entities whose mesh is READY.
        if (!cog_record_value(row, scene_api->bounds_component())) is_loading = true;
        const mesh_anim_morph_mesh *morphs = mesh_anim_read_morph_mesh(*mesh);
        for (uint64_t left = morphs ? missing : 0; left; left &= left - 1) {
            const uint32_t place = (uint32_t)__builtin_ctzll(left);
            if (mesh_anim_find_morph_target(morphs, held->weights[place].target) != mesh_anim_no_target)
                missing &= ~(1ull << place);
        }
    }
    *is_ready = has_mesh && !is_loading;
    return missing;
}

// Looks for the names of held, entity's, that were not looked for, and keeps in checked those found or warned of.
static void check_names(shown_entities *shown, cog_entity entity, const cog_morph_weights *held,
                        mesh_anim_checked_names *checked) {
    bool is_ready;
    const uint64_t missing = find_missing_names(shown->world, entity, held, checked->places, &is_ready);
    checked->places = ~missing;
    if (!missing || !is_ready) return;
    cog_entity at = entity;
    while (at.index && !is_entity_shown(shown, at)) at = find_next_taker(shown->world, entity, at);
    if (!at.index) return;
    for (uint64_t left = missing; left; left &= left - 1)
        warn_of_missing_target(shown->world_id, entity, held->weights[__builtin_ctzll(left)].target);
    checked->places = UINT64_MAX;
}

void mesh_anim_check_morph_names(void *, void *data) {
    static mesh_anim_world_queries made;
    static const char call[] = "scene_api->draw";
    const cog_scene_draw_data *draw = data;
    const cog_world handle = scene_api->get_world(draw->scene, call);
    if (!handle.id || !draw->entity_count) return;
    // The names checked are written in place and nobody asks when, so they are not stamped.
    const cog_term terms[] = {{mesh_anim_components.morph_weights, COG_TERM_READONLY},
                              {mesh_anim_components.checked_names, COG_TERM_READONLY}};
    uint32_t chunk_count;
    const cog_chunk *chunks =
        ecs_api->query_chunks(mesh_anim_get_world_query(&made, handle, terms, 2), &chunk_count);
    if (!chunk_count) return;
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    shown_entities shown = {draw, ecs_api->world_head(handle, call), handle.id, nullptr};
    for (uint32_t i = 0; i < chunk_count; i++) {
        const cog_entity *entities = cog_chunk_ids(&chunks[i]);
        const cog_morph_weights *weights = cog_chunk_column(&chunks[i], 0);
        mesh_anim_checked_names *checked = cog_chunk_column(&chunks[i], 1);
        for (uint32_t row = 0; row < chunks[i].count; row++)
            if (checked[row].places != UINT64_MAX) check_names(&shown, entities[row], &weights[row], &checked[row]);
    }
    core_api->arena_reset_to(arena, mark);
}
