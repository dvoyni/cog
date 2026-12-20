// Queries (architecture.md, ECS, Queries): kept queries, each holding the tables it matches, matched again as a drain
// makes a table, and handing out their chunks in one call, stamping them at the world's next call; queries of a CHANGED
// term handing out only the chunks stamped since their previous call; queries of a REMOVED term buffering the rows
// that lose its component and handing those out instead; and one entity's component read or written in place.

#include "ecs/ecs.h"
#include "core/api.h"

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
    cog_chunk *chunks;      // the array ecs_api->query_chunks hands out, reused by its next call
    uint32_t *chunk_tables; // each chunk handed out's table, its index in tables
    uint32_t chunk_count, chunk_capacity;
    uint64_t version;       // the world's at the query's last ecs_api->query_chunks, 0 before
    bool stamping;          // the chunks handed out wait to be stamped
    ecs_removals *removals; // for a query of a REMOVED term, NULL otherwise
};

// ---- removal buffers

// The group of query's buffer holding rows with these columns of its terms, made on first use.
static uint32_t group_of(ecs_query *query, const uint32_t *columns) {
    ecs_removals *removals = query->removals;
    size_t stride = query->term_count + 1;
    cog_arena *arena = core_api->get_thread_arena();
    size_t mark = core_api->arena_mark(arena);
    uint32_t *offsets = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, stride);
    offsets[0] = ECS_CHUNK_HEADER_SIZE;
    for (uint32_t i = 0; i < query->term_count; i++) {
        bool kept = columns[i] != UINT32_MAX && !(query->terms[i].flags & COG_TERM_WITHOUT);
        offsets[i + 1] = kept ? removals->term_offsets[i] : COG_NO_COLUMN;
    }
    uint32_t group = 0;
    while (group < removals->group_count &&
           memcmp(removals->groups[group].offsets, offsets, stride * sizeof *offsets) != 0) {
        group++;
    }
    if (group == removals->group_count) {
        removals->groups = core_api->realloc(removals->groups, (group + 1) * sizeof *removals->groups);
        removals->groups[group] = (ecs_removal_group){.offsets = core_api->alloc(stride * sizeof *offsets)};
        memcpy(removals->groups[group].offsets, offsets, stride * sizeof *offsets);
        removals->group_count++;
    }
    core_api->arena_reset_to(arena, mark);
    return group;
}

// Makes removal query watch table, which it just matched with these columns.
static void watch(ecs_query *query, ecs_table *table, const uint32_t *columns) {
    if (table->watcher_count == table->watcher_capacity) {
        table->watcher_capacity = table->watcher_capacity ? table->watcher_capacity * 2 : 4;
        table->watchers = core_api->realloc(table->watchers, table->watcher_capacity * sizeof *table->watchers);
    }
    table->watchers[table->watcher_count++] = (ecs_watcher){query, group_of(query, columns)};
}

static void unwatch(ecs_query *query, ecs_table *table) {
    for (uint32_t i = 0; i < table->watcher_count; i++) {
        if (table->watchers[i].query != query) continue;
        table->watchers[i] = table->watchers[--table->watcher_count];
        return;
    }
}

// A buffer for a query of these terms, of which one is REMOVED; NULL where the terms kept do not fit one row.
static ecs_removals *removals_make(const cog_term *terms, uint32_t count) {
    cog_arena *arena = core_api->get_thread_arena();
    size_t mark = core_api->arena_mark(arena);
    cog_component *kept = COG_ARENA_ALLOC_ARRAY(arena, cog_component, count);
    uint32_t *kept_offsets = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, count);
    uint32_t kept_count = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (!(terms[i].flags & COG_TERM_WITHOUT)) kept[kept_count++] = terms[i].component;
    }
    uint32_t capacity = ecs_chunk_layout(kept, kept_count, kept_offsets);
    ecs_removals *removals = nullptr;
    if (capacity) {
        removals = core_api->alloc_zero(sizeof *removals);
        removals->capacity = capacity;
        removals->term_offsets = core_api->alloc(count * sizeof *removals->term_offsets);
        for (uint32_t i = 0, at = 0; i < count; i++) {
            removals->term_offsets[i] = terms[i].flags & COG_TERM_WITHOUT ? COG_NO_COLUMN : kept_offsets[at++];
        }
    }
    core_api->arena_reset_to(arena, mark);
    return removals;
}

static void removals_free(ecs_removals *removals) {
    if (!removals) return;
    for (uint32_t group = 0; group < removals->group_count; group++) {
        for (uint32_t at = 0; at < removals->groups[group].chunk_count; at++) {
            ecs_chunk_free(removals->groups[group].chunks[at]);
        }
        core_api->free(removals->groups[group].chunks);
        core_api->free(removals->groups[group].offsets);
    }
    core_api->free(removals->groups);
    core_api->free(removals->term_offsets);
    core_api->free(removals);
}

void ecs_removals_empty(ecs_removals *removals) {
    removals->handed_out = false;
    for (uint32_t group = 0; group < removals->group_count; group++) {
        ecs_removal_group *emptied = &removals->groups[group];
        for (uint32_t at = 0; at < emptied->used; at++) emptied->chunks[at]->count = 0;
        emptied->used = 0;
    }
}

// The chunk of group with room for a row: its last used, else the next block, kept or new.
static ecs_chunk *group_room(ecs_removal_group *group, uint32_t capacity) {
    if (group->used && group->chunks[group->used - 1]->count < capacity) return group->chunks[group->used - 1];
    if (group->used == group->chunk_count) {
        group->chunks = core_api->realloc(group->chunks, (group->chunk_count + 1) * sizeof *group->chunks);
        group->chunks[group->chunk_count++] = ecs_chunk_alloc();
    }
    return group->chunks[group->used++];
}

// Whether a row moving to target, NULL for none, loses one of query's REMOVED terms' components.
static bool loses_removed(const ecs_query *query, const ecs_table *target) {
    if (!target) return true;
    for (uint32_t i = 0; i < query->term_count; i++) {
        if ((query->terms[i].flags & COG_TERM_REMOVED) &&
            ecs_column_of(target, query->terms[i].component) == UINT32_MAX) {
            return true;
        }
    }
    return false;
}

void ecs_removals_buffer(ecs_table *table, ecs_chunk *chunk, uint32_t row, const ecs_table *target) {
    for (uint32_t i = 0; i < table->watcher_count; i++) {
        ecs_query *query = table->watchers[i].query;
        if (!loses_removed(query, target)) continue;
        ecs_removals *removals = query->removals;
        if (removals->handed_out) ecs_removals_empty(removals);
        ecs_removal_group *group = &removals->groups[table->watchers[i].group];
        ecs_chunk *buffered = group_room(group, removals->capacity);
        uint32_t to = buffered->count++;
        ecs_chunk_ids(buffered)[to] = ecs_chunk_ids(chunk)[row];
        for (uint32_t term = 0; term < query->term_count; term++) {
            uint32_t offset = group->offsets[term + 1];
            uint32_t size = ecs_component_size(query->terms[term].component);
            if (offset == COG_NO_COLUMN || !size) continue;
            uint32_t column = ecs_column_of(table, query->terms[term].component);
            memcpy((char *)buffered + offset + to * size, (char *)chunk + table->offsets[column] + row * size, size);
        }
    }
}

// Hands out every row query's buffer holds, as ecs_api->query_chunks does, and marks them to be emptied.
static cog_chunk *removals_hand_out(ecs_query *query, uint32_t *count) {
    ecs_removals *removals = query->removals;
    if (removals->handed_out) ecs_removals_empty(removals);
    uint32_t total = 0;
    for (uint32_t group = 0; group < removals->group_count; group++) total += removals->groups[group].used;
    if (total > query->chunk_capacity) {
        query->chunk_capacity = total;
        core_api->free(query->chunks);
        query->chunks = core_api->alloc(total * sizeof *query->chunks);
    }
    uint32_t given = 0;
    for (uint32_t group = 0; group < removals->group_count; group++) {
        const ecs_removal_group *handed = &removals->groups[group];
        for (uint32_t at = 0; at < handed->used; at++) {
            query->chunks[given++] = (cog_chunk){handed->chunks[at], handed->chunks[at]->count, handed->offsets, 0};
        }
    }
    removals->handed_out = given > 0;
    if (count) *count = given;
    return query->chunks;
}

ecs_removals *ecs_query_removals(cog_query handle) {
    ecs_query *query = cog_handle_get(&queries, handle.id, "ecs_query_removals", nullptr);
    return query ? query->removals : nullptr;
}

// ---- matching

// Matches table against query, keeping it with its offsets where it matches. Its offsets are written into the next
// free slot, which it takes only once every term matches.
static void match(ecs_query *query, ecs_table *table) {
    if (query->table_count == query->table_capacity) {
        query->table_capacity = query->table_capacity ? query->table_capacity * 2 : 8;
        query->tables = core_api->realloc(query->tables, query->table_capacity * sizeof *query->tables);
        query->offsets = core_api->realloc(query->offsets,
                                     (size_t)query->table_capacity * (query->term_count + 1) * sizeof *query->offsets);
        query->columns = core_api->realloc(query->columns,
                                     (size_t)query->table_capacity * query->term_count * sizeof *query->columns);
    }
    uint32_t *offsets = query->offsets + (size_t)query->table_count * (query->term_count + 1);
    uint32_t *columns = query->columns + (size_t)query->table_count * query->term_count;
    offsets[0] = ECS_CHUNK_HEADER_SIZE;
    for (uint32_t i = 0; i < query->term_count; i++) {
        uint32_t column = ecs_column_of(table, query->terms[i].component);
        uint32_t flags = query->terms[i].flags;
        bool has = column != UINT32_MAX;
        if ((flags & COG_TERM_WITHOUT) ? has : !has && !(flags & COG_TERM_OPTIONAL)) return;
        offsets[i + 1] = has ? table->offsets[column] : COG_NO_COLUMN;
        columns[i] = column;
    }
    query->tables[query->table_count++] = table;
    if (query->removals) watch(query, table, columns);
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

cog_query ecs_query_create(cog_world world_handle, const cog_term *terms, uint32_t count) {
    static const char call[] = "ecs_api->query_create";
    ecs_world *world = ecs_world_use(world_handle, call);
    if (!world) return (cog_query){};
    if (count && !terms) {
        core_api->fail_at_call(call, "terms is NULL for %u terms", count);
        return (cog_query){};
    }
    for (uint32_t i = 0; i < count; i++) {
        if (terms[i].component == 0 || terms[i].component > ecs_component_count()) {
            core_api->fail_at_call(call, "component %u is not registered", terms[i].component);
            return (cog_query){};
        }
    }

    bool removal = false;
    for (uint32_t i = 0; i < count; i++) removal |= (terms[i].flags & COG_TERM_REMOVED) != 0;
    ecs_removals *removals = removal ? removals_make(terms, count) : nullptr;
    if (removal && !removals) {
        core_api->fail_at_call(call, "the %u terms' row is more than a chunk holds beside its id", count);
        return (cog_query){};
    }

    ecs_query *query = core_api->alloc_zero(sizeof *query);
    query->world = world;
    query->removals = removals;
    query->terms = core_api->alloc(count * sizeof *terms);
    if (count) memcpy(query->terms, terms, count * sizeof *terms);
    query->term_count = count;
    for (uint32_t i = 0; i < count; i++) query->changed |= (terms[i].flags & COG_TERM_CHANGED) != 0;
    for (uint32_t i = 0; i < world->table_count; i++) match(query, world->tables[i]);
    if (world->query_count == world->query_capacity) {
        world->query_capacity = world->query_capacity ? world->query_capacity * 2 : 8;
        world->queries = core_api->realloc(world->queries, world->query_capacity * sizeof *world->queries);
    }
    world->queries[world->query_count++] = query;
    query->handle = core_api->handle_make(&queries, query);
    return (cog_query){query->handle};
}

static void query_free(ecs_query *query) {
    core_api->free(query->terms);
    core_api->free(query->tables);
    core_api->free(query->offsets);
    core_api->free(query->columns);
    core_api->free(query->chunks);
    core_api->free(query->chunk_tables);
    removals_free(query->removals);
    core_api->free(query);
}

void ecs_query_destroy(cog_query handle) {
    ecs_query *query = core_api->handle_retire(&queries, handle.id, "ecs_api->query_destroy");
    if (!query) return;
    ecs_world *world = query->world;
    ecs_stamps_land(world);
    for (uint32_t i = 0; i < world->query_count; i++) {
        if (world->queries[i] != query) continue;
        world->queries[i] = world->queries[--world->query_count];
        break;
    }
    if (query->removals) {
        for (uint32_t i = 0; i < query->table_count; i++) unwatch(query, query->tables[i]);
    }
    query_free(query);
}

void ecs_queries_destroy(ecs_world *world) {
    for (uint32_t i = 0; i < world->query_count; i++) {
        core_api->handle_retire(&queries, world->queries[i]->handle, nullptr);
        query_free(world->queries[i]);
    }
    core_api->free(world->queries);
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

cog_chunk *ecs_query_chunks(cog_query handle, uint32_t *count) {
    if (count) *count = 0;
    ecs_query *query = cog_handle_get(&queries, handle.id, "ecs_api->query_chunks", nullptr);
    if (!query) return nullptr;
    ecs_world *world = query->world;
    ecs_stamps_land(world);
    uint64_t previous = query->version;
    query->version = ++world->version;
    if (query->removals) return removals_hand_out(query, count);

    uint32_t total = 0;
    for (uint32_t i = 0; i < query->table_count; i++) total += query->tables[i]->chunk_count;
    if (total > query->chunk_capacity) {
        query->chunk_capacity = total;
        core_api->free(query->chunks);
        core_api->free(query->chunk_tables);
        query->chunks = core_api->alloc(total * sizeof *query->chunks);
        query->chunk_tables = core_api->alloc(total * sizeof *query->chunk_tables);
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
    *column = ecs_column_of(record->table, component);
    return *column == UINT32_MAX ? nullptr : record;
}

static void *value_at(const ecs_record *record, uint32_t column, cog_component component) {
    return (char *)record->chunk + record->table->offsets[column] + record->row * ecs_component_size(component);
}

const void *ecs_record_read(const ecs_record *record, cog_component component) {
    uint32_t column = record && record->table ? ecs_column_of(record->table, component) : UINT32_MAX;
    return column == UINT32_MAX ? nullptr : value_at(record, column, component);
}

const void *ecs_entity_read_in(ecs_world *world, cog_entity entity, cog_component component) {
    return ecs_record_read(ecs_entity_record(world, entity), component);
}

const void *ecs_entity_read(cog_world world_handle, cog_entity entity, cog_component component) {
    ecs_world *world = ecs_world_use(world_handle, "ecs_api->entity_read");
    return world ? ecs_entity_read_in(world, entity, component) : nullptr;
}

void *ecs_entity_write(cog_world world_handle, cog_entity entity, cog_component component) {
    ecs_world *world = ecs_world_use(world_handle, "ecs_api->entity_write");
    uint32_t column;
    ecs_record *record = world ? record_with(world, entity, component, &column) : nullptr;
    if (!record) return nullptr;
    if (world->write_count == world->write_capacity) {
        world->write_capacity = world->write_capacity ? world->write_capacity * 2 : 16;
        world->writes = core_api->realloc(world->writes, world->write_capacity * sizeof *world->writes);
    }
    world->writes[world->write_count++] = (ecs_stamp){record->chunk, column, ++world->version};
    world->stamps_pending = true;
    return value_at(record, column, component);
}
