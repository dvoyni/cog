// Worlds and their entities (architecture.md, ECS, Worlds and entities): a world handle, and the paged index from an
// entity's index to its record.

#include "core/core.h"
#include "ecs/ecs.h"

#include <stdatomic.h>

static cog_handles worlds = {.name = "world"};

// The last generation given, in any world: each reserve takes the next, skipping 0.
static _Atomic uint32_t last_generation;

cog_world cog_world_create(void) {
    ecs_world *world = cog_alloc_zero(sizeof *world);
    world->next_index = 1;
    return (cog_world){cog_handle_make(&worlds, world)};
}

void cog_world_destroy(cog_world handle) {
    ecs_world *world = cog_handle_retire(&worlds, handle.id, "cog_world_destroy");
    if (!world) return;
    ecs_command_buffers_destroy(world);
    ecs_queries_destroy(world);
    ecs_tables_destroy(world);
    cog_free(world->writes);
    for (uint32_t i = 0; i < world->page_count; i++) cog_free(world->pages[i]);
    cog_free(world->pages);
    cog_free(world);
}

ecs_world *ecs_world_get(cog_world world, const char *call) {
    return cog_handle_get(&worlds, world.id, call, nullptr);
}

ecs_world *ecs_world_use(cog_world handle, const char *call) {
    ecs_world *world = ecs_world_get(handle, call);
    if (world) ecs_stamps_land(world);
    return world;
}

static ecs_record *record_at(ecs_world *world, uint32_t index) {
    return &world->pages[index / ECS_PAGE_RECORDS][index % ECS_PAGE_RECORDS];
}

cog_entity ecs_entity_reserve(ecs_world *world) {
    uint32_t index = world->free;
    if (index) {
        world->free = record_at(world, index)->row;
    } else {
        index = world->next_index++;
        if (index / ECS_PAGE_RECORDS == world->page_count) {
            world->pages = cog_realloc(world->pages, (world->page_count + 1) * sizeof *world->pages);
            world->pages[world->page_count++] = cog_alloc_zero(ECS_PAGE_RECORDS * sizeof(ecs_record));
        }
    }
    uint32_t generation;
    do generation = atomic_fetch_add(&last_generation, 1) + 1;
    while (generation == 0);
    *record_at(world, index) = (ecs_record){.generation = generation};
    return (cog_entity){index, generation};
}

void ecs_entity_place(ecs_world *world, cog_entity entity, ecs_table *table, ecs_chunk *chunk, uint32_t row) {
    ecs_record *record = ecs_entity_record(world, entity);
    if (record) *record = (ecs_record){entity.generation, row, table, chunk};
}

void ecs_entity_free(ecs_world *world, cog_entity entity) {
    ecs_record *record = ecs_entity_record(world, entity);
    if (!record) return;
    *record = (ecs_record){.row = world->free};
    world->free = entity.index;
}

ecs_record *ecs_entity_record(ecs_world *world, cog_entity entity) {
    if (entity.index == 0 || entity.generation == 0 || entity.index >= world->next_index) return nullptr;
    ecs_record *record = record_at(world, entity.index);
    return record->generation == entity.generation ? record : nullptr;
}

bool cog_entity_is_alive(cog_world handle, cog_entity entity) {
    ecs_world *world = ecs_world_use(handle, "cog_entity_is_alive");
    if (!world) return false;
    ecs_record *record = ecs_entity_record(world, entity);
    return record && record->table;
}
