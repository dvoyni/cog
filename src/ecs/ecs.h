// ecs's private header: what the rest of ecs, scene and ecs's tests read worlds, entities and components through
// (architecture.md, ECS). Tables, chunks and versions join it with the tickets that build them.

#ifndef COG_ECS_H
#define COG_ECS_H

#include "cog.h"

// Chunks: each a block of ECS_CHUNK_SIZE bytes, its header first, then the entity ids' column and each component's,
// every column starting ECS_COLUMN_ALIGN bytes aligned. A row must fit in one chunk beside its id, which caps a
// component's size at ECS_COMPONENT_MAX_SIZE.
constexpr uint32_t ECS_CHUNK_SIZE = 16 * 1024;
constexpr uint32_t ECS_CHUNK_HEADER_SIZE = 64;
constexpr uint32_t ECS_COLUMN_ALIGN = 64;
constexpr uint32_t ECS_COMPONENT_MAX_SIZE = ECS_CHUNK_SIZE - ECS_CHUNK_HEADER_SIZE - ECS_COLUMN_ALIGN;

// Components (architecture.md, ECS, Components): the built-ins at ids 1 to ECS_BUILTIN_COUNT, then the game's, in
// registration order. ecs_component_count gives the highest id registered; ecs_component_size an id's size, 0 for an id
// not registered.
constexpr uint32_t ECS_BUILTIN_COUNT = COG_TEXT_DATA;

uint32_t ecs_component_count(void);
uint32_t ecs_component_size(cog_component component);

// Tables and chunks, which storage defines.
typedef struct ecs_table ecs_table;
typedef struct ecs_chunk ecs_chunk;

// The paged index (architecture.md, ECS, Storage): an entity's index maps to its record, ECS_PAGE_RECORDS to a page,
// so finding it is one load and a compare. Index 0 is never given, so {0} is no entity. A record's generation is its
// entity's while the index is reserved or alive, and 0 while it is free, which no entity has. An entity is alive once
// placed in a table; reserved, it has none.
constexpr uint32_t ECS_PAGE_RECORDS = 1024;

typedef struct ecs_record {
    uint32_t generation;
    uint32_t row;       // in its chunk; while free, the next free index, or 0 for none
    ecs_table *table;   // NULL until placed
    ecs_chunk *chunk;
} ecs_record;

typedef struct ecs_world {
    ecs_record **pages;
    uint32_t page_count;
    uint32_t next_index; // the first index never given
    uint32_t free;       // the first free index, or 0 for none
} ecs_world;

// The world a handle holds: NULL for {0}, silently, and for a stale world, failing call.
ecs_world *ecs_world_get(cog_world world, const char *call);

// A new entity, reserved: a free index or a new one, under a generation no entity has had since the process started,
// so an id of another world, or a stale one, never matches a record.
cog_entity ecs_entity_reserve(ecs_world *world);

// Places a reserved or alive entity at its row, which makes it alive.
void ecs_entity_place(ecs_world *world, cog_entity entity, ecs_table *table, ecs_chunk *chunk, uint32_t row);

// Frees a reserved or alive entity's index, so its id is stale at once.
void ecs_entity_free(ecs_world *world, cog_entity entity);

// The record of a reserved or alive entity; NULL for {0}, a stale id or another world's.
ecs_record *ecs_entity_record(ecs_world *world, cog_entity entity);

#endif
