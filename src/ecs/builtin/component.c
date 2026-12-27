// The component registry (architecture.md, ECS, Components), and the components' descriptions (Described components):
// once per process, ids dense from 1 in registration order. Neither registering nor describing is thread-safe, so
// nothing here locks.

#include "ecs/builtin/ecs.h"
#include "core/api.h"

#include <string.h>

typedef struct component {
    const char *name;
    uint32_t size;
    bool is_described;
    cog_component_desc desc; // as component_get_desc gives it
    uint32_t *spawn_times;   // the offsets of its COG_FIELD_SPAWN_TIME items, spawn_time_count of them
    uint32_t spawn_time_count;
    uint32_t *own_strings;   // the offsets of its COG_FIELD_STRING_COPY items, own_string_count of them
    uint32_t own_string_count;
} component;

// By id less 1, their names copied; kept for the life of the process.
static component *registered;
static uint32_t registered_count, registered_capacity;
uint8_t *ecs_component_marks;

// The component one of whose fields is the parent, 0 until one is described.
static cog_component parent_component;

static component *component_of(cog_component id) {
    return id && id <= registered_count ? &registered[id - 1] : nullptr;
}

uint32_t ecs_component_count(void) {
    return registered_count;
}

uint32_t ecs_component_size(cog_component id) {
    const component *found = component_of(id);
    return found ? found->size : 0;
}

const cog_field *ecs_parent_field_get(cog_component *id) {
    *id = parent_component;
    if (!parent_component) return nullptr;
    const cog_field *field = component_of(parent_component)->desc.fields;
    while (!field->is_parent) field++;
    return field;
}

const uint32_t *ecs_component_get_spawn_times(cog_component id, uint32_t *count) {
    const component *found = component_of(id);
    *count = found ? found->spawn_time_count : 0;
    return found ? found->spawn_times : nullptr;
}

const uint32_t *ecs_component_get_own_strings(cog_component id, uint32_t *count) {
    const component *found = component_of(id);
    *count = found ? found->own_string_count : 0;
    return found ? found->own_strings : nullptr;
}

// The names a prefab's file uses beside components' names.
static bool is_file_name(const char *name) {
    static const char *const names[] = {"entity", "name", "prefab", "part", "of"};
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (strcmp(name, names[i]) == 0) return true;
    return false;
}

cog_component ecs_component_register(const char *name, uint32_t size) {
    static const char call[] = "ecs_api->component_register";
    if (!name || !*name) {
        core_api->fail_at_call(call, "name is %s", name ? "empty" : "NULL");
        return 0;
    }
    if (is_file_name(name)) {
        core_api->fail_at_call(call, "\"%s\" is a name prefabs' files use", name);
        return 0;
    }
    for (cog_component id = 1; id <= ecs_component_count(); id++) {
        if (strcmp(component_of(id)->name, name) == 0) {
            core_api->fail_at_call(call, "\"%s\" is registered already, as component %u", name, id);
            return 0;
        }
    }
    if (size > ECS_COMPONENT_MAX_SIZE) {
        core_api->fail_at_call(call, "\"%s\"'s size %u is more than a chunk holds, %u", name, size, ECS_COMPONENT_MAX_SIZE);
        return 0;
    }
    if (registered_count == registered_capacity) {
        registered_capacity = registered_capacity ? registered_capacity * 2 : 32;
        registered = core_api->realloc(registered, registered_capacity * sizeof *registered);
        ecs_component_marks = core_api->realloc(ecs_component_marks, registered_capacity + 1); // by id, 0 none's
    }
    size_t length = strlen(name) + 1;
    registered[registered_count++] = (component){.name = memcpy(core_api->alloc(length), name, length), .size = size};
    ecs_component_marks[registered_count] = 0;
    return ecs_component_count();
}

bool ecs_component_info(cog_component id, const char **name, uint32_t *size) {
    const component *found = component_of(id);
    if (!found) {
        if (id) core_api->fail_at_call("ecs_api->component_info", "component %u is not registered", id);
        return false;
    }
    if (name) *name = found->name;
    if (size) *size = found->size;
    return true;
}

static const char describe_call[] = "ecs_api->component_describe";

static bool fail_same_name(const component *owner, const char *name) {
    core_api->fail_at_call(describe_call, "\"%s\" has two fields named \"%s\"", owner->name, name);
    return false;
}

// Whose rows a table's are.
typedef enum table_place { TABLE_MAIN, TABLE_NESTED, TABLE_FORM } table_place;

static bool has_valid_rows(const component *owner, uint32_t size, const cog_field *fields, uint32_t count,
                           table_place place);

// Whether the form of a field of owner's has what a file needs, its table's rows valid too, but not the forms of those,
// which may be this one again.
static bool has_valid_form(const component *owner, const cog_field *field, table_place place) {
    const cog_resource_form *form = field->form;
    if (!form) return true;
    if (!form->label || !form->make || !form->read || !form->size) {
        core_api->fail_at_call(describe_call, "\"%s\"'s \"%s\" has a form without its label, make, read or size",
                               owner->name, field->name);
        return false;
    }
    return place == TABLE_FORM || has_valid_rows(owner, form->size, form->fields, form->field_count, TABLE_FORM);
}

// Whether each row of a table of owner's, of a struct inside it or of a form, lies within size bytes, has a name of its
// own and is the parent only where that may be, one entity in the main table; fails where one does not.
static bool has_valid_rows(const component *owner, uint32_t size, const cog_field *fields, uint32_t count,
                           table_place place) {
    for (uint32_t i = 0; i < count; i++) {
        const cog_field *field = &fields[i];
        if (!field->name || !*field->name) {
            core_api->fail_at_call(describe_call, "a field of \"%s\", row %u, has no name", owner->name, i);
            return false;
        }
        uint64_t field_size = (uint64_t)field->size * field->count;
        if (!field_size || field->offset + field_size > size) {
            core_api->fail_at_call(describe_call, "\"%s\"'s \"%s\", %u of %u bytes at %u, is not within its %u bytes",
                                   owner->name, field->name, field->count, field->size, field->offset, size);
            return false;
        }
        if (field->is_parent && (place != TABLE_MAIN || field->kind != COG_FIELD_KIND_ENTITY || field->count != 1)) {
            core_api->fail_at_call(describe_call, "\"%s\"'s \"%s\" cannot be the parent, which is one entity in the "
                                                  "main table, by itself", owner->name, field->name);
            return false;
        }
        const component *parent = field->is_parent ? component_of(parent_component) : nullptr;
        for (uint32_t j = 0; j < i; j++) {
            if (strcmp(fields[j].name, field->name) == 0) return fail_same_name(owner, field->name);
            if (field->is_parent && fields[j].is_parent) parent = owner;
        }
        if (parent) {
            core_api->fail_at_call(describe_call, "\"%s\"'s \"%s\" is a second parent, after \"%s\"'s", owner->name,
                                   field->name, parent->name);
            return false;
        }
        if (field->kind == COG_FIELD_KIND_STRUCT &&
            !has_valid_rows(owner, field->size, field->fields, field->field_count,
                            place == TABLE_FORM ? TABLE_FORM : TABLE_NESTED))
            return false;
        if (!has_valid_form(owner, field, place)) return false;
    }
    return true;
}

// Lists the offsets of a table's items of kind, those in its arrays and nested structs too, the table's struct base bytes
// into its component, after the first count of offsets, or only counts them where offsets is NULL. Gives count with them.
static uint32_t list_items(const cog_field *fields, uint32_t field_count, cog_field_kind kind, uint32_t base,
                           uint32_t *offsets, uint32_t count) {
    for (uint32_t i = 0; i < field_count; i++) {
        const cog_field *field = &fields[i];
        if (field->kind != kind && field->kind != COG_FIELD_KIND_STRUCT) continue;
        for (uint32_t item = 0; item < field->count; item++) {
            uint32_t offset = base + field->offset + item * field->size;
            if (field->kind == COG_FIELD_KIND_STRUCT) {
                count = list_items(field->fields, field->field_count, kind, offset, offsets, count);
                continue;
            }
            if (offsets) offsets[count] = offset;
            count++;
        }
    }
    return count;
}

static uint32_t list_spawn_times(const cog_component_desc *desc, uint32_t *offsets) {
    return list_items(desc->fields, desc->field_count, COG_FIELD_KIND_SPAWN_TIME, 0, offsets, 0);
}

// Of both of desc's tables.
static uint32_t list_own_strings(const cog_component_desc *desc, uint32_t *offsets) {
    uint32_t count = list_items(desc->fields, desc->field_count, COG_FIELD_KIND_STRING_COPY, 0, offsets, 0);
    return list_items(desc->inspected, desc->inspected_count, COG_FIELD_KIND_STRING_COPY, 0, offsets, count);
}

bool ecs_component_describe(cog_component id, const cog_component_desc *desc) {
    component *found = component_of(id);
    if (!found) {
        core_api->fail_at_call(describe_call, "component %u is not registered", id);
        return false;
    }
    if (!desc || found->is_described) {
        core_api->fail_at_call(describe_call, desc ? "\"%s\" is described already" : "\"%s\"'s desc is NULL",
                               found->name);
        return false;
    }
    if (!has_valid_rows(found, found->size, desc->fields, desc->field_count, TABLE_MAIN) ||
        !has_valid_rows(found, found->size, desc->inspected, desc->inspected_count, TABLE_NESTED))
        return false;
    for (uint32_t i = 0; i < desc->field_count; i++)
        for (uint32_t j = 0; j < desc->inspected_count; j++)
            if (strcmp(desc->fields[i].name, desc->inspected[j].name) == 0)
                return fail_same_name(found, desc->fields[i].name);

    uint32_t own_string_count = list_own_strings(desc, nullptr);
    if (own_string_count && __atomic_load_n(&ecs_component_marks[id], __ATOMIC_RELAXED)) {
        core_api->fail_at_call(describe_call, "\"%s\" has a string of the entity's own, and a command named it before "
                                              "it was described", found->name);
        return false;
    }
    if (own_string_count) {
        found->own_strings = core_api->alloc(own_string_count * sizeof *found->own_strings);
        found->own_string_count = list_own_strings(desc, found->own_strings);
        ecs_component_marks[id] = ECS_COMPONENT_HAS_OWN_STRINGS;
    }

    for (uint32_t i = 0; i < desc->field_count; i++)
        if (desc->fields[i].is_parent) parent_component = id;
    found->is_described = true;
    found->desc = *desc;
    found->spawn_time_count = list_spawn_times(desc, nullptr);
    if (found->spawn_time_count) {
        found->spawn_times = core_api->alloc(found->spawn_time_count * sizeof *found->spawn_times);
        list_spawn_times(desc, found->spawn_times);
    }
    if (!found->size) found->desc.default_value = nullptr;
    else if (!desc->default_value)
        // Not alloc_zero, through which core's own file would keep the core there is before a game wraps it, as scene
        // and ui describe their components while the builtins are composed.
        found->desc.default_value = memset(core_api->alloc(found->size), 0, found->size);
    return true;
}

bool ecs_component_get_desc(cog_component id, cog_component_desc *desc) {
    const component *found = component_of(id);
    if (!found && id) core_api->fail_at_call("ecs_api->component_get_desc", "component %u is not registered", id);
    if (!found || !found->is_described) return false;
    *desc = found->desc;
    return true;
}
