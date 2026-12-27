// The loader of prefabs' files, "*.prefab.json" (architecture.md, ECS, A prefab's file), in an object file of its own,
// which cog_prefab_loader_register alone brings in. It keeps the core registered as it registers itself.
//
// A file is walked twice: for its entities' numbers, since a field may name one further on, and which checks that it is
// JSON to its end; then for their names and components, recorded as any prefab's are. What is wrong with the file as a
// whole is found between the two and after them, so a third walk, to the entity that is wrong, gives its line.

#include "ecs/builtin/ecs.h"
#include "core/api.h"
#include "cog/json.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

constexpr uint32_t NO_ENTITY = UINT32_MAX;

// A file being loaded. Its entities are told by their place in its array.
typedef struct prefab_file {
    const char *id;
    cog_bytes bytes;
    uint64_t *numbers;       // of each entity in the file
    uint32_t count, capacity;
    uint32_t *places;        // a hash table by number: an entity's place in the array plus 1, 0 for none
    uint32_t place_mask;     // their number less 1, a power of two's
    cog_entity *entities;    // recorded in buffer, one after another
    uint32_t *parents;       // NO_ENTITY for none
    cog_command_buffer buffer;
    cog_component_reading reading;
} prefab_file;

// Gives the reading in, at the entity at index, for cog_json_fail to name its line.
static void open_at_entity(const prefab_file *file, uint32_t index, cog_json *in) {
    *in = cog_json_open(file->bytes);
    cog_json_begin_array(in);
    for (uint32_t i = 0; cog_json_take_item(in) && i < index; i++) cog_json_skip(in);
}

// ---- numbers

// Where number is among the places, or the free one it would take.
static uint32_t *find_place(const prefab_file *file, uint64_t number) {
    uint32_t at = (uint32_t)(number * 0x9e3779b97f4a7c15u >> 32);
    for (;; at++) {
        uint32_t *place = &file->places[at & file->place_mask];
        if (!*place || file->numbers[*place - 1] == number) return place;
    }
}

static void add_number(prefab_file *file, uint64_t number) {
    if (file->count == file->capacity) {
        file->capacity = file->capacity ? file->capacity * 2 : 64;
        file->numbers = core_api->realloc(file->numbers, file->capacity * sizeof *file->numbers);
    }
    file->numbers[file->count++] = number;
}

// Takes the number of the entity that begins.
static void read_number(prefab_file *file, cog_json *in) {
    uint64_t number = 0;
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (!cog_json_is_equal(name, "entity")) {
            cog_json_skip(in);
            continue;
        }
        number = cog_json_read_uint64(in);
        if (!number) cog_json_fail(in, "an entity's number is a whole one from 1");
    }
    if (!number) cog_json_fail(in, "an entity has no number, \"entity\"");
    add_number(file, number);
}

// Takes every entity's number, and finds each one's place.
static void read_numbers(prefab_file *file, cog_json *in) {
    cog_json_begin_array(in);
    while (cog_json_take_item(in)) read_number(file, in);
    if (!cog_json_close(in)) return;
    if (!file->count) cog_json_fail(in, "it has no entity");
    uint32_t place_count = 2;
    while (place_count < 2 * file->count) place_count *= 2;
    file->places = core_api->arena_alloc_zero(core_api->get_thread_arena(), place_count * sizeof *file->places,
                                              alignof(uint32_t));
    file->place_mask = place_count - 1;
    for (uint32_t i = 0; i < file->count; i++) {
        uint32_t *place = find_place(file, file->numbers[i]);
        if (*place) {
            open_at_entity(file, i, in);
            cog_json_fail(in, "a second entity is numbered %" PRIu64, file->numbers[i]);
            return;
        }
        *place = i + 1;
    }
}

// ---- entities

static cog_entity read_entity(void *payload, cog_json *in) {
    const prefab_file *file = payload;
    uint64_t number = cog_json_read_uint64(in);
    uint32_t place = *find_place(file, number);
    if (place) return file->entities[place - 1];
    cog_json_fail(in, "no entity is numbered %" PRIu64, number);
    return (cog_entity){};
}

static void warn(void *payload, cog_json *in, const char *text) {
    const prefab_file *file = payload;
    core_api->log(COG_LOG_WARN, "%s: line %" PRIu32 ": %s", file->id, cog_json_get_line(in), text);
}

// The component a file names, and its description; 0, warned of, for one that no file holds.
static cog_component find_component(prefab_file *file, cog_json *in, cog_json_string name, cog_component_desc *desc) {
    cog_component component = ecs_component_count();
    const char *registered = nullptr;
    for (; component; component--)
        if (ecs_component_info(component, &registered, nullptr) && cog_json_is_equal(name, registered)) break;
    if (component && ecs_component_get_file_desc(component, desc)) return component;
    char text[128];
    snprintf(text, sizeof text, component ? "component \"%.*s\" is not described" : "no component is named \"%.*s\"",
             name.size < 64 ? (int)name.size : 64, name.ptr);
    warn(file, in, text);
    return 0;
}

static void read_name(const prefab_file *file, cog_json *in, uint32_t index) {
    cog_json_string string = cog_json_read_string(in);
    char *name = core_api->arena_alloc(core_api->get_thread_arena(), string.size + 1, 1);
    cog_json_copy_string(in, string, name, string.size + 1);
    ecs_command_buffer_set_entity_name(file->buffer, file->entities[index], name);
}

// The components of one entity as they are read, with room for every one registered.
typedef struct entity_components {
    cog_component *components;
    void **values;
    uint32_t count;
} entity_components;

// Reads the component due, over its default or, where the entity has it already, over what it was given.
static void read_component(prefab_file *file, cog_json *in, cog_json_string name, entity_components *read) {
    cog_component_desc desc;
    cog_component component = find_component(file, in, name, &desc);
    if (!component) {
        cog_json_skip(in);
        return;
    }
    uint32_t at = 0;
    while (at < read->count && read->components[at] != component) at++;
    if (at == read->count) {
        uint32_t size = ecs_component_size(component);
        void *value = core_api->arena_alloc(core_api->get_thread_arena(), size, alignof(max_align_t));
        if (size) memcpy(value, desc.default_value, size);
        read->components[at] = component;
        read->values[at] = value;
        read->count++;
    }
    cog_component_read_json(component, in, read->values[at], &file->reading);
}

// The place of the parent among what an entity was given, NO_ENTITY for none.
static uint32_t find_parent(const prefab_file *file, const entity_components *read) {
    cog_component component;
    const cog_field *field = ecs_parent_field_get(&component);
    for (uint32_t i = 0; field && i < read->count; i++) {
        if (read->components[i] != component) continue;
        cog_entity parent;
        memcpy(&parent, (const uint8_t *)read->values[i] + field->offset, sizeof parent);
        return parent.index ? parent.index - file->entities[0].index : NO_ENTITY;
    }
    return NO_ENTITY;
}

// Records the entity due.
static void read_file_entity(prefab_file *file, cog_json *in, uint32_t index, entity_components *read) {
    cog_json_string name;
    read->count = 0;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "entity")) cog_json_skip(in);
        else if (cog_json_is_equal(name, "name")) read_name(file, in, index);
        else if (cog_json_is_equal(name, "prefab") || cog_json_is_equal(name, "part") || cog_json_is_equal(name, "of"))
            cog_json_fail(in, "\"%.*s\": cog does not copy a prefab into a file's yet", (int)name.size, name.ptr);
        else read_component(file, in, name, read);
    }
    if (in->problem[0]) return;
    if (!ecs_row_fits(read->components, read->count)) {
        open_at_entity(file, index, in);
        cog_json_fail(in, "entity %" PRIu64 "'s components are more than a chunk holds", file->numbers[index]);
        return;
    }
    file->parents[index] = find_parent(file, read);
    ecs_command_buffer_add_components(file->buffer, &file->entities[index], 1, read->components,
                                      (const void *const *)read->values, read->count);
}

static void read_entities(prefab_file *file, cog_json *in) {
    cog_arena *arena = core_api->get_thread_arena();
    uint32_t component_count = ecs_component_count();
    entity_components read = {.components = COG_ARENA_ALLOC_ARRAY(arena, cog_component, component_count),
                              .values = COG_ARENA_ALLOC_ARRAY(arena, void *, component_count)};
    file->entities = COG_ARENA_ALLOC_ARRAY(arena, cog_entity, file->count);
    file->parents = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, file->count);
    // All at once, for the ids that fields name, one after another in the array's order, which siblings keep.
    ecs_command_buffer_create_entities(file->buffer, file->count, nullptr, nullptr, 0, file->entities);
    *in = cog_json_open(file->bytes);
    cog_json_begin_array(in);
    for (uint32_t i = 0; cog_json_take_item(in); i++) {
        size_t mark = core_api->arena_mark(arena);
        read_file_entity(file, in, i, &read);
        core_api->arena_reset_to(arena, mark);
    }
}

// The place of the one entity with no parent; fails in where parents go round or another has none either.
static uint32_t find_root(const prefab_file *file, cog_json *in) {
    // By place, the entity whose climb first passed it, plus 1.
    uint32_t *climbed = core_api->arena_alloc_zero(core_api->get_thread_arena(), file->count * sizeof *climbed,
                                                   alignof(uint32_t));
    uint32_t root = NO_ENTITY;
    for (uint32_t i = 0; i < file->count; i++) {
        uint32_t at = i;
        for (; at != NO_ENTITY && !climbed[at]; at = file->parents[at]) climbed[at] = i + 1;
        if (at != NO_ENTITY && climbed[at] == i + 1) {
            open_at_entity(file, at, in);
            cog_json_fail(in, "entity %" PRIu64 " is below itself: its parents go round", file->numbers[at]);
            return NO_ENTITY;
        }
        if (file->parents[i] != NO_ENTITY) continue;
        if (root != NO_ENTITY) {
            open_at_entity(file, i, in);
            cog_json_fail(in, "entity %" PRIu64 " has no parent, as entity %" PRIu64 " has none: a prefab has one root",
                          file->numbers[i], file->numbers[root]);
            return NO_ENTITY;
        }
        root = i;
    }
    return root;
}

static void load_prefab_file(void *, cog_resource res, const char *id, cog_bytes bytes, cog_bytes, bool) {
    prefab_file file = {.id = id, .bytes = bytes};
    file.reading = (cog_component_reading){.res = res, .payload = &file, .read_entity = read_entity, .warn = warn};
    cog_json in = cog_json_open(bytes);
    read_numbers(&file, &in);
    uint32_t root = NO_ENTITY;
    if (!in.problem[0]) {
        file.buffer = ecs_prefab_get_command_buffer();
        read_entities(&file, &in);
        if (!in.problem[0]) root = find_root(&file, &in);
    }
    if (in.problem[0]) {
        ecs_command_buffer_discard(file.buffer);
        core_api->resource_fail(res, "%s", in.problem);
    } else {
        ecs_prefab_create(res, file.buffer, file.entities[root]);
    }
    core_api->free(file.numbers);
}

void cog_prefab_loader_register(void) {
    core_api->loader_register("*.prefab.json", COG_LOADER_READ_FILE, load_prefab_file, nullptr);
}
