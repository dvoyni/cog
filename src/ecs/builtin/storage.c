// Tables and chunks (architecture.md, ECS, Storage): a world's archetype tables, found by their sorted components
// through a hash, the 16 KiB chunks their rows fill, and the world's pool of emptied chunks, which shrinking frees.

#include "ecs/builtin/ecs.h"
#include "core/api.h"

#include <string.h>

static uint32_t column_size(uint32_t rows, uint32_t size) {
    uint32_t bytes = rows * size;
    return (bytes + ECS_COLUMN_ALIGN - 1) / ECS_COLUMN_ALIGN * ECS_COLUMN_ALIGN;
}

// The bytes a chunk of rows of these components uses: its header, the ids' column and each component's, each padded
// to ECS_COLUMN_ALIGN. offsets, when given, gets each component's column's, 0 for a tag.
static uint32_t layout(const cog_component *components, uint32_t count, uint32_t rows, uint32_t *offsets) {
    uint32_t used = ECS_CHUNK_HEADER_SIZE + column_size(rows, sizeof(cog_entity));
    for (uint32_t i = 0; i < count; i++) {
        uint32_t size = ecs_component_size(components[i]);
        if (offsets) offsets[i] = size ? used : 0;
        used += column_size(rows, size);
    }
    return used;
}

bool ecs_row_fits(const cog_component *components, uint32_t count) {
    return layout(components, count, 1, nullptr) <= ECS_CHUNK_SIZE;
}

uint32_t ecs_chunk_layout(const cog_component *components, uint32_t count, uint32_t *offsets) {
    if (!ecs_row_fits(components, count)) return 0;
    // A row's bytes without padding give the most rows; each column's padding then takes a few away.
    uint32_t row = sizeof(cog_entity);
    for (uint32_t i = 0; i < count; i++) row += ecs_component_size(components[i]);
    uint32_t rows = (ECS_CHUNK_SIZE - ECS_CHUNK_HEADER_SIZE) / row;
    while (layout(components, count, rows, nullptr) > ECS_CHUNK_SIZE) rows--;
    layout(components, count, rows, offsets);
    return rows;
}

ecs_chunk *ecs_chunk_alloc(void) {
    void *allocation = core_api->alloc(ECS_CHUNK_SIZE + ECS_COLUMN_ALIGN - 1);
    ecs_chunk *chunk = (ecs_chunk *)(((uintptr_t)allocation + ECS_COLUMN_ALIGN - 1) & ~(uintptr_t)(ECS_COLUMN_ALIGN - 1));
    *chunk = (ecs_chunk){allocation, 0};
    return chunk;
}

void ecs_chunk_free(ecs_chunk *chunk) {
    core_api->free(chunk->versions);
    core_api->free(chunk->allocation);
}

// FNV-1a, an id at a time.
static uint64_t hash_of(const cog_component *components, uint32_t count) {
    uint64_t hash = 0xcbf29ce484222325;
    for (uint32_t i = 0; i < count; i++) hash = (hash ^ components[i]) * 0x100000001b3;
    return hash;
}

static void link(ecs_world *world, ecs_table *table) {
    ecs_table **bucket = &world->buckets[table->hash & (world->bucket_count - 1)];
    table->next_in_bucket = *bucket;
    *bucket = table;
}

static ecs_table *table_make(ecs_world *world, const cog_component *components, uint32_t count, uint64_t hash) {
    ecs_table *table = core_api->alloc_zero(sizeof *table);
    cog_table *layout = &table->layout;
    layout->components = core_api->alloc(count * sizeof *layout->components);
    memcpy(layout->components, components, count * sizeof *components);
    layout->offsets = core_api->alloc(count * sizeof *layout->offsets);
    layout->sizes = core_api->alloc(count * sizeof *layout->sizes);
    for (uint32_t i = 0; i < count; i++) {
        layout->sizes[i] = ecs_component_size(components[i]);
        table->has_own_strings |= ecs_component_has_own_strings(components[i]);
    }
    layout->component_count = count;
    layout->columns = core_api->alloc_zero(((count ? components[count - 1] : 0) + 1) * sizeof *layout->columns);
    for (uint32_t i = 0; i < count; i++) layout->columns[components[i]] = (uint16_t)(i + 1);
    layout->capacity = ecs_chunk_layout(components, count, layout->offsets);
    for (uint32_t i = 0; i < count; i++) {
        uint32_t spawn_time_count;
        ecs_component_get_items(components[i], ECS_LISTED_SPAWN_TIMES, &spawn_time_count);
        if (spawn_time_count) table->has_spawn_times = true;
    }
    table->hash = hash;

    if (world->table_count == world->table_capacity) {
        world->table_capacity = world->table_capacity ? world->table_capacity * 2 : 16;
        world->tables = core_api->realloc(world->tables, world->table_capacity * sizeof *world->tables);
    }
    world->tables[world->table_count++] = table;
    // At most one table per bucket on average.
    if (world->table_count > world->bucket_count) {
        core_api->free(world->buckets);
        world->bucket_count = world->bucket_count ? world->bucket_count * 2 : 16;
        world->buckets = core_api->alloc_zero(world->bucket_count * sizeof *world->buckets);
        for (uint32_t i = 0; i < world->table_count; i++) link(world, world->tables[i]);
    } else {
        link(world, table);
    }
    ecs_queries_match(world, table);
    return table;
}

ecs_table *ecs_table_get(ecs_world *world, const cog_component *components, uint32_t count) {
    uint64_t hash = hash_of(components, count);
    if (world->bucket_count) {
        for (ecs_table *table = world->buckets[hash & (world->bucket_count - 1)]; table; table = table->next_in_bucket) {
            if (table->hash == hash && table->layout.component_count == count &&
                memcmp(table->layout.components, components, count * sizeof *components) == 0) {
                return table;
            }
        }
    }
    return table_make(world, components, count, hash);
}

void ecs_chunk_stamp(ecs_world *world, ecs_table *table, ecs_chunk *chunk) {
    for (uint32_t i = 0; i < table->layout.component_count; i++) chunk->versions[i] = world->head.version;
}

// A chunk for table's next rows: a pooled one, else a new block.
static ecs_chunk *chunk_make(ecs_world *world, ecs_table *table) {
    ecs_chunk *chunk = world->pooled_count ? world->pooled[--world->pooled_count] : ecs_chunk_alloc();
    if (chunk->version_capacity < table->layout.component_count) {
        chunk->version_capacity = table->layout.component_count;
        chunk->versions = core_api->realloc(chunk->versions, chunk->version_capacity * sizeof *chunk->versions);
    }
    if (table->chunk_count == table->chunk_capacity) {
        table->chunk_capacity = table->chunk_capacity ? table->chunk_capacity * 2 : 4;
        table->chunks = core_api->realloc(table->chunks, table->chunk_capacity * sizeof *table->chunks);
    }
    table->chunks[table->chunk_count++] = chunk;
    return chunk;
}

ecs_chunk *ecs_chunk_with_room(ecs_world *world, ecs_table *table) {
    ecs_chunk *chunk = table->chunk_count ? table->chunks[table->chunk_count - 1] : nullptr;
    if (!chunk || chunk->count == table->layout.capacity) chunk = chunk_make(world, table);
    ecs_chunk_stamp(world, table, chunk);
    return chunk;
}

void ecs_rows_fill_spawn_times(const ecs_world *world, const ecs_table *table, ecs_chunk *chunk, uint32_t row,
                               uint32_t count, const ecs_table *source, bool has_ages) {
    float time = (float)world->time;
    for (uint32_t i = 0; i < table->layout.component_count; i++) {
        cog_component component = table->layout.components[i];
        uint32_t spawn_time_count, size = table->layout.sizes[i];
        const ecs_field_item *spawn_times =
            ecs_component_get_items(component, ECS_LISTED_SPAWN_TIMES, &spawn_time_count);
        if (!spawn_time_count || (source && ecs_column_of(source, component) != UINT32_MAX)) continue;
        char *value = (char *)chunk + table->layout.offsets[i] + row * size;
        for (uint32_t filled = 0; filled < count; filled++, value += size)
            for (uint32_t at = 0; at < spawn_time_count; at++) {
                float *spawn_time = (float *)(value + spawn_times[at].offset);
                *spawn_time = has_ages ? (float)(world->time + *spawn_time) : time;
            }
    }
}

void ecs_table_append(ecs_world *world, ecs_table *table, uint32_t count, const cog_entity *entities,
                      const uint8_t *values, bool has_ages) {
    for (uint32_t done = 0; done < count;) {
        ecs_chunk *chunk = ecs_chunk_with_room(world, table);
        uint32_t rows = table->layout.capacity - chunk->count;
        if (rows > count - done) rows = count - done;

        memcpy(ecs_chunk_ids(chunk) + chunk->count, entities + done, rows * sizeof *entities);
        const uint8_t *column_values = values;
        for (uint32_t i = 0; i < table->layout.component_count; i++) {
            uint32_t size = table->layout.sizes[i];
            memcpy((char *)chunk + table->layout.offsets[i] + chunk->count * size, column_values + done * size,
                   rows * size);
            column_values += count * size;
        }
        if (table->has_spawn_times)
            ecs_rows_fill_spawn_times(world, table, chunk, chunk->count, rows, nullptr, has_ages);
        for (uint32_t row = 0; row < rows; row++) {
            ecs_entity_place(world, entities[done + row], table, chunk, chunk->count + row);
        }
        chunk->count += rows;
        done += rows;
    }
}

// Puts a chunk its table no longer holds in world's pool, emptied.
static void chunk_pool(ecs_world *world, ecs_chunk *chunk) {
    chunk->count = 0;
    if (world->pooled_count == world->pooled_capacity) {
        world->pooled_capacity = world->pooled_capacity ? world->pooled_capacity * 2 : 16;
        world->pooled = core_api->realloc(world->pooled, world->pooled_capacity * sizeof *world->pooled);
    }
    world->pooled[world->pooled_count++] = chunk;
}

void ecs_table_remove(ecs_world *world, ecs_table *table, ecs_chunk *chunk, uint32_t row) {
    ecs_chunk *last = table->chunks[table->chunk_count - 1];
    uint32_t last_row = last->count - 1;
    if (last != chunk || last_row != row) {
        cog_entity moved = ecs_chunk_ids(last)[last_row];
        ecs_chunk_ids(chunk)[row] = moved;
        for (uint32_t i = 0; i < table->layout.component_count; i++) {
            uint32_t size = table->layout.sizes[i];
            memcpy((char *)chunk + table->layout.offsets[i] + row * size,
                   (char *)last + table->layout.offsets[i] + last_row * size,
                   size);
        }
        ecs_entity_place(world, moved, table, chunk, row);
    }
    ecs_chunk_stamp(world, table, chunk);
    ecs_chunk_stamp(world, table, last);
    if (--last->count > 0) return;
    table->chunk_count--;
    chunk_pool(world, last);
}

// ---- moving rows between tables

// The table's edge for component, added on first use.
static ecs_edge *edge(ecs_table *table, cog_component component) {
    for (uint32_t i = 0; i < table->edge_count; i++) {
        if (table->edges[i].component == component) return &table->edges[i];
    }
    if (table->edge_count == table->edge_capacity) {
        table->edge_capacity = table->edge_capacity ? table->edge_capacity * 2 : 4;
        table->edges = core_api->realloc(table->edges, table->edge_capacity * sizeof *table->edges);
    }
    table->edges[table->edge_count] = (ecs_edge){.component = component};
    return &table->edges[table->edge_count++];
}

// component's index in table's components, or where it would go, with found telling which.
static uint32_t component_at(const ecs_table *table, cog_component component, bool *found) {
    uint32_t at = ecs_column_of(table, component);
    *found = at != UINT32_MAX;
    if (*found) return at;
    at = 0;
    while (at < table->layout.component_count && table->layout.components[at] < component) at++;
    return at;
}

// The table of table's components with component added or removed, through table's edges.
static ecs_table *neighbour(ecs_world *world, ecs_table *table, cog_component component, bool adding) {
    bool found;
    uint32_t at = component_at(table, component, &found);
    if (found == adding) return table;
    ecs_table **cached = adding ? &edge(table, component)->add : &edge(table, component)->remove;
    if (*cached) return *cached;

    // table's components with component put in at, or taken out from it.
    cog_arena *arena = core_api->get_thread_arena();
    size_t mark = core_api->arena_mark(arena);
    uint32_t count = adding ? table->layout.component_count + 1 : table->layout.component_count - 1;
    cog_component *components = COG_ARENA_ALLOC_ARRAY(arena, cog_component, count);
    memcpy(components, table->layout.components, at * sizeof *components);
    if (adding) components[at] = component;
    uint32_t after = adding ? at + 1 : at;
    memcpy(components + after, table->layout.components + table->layout.component_count - (count - after),
           (count - after) * sizeof *components);
    ecs_table *target = ecs_row_fits(components, count) ? ecs_table_get(world, components, count) : nullptr;
    core_api->arena_reset_to(arena, mark);
    if (!target) return nullptr;
    *cached = target;
    ecs_edge *back = edge(target, component);
    if (adding) back->remove = table;
    else back->add = table;
    return target;
}

ecs_table *ecs_table_with(ecs_world *world, ecs_table *table, cog_component component) {
    return neighbour(world, table, component, true);
}

ecs_table *ecs_table_without(ecs_world *world, ecs_table *table, cog_component component) {
    return neighbour(world, table, component, false);
}

uint32_t ecs_components_merge(const cog_component *own, uint32_t own_count, const cog_component *added,
                              uint32_t added_count, cog_component *merged) {
    uint32_t merged_count = 0;
    for (uint32_t i = 0, j = 0; i < own_count || j < added_count;) {
        bool takes_own = j == added_count || (i < own_count && own[i] <= added[j]);
        cog_component next = takes_own ? own[i++] : added[j];
        if (j < added_count && added[j] == next) j++;
        merged[merged_count++] = next;
    }
    return merged_count;
}

ecs_table *ecs_table_with_all(ecs_world *world, ecs_table *table, const cog_component *components, uint32_t count) {
    const cog_table *layout = &table->layout;
    cog_arena *arena = core_api->get_thread_arena();
    size_t mark = core_api->arena_mark(arena);
    cog_component *merged = COG_ARENA_ALLOC_ARRAY(arena, cog_component, layout->component_count + count);
    uint32_t merged_count =
        ecs_components_merge(layout->components, layout->component_count, components, count, merged);
    ecs_table *target = table;
    if (merged_count > layout->component_count) {
        target = ecs_row_fits(merged, merged_count) ? ecs_table_get(world, merged, merged_count) : nullptr;
    }
    core_api->arena_reset_to(arena, mark);
    return target;
}

void ecs_chunk_stamp_component(ecs_world *world, ecs_table *table, ecs_chunk *chunk, cog_component component) {
    bool found;
    uint32_t at = component_at(table, component, &found);
    if (found) chunk->versions[at] = world->head.version;
}

void *ecs_chunk_column(ecs_table *table, ecs_chunk *chunk, cog_component component) {
    bool found;
    uint32_t at = component_at(table, component, &found);
    return found && table->layout.offsets[at] ? (char *)chunk + table->layout.offsets[at] : nullptr;
}

// Copies count rows of from, a chunk of source, from its row from_row on, to to, a chunk of target, from its row to_row
// on: their ids, the columns both tables have, and the rest from addition.
static void rows_copy(const ecs_table *source, ecs_chunk *from, uint32_t from_row, const ecs_table *target,
                      ecs_chunk *to, uint32_t to_row, uint32_t count, const ecs_addition *addition) {
    memcpy(ecs_chunk_ids(to) + to_row, ecs_chunk_ids(from) + from_row, count * sizeof(cog_entity));
    // All three's components are ascending, so one walk pairs the columns they share.
    const cog_table *own = &source->layout;
    const uint8_t *values = addition ? addition->values : nullptr; // of the added component the walk is at
    uint32_t shared = 0, added = 0; // source's and addition's indices of the component the walk is at
    for (uint32_t i = 0; i < target->layout.component_count; i++) {
        cog_component component = target->layout.components[i];
        uint32_t size = target->layout.sizes[i];
        const uint8_t *given = nullptr;
        if (addition && added < addition->component_count && addition->components[added] == component) {
            added++;
            if (values) {
                given = values + (size_t)addition->row * size;
                values += (size_t)addition->value_count * size;
            }
        }
        void *destination = (char *)to + target->layout.offsets[i] + to_row * size;
        while (shared < own->component_count && own->components[shared] < component) shared++;
        if (shared < own->component_count && own->components[shared] == component) {
            memcpy(destination, (char *)from + own->offsets[shared] + from_row * size, count * size);
        } else if (given) {
            memcpy(destination, given, count * size);
        } else {
            memset(destination, 0, count * size);
        }
    }
}

void ecs_entity_move(ecs_world *world, cog_entity entity, ecs_table *target, const ecs_addition *addition) {
    ecs_record *record = ecs_entity_record(world, entity);
    ecs_table *source = ecs_record_get_table(record);
    ecs_chunk *from = record->chunk;
    uint32_t from_row = record->row;
    ecs_removals_buffer(source, from, from_row, target);
    if (source->has_own_strings) ecs_table_free_own_strings(source, from, from_row, 1, target);
    ecs_chunk *to = ecs_chunk_with_room(world, target);
    uint32_t to_row = to->count++;
    rows_copy(source, from, from_row, target, to, to_row, 1, addition);
    if (addition && target->has_spawn_times)
        ecs_rows_fill_spawn_times(world, target, to, to_row, 1, source, addition->has_ages);
    ecs_entity_place(world, entity, target, to, to_row);
    ecs_table_remove(world, source, from, from_row);
}

uint32_t ecs_table_count_leading_rows(const ecs_table *table, const cog_entity *entities, uint32_t count) {
    if (!table->chunk_count) return 0;
    uint32_t full_count = table->chunk_count - 1;
    uint32_t total = full_count * table->layout.capacity + table->chunks[full_count]->count;
    if (total > count) return 0;
    for (uint32_t i = 0; i < table->chunk_count; i++) {
        ecs_chunk *chunk = table->chunks[i];
        if (memcmp(ecs_chunk_ids(chunk), entities + i * table->layout.capacity, chunk->count * sizeof *entities) != 0) {
            return 0;
        }
    }
    return total;
}

void ecs_table_move_rows(ecs_world *world, ecs_table *source, ecs_table *target, ecs_addition addition) {
    for (uint32_t i = 0; i < source->chunk_count; i++) {
        ecs_chunk *from = source->chunks[i];
        for (uint32_t done = 0; done < from->count;) {
            ecs_chunk *to = ecs_chunk_with_room(world, target);
            uint32_t rows = target->layout.capacity - to->count;
            if (rows > from->count - done) rows = from->count - done;
            rows_copy(source, from, done, target, to, to->count, rows, &addition);
            if (target->has_spawn_times)
                ecs_rows_fill_spawn_times(world, target, to, to->count, rows, source, addition.has_ages);
            for (uint32_t row = to->count; row < to->count + rows; row++) {
                ecs_entity_place(world, ecs_chunk_ids(to)[row], target, to, row);
            }
            to->count += rows;
            done += rows;
            addition.row += rows;
        }
        chunk_pool(world, from);
    }
    source->chunk_count = 0;
}

// ---- shrinking

static void table_free(ecs_table *table) {
    for (uint32_t chunk = 0; chunk < table->chunk_count; chunk++) ecs_chunk_free(table->chunks[chunk]);
    core_api->free(table->chunks);
    core_api->free(table->layout.components);
    core_api->free(table->layout.columns);
    core_api->free(table->layout.offsets);
    core_api->free(table->layout.sizes);
    core_api->free(table->edges);
    core_api->free(table->watchers);
    core_api->free(table);
}

static void pool_free(ecs_world *world) {
    for (uint32_t i = 0; i < world->pooled_count; i++) ecs_chunk_free(world->pooled[i]);
    core_api->free(world->pooled);
    world->pooled = nullptr;
    world->pooled_count = world->pooled_capacity = 0;
}

void ecs_world_shrink(cog_world handle) {
    ecs_world *world = ecs_world_use(handle, "ecs_api->world_shrink");
    if (!world) return;
    pool_free(world);
    // The tables kept forget their edges to the empty ones, which are freed.
    for (uint32_t i = 0; i < world->table_count; i++) {
        ecs_table *table = world->tables[i];
        if (!table->chunk_count) continue;
        uint32_t edges = 0;
        for (uint32_t at = 0; at < table->edge_count; at++) {
            ecs_edge kept_edge = table->edges[at];
            if (kept_edge.add && !kept_edge.add->chunk_count) kept_edge.add = nullptr;
            if (kept_edge.remove && !kept_edge.remove->chunk_count) kept_edge.remove = nullptr;
            if (kept_edge.add || kept_edge.remove) table->edges[edges++] = kept_edge;
        }
        table->edge_count = edges;
    }
    uint32_t kept = 0;
    for (uint32_t i = 0; i < world->table_count; i++) {
        ecs_table *table = world->tables[i];
        if (table->chunk_count) world->tables[kept++] = table;
        else {
            ecs_queries_forget(world, table);
            table_free(table);
        }
    }
    if (kept == world->table_count) return;
    world->table_count = kept;
    memset(world->buckets, 0, world->bucket_count * sizeof *world->buckets);
    for (uint32_t i = 0; i < kept; i++) link(world, world->tables[i]);
}

void ecs_tables_destroy(ecs_world *world) {
    for (uint32_t i = 0; i < world->table_count; i++) {
        ecs_table *table = world->tables[i];
        for (uint32_t at = 0; table->has_own_strings && at < table->chunk_count; at++)
            ecs_table_free_own_strings(table, table->chunks[at], 0, table->chunks[at]->count, nullptr);
        table_free(table);
    }
    core_api->free(world->tables);
    core_api->free(world->buckets);
    pool_free(world);
}
