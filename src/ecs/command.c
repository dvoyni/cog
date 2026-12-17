// Command buffers (architecture.md, ECS, Command buffers): structural changes recorded as commands into a buffer taken
// from its world's pool, queued by submitting, and applied in order by a drain, which returns the buffers to the pool.
// A buffer's handle is live while it is taken: submitting or discarding retires it.

#include "core/core.h"
#include "ecs/ecs.h"

#include <string.h>

static cog_handles buffers = {.name = "command buffer"};

struct ecs_command_buffer {
    ecs_world *world;
    uint64_t handle;           // while taken; 0 once queued or pooled
    uint8_t *bytes;            // the commands as recorded, each 8 bytes aligned
    size_t size, capacity;
    ecs_command_buffer *next;  // in the pool or the queue
};

enum { COMMAND_CREATE = 1, COMMAND_DESTROY, COMMAND_ADD, COMMAND_REMOVE, COMMAND_SET, COMMAND_SET_OR_ADD,
       COMMAND_DESTROY_NODES };

// A command, followed by its arrays, each starting 8 bytes aligned. A creation's: its components, ascending; the ids
// it reserved; then each component's count values in the components' order, back to back at its size. A destruction's,
// of entities or of nodes: its ids. An addition's, a removal's, a setting's or a setting or adding's: its one
// component; the entities given; then, but for a removal, their count values.
typedef struct command {
    uint64_t size; // with its arrays, up to the next command
    uint32_t kind;
    uint32_t count;
    uint32_t component_count;
} command;

static size_t align8(size_t size) {
    return (size + 7) & ~(size_t)7;
}

static cog_component *command_components(command *recorded) {
    return (cog_component *)((uint8_t *)recorded + align8(sizeof *recorded));
}

static cog_entity *command_entities(command *recorded) {
    return (cog_entity *)((uint8_t *)command_components(recorded) + align8(recorded->component_count * sizeof(cog_component)));
}

static uint8_t *command_values(command *recorded) {
    return (uint8_t *)(command_entities(recorded) + recorded->count);
}

// Appends a command of these counts, its arrays laid out as the accessors above read them, but not filled.
static command *command_append(ecs_command_buffer *buffer, uint32_t kind, uint32_t count, uint32_t component_count,
                               size_t values_size) {
    size_t size = align8(align8(sizeof(command)) + align8(component_count * sizeof(cog_component)) +
                         count * sizeof(cog_entity) + values_size);
    if (buffer->size + size > buffer->capacity) {
        while (buffer->size + size > buffer->capacity) buffer->capacity = buffer->capacity ? buffer->capacity * 2 : 4096;
        buffer->bytes = cog_realloc(buffer->bytes, buffer->capacity);
    }
    command *appended = (command *)(buffer->bytes + buffer->size);
    buffer->size += size;
    *appended = (command){size, kind, count, component_count};
    return appended;
}

// ---- taking, discarding, submitting

cog_command_buffer cog_world_get_command_buffer(cog_world handle) {
    ecs_world *world = ecs_world_get(handle, "cog_world_get_command_buffer");
    if (!world) return (cog_command_buffer){};
    cog_mutex_lock(&world->mutex);
    ecs_command_buffer *buffer = world->pool;
    if (buffer) {
        world->pool = buffer->next;
    } else {
        buffer = cog_alloc_zero(sizeof *buffer);
        buffer->world = world;
        world->buffers = cog_realloc(world->buffers, (world->buffer_count + 1) * sizeof *world->buffers);
        world->buffers[world->buffer_count++] = buffer;
    }
    buffer->handle = cog_handle_make(&buffers, buffer);
    cog_mutex_unlock(&world->mutex);
    return (cog_command_buffer){buffer->handle};
}

// Empties a buffer no longer taken into its world's pool; the world's mutex is held.
static void pool(ecs_command_buffer *buffer) {
    buffer->handle = 0;
    buffer->size = 0;
    buffer->next = buffer->world->pool;
    buffer->world->pool = buffer;
}

void cog_command_buffer_discard(cog_command_buffer handle) {
    ecs_command_buffer *buffer = cog_handle_retire(&buffers, handle.id, "cog_command_buffer_discard");
    if (!buffer) return;
    ecs_world *world = buffer->world;
    cog_mutex_lock(&world->mutex);
    for (size_t at = 0; at < buffer->size;) {
        command *recorded = (command *)(buffer->bytes + at);
        if (recorded->kind == COMMAND_CREATE) {
            for (uint32_t i = 0; i < recorded->count; i++) ecs_entity_free(world, command_entities(recorded)[i]);
        }
        at += recorded->size;
    }
    pool(buffer);
    cog_mutex_unlock(&world->mutex);
}

void cog_world_submit(cog_world world_handle, cog_command_buffer handle) {
    static const char call[] = "cog_world_submit";
    ecs_world *world = ecs_world_get(world_handle, call);
    ecs_command_buffer *buffer = cog_handle_get(&buffers, handle.id, call, nullptr);
    if (!world || !buffer) return;
    if (buffer->world != world) {
        cog_fail_at_call(call, "command buffer 0x%016llx is another world's", (unsigned long long)handle.id);
        return;
    }
    cog_handle_retire(&buffers, handle.id, call);
    cog_mutex_lock(&world->mutex);
    buffer->handle = 0;
    buffer->next = nullptr;
    if (world->queue_last) world->queue_last->next = buffer;
    else world->queue_first = buffer;
    world->queue_last = buffer;
    cog_mutex_unlock(&world->mutex);
}

// ---- recording

// Whether components, ascending, are registered, each once, and fit a row in a chunk; failing call where not.
static bool components_fit(const cog_component *components, uint32_t count, const char *call) {
    for (uint32_t i = 0; i < count; i++) {
        if (components[i] == 0 || components[i] > ecs_component_count()) {
            cog_fail_at_call(call, "component %u is not registered", components[i]);
            return false;
        }
        if (i > 0 && components[i] == components[i - 1]) {
            cog_fail_at_call(call, "component %u is given twice", components[i]);
            return false;
        }
    }
    if (!ecs_row_fits(components, count)) {
        cog_fail_at_call(call, "the %u components' row is more than a chunk holds beside its id", count);
        return false;
    }
    return true;
}

void cog_command_buffer_create_entities(cog_command_buffer handle, uint32_t count, const cog_component *components,
                                        const void *const *values, uint32_t component_count, cog_entity *entities) {
    static const char call[] = "cog_command_buffer_create_entities";
    if (entities) memset(entities, 0, count * sizeof *entities);
    ecs_command_buffer *buffer = cog_handle_get(&buffers, handle.id, call, nullptr);
    if (!buffer || !count) return;
    if (component_count && !components) {
        cog_fail_at_call(call, "components is NULL for %u components", component_count);
        return;
    }

    // The components in ascending order, and order's indices into the caller's arrays.
    cog_arena *arena = cog_get_thread_arena();
    size_t mark = cog_arena_mark(arena);
    uint32_t *order = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, component_count);
    cog_component *sorted = COG_ARENA_ALLOC_ARRAY(arena, cog_component, component_count);
    size_t values_size = 0;
    for (uint32_t i = 0; i < component_count; i++) {
        uint32_t at = i;
        for (; at > 0 && components[order[at - 1]] > components[i]; at--) order[at] = order[at - 1];
        order[at] = i;
        values_size += (size_t)count * ecs_component_size(components[i]);
    }
    for (uint32_t i = 0; i < component_count; i++) sorted[i] = components[order[i]];

    if (components_fit(sorted, component_count, call)) {
        command *recorded = command_append(buffer, COMMAND_CREATE, count, component_count, values_size);
        memcpy(command_components(recorded), sorted, component_count * sizeof *sorted);
        uint8_t *column = command_values(recorded);
        for (uint32_t i = 0; i < component_count; i++) {
            size_t size = (size_t)count * ecs_component_size(sorted[i]);
            const void *given = values ? values[order[i]] : nullptr;
            if (given) memcpy(column, given, size);
            else memset(column, 0, size);
            column += size;
        }
        ecs_world *world = buffer->world;
        cog_entity *reserved = command_entities(recorded);
        cog_mutex_lock(&world->mutex);
        for (uint32_t i = 0; i < count; i++) reserved[i] = ecs_entity_reserve(world);
        cog_mutex_unlock(&world->mutex);
        if (entities) memcpy(entities, reserved, count * sizeof *entities);
    }
    cog_arena_reset_to(arena, mark);
}

// Records a destruction of kind on count entities.
static void record_destruction(cog_command_buffer handle, uint32_t kind, const cog_entity *entities, uint32_t count,
                               const char *call) {
    ecs_command_buffer *buffer = cog_handle_get(&buffers, handle.id, call, nullptr);
    if (!buffer || !count) return;
    if (!entities) {
        cog_fail_at_call(call, "entities is NULL for %u entities", count);
        return;
    }
    command *recorded = command_append(buffer, kind, count, 0, 0);
    memcpy(command_entities(recorded), entities, count * sizeof *entities);
}

void cog_command_buffer_destroy_entities(cog_command_buffer buffer, const cog_entity *entities, uint32_t count) {
    record_destruction(buffer, COMMAND_DESTROY, entities, count, "cog_command_buffer_destroy_entities");
}

void cog_command_buffer_destroy_nodes(cog_command_buffer buffer, const cog_entity *nodes, uint32_t count) {
    record_destruction(buffer, COMMAND_DESTROY_NODES, nodes, count, "cog_command_buffer_destroy_nodes");
}

// Records a command of kind on count entities and one component, with count values of it, zeroed where values is
// NULL, unless kind is a removal.
static void record_change(cog_command_buffer handle, uint32_t kind, const cog_entity *entities, uint32_t count,
                          cog_component component, const void *values, const char *call) {
    ecs_command_buffer *buffer = cog_handle_get(&buffers, handle.id, call, nullptr);
    if (!buffer || !count) return;
    if (!entities) {
        cog_fail_at_call(call, "entities is NULL for %u entities", count);
        return;
    }
    if (!components_fit(&component, 1, call)) return;
    size_t values_size = kind == COMMAND_REMOVE ? 0 : (size_t)count * ecs_component_size(component);
    command *recorded = command_append(buffer, kind, count, 1, values_size);
    command_components(recorded)[0] = component;
    memcpy(command_entities(recorded), entities, count * sizeof *entities);
    if (values) memcpy(command_values(recorded), values, values_size);
    else memset(command_values(recorded), 0, values_size);
}

void cog_command_buffer_add(cog_command_buffer buffer, const cog_entity *entities, uint32_t count,
                            cog_component component, const void *values) {
    record_change(buffer, COMMAND_ADD, entities, count, component, values, "cog_command_buffer_add");
}

void cog_command_buffer_remove(cog_command_buffer buffer, const cog_entity *entities, uint32_t count,
                               cog_component component) {
    record_change(buffer, COMMAND_REMOVE, entities, count, component, nullptr, "cog_command_buffer_remove");
}

void cog_command_buffer_set(cog_command_buffer buffer, const cog_entity *entities, uint32_t count,
                            cog_component component, const void *values) {
    record_change(buffer, COMMAND_SET, entities, count, component, values, "cog_command_buffer_set");
}

void cog_command_buffer_set_or_add(cog_command_buffer buffer, const cog_entity *entities, uint32_t count,
                                   cog_component component, const void *values) {
    record_change(buffer, COMMAND_SET_OR_ADD, entities, count, component, values, "cog_command_buffer_set_or_add");
}

// ---- draining

static const char drain_call[] = "cog_world_drain_buffers";

// Writes value over an alive entity's component in place, where it has it with data, stamping its chunk; a node's
// cog_node moves it last under the parent its value names, its links being cog's.
static void value_set(ecs_world *world, cog_entity entity, ecs_record *record, cog_component component,
                      const uint8_t *value, uint32_t size) {
    uint8_t *column = ecs_chunk_column(record->table, record->chunk, component);
    if (!column) return;
    if (component == COG_NODE) {
        ecs_tree_reparent(world, entity, ((const cog_node *)value)->parent);
        return;
    }
    memcpy(column + record->row * size, value, size);
    ecs_chunk_stamp(world, record->table, record->chunk);
}

void ecs_entity_destroy(ecs_world *world, cog_entity entity) {
    ecs_tree_unlink(world, entity);
    ecs_record *record = ecs_entity_record(world, entity);
    ecs_removals_buffer(record->table, record->chunk, record->row, nullptr);
    ecs_table_remove(world, record->table, record->chunk, record->row);
    ecs_entity_free(world, entity);
}

// Applies a destruction, an addition, a removal, a setting or a setting or adding to each of its entities alive: a destroyed one's row is
// filled by its table's last, and its id goes stale; a node given cog_node is linked, and one losing it unlinked, its
// children becoming roots. The number of its entities not alive, whose part is dropped.
static uint32_t apply_to_entities(ecs_world *world, command *recorded) {
    cog_component component = recorded->component_count ? command_components(recorded)[0] : 0;
    uint32_t size = ecs_component_size(component);
    uint32_t dropped = 0;
    for (uint32_t i = 0; i < recorded->count; i++) {
        cog_entity entity = command_entities(recorded)[i];
        ecs_record *record = ecs_entity_record(world, entity);
        if (!record || !record->table) {
            dropped++;
            continue;
        }
        const uint8_t *value = command_values(recorded) + (size_t)i * size;
        switch (recorded->kind) {
        case COMMAND_DESTROY:
            ecs_entity_destroy(world, entity);
            break;
        case COMMAND_DESTROY_NODES:
            ecs_tree_destroy(world, entity);
            break;
        case COMMAND_ADD:
        case COMMAND_SET_OR_ADD: {
            ecs_table *target = ecs_table_with(world, record->table, component);
            if (!target) {
                cog_fail_at_call(drain_call, "adding component %u to entity %u makes a row more than a chunk holds "
                                 "beside its id", component, entity.index);
            } else if (target != record->table) {
                ecs_entity_move(world, entity, target, value);
                if (component == COG_NODE) ecs_tree_link(world, &entity, 1);
            } else if (recorded->kind == COMMAND_SET_OR_ADD) {
                value_set(world, entity, record, component, value, size);
            }
            break;
        }
        case COMMAND_REMOVE: {
            ecs_table *target = ecs_table_without(world, record->table, component);
            if (target == record->table) break;
            if (component == COG_NODE) ecs_tree_unlink(world, entity);
            ecs_entity_move(world, entity, target, nullptr);
            break;
        }
        case COMMAND_SET:
            value_set(world, entity, record, component, value, size);
            break;
        }
    }
    return dropped;
}

// Applies a buffer's commands in recording order; the number dropped.
static uint32_t apply(ecs_world *world, ecs_command_buffer *buffer) {
    uint32_t dropped = 0;
    for (size_t at = 0; at < buffer->size;) {
        command *recorded = (command *)(buffer->bytes + at);
        if (recorded->kind == COMMAND_CREATE) {
            ecs_table *table = ecs_table_get(world, command_components(recorded), recorded->component_count);
            ecs_table_append(world, table, recorded->count, command_entities(recorded), command_values(recorded));
            ecs_tree_link(world, command_entities(recorded), recorded->count);
        } else {
            dropped += apply_to_entities(world, recorded);
        }
        at += recorded->size;
    }
    return dropped;
}

uint32_t cog_world_drain_buffers(cog_world handle) {
    ecs_world *world = ecs_world_use(handle, drain_call);
    if (!world) return 0;
    uint32_t dropped = 0;
    cog_mutex_lock(&world->mutex);
    world->version++; // the version this drain stamps the chunks it changes with
    while (world->queue_first) {
        ecs_command_buffer *buffer = world->queue_first;
        world->queue_first = buffer->next;
        dropped += apply(world, buffer);
        pool(buffer);
    }
    world->queue_last = nullptr;
    cog_mutex_unlock(&world->mutex);
    return dropped;
}

void ecs_command_buffers_destroy(ecs_world *world) {
    for (uint32_t i = 0; i < world->buffer_count; i++) {
        ecs_command_buffer *buffer = world->buffers[i];
        if (buffer->handle) cog_handle_retire(&buffers, buffer->handle, nullptr);
        cog_free(buffer->bytes);
        cog_free(buffer);
    }
    cog_free(world->buffers);
}
