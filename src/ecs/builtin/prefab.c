// Prefabs (architecture.md, ECS, Prefabs): a resource of core's, entities with their components' values kept outside
// any world. One is recorded with the buffer of a world of its own, one with no handle: closing applies the commands
// there as a drain would, checks what they made, copies it out packed, and frees that world. So every command works on
// a prefab, and its ids, their generations from the one counter, are unlike any other entity's.
//
// Its entities are kept in tree order, a parent before its children and siblings as recorded, so an entity and all
// below it are a run of positions. Their values are kept by set of components, as a table's are but with no room to
// spare, the rows of a set in tree order too. An entity field holds the id it was given; positions leads from that to
// the entity.
//
// A copy is the same rows put into a world's tables, their entity fields then led through positions to the copy's ids.
// One of a part is a run of each set's rows, its ids counted from the part's position.

#include "ecs/builtin/ecs.h"
#include "core/api.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

constexpr uint32_t NO_POSITION = UINT32_MAX;

typedef struct prefab_entity {
    cog_entity id;
    uint32_t end; // the first position past it and all below it
    uint32_t set;
} prefab_entity;

// One entity a component holds, in whatever array or nested struct.
typedef struct entity_field {
    const cog_field *field;
    uint32_t offset; // from the component's start
} entity_field;

// A component's values, one for each row of its set, back to back from offset in the prefab's values.
typedef struct prefab_column {
    size_t offset;
    const entity_field *entity_fields;
    uint32_t entity_field_count, size;
} prefab_column;

// The entities of exactly one set of components.
typedef struct prefab_set {
    uint32_t count, column_count;
    uint32_t *entities;        // each row's position, ascending
    cog_component *components; // each column's, ascending
    prefab_column *columns;
} prefab_set;

typedef struct prefab_name {
    uint32_t entity; // its position
    uint32_t text;   // from the prefab's texts
} prefab_name;

struct ecs_prefab {
    uint32_t hold_count; // its resource's, and one for each command that copies it; under holds
    uint32_t count, id_count, set_count, name_count;
    prefab_entity *entities;     // in tree order, the root first
    uint32_t *positions;         // by an id's index, up to id_count; NO_POSITION for one it lacks
    prefab_set *sets;
    uint32_t *rows;              // what every set's entities point into
    cog_component *components;   // what every set's components point into
    prefab_column *columns;      // what every set's columns point into
    entity_field *entity_fields; // what every column's entity_fields point into
    void *allocation;            // of values, which are ECS_COLUMN_ALIGN bytes aligned
    uint8_t *values;
    prefab_name *names;          // of the entities that have one, in tree order
    char *texts;
    bool has_own_strings;        // a value has strings of its own, which are the prefab's
    ecs_prefab_list named;       // those its described fields name
};

static void free_own_strings(const ecs_prefab *destroyed) {
    for (uint32_t i = 0; i < destroyed->set_count; i++) {
        const prefab_set *set = &destroyed->sets[i];
        for (uint32_t at = 0; at < set->column_count; at++)
            ecs_own_strings_free(set->components[at], destroyed->values + set->columns[at].offset, set->count);
    }
}

static void free_prefab(ecs_prefab *destroyed) {
    if (destroyed->has_own_strings) free_own_strings(destroyed);
    core_api->free(destroyed->entities);
    core_api->free(destroyed->positions);
    core_api->free(destroyed->sets);
    core_api->free(destroyed->rows);
    core_api->free(destroyed->components);
    core_api->free(destroyed->columns);
    core_api->free(destroyed->entity_fields);
    core_api->free(destroyed->allocation);
    core_api->free(destroyed->names);
    core_api->free(destroyed->texts);
    core_api->free(destroyed->named.prefabs);
    core_api->free(destroyed);
}

// Guards every prefab's hold_count. A hold is taken under it with the look into the handle, since the handle's destroy
// may come from another thread between the two.
static cog_mutex holds;

void ecs_prefab_release(ecs_prefab *held) {
    core_api->mutex_lock(&holds);
    bool is_last = --held->hold_count == 0;
    core_api->mutex_unlock(&holds);
    if (is_last) free_prefab(held);
}

static void release_object(void *object) {
    ecs_prefab_release(object);
}

static const cog_resource_type prefab_type = {.name = "prefab", .destroy = release_object};

ecs_prefab *ecs_prefab_hold(cog_prefab handle) {
    core_api->mutex_lock(&holds);
    ecs_prefab *held = core_api->resource_object(handle.id, &prefab_type, nullptr, nullptr, nullptr);
    if (held) held->hold_count++;
    core_api->mutex_unlock(&holds);
    return held;
}

// ---- closing

// A prefab being closed: the world its commands made, its entities' names by their indices, and, once it fails, why.
typedef struct closing {
    ecs_world *world;
    const char *const *names;
    bool drops_lost; // as ecs_prefab_close has it
    char why[512];
} closing;

// Fails it for what fmt says of the entity at index, which the reason names first. Gives false.
[[gnu::format(printf, 3, 4)]] static bool fail_entity(closing *closed, uint32_t index, const char *fmt, ...) {
    const char *name = closed->names[index];
    bool is_named = name && *name;
    int length = is_named ? snprintf(closed->why, sizeof closed->why, "entity %u \"%.200s\" ", index, name)
                          : snprintf(closed->why, sizeof closed->why, "entity %u ", index);
    va_list args;
    va_start(args, fmt);
    vsnprintf(closed->why + length, sizeof closed->why - (size_t)length, fmt, args);
    va_end(args);
    return false;
}

static bool has_entity(const closing *closed, cog_entity entity) {
    const ecs_record *record = ecs_entity_record(closed->world, entity);
    return record && record->table;
}

// The record of an index below the world's next_index.
static const ecs_record *record_get(const closing *closed, uint32_t index) {
    return &closed->world->head.pages[index / ECS_PAGE_RECORDS][index % ECS_PAGE_RECORDS];
}

// Lists the entities a table's fields hold, the table's struct base bytes into its component, after the first count of
// list, or only counts them where list is NULL. Gives count with them.
static uint32_t list_entity_fields(const cog_field *fields, uint32_t field_count, uint32_t base, entity_field *list,
                                   uint32_t count) {
    for (uint32_t i = 0; i < field_count; i++) {
        const cog_field *field = &fields[i];
        if (field->kind != COG_FIELD_KIND_ENTITY && field->kind != COG_FIELD_KIND_STRUCT) continue;
        for (uint32_t item = 0; item < field->count; item++) {
            uint32_t offset = base + field->offset + item * field->size;
            if (field->kind == COG_FIELD_KIND_STRUCT) {
                count = list_entity_fields(field->fields, field->field_count, offset, list, count);
                continue;
            }
            if (list) list[count] = (entity_field){field, offset};
            count++;
        }
    }
    return count;
}

// list_entity_fields of a component's own fields, none for one not described.
static uint32_t list_component_entity_fields(cog_component component, entity_field *list) {
    cog_component_desc desc;
    return ecs_component_get_desc(component, &desc) ? list_entity_fields(desc.fields, desc.field_count, 0, list, 0) : 0;
}

// Whether each entity that table's component holds, in every row, is the prefab's own or none; one that is not becomes
// none where those lost are dropped, and else fails it.
static bool has_own_entities_in(closing *closed, ecs_table *table, cog_component component) {
    uint32_t count = list_component_entity_fields(component, nullptr);
    if (!count) return true;
    entity_field *held = COG_ARENA_ALLOC_ARRAY(core_api->get_thread_arena(), entity_field, count);
    list_component_entity_fields(component, held);
    uint32_t size = ecs_component_size(component);
    for (uint32_t i = 0; i < table->chunk_count; i++) {
        ecs_chunk *chunk = table->chunks[i];
        uint8_t *value = ecs_chunk_column(table, chunk, component);
        for (uint32_t row = 0; row < chunk->count; row++, value += size) {
            for (uint32_t at = 0; at < count; at++) {
                cog_entity named;
                memcpy(&named, value + held[at].offset, sizeof named);
                if (cog_entity_equal(named, (cog_entity){}) || has_entity(closed, named)) continue;
                if (closed->drops_lost) {
                    memset(value + held[at].offset, 0, sizeof named);
                    continue;
                }
                const char *name = nullptr;
                ecs_component_info(component, &name, nullptr);
                return fail_entity(closed, ecs_chunk_ids(chunk)[row].index,
                                   "names an entity that is not the prefab's in its %s, field \"%s\"", name,
                                   held[at].field->name);
            }
        }
    }
    return true;
}

static bool has_own_entities(closing *closed) {
    for (uint32_t i = 0; i < closed->world->table_count; i++) {
        ecs_table *table = closed->world->tables[i];
        for (uint32_t column = 0; column < table->layout.component_count; column++)
            if (!has_own_entities_in(closed, table, table->layout.components[column])) return false;
    }
    return true;
}

// The entity's parent, {0} for none, by its component's value.
static cog_entity parent_get_id(const closing *closed, uint32_t index) {
    cog_component component;
    const cog_field *field = ecs_parent_field_get(&component);
    const uint8_t *value = field ? cog_record_value(record_get(closed, index), component) : nullptr;
    cog_entity parent = {};
    if (value) memcpy(&parent, value + field->offset, sizeof parent);
    return parent;
}

// The index of the entity's parent, one of the prefab's, 0 for none.
static uint32_t parent_get(const closing *closed, uint32_t index) {
    return parent_get_id(closed, index).index;
}

// Drops each entity whose parent is not there, with all below it.
static void drop_lost_entities(closing *closed) {
    uint32_t id_count = closed->world->head.next_index;
    cog_arena *arena = core_api->get_thread_arena();
    uint32_t *first_children = core_api->arena_alloc_zero(arena, id_count * sizeof(uint32_t), alignof(uint32_t));
    uint32_t *nexts = core_api->arena_alloc_zero(arena, id_count * sizeof(uint32_t), alignof(uint32_t));
    uint32_t first_lost = 0; // of a list by nexts, as each entity's children are
    for (uint32_t index = 1; index < id_count; index++) {
        if (!record_get(closed, index)->table) continue;
        cog_entity parent = parent_get_id(closed, index);
        if (!parent.index) continue;
        uint32_t *first = has_entity(closed, parent) ? &first_children[parent.index] : &first_lost;
        nexts[index] = *first;
        *first = index;
    }
    while (first_lost) {
        uint32_t index = first_lost;
        first_lost = nexts[index];
        for (uint32_t child = first_children[index], next; child; child = next) {
            next = nexts[child];
            nexts[child] = first_lost;
            first_lost = child;
        }
        const ecs_record *record = record_get(closed, index);
        ecs_table *table = ecs_record_get_table(record);
        if (table->has_own_strings) ecs_table_free_own_strings(table, record->chunk, record->row, 1, nullptr);
        ecs_table_remove(closed->world, table, record->chunk, record->row);
        ecs_entity_free(closed->world, (cog_entity){index, record->generation});
    }
}

// Fails it for an entity that is not below the root, or for the root that has a parent: by what is above it, a second
// top or a round of parents.
static bool fail_strays(closing *closed, uint32_t index) {
    uint32_t climbed = 0;
    for (uint32_t parent; climbed < closed->world->head.next_index && (parent = parent_get(closed, index)); climbed++)
        index = parent;
    // Climbed more than there are entities: the round itself.
    if (climbed == closed->world->head.next_index)
        return fail_entity(closed, index, "is below itself: its parents go round");
    cog_component component;
    return fail_entity(closed, index, "is neither the root nor below it%s",
                       ecs_parent_field_get(&component) ? "" : ", since no component has a field that is the parent");
}

// Puts the entities in tree order, each with its end; fails it where they are no tree under root.
static bool order_entities(closing *closed, cog_entity root, ecs_prefab *made) {
    if (!has_entity(closed, root)) {
        // It may be another world's, whose index names another entity here.
        snprintf(closed->why, sizeof closed->why, "the root, entity %u, is not one of its entities", root.index);
        return false;
    }
    if (parent_get(closed, root.index)) return fail_strays(closed, root.index);

    // By index, which grows as entities are recorded: going down, each comes before its later siblings.
    made->id_count = closed->world->head.next_index;
    size_t links_size = made->id_count * sizeof(uint32_t);
    cog_arena *arena = core_api->get_thread_arena();
    uint32_t *parents = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, made->id_count);
    uint32_t *first_children = core_api->arena_alloc_zero(arena, links_size, alignof(uint32_t));
    uint32_t *next_siblings = core_api->arena_alloc_zero(arena, links_size, alignof(uint32_t));
    made->positions = core_api->alloc(links_size);
    memset(made->positions, 0xff, links_size); // NO_POSITION
    for (uint32_t index = made->id_count - 1; index > 0; index--) {
        if (!record_get(closed, index)->table) continue;
        made->count++;
        uint32_t parent = parents[index] = parent_get(closed, index);
        if (!parent) continue;
        next_siblings[index] = first_children[parent];
        first_children[parent] = index;
    }

    made->entities = core_api->alloc(made->count * sizeof *made->entities);
    uint32_t reached = 0;
    for (uint32_t index = root.index; index;) {
        made->positions[index] = reached;
        made->entities[reached++].id = (cog_entity){index, record_get(closed, index)->generation};
        if (first_children[index]) {
            index = first_children[index];
            continue;
        }
        // Up from each last child to one with a sibling to go on to, or past the root.
        for (;; index = parents[index]) {
            made->entities[made->positions[index]].end = reached;
            if (index == root.index || next_siblings[index]) break;
        }
        index = next_siblings[index];
    }
    if (reached == made->count) return true;
    uint32_t stray = 1;
    while (!record_get(closed, stray)->table || made->positions[stray] != NO_POSITION) stray++;
    return fail_strays(closed, stray);
}

static uint32_t count_rows(const ecs_table *table) {
    return (table->chunk_count - 1) * table->layout.capacity + table->chunks[table->chunk_count - 1]->count;
}

// Takes every value out of the world, the entities in order already, and with them their own strings.
static void keep_values(const closing *closed, ecs_prefab *made) {
    uint32_t column_count = 0, entity_field_count = 0;
    for (uint32_t i = 0; i < closed->world->table_count; i++) {
        const ecs_table *table = closed->world->tables[i];
        if (!table->chunk_count) continue;
        made->set_count++;
        made->has_own_strings |= table->has_own_strings;
        column_count += table->layout.component_count;
        for (uint32_t at = 0; at < table->layout.component_count; at++)
            entity_field_count += list_component_entity_fields(table->layout.components[at], nullptr);
    }
    made->sets = core_api->alloc(made->set_count * sizeof *made->sets);
    made->rows = core_api->alloc(made->count * sizeof *made->rows);
    made->components = core_api->alloc(column_count * sizeof *made->components);
    made->columns = core_api->alloc(column_count * sizeof *made->columns);
    made->entity_fields = core_api->alloc(entity_field_count * sizeof *made->entity_fields);

    cog_component *component = made->components;
    prefab_column *column = made->columns;
    entity_field *listed = made->entity_fields;
    uint32_t *rows = made->rows;
    size_t size = 0;
    for (uint32_t i = 0, set = 0; i < closed->world->table_count; i++) {
        const ecs_table *table = closed->world->tables[i];
        if (!table->chunk_count) continue;
        uint32_t row_count = count_rows(table);
        uint32_t set_columns = table->layout.component_count;
        made->sets[set] = (prefab_set){
            .column_count = set_columns, .entities = rows, .components = component, .columns = column};
        memcpy(component, table->layout.components, set_columns * sizeof *component);
        component += set_columns;
        for (uint32_t at = 0; at < set_columns; at++) {
            uint32_t value_size = table->layout.sizes[at];
            // A type's size is a multiple of its alignment, so the largest power of two in the one serves the other.
            size_t align = value_size ? value_size & -value_size : 1;
            if (align > ECS_COLUMN_ALIGN) align = ECS_COLUMN_ALIGN;
            size = (size + align - 1) & ~(align - 1);
            uint32_t listed_count = list_component_entity_fields(table->layout.components[at], listed);
            *column++ = (prefab_column){size, listed, listed_count, value_size};
            listed += listed_count;
            size += (size_t)value_size * row_count;
        }
        for (uint32_t chunk = 0; chunk < table->chunk_count; chunk++)
            for (uint32_t row = 0; row < table->chunks[chunk]->count; row++)
                made->entities[made->positions[ecs_chunk_ids(table->chunks[chunk])[row].index]].set = set;
        rows += row_count;
        set++;
    }
    made->allocation = core_api->alloc(size + ECS_COLUMN_ALIGN - 1);
    uintptr_t past = (uintptr_t)made->allocation + ECS_COLUMN_ALIGN - 1;
    made->values = (uint8_t *)(past & ~(uintptr_t)(ECS_COLUMN_ALIGN - 1));

    for (uint32_t position = 0; position < made->count; position++) {
        const ecs_record *record = record_get(closed, made->entities[position].id.index);
        prefab_set *set = &made->sets[made->entities[position].set];
        uint32_t row = set->count++;
        set->entities[row] = position;
        for (uint32_t at = 0; at < set->column_count; at++) {
            const prefab_column *kept = &set->columns[at];
            const char *values = (const char *)record->chunk + record->table->offsets[at];
            memcpy(made->values + kept->offset + (size_t)row * kept->size, values + (size_t)record->row * kept->size,
                   kept->size);
        }
    }
    for (uint32_t i = 0; i < closed->world->table_count; i++) closed->world->tables[i]->has_own_strings = false;
}

static void keep_names(const closing *closed, ecs_prefab *made) {
    size_t size = 0;
    for (uint32_t position = 0; position < made->count; position++) {
        const char *name = closed->names[made->entities[position].id.index];
        if (!name || !*name) continue;
        made->name_count++;
        size += strlen(name) + 1;
    }
    if (!made->name_count) return;
    made->names = core_api->alloc(made->name_count * sizeof *made->names);
    made->texts = core_api->alloc(size);
    prefab_name *kept = made->names;
    uint32_t text = 0;
    for (uint32_t position = 0; position < made->count; position++) {
        const char *name = closed->names[made->entities[position].id.index];
        if (!name || !*name) continue;
        *kept++ = (prefab_name){position, text};
        size_t length = strlen(name) + 1;
        memcpy(made->texts + text, name, length);
        text += (uint32_t)length;
    }
}

void ecs_prefab_list_add(ecs_prefab_list *list, cog_prefab prefab) {
    for (uint32_t i = 0; i < list->count; i++)
        if (list->prefabs[i].id == prefab.id) return;
    if (list->count == list->capacity) {
        list->capacity = list->capacity ? list->capacity * 2 : 4;
        list->prefabs = core_api->realloc(list->prefabs, list->capacity * sizeof *list->prefabs);
    }
    list->prefabs[list->count++] = prefab;
}

// Keeps the prefabs named by the fields of one struct, a component or one inside it.
static void keep_prefabs_named_in(ecs_prefab *made, const cog_field *fields, uint32_t count, const uint8_t *value) {
    for (uint32_t i = 0; i < count; i++) {
        const cog_field *field = &fields[i];
        if (field->kind != COG_FIELD_KIND_PREFAB && field->kind != COG_FIELD_KIND_STRUCT) continue;
        for (uint32_t item = 0; item < field->count; item++) {
            const uint8_t *at = value + field->offset + (size_t)item * field->size;
            if (field->kind == COG_FIELD_KIND_STRUCT) {
                keep_prefabs_named_in(made, field->fields, field->field_count, at);
                continue;
            }
            cog_prefab named;
            memcpy(&named, at, sizeof named);
            if (named.id) ecs_prefab_list_add(&made->named, named);
        }
    }
}

// Keeps the prefabs every value names, the values kept already.
static void keep_named_prefabs(ecs_prefab *made) {
    for (uint32_t i = 0; i < made->set_count; i++) {
        const prefab_set *set = &made->sets[i];
        for (uint32_t at = 0; at < set->column_count; at++) {
            cog_component_desc desc;
            if (!ecs_component_get_desc(set->components[at], &desc)) continue;
            const prefab_column *column = &set->columns[at];
            for (uint32_t row = 0; row < set->count; row++)
                keep_prefabs_named_in(made, desc.fields, desc.field_count,
                                      made->values + column->offset + (size_t)row * column->size);
        }
    }
}

cog_command_buffer ecs_prefab_get_command_buffer(void) {
    ecs_world *world = ecs_world_make();
    world->records_prefab = true;
    return ecs_command_buffer_take(world);
}

cog_prefab ecs_prefab_create(cog_resource res, cog_command_buffer buffer, cog_entity root) {
    return ecs_prefab_close(res, buffer, root, false);
}

cog_prefab ecs_prefab_close(cog_resource res, cog_command_buffer buffer, cog_entity root, bool drops_lost) {
    static const char call[] = "ecs_api->prefab_create";
    cog_arena *arena = core_api->get_thread_arena();
    size_t mark = core_api->arena_mark(arena);
    closing closed = {.drops_lost = drops_lost};
    closed.world = ecs_command_buffer_close(buffer, call, &closed.names);
    if (!closed.world) return (cog_prefab){};
    if (drops_lost) drop_lost_entities(&closed);
    ecs_prefab *made = core_api->alloc_zero(sizeof *made);
    made->hold_count = 1;
    uint64_t handle = 0;
    if (has_own_entities(&closed) && order_entities(&closed, root, made)) {
        keep_values(&closed, made);
        keep_names(&closed, made);
        keep_named_prefabs(made);
        handle = core_api->resource_put(res, &prefab_type, made, COG_RESOURCE_READY, call);
    } else if (core_api->resource_managed(res.id)) {
        // Put first, so that it fails its id only where it could have been created there.
        if (core_api->resource_put(res, &prefab_type, made, COG_RESOURCE_PENDING, call))
            core_api->resource_failed(res.id, made, "%s", closed.why);
    } else {
        free_prefab(made);
        core_api->fail_at_call(call, "%s", closed.why);
    }
    ecs_world_free(closed.world);
    core_api->arena_reset_to(arena, mark);
    return (cog_prefab){handle};
}

void ecs_prefab_destroy(cog_prefab handle) {
    core_api->resource_destroy(handle.id, &prefab_type, "ecs_api->prefab_destroy");
}

// ---- asking

cog_prefab ecs_prefab_get(const char *id) {
    return (cog_prefab){core_api->resource_get(id, &prefab_type, "ecs_api->prefab_get", nullptr).id};
}

cog_resource_state ecs_prefab_get_own_state(cog_prefab handle, const char *call) {
    cog_resource_state state;
    core_api->resource_object(handle.id, &prefab_type, call, &state, nullptr);
    return state;
}

ecs_prefab *ecs_prefab_hold_or_load(cog_prefab handle, const char *call) {
    ecs_prefab *held = ecs_prefab_hold(handle);
    if (held) return held;
    const char *id = core_api->resource_id_of(handle.id);
    if (id) core_api->resource_get(id, &prefab_type, call, nullptr);
    else ecs_prefab_get_own_state(handle, call); // logs a stale one
    return nullptr;
}

const ecs_prefab_list *ecs_prefab_get_named(const ecs_prefab *asked) {
    return &asked->named;
}

// The entity's position in asked, NO_POSITION where it is not one of its entities.
static uint32_t position_get(const ecs_prefab *asked, cog_entity entity) {
    uint32_t position = entity.index < asked->id_count ? asked->positions[entity.index] : NO_POSITION;
    return position != NO_POSITION && cog_entity_equal(asked->entities[position].id, entity) ? position : NO_POSITION;
}

// The position of the first entity of that name from first to before end; NO_POSITION for none.
static uint32_t find_named(const ecs_prefab *asked, uint32_t first, uint32_t end, const char *name) {
    for (uint32_t i = 0; i < asked->name_count; i++) {
        const prefab_name *named = &asked->names[i];
        if (named->entity >= first && named->entity < end && strcmp(asked->texts + named->text, name) == 0)
            return named->entity;
    }
    return NO_POSITION;
}

uint32_t ecs_prefab_find_below(const ecs_prefab *asked, uint32_t position, const char *name) {
    return find_named(asked, position + 1, asked->entities[position].end, name);
}

cog_entity ecs_prefab_find(cog_prefab handle, cog_entity below, const char *name) {
    const ecs_prefab *asked =
        core_api->resource_object(handle.id, &prefab_type, "ecs_api->prefab_find", nullptr, nullptr);
    if (!asked || !name) return (cog_entity){};
    uint32_t found;
    if (cog_entity_equal(below, (cog_entity){})) {
        found = find_named(asked, 0, asked->count, name);
    } else {
        uint32_t position = position_get(asked, below);
        if (position == NO_POSITION) return (cog_entity){};
        found = ecs_prefab_find_below(asked, position, name);
    }
    return found == NO_POSITION ? (cog_entity){} : asked->entities[found].id;
}

// The first of the set's rows whose entity is at position or past it; the set's count where none is.
static uint32_t find_row(const prefab_set *set, uint32_t position) {
    uint32_t row = 0;
    for (uint32_t count = set->count; count > 0;) {
        uint32_t half = count / 2;
        if (set->entities[row + half] < position) {
            row += half + 1;
            count -= half + 1;
        } else {
            count = half;
        }
    }
    return row;
}

const cog_component *ecs_prefab_get_components(const ecs_prefab *asked, uint32_t position, uint32_t *count) {
    const prefab_set *set = &asked->sets[asked->entities[position].set];
    *count = set->column_count;
    return set->components;
}

const void *ecs_prefab_get_value(const ecs_prefab *asked, uint32_t position, cog_component component) {
    const prefab_set *set = &asked->sets[asked->entities[position].set];
    uint32_t at = 0;
    while (at < set->column_count && set->components[at] != component) at++;
    if (at == set->column_count) return nullptr;
    return asked->values + set->columns[at].offset + (size_t)find_row(set, position) * set->columns[at].size;
}

const void *ecs_prefab_read(cog_prefab handle, cog_entity entity, cog_component component) {
    const ecs_prefab *asked =
        core_api->resource_object(handle.id, &prefab_type, "ecs_api->prefab_read", nullptr, nullptr);
    if (!asked) return nullptr;
    uint32_t position = cog_entity_equal(entity, (cog_entity){}) ? 0 : position_get(asked, entity);
    return position == NO_POSITION ? nullptr : ecs_prefab_get_value(asked, position, component);
}

// ---- copies

bool ecs_prefab_find_copied_root(const ecs_prefab *copied, cog_entity from, uint32_t *root_position) {
    *root_position = cog_entity_equal(from, (cog_entity){}) ? 0 : position_get(copied, from);
    return *root_position != NO_POSITION;
}

uint32_t ecs_prefab_get_entity_count(const ecs_prefab *copied, uint32_t root_position) {
    return copied->entities[root_position].end - root_position;
}

const char *ecs_prefab_get_name(const ecs_prefab *copied, uint32_t index, uint32_t *position) {
    if (index >= copied->name_count) return nullptr;
    *position = copied->names[index].entity;
    return copied->texts + copied->names[index].text;
}

void ecs_prefab_lead_entities(const ecs_prefab *copied, cog_component component, void *value,
                              const cog_entity *entities) {
    uint32_t count = list_component_entity_fields(component, nullptr);
    if (!count) return;
    cog_arena *arena = core_api->get_thread_arena();
    size_t mark = core_api->arena_mark(arena);
    entity_field *held = COG_ARENA_ALLOC_ARRAY(arena, entity_field, count);
    list_component_entity_fields(component, held);
    for (uint32_t i = 0; i < count; i++) {
        uint8_t *field = (uint8_t *)value + held[i].offset;
        cog_entity named; // the prefab's own, or none, at index 0, which has NO_POSITION
        memcpy(&named, field, sizeof named);
        uint32_t position = copied->positions[named.index];
        named = position == NO_POSITION ? (cog_entity){} : entities[position];
        memcpy(field, &named, sizeof named);
    }
    core_api->arena_reset_to(arena, mark);
}

void ecs_prefab_fill_part_ids(const ecs_prefab *copied, uint32_t root_position, const cog_entity *entities,
                              const cog_prefab_copies *copies) {
    uint32_t entity_count = ecs_prefab_get_entity_count(copied, root_position);
    for (uint32_t part = 0; part < copies->part_count; part++) {
        // Past the copy's entities for one before the part copied too, and for NO_POSITION.
        uint32_t at = position_get(copied, copies->parts[part]) - root_position;
        if (at >= entity_count) continue;
        for (uint32_t i = 0; i < copies->count; i++)
            copies->part_ids[(size_t)i * copies->part_count + part] = entities[(size_t)i * entity_count + at];
    }
}

// The components of the entity at root_position and those given over them, ascending, in the thread's arena.
static cog_component *merge_root_components(const ecs_prefab *copied, uint32_t root_position,
                                            const cog_component *given, uint32_t given_count, uint32_t *count) {
    const prefab_set *set = &copied->sets[copied->entities[root_position].set];
    cog_component *merged =
        COG_ARENA_ALLOC_ARRAY(core_api->get_thread_arena(), cog_component, set->column_count + given_count);
    *count = ecs_components_merge(set->components, set->column_count, given, given_count, merged);
    return merged;
}

bool ecs_prefab_root_fits(const ecs_prefab *copied, uint32_t root_position, const cog_component *given,
                          uint32_t given_count) {
    cog_arena *arena = core_api->get_thread_arena();
    size_t mark = core_api->arena_mark(arena);
    uint32_t count;
    const cog_component *merged = merge_root_components(copied, root_position, given, given_count, &count);
    bool fits = ecs_row_fits(merged, count);
    core_api->arena_reset_to(arena, mark);
    return fits;
}

// Fills count rows of to, size bytes each, with from's period rows over and over, beginning at its row phase: from
// once around, then what is filled copied after itself, twice as much each time.
static void fill_rows(uint8_t *to, const uint8_t *from, size_t size, uint32_t period, uint32_t phase, uint32_t count) {
    uint32_t filled = period < count ? period : count;
    uint32_t leading = period - phase < filled ? period - phase : filled;
    memcpy(to, from + phase * size, leading * size);
    memcpy(to + leading * size, from, (filled - leading) * size);
    while (filled < count) {
        uint32_t more = filled < count - filled ? filled : count - filled;
        memcpy(to + filled * size, to, more * size);
        filled += more;
    }
}

// Gives count rows of chunk, a chunk of table, from its row first on, just filled from set, strings of their own in place
// of the prefab's; but in the given components, whose values are not the prefab's.
static void copy_own_strings(ecs_table *table, ecs_chunk *chunk, uint32_t first, uint32_t count, const prefab_set *set,
                             const cog_component *given, uint32_t given_count) {
    for (uint32_t i = 0; i < set->column_count; i++) {
        cog_component component = set->components[i];
        if (!ecs_component_has_own_strings(component)) continue;
        uint32_t at = 0;
        while (at < given_count && given[at] != component) at++;
        if (at < given_count) continue;
        uint8_t *values = ecs_chunk_column(table, chunk, component);
        ecs_own_strings_copy(component, values + (size_t)first * set->columns[i].size, count);
    }
}

// Puts period rows of set, from its row first on, into table, once for each copy, one copy after another. With
// is_root they are each copy's root alone, over which goes what the copies are given.
static void put_rows(ecs_world *world, ecs_table *table, const ecs_copies *copies, const prefab_set *set,
                     uint32_t first, uint32_t period, bool is_root) {
    const ecs_prefab *copied = copies->prefab;
    const uint32_t *members = set->entities + first;
    const uint32_t *positions = copied->positions;
    uint32_t root_position = copies->root_position;
    uint32_t entity_count = ecs_prefab_get_entity_count(copied, root_position);
    uint32_t total = period * copies->count;
    for (uint32_t done = 0; done < total;) {
        ecs_chunk *chunk = ecs_chunk_with_room(world, table);
        uint32_t at = chunk->count, count = table->layout.capacity - at;
        if (count > total - done) count = total - done;
        uint32_t phase = done % period;
        const cog_entity *first_copy = copies->entities + (size_t)(done / period) * entity_count;

        const cog_entity *copy = first_copy;
        for (uint32_t i = 0, row = phase; i < count; i++) {
            cog_entity entity = ecs_chunk_ids(chunk)[at + i] = copy[members[row] - root_position];
            ecs_entity_place(world, entity, table, chunk, at + i);
            if (++row == period) row = 0, copy += entity_count;
        }
        for (uint32_t i = 0; i < set->column_count; i++) {
            const prefab_column *column = &set->columns[i];
            size_t size = column->size;
            if (!size) continue;
            uint8_t *values = (uint8_t *)ecs_chunk_column(table, chunk, set->components[i]) + at * size;
            fill_rows(values, copied->values + column->offset + first * size, size, period, phase, count);
            for (uint32_t held = 0; held < column->entity_field_count; held++) {
                uint8_t *field = values + column->entity_fields[held].offset;
                copy = first_copy;
                for (uint32_t j = 0, row = phase; j < count; j++, field += size) {
                    cog_entity named; // the prefab's own, or none
                    memcpy(&named, field, sizeof named);
                    // Past the copy's entities for one left out, before the part or after it, and for none, at index 0,
                    // which has NO_POSITION.
                    uint32_t target = positions[named.index] - root_position;
                    named = target < entity_count ? copy[target] : (cog_entity){};
                    memcpy(field, &named, sizeof named);
                    if (++row == period) row = 0, copy += entity_count;
                }
            }
        }
        const uint8_t *given = copies->values;
        for (uint32_t i = 0; is_root && i < copies->component_count; i++) {
            size_t size = ecs_component_size(copies->components[i]);
            if (!size) continue;
            uint8_t *values = (uint8_t *)ecs_chunk_column(table, chunk, copies->components[i]) + at * size;
            memcpy(values, given + done * size, count * size);
            given += copies->count * size;
        }
        if (copied->has_own_strings)
            copy_own_strings(table, chunk, at, count, set, copies->components, is_root ? copies->component_count : 0);
        chunk->count += count;
        done += count;
    }
}

// put_rows, then the spawn times of the rows it put, where table has any: apart from put_rows,
// whose loop every copy pays for.
static void put_spawned_rows(ecs_world *world, ecs_table *table, const ecs_copies *copies, const prefab_set *set,
                             uint32_t first, uint32_t period, bool is_root) {
    // Where its rows begin: past the last chunk's, if it has room.
    uint32_t at = table->chunk_count ? table->chunk_count - 1 : 0;
    uint32_t row = table->chunk_count ? table->chunks[at]->count : 0;
    put_rows(world, table, copies, set, first, period, is_root);
    for (; table->has_spawn_times && at < table->chunk_count; at++, row = 0)
        ecs_rows_fill_spawn_times(world, table, table->chunks[at], row, table->chunks[at]->count - row, nullptr);
}

void ecs_prefab_put_copies(ecs_world *world, const ecs_copies *copies) {
    const ecs_prefab *copied = copies->prefab;
    cog_arena *arena = core_api->get_thread_arena();
    size_t mark = core_api->arena_mark(arena);
    uint32_t root_component_count;
    const cog_component *root_components =
        merge_root_components(copied, copies->root_position, copies->components, copies->component_count,
                              &root_component_count);
    ecs_table *root_table = ecs_table_get(world, root_components, root_component_count);
    core_api->arena_reset_to(arena, mark);
    // The root is the first row copied of its set, and what it is given may put it in a table of its own.
    uint32_t root_position = copies->root_position, end = copied->entities[root_position].end;
    uint32_t root_set = copied->entities[root_position].set;
    put_spawned_rows(world, root_table, copies, &copied->sets[root_set],
                     find_row(&copied->sets[root_set], root_position), 1, true);
    for (uint32_t i = 0; i < copied->set_count; i++) {
        const prefab_set *set = &copied->sets[i];
        uint32_t first = find_row(set, root_position + 1), past = find_row(set, end);
        if (first == past) continue;
        put_spawned_rows(world, ecs_table_get(world, set->components, set->column_count), copies, set, first,
                         past - first, false);
    }
}
