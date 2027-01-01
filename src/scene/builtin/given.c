// What scene gives an entity to draw its sprite or its text (scene.h; architecture.md, Scene, Sprites and text): its
// cog_sprite_data or cog_text_data, its mesh, its material and its scene_atlas; and to one with a list of levels of
// detail, its mesh, its material or both.
//
// What an entity has is written in place, stamping that column alone. An entity that lacks any is given all it lacks by
// one command, so its row moves once, and with them, where it then has a mesh, what the update would next give it, that
// mesh being ready or not (scene_list_gained_components), zeroed, so that it does not move again. The entities given
// the same components are gathered into one command, so that new ones, all of a table, move a table at a time.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

static const uint32_t sizes[SCENE_GIVEN_COUNT] = {
    [SCENE_GIVEN_DATA] = sizeof(cog_sprite_data),
    [SCENE_GIVEN_MESH] = sizeof(cog_mesh),
    [SCENE_GIVEN_MATERIAL] = sizeof(cog_material),
    [SCENE_GIVEN_ATLAS] = sizeof(scene_atlas),
};
static_assert(sizeof(cog_sprite_data) == sizeof(cog_text_data));

scene_giving scene_giving_make(cog_world world, cog_component data_component) {
    scene_giving giving = {.world = world,
                           .components = {[SCENE_GIVEN_DATA] = data_component,
                                          [SCENE_GIVEN_MESH] = scene_components.mesh,
                                          [SCENE_GIVEN_MATERIAL] = scene_components.material,
                                          [SCENE_GIVEN_ATLAS] = scene_components.atlas}};
    scene_list_gained_components(giving.components + SCENE_GIVEN_COUNT);
    return giving;
}

void scene_giving_free(scene_giving *giving) {
    core_api->free(giving->entities);
    for (uint32_t part = 0; part < SCENE_GIVEN_COUNT; part++) core_api->free(giving->values[part]);
}

// The components the entities of table lack, a bit each. One without cog_transform is given no place.
static uint32_t find_lacked(const scene_giving *giving, const cog_table *table) {
    uint32_t lacked = 0;
    bool placed = cog_table_find(table, scene_components.transform) != UINT32_MAX;
    uint32_t count = placed ? SCENE_GIVING_COUNT : SCENE_GIVEN_COUNT;
    for (uint32_t part = 0; part < count; part++)
        if (cog_table_find(table, giving->components[part]) == UINT32_MAX) lacked |= 1u << part;
    return lacked;
}

// Records the entities gathered into buffer, as one command.
static void record_gathered(scene_giving *giving, cog_command_buffer buffer) {
    if (!giving->count) return;
    cog_component added[SCENE_GIVING_COUNT];
    const void *values[SCENE_GIVING_COUNT];
    uint32_t added_count = 0;
    for (uint32_t part = 0; part < SCENE_GIVING_COUNT; part++) {
        if (!(giving->lacked & 1u << part)) continue;
        added[added_count] = giving->components[part];
        values[added_count++] = part < SCENE_GIVEN_COUNT ? giving->values[part] : nullptr;
    }
    ecs_api->command_buffer_add_components(buffer, giving->entities, giving->count, added, values, added_count);
    giving->count = 0;
    giving->recorded = true;
}

static void grow(scene_giving *giving) {
    giving->capacity = giving->capacity ? giving->capacity * 2 : 64;
    giving->entities = core_api->realloc(giving->entities, giving->capacity * sizeof *giving->entities);
    for (uint32_t part = 0; part < SCENE_GIVEN_COUNT; part++)
        if (giving->components[part])
            giving->values[part] = core_api->realloc(giving->values[part], (size_t)giving->capacity * sizes[part]);
}

void scene_give(scene_giving *giving, cog_command_buffer buffer, const cog_world_head *world, cog_entity entity,
                const void *const values[SCENE_GIVEN_COUNT], uint32_t changes, bool is_mesh_ready) {
    const cog_table *table = cog_world_record(world, entity)->table;
    if (table != giving->table) {
        giving->table = table;
        giving->table_lacked = find_lacked(giving, table);
    }
    uint32_t given = changes;
    if (changes & SCENE_MESH_CHANGES || !(giving->table_lacked & SCENE_MESH_CHANGES))
        given |= is_mesh_ready ? SCENE_GAINS : SCENE_GAINS & ~SCENE_BOUNDS_GAIN;
    uint32_t lacked = giving->table_lacked & given;
    for (uint32_t part = 0; part < SCENE_GIVEN_COUNT; part++)
        if (changes & ~lacked & 1u << part)
            memcpy(ecs_api->entity_write(giving->world, entity, giving->components[part]), values[part], sizes[part]);
    if (!(changes & lacked)) return;
    if (lacked != giving->lacked) {
        record_gathered(giving, buffer);
        giving->lacked = lacked;
    }
    if (giving->count == giving->capacity) grow(giving);
    for (uint32_t part = 0; part < SCENE_GIVEN_COUNT; part++)
        if (lacked & 1u << part)
            memcpy((uint8_t *)giving->values[part] + (size_t)giving->count * sizes[part], values[part], sizes[part]);
    giving->entities[giving->count++] = entity;
}

bool scene_giving_finish(scene_giving *giving, cog_command_buffer buffer) {
    record_gathered(giving, buffer);
    bool recorded = giving->recorded;
    giving->recorded = false;
    giving->table = nullptr;
    return recorded;
}
