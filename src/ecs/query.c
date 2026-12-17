// Queries (architecture.md, ECS, Queries): kept queries, each holding the tables it matches, matched again as a drain
// makes a table, and handing out their chunks in one call; and one entity's component read or written in place.

#include "core/core.h"
#include "ecs/ecs.h"

#include <string.h>

static cog_handles queries = {.name = "query"};

struct ecs_query {
    ecs_world *world;
    uint64_t handle;
    cog_term *terms;
    uint32_t term_count;
    // The tables matched, in the order matched, and each one's offsets as cog_chunk gives them: the ids' column's,
    // then each term's, term_count + 1 of them per table, back to back.
    ecs_table **tables;
    uint32_t *offsets;
    uint32_t table_count, table_capacity;
    cog_chunk *chunks; // the array cog_query_chunks hands out, reused by its next call
    uint32_t chunk_capacity;
};

// The column of component in table, or UINT32_MAX where the table lacks it.
static uint32_t column_of(const ecs_table *table, cog_component component) {
    uint32_t low = 0, high = table->component_count;
    while (low < high) {
        uint32_t middle = (low + high) / 2;
        if (table->components[middle] < component) low = middle + 1;
        else high = middle;
    }
    return low < table->component_count && table->components[low] == component ? low : UINT32_MAX;
}

// Matches table against query, keeping it with its offsets where it matches. Its offsets are written into the next
// free slot, which it takes only once every term matches.
static void match(ecs_query *query, ecs_table *table) {
    if (query->table_count == query->table_capacity) {
        query->table_capacity = query->table_capacity ? query->table_capacity * 2 : 8;
        query->tables = cog_realloc(query->tables, query->table_capacity * sizeof *query->tables);
        query->offsets = cog_realloc(query->offsets,
                                     (size_t)query->table_capacity * (query->term_count + 1) * sizeof *query->offsets);
    }
    uint32_t *offsets = query->offsets + (size_t)query->table_count * (query->term_count + 1);
    offsets[0] = ECS_CHUNK_HEADER_SIZE;
    for (uint32_t i = 0; i < query->term_count; i++) {
        uint32_t column = column_of(table, query->terms[i].component);
        uint32_t flags = query->terms[i].flags;
        bool has = column != UINT32_MAX;
        if ((flags & COG_TERM_WITHOUT) ? has : !has && !(flags & COG_TERM_OPTIONAL)) return;
        offsets[i + 1] = has ? table->offsets[column] : COG_NO_COLUMN;
    }
    query->tables[query->table_count++] = table;
}

void ecs_queries_match(ecs_world *world, ecs_table *table) {
    for (uint32_t i = 0; i < world->query_count; i++) match(world->queries[i], table);
}

void ecs_queries_forget(ecs_world *world, ecs_table *table) {
    for (uint32_t i = 0; i < world->query_count; i++) {
        ecs_query *query = world->queries[i];
        size_t stride = query->term_count + 1;
        for (uint32_t at = 0; at < query->table_count; at++) {
            if (query->tables[at] != table) continue;
            uint32_t last = --query->table_count;
            query->tables[at] = query->tables[last];
            memcpy(query->offsets + at * stride, query->offsets + last * stride, stride * sizeof *query->offsets);
            break;
        }
    }
}

cog_query cog_query_create(cog_world world_handle, const cog_term *terms, uint32_t count) {
    static const char call[] = "cog_query_create";
    ecs_world *world = ecs_world_get(world_handle, call);
    if (!world) return (cog_query){};
    if (count && !terms) {
        cog_fail_at_call(call, "terms is NULL for %u terms", count);
        return (cog_query){};
    }
    for (uint32_t i = 0; i < count; i++) {
        if (terms[i].component == 0 || terms[i].component > ecs_component_count()) {
            cog_fail_at_call(call, "component %u is not registered", terms[i].component);
            return (cog_query){};
        }
    }

    ecs_query *query = cog_alloc_zero(sizeof *query);
    query->world = world;
    query->terms = cog_alloc(count * sizeof *terms);
    if (count) memcpy(query->terms, terms, count * sizeof *terms);
    query->term_count = count;
    for (uint32_t i = 0; i < world->table_count; i++) match(query, world->tables[i]);
    if (world->query_count == world->query_capacity) {
        world->query_capacity = world->query_capacity ? world->query_capacity * 2 : 8;
        world->queries = cog_realloc(world->queries, world->query_capacity * sizeof *world->queries);
    }
    world->queries[world->query_count++] = query;
    query->handle = cog_handle_make(&queries, query);
    return (cog_query){query->handle};
}

static void query_free(ecs_query *query) {
    cog_free(query->terms);
    cog_free(query->tables);
    cog_free(query->offsets);
    cog_free(query->chunks);
    cog_free(query);
}

void cog_query_destroy(cog_query handle) {
    ecs_query *query = cog_handle_retire(&queries, handle.id, "cog_query_destroy");
    if (!query) return;
    ecs_world *world = query->world;
    for (uint32_t i = 0; i < world->query_count; i++) {
        if (world->queries[i] != query) continue;
        world->queries[i] = world->queries[--world->query_count];
        break;
    }
    query_free(query);
}

void ecs_queries_destroy(ecs_world *world) {
    for (uint32_t i = 0; i < world->query_count; i++) {
        cog_handle_retire(&queries, world->queries[i]->handle, nullptr);
        query_free(world->queries[i]);
    }
    cog_free(world->queries);
}

cog_chunk *cog_query_chunks(cog_query handle, uint32_t *count) {
    if (count) *count = 0;
    ecs_query *query = cog_handle_get(&queries, handle.id, "cog_query_chunks", nullptr);
    if (!query) return nullptr;
    uint32_t total = 0;
    for (uint32_t i = 0; i < query->table_count; i++) total += query->tables[i]->chunk_count;
    if (total > query->chunk_capacity) {
        query->chunk_capacity = total;
        cog_free(query->chunks);
        query->chunks = cog_alloc(total * sizeof *query->chunks);
    }
    uint32_t given = 0;
    for (uint32_t i = 0; i < query->table_count; i++) {
        const ecs_table *table = query->tables[i];
        const uint32_t *offsets = query->offsets + (size_t)i * (query->term_count + 1);
        for (uint32_t at = 0; at < table->chunk_count; at++) {
            ecs_chunk *chunk = table->chunks[at];
            if (chunk->count) query->chunks[given++] = (cog_chunk){chunk, chunk->count, offsets, 0};
        }
    }
    if (count) *count = given;
    return query->chunks;
}

// The component's value of entity in world, or NULL for a stale entity or one without it.
static void *component_of(cog_world world_handle, cog_entity entity, cog_component component, const char *call) {
    ecs_world *world = ecs_world_get(world_handle, call);
    if (!world) return nullptr;
    ecs_record *record = ecs_entity_record(world, entity);
    if (!record || !record->table) return nullptr;
    uint32_t column = column_of(record->table, component);
    if (column == UINT32_MAX) return nullptr;
    return (char *)record->chunk + record->table->offsets[column] + record->row * ecs_component_size(component);
}

const void *cog_entity_read(cog_world world, cog_entity entity, cog_component component) {
    return component_of(world, entity, component, "cog_entity_read");
}

void *cog_entity_write(cog_world world, cog_entity entity, cog_component component) {
    return component_of(world, entity, component, "cog_entity_write");
}
