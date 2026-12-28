// Worlds and their entities (architecture.md, ECS, Worlds and entities): a world handle, and the paged index from an
// entity's index to its record.

#include "ecs/builtin/ecs.h"
#include "core/api.h"

#include <stdatomic.h>
#include <string.h>

static cog_handles worlds = {.name = "world"};

// Every world there is, in the order made.
static struct {
    cog_world *worlds;
    uint32_t count, capacity;
} created;

static cog_kept_metric entities_alive = {"cog.ecs.entities", COG_METRIC_COUNT, true}; // command.c's too

// The last generation given, in any world: each reserve takes the next, skipping 0.
static _Atomic uint32_t last_generation;

ecs_world *ecs_world_make(void) {
    ecs_world *world = core_api->alloc_zero(sizeof *world);
    world->head.next_index = 1;
    return world;
}

cog_world ecs_world_create(void) {
    if (created.count == created.capacity) {
        created.capacity = created.capacity ? created.capacity * 2 : 4;
        created.worlds = core_api->realloc(created.worlds, created.capacity * sizeof *created.worlds);
    }
    cog_world world = {core_api->handle_make(&worlds, ecs_world_make())};
    created.worlds[created.count++] = world;
    return world;
}

// Takes world's entities, about to go with it, off those alive.
static void count_destroyed_entities(const ecs_world *world) {
    if (!is_metric_on(&entities_alive)) return;
    double count = 0;
    for (uint32_t i = 0; i < world->table_count; i++) {
        const ecs_table *table = world->tables[i];
        for (uint32_t chunk = 0; chunk < table->chunk_count; chunk++) count += table->chunks[chunk]->count;
    }
    metric_count(&entities_alive, -count);
}

void ecs_world_free(ecs_world *world) {
    ecs_command_buffers_destroy(world);
    ecs_queries_destroy(world);
    ecs_tables_destroy(world);
    core_api->free(world->writes);
    for (uint32_t i = 0; i < world->page_count; i++) core_api->free(world->head.pages[i]);
    core_api->free(world->head.pages);
    for (uint32_t i = 0; i < world->retired_count; i++) core_api->free(world->retired_pages[i]);
    core_api->free(world->retired_pages);
    core_api->free(world);
}

void ecs_world_destroy(cog_world handle) {
    ecs_world *world = core_api->handle_retire(&worlds, handle.id, "ecs_api->world_destroy");
    if (!world) return;
    uint32_t i = 0;
    while (created.worlds[i].id != handle.id) i++;
    memmove(&created.worlds[i], &created.worlds[i + 1], (--created.count - i) * sizeof *created.worlds);
    count_destroyed_entities(world);
    ecs_world_free(world);
}

const cog_world *ecs_get_worlds(uint32_t *count) {
    if (count) *count = created.count;
    return created.worlds;
}

ecs_world *ecs_world_get(cog_world world, const char *call) {
    return cog_handle_get(&worlds, world.id, call, nullptr);
}

ecs_world *ecs_world_use(cog_world handle, const char *call) {
    ecs_world *world = ecs_world_get(handle, call);
    if (world) ecs_stamps_land(world);
    return world;
}

const cog_world_head *ecs_world_head(cog_world handle, const char *call) {
    ecs_world *world = ecs_world_use(handle, call);
    return world ? &world->head : nullptr;
}

uint64_t ecs_world_take_version(cog_world handle) {
    ecs_world *world = ecs_world_get(handle, "ecs_api->world_take_version");
    return world ? ++world->head.version : 0;
}

void ecs_world_set_time(cog_world handle, double seconds) {
    ecs_world *world = ecs_world_get(handle, "ecs_api->world_set_time");
    if (world) world->time = seconds;
}

double ecs_world_get_time(cog_world handle) {
    const ecs_world *world = ecs_world_get(handle, "ecs_api->world_get_time");
    return world ? world->time : 0;
}

static ecs_record *record_at(ecs_record **pages, uint32_t index) {
    return &pages[index / ECS_PAGE_RECORDS][index % ECS_PAGE_RECORDS];
}

// Adds a page for the indices from next_index on, publishing a grown directory where the current one is full.
static void page_add(ecs_world *world) {
    if (world->page_count == world->page_capacity) {
        uint32_t capacity = world->page_capacity ? world->page_capacity * 2 : 1;
        ecs_record **grown = core_api->alloc(capacity * sizeof *grown);
        if (world->page_count) memcpy(grown, world->head.pages, world->page_count * sizeof *grown);
        if (world->head.pages) {
            world->retired_pages =
                core_api->realloc(world->retired_pages, (world->retired_count + 1) * sizeof *world->retired_pages);
            world->retired_pages[world->retired_count++] = world->head.pages;
        }
        world->page_capacity = capacity;
        __atomic_store_n(&world->head.pages, grown, __ATOMIC_RELEASE);
    }
    world->head.pages[world->page_count++] = core_api->alloc_zero(ECS_PAGE_RECORDS * sizeof(ecs_record));
}

cog_entity ecs_entity_reserve(ecs_world *world) {
    uint32_t index = world->free;
    if (index) {
        world->free = record_at(world->head.pages, index)->row;
    } else {
        index = world->head.next_index;
        if (index / ECS_PAGE_RECORDS == world->page_count) page_add(world);
    }
    uint32_t generation;
    do generation = atomic_fetch_add(&last_generation, 1) + 1;
    while (generation == 0);
    *record_at(world->head.pages, index) = (ecs_record){.generation = generation};
    if (index == world->head.next_index) __atomic_store_n(&world->head.next_index, index + 1, __ATOMIC_RELEASE);
    return (cog_entity){index, generation};
}

void ecs_entity_place(ecs_world *world, cog_entity entity, ecs_table *table, ecs_chunk *chunk, uint32_t row) {
    ecs_record *record = ecs_entity_record(world, entity);
    if (record) *record = (ecs_record){entity.generation, row, &table->layout, chunk};
}

void ecs_entity_free(ecs_world *world, cog_entity entity) {
    ecs_record *record = ecs_entity_record(world, entity);
    if (!record) return;
    *record = (ecs_record){.row = world->free};
    world->free = entity.index;
}

ecs_record *ecs_entity_record(ecs_world *world, cog_entity entity) {
    if (entity.index == 0 || entity.generation == 0) return nullptr;
    if (entity.index >= __atomic_load_n(&world->head.next_index, __ATOMIC_ACQUIRE)) return nullptr;
    ecs_record *record = record_at(__atomic_load_n(&world->head.pages, __ATOMIC_ACQUIRE), entity.index);
    return record->generation == entity.generation ? record : nullptr;
}

bool ecs_entity_is_alive(cog_world handle, cog_entity entity) {
    ecs_world *world = ecs_world_use(handle, "ecs_api->entity_is_alive");
    if (!world) return false;
    ecs_record *record = ecs_entity_record(world, entity);
    return record && record->table;
}
