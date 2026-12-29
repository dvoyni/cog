// What terrain gives an entity that shows one (architecture.md, Terrain, A terrain): at each COG_SCENE_UPDATE_HOOK, so
// before scene works out bounds, the box of the whole terrain, by which scene culls it, and a material where the entity
// has none. Beside them stands a component of terrain's own, which keeps what was given, so that it goes with the
// cog_terrain and the game's own material stays. By it terrain knows too which of them came, moved or changed since the
// last update, and only then looks for neighbours (normals.c). What was written in play is followed here too
// (changes.c).

#include "ecs/api.h"
#include "scene/api.h"
#include "terrain/builtin/terrain.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

static const char call[] = "scene_api->update";

// Whether material, an entity's, is the one terrain gave it, by given.
static bool is_given(const terrain_given *given, cog_material material) {
    return given && given->material.id && given->material.id == material.id;
}

bool terrain_is_component_derived(void *, cog_world world, cog_entity entity, cog_component component) {
    if (component != scene_api->material_component()) return false;
    return is_given(ecs_api->entity_read(world, entity, terrain_given_component()),
                    *(const cog_material *)ecs_api->entity_read(world, entity, component));
}

// What an update changes in a world.
typedef struct giving {
    cog_world world;
    cog_command_buffer changes; // {0} until there is one
    terrain_standing *standing; // every terrain shown
    uint32_t standing_count;
    bool has_changed; // whether one of them came, moved or changed
    bool is_written;  // whether heights of one of them were
} giving;

static cog_command_buffer get_changes(giving *g) {
    if (!g->changes.id) g->changes = ecs_api->world_get_command_buffer(g->world);
    return g->changes;
}

// What an entity that shows a terrain has of what is given, NULL for each it lacks.
typedef struct held_parts {
    const cog_local_bounds *bounds;
    const cog_material *material;
    const terrain_given *given;
} held_parts;

static void give(giving *g, cog_entity entity, cog_terrain handle, terrain_resource *terrain, held_parts held) {
    const float side = (float)terrain->squares * terrain->grid_step;
    const cog_local_bounds bounds = {{{0, terrain->lowest, 0}, {side, terrain->highest, side}}};
    const cog_component components[] = {scene_api->local_bounds_component(), scene_api->material_component(),
                                        terrain_given_component()};
    const cog_material own = terrain->material.id ? terrain->material : terrain_get_default_material();
    const bool is_games_own = held.material && !is_given(held.given, *held.material);
    terrain_given given = {is_games_own ? (cog_material){} : own, terrain_get_number(terrain),
                           scene_api->entity_world_transform(g->world, entity)};
    const bool is_as_before = held.given && held.given->terrain_number == given.terrain_number &&
                              memcmp(&held.given->transform, &given.transform, sizeof given.transform) == 0;
    g->standing[g->standing_count++] = (terrain_standing){terrain, handle, given.transform, !is_as_before};
    g->has_changed |= !is_as_before;
    g->is_written |= terrain->changed_areas.count > 0;
    if (held.bounds && memcmp(held.bounds, &bounds, sizeof bounds) != 0)
        *(cog_local_bounds *)ecs_api->entity_write(g->world, entity, components[0]) = bounds;
    // Another terrain is shown, or its file, loaded again, names another.
    if (held.material && !is_games_own && held.material->id != own.id)
        *(cog_material *)ecs_api->entity_write(g->world, entity, components[1]) = own;
    if (held.given && !(is_as_before && held.given->material.id == given.material.id))
        *(terrain_given *)ecs_api->entity_write(g->world, entity, components[2]) = given;
    if (held.bounds && held.material && held.given) return;
    // One it has keeps its value.
    ecs_api->command_buffer_add_components(get_changes(g), &entity, 1, components,
                                           (const void *const[]){&bounds, &given.material, &given}, 3);
}

// Takes from each entity of chunk, whose cog_terrain is gone, what terrain gave it.
static void take_back(giving *g, const cog_chunk *chunk) {
    const cog_entity *entities = cog_chunk_ids(chunk);
    const terrain_given *given = cog_chunk_column(chunk, 0);
    const cog_component material = scene_api->material_component();
    const cog_command_buffer changes = get_changes(g);
    for (uint32_t row = 0; row < chunk->count; row++) {
        const cog_material *held = ecs_api->entity_read(g->world, entities[row], material);
        if (held && is_given(&given[row], *held)) ecs_api->command_buffer_remove(changes, &entities[row], 1, material);
    }
    ecs_api->command_buffer_remove(changes, entities, chunk->count, scene_api->local_bounds_component());
    ecs_api->command_buffer_remove(changes, entities, chunk->count, terrain_given_component());
}

void terrain_give_components(void *, void *data) {
    terrain_embed(); // for a game's shader, in a world with no terrain yet
    giving g = {.world = scene_api->get_world(((const cog_scene_update_data *)data)->scene, call)};
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    uint32_t chunk_count, row_count = 0;
    const cog_chunk *chunks = terrain_get_chunks(g.world, TERRAIN_QUERY_SHOWN, &chunk_count, call);
    for (uint32_t i = 0; i < chunk_count; i++) row_count += chunks[i].count;
    if (row_count) g.standing = COG_ARENA_ALLOC_ARRAY(arena, terrain_standing, row_count);
    for (uint32_t i = 0; i < chunk_count; i++) {
        const cog_entity *entities = cog_chunk_ids(&chunks[i]);
        const cog_terrain *terrains = cog_chunk_column(&chunks[i], TERRAIN_SHOWN);
        const cog_local_bounds *bounds = cog_chunk_column(&chunks[i], TERRAIN_LOCAL_BOUNDS);
        const cog_material *materials = cog_chunk_column(&chunks[i], TERRAIN_MATERIAL);
        const terrain_given *given = cog_chunk_column(&chunks[i], TERRAIN_GIVEN);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            terrain_resource *terrain = terrain_read(terrains[row], call);
            if (!terrain) continue;
            give(&g, entities[row], terrains[row], terrain,
                 (held_parts){bounds ? &bounds[row] : nullptr, materials ? &materials[row] : nullptr,
                              given ? &given[row] : nullptr});
        }
    }
    chunks = terrain_get_chunks(g.world, TERRAIN_QUERY_LEFT, &chunk_count, call);
    for (uint32_t i = 0; i < chunk_count; i++) take_back(&g, &chunks[i]);
    if (g.changes.id) {
        ecs_api->command_buffer_apply(g.changes, call);
        ecs_api->command_buffer_discard(g.changes);
    }
    if (g.has_changed) terrain_find_neighbours(g.standing, g.standing_count);
    if (g.is_written) terrain_follow_changes(g.standing, g.standing_count);
    core_api->arena_reset_to(arena, mark);
}
