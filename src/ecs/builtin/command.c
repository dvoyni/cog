// Command buffers (architecture.md, ECS, Command buffers): structural changes recorded as commands into a buffer taken
// from its world's pool, queued by submitting, and applied in order by a drain, which returns the buffers to the pool.
// A buffer's handle is live while it is taken: submitting, discarding or closing retires it. A prefab's buffer is the
// one of a world of its own, which goes with it (prefab.c).

#include "ecs/builtin/ecs.h"
#include "core/api.h"

#include <string.h>

static cog_handles buffers = {.name = "command buffer"};

static cog_kept_metric commands_applied = {"cog.ecs.commands", COG_METRIC_COUNT, false};
static cog_kept_metric entities_alive = {"cog.ecs.entities", COG_METRIC_COUNT, true}; // world.c's too

struct ecs_command_buffer {
    ecs_world *world;
    uint64_t handle;           // while taken; 0 once queued or pooled
    uint8_t *bytes;            // the commands as recorded, each 8 bytes aligned
    size_t size, capacity;
    ecs_command_buffer *next;  // in the pool or the queue
};

enum { COMMAND_CREATE = 1, COMMAND_DESTROY, COMMAND_ADD, COMMAND_REMOVE, COMMAND_SET, COMMAND_SET_OR_ADD,
       COMMAND_ADD_COMPONENTS, COMMAND_SET_NAME, COMMAND_COPY_PREFAB };

// A command, followed by its arrays, each starting 8 bytes aligned. A creation's: its components, ascending; the ids
// it reserved; then each component's count values in the components' order, back to back at its size. A destruction's:
// its ids. An addition's, a removal's, a setting's or a setting or adding's: its one component; the entities given;
// then, but for a removal, their count values. An addition of several components': its components, ascending; the
// entities given; then, unless it is valueless, the values as a creation's. A naming's: its one entity; then the name,
// terminated. A prefab's copies': the components given to their roots, ascending; the ids it reserved, each copy's in
// the prefab's tree order, one copy after another; then the values as a creation's, one of each for each copy. In a
// prefab's buffer a naming of each copied entity that has a name follows it.
typedef struct command {
    uint64_t size; // with its arrays, up to the next command
    uint32_t count;
    uint32_t component_count;
    uint32_t root_position; // of copies: in the prefab, of the entity each is a copy of
    uint32_t own_string_rows; // the values of each component, where one of them has strings of its own, else 0
    uint8_t kind;
    bool valueless; // an addition of several components, all zeroed: no values follow
    bool has_ages;  // a creation of a save's: its spawn times are told from the drain's
    ecs_prefab *prefab; // of copies, held until they are applied or dropped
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
        buffer->bytes = core_api->realloc(buffer->bytes, buffer->capacity);
    }
    command *appended = (command *)(buffer->bytes + buffer->size);
    buffer->size += size;
    *appended = (command){.size = size, .kind = (uint8_t)kind, .count = count, .component_count = component_count};
    return appended;
}

// Makes the strings of recorded's values, value_count of each component, the command's own. They become a row's with the
// value, and those of a value no row takes are freed by free_own_strings.
static void copy_own_strings(command *recorded, uint32_t value_count) {
    recorded->own_string_rows = value_count;
    uint8_t *values = command_values(recorded);
    for (uint32_t i = 0; i < recorded->component_count; i++) {
        cog_component component = command_components(recorded)[i];
        ecs_own_strings_copy(component, values, value_count);
        values += (size_t)value_count * ecs_component_size(component);
    }
}

// Frees the own strings of recorded's values from first on, count of each component, in the components kept has, or in
// all of them where it is NULL.
static void free_own_strings(command *recorded, uint32_t first, uint32_t count, const ecs_table *kept) {
    if (!recorded->own_string_rows) return;
    uint8_t *values = command_values(recorded);
    for (uint32_t i = 0; i < recorded->component_count; i++) {
        cog_component component = command_components(recorded)[i];
        size_t size = ecs_component_size(component);
        if (ecs_component_has_own_strings(component) && (!kept || ecs_column_of(kept, component) != UINT32_MAX))
            ecs_own_strings_free(component, values + first * size, count);
        values += recorded->own_string_rows * size;
    }
}

// ---- taking, discarding, submitting

cog_command_buffer ecs_command_buffer_take(ecs_world *world) {
    core_api->mutex_lock(&world->mutex);
    ecs_command_buffer *buffer = world->pool;
    if (buffer) {
        world->pool = buffer->next;
    } else {
        buffer = core_api->alloc_zero(sizeof *buffer);
        buffer->world = world;
        world->buffers = core_api->realloc(world->buffers, (world->buffer_count + 1) * sizeof *world->buffers);
        world->buffers[world->buffer_count++] = buffer;
    }
    buffer->handle = core_api->handle_make(&buffers, buffer);
    core_api->mutex_unlock(&world->mutex);
    return (cog_command_buffer){buffer->handle};
}

cog_command_buffer ecs_world_get_command_buffer(cog_world handle) {
    ecs_world *world = ecs_world_get(handle, "ecs_api->world_get_command_buffer");
    return world ? ecs_command_buffer_take(world) : (cog_command_buffer){};
}

// Empties a buffer no longer taken into its world's pool; the world's mutex is held.
static void pool(ecs_command_buffer *buffer) {
    buffer->handle = 0;
    buffer->size = 0;
    buffer->next = buffer->world->pool;
    buffer->world->pool = buffer;
}

// Lets go of what recording buffer's commands took, none of them applied: the ids reserved, the prefabs held and the
// values' own strings. The world's mutex is held, unless the world is going.
static void drop_commands(ecs_command_buffer *buffer) {
    for (size_t at = 0; at < buffer->size;) {
        command *recorded = (command *)(buffer->bytes + at);
        if (recorded->kind == COMMAND_CREATE || recorded->kind == COMMAND_COPY_PREFAB) {
            for (uint32_t i = 0; i < recorded->count; i++) ecs_entity_free(buffer->world, command_entities(recorded)[i]);
        }
        if (recorded->kind == COMMAND_COPY_PREFAB) ecs_prefab_release(recorded->prefab);
        free_own_strings(recorded, 0, recorded->own_string_rows, nullptr);
        at += recorded->size;
    }
}

void ecs_command_buffer_discard(cog_command_buffer handle) {
    ecs_command_buffer *buffer = core_api->handle_retire(&buffers, handle.id, "ecs_api->command_buffer_discard");
    if (!buffer) return;
    ecs_world *world = buffer->world;
    if (world->records_prefab) {
        buffer->handle = 0;
        ecs_world_free(world);
        return;
    }
    core_api->mutex_lock(&world->mutex);
    drop_commands(buffer);
    pool(buffer);
    core_api->mutex_unlock(&world->mutex);
}

void ecs_world_submit(cog_world world_handle, cog_command_buffer handle) {
    static const char call[] = "ecs_api->world_submit";
    ecs_world *world = ecs_world_get(world_handle, call);
    ecs_command_buffer *buffer = cog_handle_get(&buffers, handle.id, call, nullptr);
    if (!world || !buffer) return;
    if (buffer->world != world) {
        core_api->fail_at_call(call, "command buffer 0x%016llx is %s", (unsigned long long)handle.id,
                               buffer->world->records_prefab ? "a prefab's" : "another world's");
        return;
    }
    core_api->handle_retire(&buffers, handle.id, call);
    core_api->mutex_lock(&world->mutex);
    buffer->handle = 0;
    buffer->next = nullptr;
    if (world->queue_last) world->queue_last->next = buffer;
    else world->queue_first = buffer;
    world->queue_last = buffer;
    core_api->mutex_unlock(&world->mutex);
}

// ---- recording

// Whether components, ascending, are registered, each once, and fit a row in a chunk; failing call where not.
static bool components_fit(const cog_component *components, uint32_t count, const char *call) {
    for (uint32_t i = 0; i < count; i++) {
        if (components[i] == 0 || components[i] > ecs_component_count()) {
            core_api->fail_at_call(call, "component %u is not registered", components[i]);
            return false;
        }
        if (i > 0 && components[i] == components[i - 1]) {
            core_api->fail_at_call(call, "component %u is given twice", components[i]);
            return false;
        }
    }
    if (!ecs_row_fits(components, count)) {
        core_api->fail_at_call(call, "the %u components' row is more than a chunk holds beside its id", count);
        return false;
    }
    return true;
}

// Records a command of kind on count entities and several components, sorted, with value_count values of each, zeroed
// where not given; an addition given none records none. NULL, failing call, where the components are refused; else the
// command, its entities for the caller to fill.
static command *record_components(ecs_command_buffer *buffer, uint32_t kind, uint32_t count, uint32_t value_count,
                                  const cog_component *components, const void *const *values, uint32_t component_count,
                                  const char *call) {
    if (component_count && !components) {
        core_api->fail_at_call(call, "components is NULL for %u components", component_count);
        return nullptr;
    }

    // The components in ascending order, and order's indices into the caller's arrays.
    cog_arena *arena = core_api->get_thread_arena();
    size_t mark = core_api->arena_mark(arena);
    uint32_t *order = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, component_count);
    cog_component *sorted = COG_ARENA_ALLOC_ARRAY(arena, cog_component, component_count);
    size_t values_size = 0;
    for (uint32_t i = 0; i < component_count; i++) {
        uint32_t at = i;
        for (; at > 0 && components[order[at - 1]] > components[i]; at--) order[at] = order[at - 1];
        order[at] = i;
        values_size += (size_t)value_count * ecs_component_size(components[i]);
    }
    for (uint32_t i = 0; i < component_count; i++) sorted[i] = components[order[i]];

    command *recorded = nullptr;
    if (components_fit(sorted, component_count, call)) {
        bool valueless = kind == COMMAND_ADD_COMPONENTS && !values;
        recorded = command_append(buffer, kind, count, component_count, valueless ? 0 : values_size);
        recorded->valueless = valueless;
        memcpy(command_components(recorded), sorted, component_count * sizeof *sorted);
        uint8_t *column = command_values(recorded);
        bool has_own_strings = false;
        for (uint32_t i = 0; i < component_count; i++) has_own_strings |= ecs_component_use(sorted[i]);
        for (uint32_t i = 0; !valueless && i < component_count; i++) {
            size_t size = (size_t)value_count * ecs_component_size(sorted[i]);
            const void *given = values ? values[order[i]] : nullptr;
            if (given) memcpy(column, given, size);
            else memset(column, 0, size);
            column += size;
        }
        if (has_own_strings && !valueless) copy_own_strings(recorded, value_count);
    }
    core_api->arena_reset_to(arena, mark);
    return recorded;
}

void ecs_entities_reserve(ecs_world *world, cog_entity *entities, uint32_t count) {
    core_api->mutex_lock(&world->mutex);
    for (uint32_t i = 0; i < count; i++) entities[i] = ecs_entity_reserve(world);
    core_api->mutex_unlock(&world->mutex);
}

void ecs_command_buffer_create_entities(cog_command_buffer handle, uint32_t count, const cog_component *components,
                                        const void *const *values, uint32_t component_count, cog_entity *entities) {
    static const char call[] = "ecs_api->command_buffer_create_entities";
    if (entities) memset(entities, 0, count * sizeof *entities);
    ecs_command_buffer *buffer = cog_handle_get(&buffers, handle.id, call, nullptr);
    if (!buffer || !count) return;
    command *recorded = record_components(buffer, COMMAND_CREATE, count, count, components, values, component_count, call);
    if (!recorded) return;
    cog_entity *reserved = command_entities(recorded);
    ecs_entities_reserve(buffer->world, reserved, count);
    if (entities) memcpy(entities, reserved, count * sizeof *entities);
}

uint8_t *ecs_command_buffer_add_rows(cog_command_buffer handle, const ecs_table *table, uint32_t count,
                                     cog_entity **entities) {
    const cog_table *layout = &table->layout;
    size_t row_size = 0;
    for (uint32_t i = 0; i < layout->component_count; i++) row_size += layout->sizes[i];
    command *recorded = command_append(cog_handle_get(&buffers, handle.id, nullptr, nullptr), COMMAND_CREATE, count,
                                       layout->component_count, count * row_size);
    recorded->own_string_rows = table->has_own_strings ? count : 0;
    recorded->has_ages = true;
    memcpy(command_components(recorded), layout->components, layout->component_count * sizeof(cog_component));
    *entities = command_entities(recorded);
    return command_values(recorded);
}

void ecs_command_buffer_destroy_entities(cog_command_buffer handle, const cog_entity *entities, uint32_t count) {
    static const char call[] = "ecs_api->command_buffer_destroy_entities";
    ecs_command_buffer *buffer = cog_handle_get(&buffers, handle.id, call, nullptr);
    if (!buffer || !count) return;
    if (!entities) {
        core_api->fail_at_call(call, "entities is NULL for %u entities", count);
        return;
    }
    command *recorded = command_append(buffer, COMMAND_DESTROY, count, 0, 0);
    memcpy(command_entities(recorded), entities, count * sizeof *entities);
}

// Records a command of kind on count entities and one component, with count values of it, zeroed where values is
// NULL, unless kind is a removal.
static void record_change(cog_command_buffer handle, uint32_t kind, const cog_entity *entities, uint32_t count,
                          cog_component component, const void *values, const char *call) {
    ecs_command_buffer *buffer = cog_handle_get(&buffers, handle.id, call, nullptr);
    if (!buffer || !count) return;
    if (!entities) {
        core_api->fail_at_call(call, "entities is NULL for %u entities", count);
        return;
    }
    if (!components_fit(&component, 1, call)) return;
    size_t values_size = kind == COMMAND_REMOVE ? 0 : (size_t)count * ecs_component_size(component);
    command *recorded = command_append(buffer, kind, count, 1, values_size);
    command_components(recorded)[0] = component;
    memcpy(command_entities(recorded), entities, count * sizeof *entities);
    if (values) memcpy(command_values(recorded), values, values_size);
    else memset(command_values(recorded), 0, values_size);
    if (ecs_component_use(component) && values_size) copy_own_strings(recorded, count);
}

void ecs_command_buffer_add(cog_command_buffer buffer, const cog_entity *entities, uint32_t count,
                            cog_component component, const void *values) {
    record_change(buffer, COMMAND_ADD, entities, count, component, values, "ecs_api->command_buffer_add");
}

void ecs_command_buffer_remove(cog_command_buffer buffer, const cog_entity *entities, uint32_t count,
                               cog_component component) {
    record_change(buffer, COMMAND_REMOVE, entities, count, component, nullptr, "ecs_api->command_buffer_remove");
}

void ecs_command_buffer_set(cog_command_buffer buffer, const cog_entity *entities, uint32_t count,
                            cog_component component, const void *values) {
    record_change(buffer, COMMAND_SET, entities, count, component, values, "ecs_api->command_buffer_set");
}

void ecs_command_buffer_set_or_add(cog_command_buffer buffer, const cog_entity *entities, uint32_t count,
                                   cog_component component, const void *values) {
    record_change(buffer, COMMAND_SET_OR_ADD, entities, count, component, values, "ecs_api->command_buffer_set_or_add");
}

void ecs_command_buffer_add_components(cog_command_buffer handle, const cog_entity *entities, uint32_t count,
                                       const cog_component *components, const void *const *values,
                                       uint32_t component_count) {
    static const char call[] = "ecs_api->command_buffer_add_components";
    ecs_command_buffer *buffer = cog_handle_get(&buffers, handle.id, call, nullptr);
    if (!buffer || !count || !component_count) return;
    if (!entities) {
        core_api->fail_at_call(call, "entities is NULL for %u entities", count);
        return;
    }
    command *recorded =
        record_components(buffer, COMMAND_ADD_COMPONENTS, count, count, components, values, component_count, call);
    if (recorded) memcpy(command_entities(recorded), entities, count * sizeof *entities);
}

static void append_name(ecs_command_buffer *buffer, cog_entity entity, const char *name) {
    size_t size = strlen(name) + 1;
    command *recorded = command_append(buffer, COMMAND_SET_NAME, 1, 0, size);
    *command_entities(recorded) = entity;
    memcpy(command_values(recorded), name, size);
}

// Names the entities of the copies recorded last as the prefab's are.
static void append_copies_names(ecs_command_buffer *buffer, const command *copies) {
    // Each append may move the buffer's bytes, and the copies with them.
    size_t at = (size_t)((const uint8_t *)copies - buffer->bytes);
    const ecs_prefab *prefab = copies->prefab;
    uint32_t root_position = copies->root_position, count = copies->count;
    uint32_t entity_count = ecs_prefab_get_entity_count(prefab, root_position);
    uint32_t position;
    const char *name;
    for (uint32_t i = 0; (name = ecs_prefab_get_name(prefab, i, &position)); i++) {
        uint32_t entity = position - root_position; // past the copy's for one before the part copied too
        if (entity >= entity_count) continue;
        for (; entity < count; entity += entity_count)
            append_name(buffer, command_entities((command *)(buffer->bytes + at))[entity], name);
    }
}

const ecs_prefab *ecs_command_buffer_copy_prefab(cog_command_buffer handle, const cog_prefab_copies *copies) {
    static const char call[] = "ecs_api->command_buffer_instantiate_prefab";
    if (copies->roots) memset(copies->roots, 0, copies->count * sizeof *copies->roots);
    if (copies->part_ids)
        memset(copies->part_ids, 0, (size_t)copies->count * copies->part_count * sizeof *copies->part_ids);
    ecs_command_buffer *buffer = cog_handle_get(&buffers, handle.id, call, nullptr);
    if (!buffer) return nullptr;
    if (copies->part_count && !copies->parts) {
        core_api->fail_at_call(call, "parts is NULL for %u parts", copies->part_count);
        return nullptr;
    }
    ecs_prefab *prefab = ecs_prefab_hold_or_load(copies->prefab, call);
    if (!prefab) return nullptr;
    uint32_t root_position;
    if (!ecs_prefab_find_copied_root(prefab, copies->from, &root_position)) {
        core_api->fail_at_call(call, "from, entity %u, is not one of the prefab's", copies->from.index);
        ecs_prefab_release(prefab);
        return nullptr;
    }
    uint32_t entity_count = ecs_prefab_get_entity_count(prefab, root_position);
    command *recorded = record_components(buffer, COMMAND_COPY_PREFAB, copies->count * entity_count, copies->count,
                                          copies->components, copies->values, copies->component_count, call);
    if (recorded && !ecs_prefab_root_fits(prefab, root_position, command_components(recorded),
                                          copies->component_count)) {
        core_api->fail_at_call(call, "the root's row with the %u components given is more than a chunk holds beside "
                                     "its id", copies->component_count);
        free_own_strings(recorded, 0, recorded->own_string_rows, nullptr);
        buffer->size -= recorded->size;
        recorded = nullptr;
    }
    if (!recorded) {
        ecs_prefab_release(prefab);
        return nullptr;
    }
    recorded->prefab = prefab;
    recorded->root_position = root_position;
    cog_entity *reserved = command_entities(recorded);
    ecs_entities_reserve(buffer->world, reserved, recorded->count);
    for (uint32_t i = 0; copies->roots && i < copies->count; i++) copies->roots[i] = reserved[(size_t)i * entity_count];
    if (copies->part_ids) ecs_prefab_fill_part_ids(prefab, root_position, reserved, copies);
    if (buffer->world->records_prefab) append_copies_names(buffer, recorded);
    return prefab;
}

bool ecs_command_buffer_instantiate_prefab(cog_command_buffer buffer, const cog_prefab_copies *copies) {
    return ecs_command_buffer_copy_prefab(buffer, copies) != nullptr;
}

const cog_entity *ecs_command_buffer_list_entities(cog_command_buffer handle, uint32_t *count) {
    const ecs_command_buffer *buffer = cog_handle_get(&buffers, handle.id, nullptr, nullptr);
    const cog_world_head *head = &buffer->world->head;
    cog_entity *entities = COG_ARENA_ALLOC_ARRAY(core_api->get_thread_arena(), cog_entity, head->next_index);
    entities[0] = (cog_entity){};
    for (uint32_t i = 1; i < head->next_index; i++)
        entities[i] = (cog_entity){i, head->pages[i / ECS_PAGE_RECORDS][i % ECS_PAGE_RECORDS].generation};
    *count = head->next_index;
    return entities;
}

void ecs_command_buffer_set_entity_name(cog_command_buffer handle, cog_entity entity, const char *name) {
    ecs_command_buffer *buffer =
        cog_handle_get(&buffers, handle.id, "ecs_api->command_buffer_set_entity_name", nullptr);
    if (buffer && buffer->world->records_prefab) append_name(buffer, entity, name ? name : "");
}

// ---- draining

static const char drain_call[] = "ecs_api->world_drain_buffers";

// Writes value over an alive entity's component in place, where it has it with data, stamping its chunk's column of it
// alone, as a query's term stamps, so a set marks no other component of the chunk changed. The own strings of what was
// there are freed, and value's are the entity's. Whether it had it.
static bool value_set(ecs_world *world, ecs_record *record, cog_component component, const uint8_t *value,
                      uint32_t size) {
    uint8_t *column = ecs_chunk_column(ecs_record_get_table(record), record->chunk, component);
    if (!column) return false;
    if (ecs_component_has_own_strings(component))
        ecs_own_strings_free(component, column + record->row * size, 1);
    memcpy(column + record->row * size, value, size);
    ecs_chunk_stamp_component(world, ecs_record_get_table(record), record->chunk, component);
    return true;
}

// Applies a destruction, an addition, a removal, a setting or a setting or adding to each of its entities alive: a
// destroyed one's row is filled by its table's last, and its id goes stale. A naming does nothing here. The number of
// its entities not alive, whose part is dropped.
static uint32_t apply_to_entities(ecs_world *world, command *recorded, const char *call) {
    cog_component component = recorded->component_count ? command_components(recorded)[0] : 0;
    uint32_t size = ecs_component_size(component);
    uint32_t dropped = 0;
    for (uint32_t i = 0; i < recorded->count; i++) {
        cog_entity entity = command_entities(recorded)[i];
        ecs_record *record = ecs_entity_record(world, entity);
        if (!record || !record->table) {
            free_own_strings(recorded, i, 1, nullptr);
            dropped++;
            continue;
        }
        const uint8_t *value = command_values(recorded) + (size_t)i * size;
        bool is_taken = false; // the value, by the entity's row
        switch (recorded->kind) {
        case COMMAND_DESTROY:
            ecs_removals_buffer(ecs_record_get_table(record), record->chunk, record->row, nullptr);
            if (ecs_record_get_table(record)->has_own_strings)
                ecs_table_free_own_strings(ecs_record_get_table(record), record->chunk, record->row, 1, nullptr);
            ecs_table_remove(world, ecs_record_get_table(record), record->chunk, record->row);
            ecs_entity_free(world, entity);
            break;
        case COMMAND_ADD:
        case COMMAND_SET_OR_ADD: {
            ecs_table *target = ecs_table_with(world, ecs_record_get_table(record), component);
            if (!target) {
                core_api->fail_at_call(call, "adding component %u to entity %u makes a row more than a chunk holds "
                                 "beside its id", component, entity.index);
            } else if (target != ecs_record_get_table(record)) {
                ecs_entity_move(world, entity, target, &(ecs_addition){&component, 1, 1, value, 0, world->has_ages});
                is_taken = true;
            } else if (recorded->kind == COMMAND_SET_OR_ADD) {
                is_taken = value_set(world, record, component, value, size);
            }
            break;
        }
        case COMMAND_REMOVE: {
            ecs_table *target = ecs_table_without(world, ecs_record_get_table(record), component);
            if (target != ecs_record_get_table(record)) ecs_entity_move(world, entity, target, nullptr);
            break;
        }
        case COMMAND_SET:
            is_taken = value_set(world, record, component, value, size);
            break;
        }
        if (!is_taken) free_own_strings(recorded, i, 1, nullptr);
    }
    return dropped;
}

// Applies an addition of several components, moving each of its entities alive once, a table's rows all together where
// the entities name every one of them in order. The number of its entities not alive, whose part is dropped.
static uint32_t apply_components(ecs_world *world, command *recorded, const char *call) {
    const cog_entity *entities = command_entities(recorded);
    ecs_addition addition = {
        .components = command_components(recorded),
        .component_count = recorded->component_count,
        .value_count = recorded->count,
        .values = recorded->valueless ? nullptr : command_values(recorded),
        .has_ages = world->has_ages,
    };
    uint32_t dropped = 0;
    ecs_table *source = nullptr, *target = nullptr; // the last entity's table, and where the addition leads from it
    for (uint32_t i = 0; i < recorded->count;) {
        const ecs_record *record = ecs_entity_record(world, entities[i]);
        uint32_t row_count = 1; // moved, or passed over, together
        const ecs_table *kept = nullptr; // the table whose components keep their values; NULL where none given is taken
        if (!record || !record->table) {
            dropped++;
        } else {
            if (ecs_record_get_table(record) != source) {
                source = ecs_record_get_table(record);
                target = ecs_table_with_all(world, source, addition.components, addition.component_count);
            }
            addition.row = i;
            kept = target ? source : nullptr;
            if (!target) {
                core_api->fail_at_call(call, "adding %u components to entity %u makes a row more than a chunk "
                                 "holds beside its id", addition.component_count, entities[i].index);
            } else if (target != source) {
                // Only a table's first row can begin all its rows.
                uint32_t leading_count =
                    record->row ? 0 : ecs_table_count_leading_rows(source, entities + i, recorded->count - i);
                if (leading_count) {
                    ecs_table_move_rows(world, source, target, addition);
                    row_count = leading_count;
                } else {
                    ecs_entity_move(world, entities[i], target, &addition);
                }
            }
        }
        free_own_strings(recorded, i, row_count, kept);
        i += row_count;
    }
    return dropped;
}

// Applies the copies of a prefab, and lets go of it.
static void apply_copies(ecs_world *world, command *recorded) {
    ecs_prefab_put_copies(world, &(ecs_copies){
        .prefab = recorded->prefab,
        .root_position = recorded->root_position,
        .count = recorded->count / ecs_prefab_get_entity_count(recorded->prefab, recorded->root_position),
        .component_count = recorded->component_count,
        .entities = command_entities(recorded),
        .components = command_components(recorded),
        .values = command_values(recorded),
    });
    ecs_prefab_release(recorded->prefab);
}

// Applies a buffer's commands in recording order, failing call for an addition left undone; the number dropped. Its
// metrics are added once, at its end, but for a prefab's, whose entities are never alive.
static uint32_t apply(ecs_world *world, ecs_command_buffer *buffer, const char *call) {
    uint32_t dropped = 0;
    bool counting = !world->records_prefab && is_metric_on(&commands_applied);
    double applied_count = 0, alive_change = 0;
    for (size_t at = 0; at < buffer->size;) {
        command *recorded = (command *)(buffer->bytes + at);
        uint32_t missing_count = 0; // its entities not alive
        if (recorded->kind == COMMAND_CREATE) {
            ecs_table *table = ecs_table_get(world, command_components(recorded), recorded->component_count);
            ecs_table_append(world, table, recorded->count, command_entities(recorded), command_values(recorded),
                             recorded->has_ages);
        } else if (recorded->kind == COMMAND_COPY_PREFAB) {
            apply_copies(world, recorded);
        } else {
            missing_count = recorded->kind == COMMAND_ADD_COMPONENTS ? apply_components(world, recorded, call)
                                                                     : apply_to_entities(world, recorded, call);
            dropped += missing_count;
        }
        if (counting) {
            uint32_t reached_count = recorded->count - missing_count;
            applied_count += reached_count;
            if (recorded->kind == COMMAND_CREATE || recorded->kind == COMMAND_COPY_PREFAB)
                alive_change += reached_count;
            if (recorded->kind == COMMAND_DESTROY) alive_change -= reached_count;
        }
        at += recorded->size;
    }
    metric_count(&commands_applied, applied_count);
    metric_count(&entities_alive, alive_change);
    return dropped;
}

uint32_t ecs_world_drain_buffers(cog_world handle) {
    ecs_world *world = ecs_world_use(handle, drain_call);
    if (!world) return 0;
    uint32_t dropped = 0;
    core_api->mutex_lock(&world->mutex);
    world->head.version++; // the version this drain stamps the chunks it changes with
    while (world->queue_first) {
        ecs_command_buffer *buffer = world->queue_first;
        world->queue_first = buffer->next;
        dropped += apply(world, buffer, drain_call);
        pool(buffer);
    }
    world->queue_last = nullptr;
    core_api->mutex_unlock(&world->mutex);
    return dropped;
}

uint32_t ecs_command_buffer_apply(cog_command_buffer handle, const char *call) {
    ecs_command_buffer *buffer = cog_handle_get(&buffers, handle.id, call, nullptr);
    if (!buffer) return 0;
    ecs_world *world = buffer->world;
    if (world->records_prefab) {
        if (call) core_api->fail_at_call(call, "command buffer 0x%016llx is a prefab's", (unsigned long long)handle.id);
        return 0;
    }
    ecs_stamps_land(world);
    core_api->mutex_lock(&world->mutex);
    world->head.version++; // as a drain's
    uint32_t dropped = apply(world, buffer, drain_call);
    buffer->size = 0;
    core_api->mutex_unlock(&world->mutex);
    return dropped;
}

ecs_world *ecs_command_buffer_close(cog_command_buffer handle, const char *call, const char *const **names) {
    ecs_command_buffer *buffer = cog_handle_get(&buffers, handle.id, call, nullptr);
    if (!buffer) return nullptr;
    ecs_world *world = buffer->world;
    if (!world->records_prefab) {
        core_api->fail_at_call(call, "command buffer 0x%016llx is a world's", (unsigned long long)handle.id);
        return nullptr;
    }
    core_api->handle_retire(&buffers, handle.id, call);
    buffer->handle = 0;
    apply(world, buffer, call);

    size_t names_size = world->head.next_index * sizeof(char *);
    const char **given = core_api->arena_alloc_zero(core_api->get_thread_arena(), names_size, alignof(char *));
    for (size_t at = 0; at < buffer->size;) {
        command *recorded = (command *)(buffer->bytes + at);
        cog_entity entity = recorded->kind == COMMAND_SET_NAME ? *command_entities(recorded) : (cog_entity){};
        if (ecs_entity_record(world, entity)) given[entity.index] = (const char *)command_values(recorded);
        at += recorded->size;
    }
    buffer->size = 0; // applied, so nothing is left to drop; the names stay where they are
    *names = given;
    return world;
}

void ecs_command_buffers_destroy(ecs_world *world) {
    for (uint32_t i = 0; i < world->buffer_count; i++) {
        ecs_command_buffer *buffer = world->buffers[i];
        if (buffer->handle) core_api->handle_retire(&buffers, buffer->handle, nullptr);
        drop_commands(buffer);
        core_api->free(buffer->bytes);
        core_api->free(buffer);
    }
    core_api->free(world->buffers);
}
