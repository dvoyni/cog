// Queries (architecture.md, ECS, Queries): kept queries, each holding the tables it matches, matched again as a drain
// makes a table, and handing out their chunks in one call, stamping them at the world's next call; queries of a CHANGED
// term handing out only the chunks stamped since their previous call; and one entity's component read or written in
// place.

#include "core/core.h"
#include "ecs/ecs.h"

#include <string.h>

static cog_handles queries = {.name = "query"};

struct ecs_query {
    ecs_world *world;
    uint64_t handle;
    cog_term *terms;
    uint32_t term_count;
    bool changed; // a term is COG_TERM_CHANGED
    // The tables matched, in the order matched; each one's offsets as cog_chunk gives them: the ids' column's, then
    // each term's, term_count + 1 of them per table, back to back; and each term's index in the table's components,
    // UINT32_MAX where it lacks it, term_count per table.
    ecs_table **tables;
    uint32_t *offsets;
    uint32_t *columns;
    uint32_t table_count, table_capacity;
    cog_chunk *chunks;      // the array cog_query_chunks hands out, reused by its next call
    uint32_t *chunk_tables; // each chunk handed out's table, its index in tables
    uint32_t chunk_count, chunk_capacity;
    uint64_t version;       // the world's at the query's last cog_query_chunks, 0 before
    bool stamping;          // the chunks handed out wait to be stamped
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
        query->columns = cog_realloc(query->columns,
                                     (size_t)query->table_capacity * query->term_count * sizeof *query->columns);
    }
    uint32_t *offsets = query->offsets + (size_t)query->table_count * (query->term_count + 1);
    uint32_t *columns = query->columns + (size_t)query->table_count * query->term_count;
    offsets[0] = ECS_CHUNK_HEADER_SIZE;
    for (uint32_t i = 0; i < query->term_count; i++) {
        uint32_t column = column_of(table, query->terms[i].component);
        uint32_t flags = query->terms[i].flags;
        bool has = column != UINT32_MAX;
        if ((flags & COG_TERM_WITHOUT) ? has : !has && !(flags & COG_TERM_OPTIONAL)) return;
        offsets[i + 1] = has ? table->offsets[column] : COG_NO_COLUMN;
        columns[i] = column;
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
            memcpy(query->columns + at * query->term_count, query->columns + last * query->term_count,
                   query->term_count * sizeof *query->columns);
            break;
        }
    }
}

cog_query cog_query_create(cog_world world_handle, const cog_term *terms, uint32_t count) {
    static const char call[] = "cog_query_create";
    ecs_world *world = ecs_world_use(world_handle, call);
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
    for (uint32_t i = 0; i < count; i++) query->changed |= (terms[i].flags & COG_TERM_CHANGED) != 0;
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
    cog_free(query->columns);
    cog_free(query->chunks);
    cog_free(query->chunk_tables);
    cog_free(query);
}

void cog_query_destroy(cog_query handle) {
    ecs_query *query = cog_handle_retire(&queries, handle.id, "cog_query_destroy");
    if (!query) return;
    ecs_world *world = query->world;
    ecs_stamps_land(world);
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

// Stamps column of chunk with version, unless a later stamp is there.
static void stamp(ecs_chunk *chunk, uint32_t column, uint64_t version) {
    if (chunk->versions[column] < version) chunk->versions[column] = version;
}

// Stamps the chunks query handed out in each term without COG_TERM_READONLY, but those the game left unchanged.
static void query_land(ecs_query *query) {
    query->stamping = false;
    for (uint32_t at = 0; at < query->chunk_count; at++) {
        if (query->chunks[at].unchanged) continue;
        const uint32_t *columns = query->columns + (size_t)query->chunk_tables[at] * query->term_count;
        for (uint32_t i = 0; i < query->term_count; i++) {
            if (columns[i] != UINT32_MAX && !(query->terms[i].flags & COG_TERM_READONLY)) {
                stamp(query->chunks[at].base, columns[i], query->version);
            }
        }
    }
}

void ecs_stamps_land(ecs_world *world) {
    if (!world->stamps_pending) return;
    world->stamps_pending = false;
    for (uint32_t i = 0; i < world->query_count; i++) {
        if (world->queries[i]->stamping) query_land(world->queries[i]);
    }
    for (uint32_t i = 0; i < world->write_count; i++) {
        stamp(world->writes[i].chunk, world->writes[i].column, world->writes[i].version);
    }
    world->write_count = 0;
}

// Whether chunk's column of one of query's CHANGED terms is newer than version; columns are its table's.
static bool changed_since(const ecs_query *query, const uint32_t *columns, const ecs_chunk *chunk, uint64_t version) {
    for (uint32_t i = 0; i < query->term_count; i++) {
        if ((query->terms[i].flags & COG_TERM_CHANGED) && columns[i] != UINT32_MAX &&
            chunk->versions[columns[i]] > version) {
            return true;
        }
    }
    return false;
}

cog_chunk *cog_query_chunks(cog_query handle, uint32_t *count) {
    if (count) *count = 0;
    ecs_query *query = cog_handle_get(&queries, handle.id, "cog_query_chunks", nullptr);
    if (!query) return nullptr;
    ecs_world *world = query->world;
    ecs_stamps_land(world);
    uint64_t previous = query->version;
    query->version = ++world->version;

    uint32_t total = 0;
    for (uint32_t i = 0; i < query->table_count; i++) total += query->tables[i]->chunk_count;
    if (total > query->chunk_capacity) {
        query->chunk_capacity = total;
        cog_free(query->chunks);
        cog_free(query->chunk_tables);
        query->chunks = cog_alloc(total * sizeof *query->chunks);
        query->chunk_tables = cog_alloc(total * sizeof *query->chunk_tables);
    }
    uint32_t given = 0;
    for (uint32_t i = 0; i < query->table_count; i++) {
        const ecs_table *table = query->tables[i];
        const uint32_t *offsets = query->offsets + (size_t)i * (query->term_count + 1);
        const uint32_t *columns = query->columns + (size_t)i * query->term_count;
        for (uint32_t at = 0; at < table->chunk_count; at++) {
            ecs_chunk *chunk = table->chunks[at];
            if (!chunk->count || (query->changed && !changed_since(query, columns, chunk, previous))) continue;
            query->chunk_tables[given] = i;
            query->chunks[given++] = (cog_chunk){chunk, chunk->count, offsets, 0};
        }
    }
    query->chunk_count = given;
    if (given) query->stamping = world->stamps_pending = true;
    if (count) *count = given;
    return query->chunks;
}

// The record of entity in world where it has component, and the component's index in its table's; NULL for a stale
// entity or one without it.
static ecs_record *record_with(ecs_world *world, cog_entity entity, cog_component component, uint32_t *column) {
    ecs_record *record = ecs_entity_record(world, entity);
    if (!record || !record->table) return nullptr;
    *column = column_of(record->table, component);
    return *column == UINT32_MAX ? nullptr : record;
}

static void *value_at(const ecs_record *record, uint32_t column, cog_component component) {
    return (char *)record->chunk + record->table->offsets[column] + record->row * ecs_component_size(component);
}

const void *cog_entity_read(cog_world world_handle, cog_entity entity, cog_component component) {
    ecs_world *world = ecs_world_use(world_handle, "cog_entity_read");
    uint32_t column;
    ecs_record *record = world ? record_with(world, entity, component, &column) : nullptr;
    return record ? value_at(record, column, component) : nullptr;
}

void *cog_entity_write(cog_world world_handle, cog_entity entity, cog_component component) {
    ecs_world *world = ecs_world_use(world_handle, "cog_entity_write");
    uint32_t column;
    ecs_record *record = world ? record_with(world, entity, component, &column) : nullptr;
    if (!record) return nullptr;
    if (world->write_count == world->write_capacity) {
        world->write_capacity = world->write_capacity ? world->write_capacity * 2 : 16;
        world->writes = cog_realloc(world->writes, world->write_capacity * sizeof *world->writes);
    }
    world->writes[world->write_count++] = (ecs_stamp){record->chunk, column, ++world->version};
    world->stamps_pending = true;
    return value_at(record, column, component);
}
