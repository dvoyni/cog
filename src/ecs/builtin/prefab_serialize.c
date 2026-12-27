// cog_prefab_serialize, a prefab written as its file's JSON (architecture.md, ECS, A prefab's file), in an object file
// of its own, for its callers alone. What it writes is what component_json.c and prefab_file.c read.
//
// An entity is written from its number, its name and its components' values, and what it names by a function that
// numbers entities, so nothing of that needs a prefab.

#include "ecs/builtin/ecs.h"
#include "core/api.h"
#include "cog/json.h"

#include <float.h>
#include <inttypes.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// What every entity of a file is written with, and the one being written, for warnings.
typedef struct entity_writing {
    cog_json_writer *out;
    uint64_t (*get_number)(const void *payload, cog_entity entity); // in the file, 0 for one not there
    const void *payload;
    uint64_t number;
    const char *name;      // NULL for none
    const char *component; // the name of the one being written
} entity_writing;

// Warns of what is written otherwise than it is in a field of the entity being written.
static void warn(const entity_writing *with, const cog_field *field, const char *what) {
    const char *name = with->name;
    core_api->log(COG_LOG_WARN, "cog_prefab_serialize: entity %" PRIu64 "%s%.64s%s: %s's \"%s\" %s", with->number,
                  name ? " \"" : "", name ? name : "", name ? "\"" : "", with->component, field->name, what);
}

// ---- values, each of one item, whose name is NULL in an array

// The number, or the nearest JSON has: 0 for NaN, and the largest of its type, most, for an infinity.
static double make_finite(const entity_writing *with, const cog_field *field, double value, double most) {
    if (isfinite(value)) return value;
    warn(with, field, isnan(value) ? "is NaN, which JSON lacks, written as 0"
                                   : "is infinite, which JSON lacks, written as the largest number");
    return isnan(value) ? 0 : copysign(most, value);
}

static void write_float(const entity_writing *with, const cog_field *field, const char *name, float value) {
    cog_json_write_float(with->out, name, (float)make_finite(with, field, value, FLT_MAX));
}

static void write_enum(const entity_writing *with, const cog_field *field, const char *name, uint64_t value) {
    if (value < field->name_count && field->names[value])
        cog_json_write_string(with->out, name, field->names[value]);
    else
        cog_json_write_uint64(with->out, name, value);
}

static void write_bits(const entity_writing *with, const cog_field *field, const char *name, uint64_t bits) {
    cog_json_writer_begin_array(with->out, name);
    for (uint32_t bit = 0; bit < 64; bit++) {
        uint64_t value = UINT64_C(1) << bit;
        if (!(bits & value)) continue;
        if (bit < field->name_count && field->names[bit])
            cog_json_write_string(with->out, nullptr, field->names[bit]);
        else
            cog_json_write_uint64(with->out, nullptr, value);
    }
    cog_json_writer_end_array(with->out);
}

static void write_color(const entity_writing *with, const char *name, cog_color color) {
    char text[sizeof "#ffcc00ff"];
    int length = snprintf(text, sizeof text, "#%02x%02x%02x", color.r, color.g, color.b);
    if (color.a != 255) snprintf(text + length, sizeof text - (size_t)length, "%02x", color.a);
    cog_json_write_string(with->out, name, text);
}

static void write_fields(const entity_writing *with, const cog_field *fields, uint32_t field_count,
                         const uint8_t *value);

// Writes what the resource is made from; false, with nothing written, where its form cannot tell.
static bool write_form(const entity_writing *with, const cog_resource_form *form, const char *name, uint64_t resource) {
    cog_arena *arena = core_api->get_thread_arena();
    size_t mark = core_api->arena_mark(arena);
    void *value = core_api->arena_alloc_zero(arena, form->size, alignof(max_align_t));
    bool is_read = form->read(form->payload, resource, value);
    if (is_read) {
        cog_json_writer_begin_object(with->out, name);
        write_fields(with, form->fields, form->field_count, value);
        cog_json_writer_end_object(with->out);
    }
    core_api->arena_reset_to(arena, mark);
    return is_read;
}

static void write_resource(const entity_writing *with, const cog_field *field, const char *name, uint64_t resource) {
    if (resource && field->form && write_form(with, field->form, name, resource)) return;
    const char *id = resource ? core_api->resource_id_of(resource) : nullptr;
    if (resource && !id) warn(with, field, "is a resource with no id, written as null");
    cog_json_write_string(with->out, name, id);
}

static void write_item(const entity_writing *with, const cog_field *field, const char *name, const uint8_t *at) {
    cog_json_writer *out = with->out;
    uint32_t float_count = ecs_field_get_float_count(field);
    if (float_count) {
        cog_json_writer_begin_array(out, name);
        for (uint32_t i = 0; i < float_count; i++) write_float(with, field, nullptr, ((const float *)at)[i]);
        cog_json_writer_end_array(out);
        return;
    }
    uint64_t whole = 0; // its low bytes are the item's, as they are read
    if (field->size <= sizeof whole) memcpy(&whole, at, field->size);
    switch ((cog_field_kind)field->kind) {
    case COG_FIELD_KIND_STRUCT:
        cog_json_writer_begin_object(out, name);
        write_fields(with, field->fields, field->field_count, at);
        cog_json_writer_end_object(out);
        return;
    case COG_FIELD_KIND_FLOAT: write_float(with, field, name, *(const float *)at); return;
    case COG_FIELD_KIND_DOUBLE:
        cog_json_write_double(out, name, make_finite(with, field, *(const double *)at, DBL_MAX));
        return;
    case COG_FIELD_KIND_COLOR: write_color(with, name, *(const cog_color *)at); return;
    case COG_FIELD_KIND_BOOL: cog_json_write_bool(out, name, *(const bool *)at); return;
    case COG_FIELD_KIND_ENTITY: {
        uint64_t number = with->get_number(with->payload, *(const cog_entity *)at);
        if (number) cog_json_write_uint64(out, name, number);
        else cog_json_write_null(out, name);
        return;
    }
    case COG_FIELD_KIND_INT8:
    case COG_FIELD_KIND_INT16:
    case COG_FIELD_KIND_INT32:
    case COG_FIELD_KIND_INT64: {
        uint32_t unused_bits = 64 - 8 * field->size;
        cog_json_write_int64(out, name, (int64_t)(whole << unused_bits) >> unused_bits);
        return;
    }
    case COG_FIELD_KIND_UINT8:
    case COG_FIELD_KIND_UINT16:
    case COG_FIELD_KIND_UINT32:
    case COG_FIELD_KIND_UINT64: cog_json_write_uint64(out, name, whole); return;
    case COG_FIELD_KIND_ENUM: write_enum(with, field, name, whole); return;
    case COG_FIELD_KIND_BITS: write_bits(with, field, name, whole); return;
    case COG_FIELD_KIND_RESOURCE:
    case COG_FIELD_KIND_PREFAB: write_resource(with, field, name, whole); return;
    case COG_FIELD_KIND_STRING_REF:
    case COG_FIELD_KIND_STRING_COPY: cog_json_write_string(out, name, *(const char *const *)at); return;
    default: return; // a math type, written above, and a spawn time, which write_fields leaves out
    }
}

// ---- fields, components and entities

// Writes every field of a component, of a struct inside one or of a form, but a spawn time, into the object that is
// open.
static void write_fields(const entity_writing *with, const cog_field *fields, uint32_t field_count,
                         const uint8_t *value) {
    for (uint32_t i = 0; i < field_count; i++) {
        const cog_field *field = &fields[i];
        const uint8_t *at = value + field->offset;
        if (field->kind == COG_FIELD_KIND_SPAWN_TIME) continue;
        if (field->count == 1) {
            write_item(with, field, field->name, at);
            continue;
        }
        cog_json_writer_begin_array(with->out, field->name);
        for (uint32_t item = 0; item < field->count; item++, at += field->size) write_item(with, field, nullptr, at);
        cog_json_writer_end_array(with->out);
    }
}

// Writes an entity of that number and name, NULL for none, and of its count components those that a file holds. values
// has each one's, any for a tag.
static void write_entity(entity_writing *with, uint64_t number, const char *name, const cog_component *components,
                         const void *const *values, uint32_t count) {
    with->number = number;
    with->name = name;
    cog_json_writer_begin_object(with->out, nullptr);
    cog_json_write_uint64(with->out, "entity", number);
    if (name) cog_json_write_string(with->out, "name", name);
    for (uint32_t i = 0; i < count; i++) {
        cog_component_desc desc;
        if (!ecs_component_get_file_desc(components[i], &desc)) continue;
        ecs_component_info(components[i], &with->component, nullptr);
        cog_json_writer_begin_object(with->out, with->component);
        write_fields(with, desc.fields, desc.field_count, values[i]);
        cog_json_writer_end_object(with->out);
    }
    cog_json_writer_end_object(with->out);
}

// ---- a prefab

// An entity's number is its position in tree order, from 1; the position of one not there, UINT32_MAX, comes round to
// 0.
static uint64_t get_prefab_number(const void *payload, cog_entity entity) {
    return ecs_prefab_get_position(payload, entity) + 1;
}

static void write_prefab(const ecs_prefab *prefab, cog_json_writer *out) {
    cog_arena *arena = core_api->get_thread_arena();
    entity_writing with = {.out = out, .get_number = get_prefab_number, .payload = prefab};
    uint32_t entity_count = ecs_prefab_get_entity_count(prefab, 0), name_index = 0, named = UINT32_MAX;
    const char *name = ecs_prefab_get_name(prefab, 0, &named); // the next one, of the entity at named
    cog_json_writer_begin_array(out, nullptr);
    for (uint32_t position = 0; position < entity_count; position++) {
        size_t mark = core_api->arena_mark(arena);
        uint32_t count;
        const cog_component *components = ecs_prefab_get_components(prefab, position, &count);
        const void **values = COG_ARENA_ALLOC_ARRAY(arena, const void *, count);
        for (uint32_t i = 0; i < count; i++) values[i] = ecs_prefab_get_value(prefab, position, components[i]);
        bool is_named = name && named == position;
        write_entity(&with, (uint64_t)position + 1, is_named ? name : nullptr, components, values, count);
        if (is_named) name = ecs_prefab_get_name(prefab, ++name_index, &named);
        core_api->arena_reset_to(arena, mark);
    }
    cog_json_writer_end_array(out);
}

// Copies a file's JSON, which has no spaces, into text for a person to read and to compare: a line for each entity,
// with its number and name, and one for each of its components, more where it is long. Returns its size but for the
// terminator, and only counts it where text is NULL.
static size_t lay_out(const char *json, char *text) {
    constexpr size_t LONG_LINE = 100;              // past it, a component's next field begins another
    static const char name_field[] = "\"name\":"; // no component is called so
    size_t size = 0, line_start = 0;
    uint32_t depth = 0;
    bool is_in_string = false, is_escaped = false;
    for (const char *at = json; *at; at++) {
        const char *before = "", *after = "";
        if (*at == '"' && !is_escaped) is_in_string = !is_in_string;
        is_escaped = is_in_string && *at == '\\' && !is_escaped;
        if (is_in_string) {
        } else if (*at == '[' || *at == '{') {
            if (++depth == 1) after = "\n  ";
        } else if (*at == ']' || *at == '}') {
            if (--depth == 0) before = after = "\n";
        } else if (*at == ',' && depth == 1) {
            after = "\n  ";
        } else if (*at == ',' && depth == 2 && strncmp(at + 1, name_field, sizeof name_field - 1) != 0) {
            after = "\n   ";
        } else if (*at == ',' && depth == 3 && size - line_start > LONG_LINE) {
            after = "\n    ";
        } else if (*at == ',' || *at == ':') {
            after = " ";
        }
        size_t before_size = strlen(before), after_size = strlen(after);
        if (text) {
            memcpy(text + size, before, before_size);
            text[size + before_size] = *at;
            memcpy(text + size + before_size + 1, after, after_size);
        }
        size += before_size + 1;
        if (*after == '\n') line_start = size + 1;
        size += after_size;
    }
    if (text) text[size] = '\0';
    return size;
}

char *cog_prefab_serialize(cog_prefab prefab) {
    ecs_prefab *held = ecs_prefab_hold(prefab);
    if (!held) {
        const char *id = core_api->resource_id_of(prefab.id);
        if (id) core_api->fail_at_call("cog_prefab_serialize", "\"%s\" is not loaded, or failed", id);
        else core_api->fail_at_call("cog_prefab_serialize", "the prefab is {0} or destroyed");
        return nullptr;
    }
    cog_json_writer out = {};
    write_prefab(held, &out);
    ecs_prefab_release(held);
    char *text = core_api->alloc(lay_out(out.ptr, nullptr) + 1);
    lay_out(out.ptr, text);
    core_api->free(out.ptr);
    return text;
}
