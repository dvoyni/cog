// An entity written as JSON from its number, its name and its components' values, or one component's alone
// (architecture.md, ECS, A prefab's file and A world's save), in an object file of its own, which cog_prefab_serialize,
// cog_component_write_json and cog_world_write_json bring. What it writes is what component_json.c and prefab_file.c
// read.
//
// What an entity names is written by a function that numbers entities, so nothing here needs a prefab or a world.

#include "ecs/builtin/ecs.h"
#include "core/api.h"
#include "cog/json.h"

#include <float.h>
#include <inttypes.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// Warns of what is written otherwise than it is in a field of the entity being written.
[[gnu::format(printf, 3, 4)]]
static void warn(const ecs_entity_writing *with, const cog_field *field, const char *fmt, ...) {
    char what[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(what, sizeof what, fmt, args);
    va_end(args);
    const char *name = with->name;
    core_api->log(COG_LOG_WARN, "%s: entity %" PRIu64 "%s%.64s%s: %s's \"%s\" %s", with->call, with->number,
                  name ? " \"" : "", name ? name : "", name ? "\"" : "", with->component, field->name, what);
}

// ---- values, each of one item, whose name is NULL in an array

// The number, or the nearest JSON has: 0 for NaN, and the largest of its type, most, for an infinity.
static double make_finite(const ecs_entity_writing *with, const cog_field *field, double value, double most) {
    if (isfinite(value)) return value;
    if (isnan(value)) warn(with, field, "is NaN, which JSON lacks, written as 0");
    else warn(with, field, "is infinite, which JSON lacks, written as the largest number");
    return isnan(value) ? 0 : copysign(most, value);
}

// Shows a number that JSON lacks to one who looks, by its name; false, with nothing written, for any other.
static bool show_non_finite(const ecs_entity_writing *with, const char *name, double value) {
    if (!with->shown || isfinite(value)) return false;
    cog_json_write_string(with->out, name, isnan(value) ? "NaN" : value > 0 ? "Infinity" : "-Infinity");
    return true;
}

static void write_float(const ecs_entity_writing *with, const cog_field *field, const char *name, float value) {
    if (show_non_finite(with, name, value)) return;
    cog_json_write_float(with->out, name, (float)make_finite(with, field, value, FLT_MAX));
}

static void write_enum(const ecs_entity_writing *with, const cog_field *field, const char *name, uint64_t value) {
    if (value < field->name_count && field->names[value])
        cog_json_write_string(with->out, name, field->names[value]);
    else
        cog_json_write_uint64(with->out, name, value);
}

static void write_bits(const ecs_entity_writing *with, const cog_field *field, const char *name, uint64_t bits) {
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

static void write_color(const ecs_entity_writing *with, const char *name, cog_color color) {
    char text[sizeof "#ffcc00ff"];
    int length = snprintf(text, sizeof text, "#%02x%02x%02x", color.r, color.g, color.b);
    if (color.a != 255) snprintf(text + length, sizeof text - (size_t)length, "%02x", color.a);
    cog_json_write_string(with->out, name, text);
}

static void write_fields(const ecs_entity_writing *with, const cog_field *fields, uint32_t field_count,
                         const uint8_t *value);

// Writes what the resource is made from; false, with nothing written, where its form cannot tell.
static bool write_form(const ecs_entity_writing *with, const cog_resource_form *form, const char *name,
                       uint64_t resource) {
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

// Writes a resource with no id into a save, in place where its form tells all of it, else as null: with a warning, or,
// inside another resource written in place, telling that one that it is not whole.
static void write_unnamed_resource(const ecs_entity_writing *with, const cog_field *field, const char *name,
                                   uint64_t resource) {
    size_t size_before = with->out->size;
    const cog_field *lost = nullptr; // what is inside it, or itself, that cannot be written
    ecs_entity_writing in_place = *with;
    in_place.lost = &lost;
    if (!field->form || !write_form(&in_place, field->form, name, resource)) lost = field;
    if (!lost) return;
    if (with->lost) { // the outermost takes back what is written of it
        *with->lost = lost;
        return;
    }
    with->out->size = size_before; // an object written whole leaves nothing else changed
    if (lost == field)
        warn(with, field, "is a resource with no id, written as null");
    else
        warn(with, field, "is made with a resource that has no id, its \"%s\", so all of it is written as null: give "
                          "that one an id by a loader", lost->name);
    cog_json_write_null(with->out, name);
}

static void write_resource(const ecs_entity_writing *with, const cog_field *field, const char *name,
                           uint64_t resource) {
    if (resource && !with->is_save && field->form && write_form(with, field->form, name, resource)) return;
    const char *id = resource ? core_api->resource_id_of(resource) : nullptr;
    if (resource && !id && with->is_save) {
        write_unnamed_resource(with, field, name, resource);
        return;
    }
    if (resource && !id && with->shown) {
        char number[sizeof "0x0000000100000005"]; // as cog's log writes it
        snprintf(number, sizeof number, "0x%016" PRIx64, resource);
        cog_json_write_string(with->out, name, number);
        return;
    }
    if (resource && !id) warn(with, field, "is a resource with no id, written as null");
    cog_json_write_string(with->out, name, id);
}

static void write_entity(const ecs_entity_writing *with, const cog_field *field, const char *name, cog_entity entity) {
    if (with->shown) {
        if (entity.index || entity.generation) with->shown->write_entity(with->shown->payload, with->out, name, entity);
        else cog_json_write_null(with->out, name);
        return;
    }
    uint64_t number = with->get_number(with->payload, field, entity);
    if (number) cog_json_write_uint64(with->out, name, number);
    else cog_json_write_null(with->out, name);
}

static void write_item(const ecs_entity_writing *with, const cog_field *field, const char *name, const uint8_t *at) {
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
        if (show_non_finite(with, name, *(const double *)at)) return;
        cog_json_write_double(out, name, make_finite(with, field, *(const double *)at, DBL_MAX));
        return;
    case COG_FIELD_KIND_COLOR: write_color(with, name, *(const cog_color *)at); return;
    case COG_FIELD_KIND_BOOL: cog_json_write_bool(out, name, *(const bool *)at); return;
    case COG_FIELD_KIND_ENTITY: write_entity(with, field, name, *(const cog_entity *)at); return;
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
    case COG_FIELD_KIND_SPAWN_TIME: write_float(with, field, name, with->time - *(const float *)at); return;
    default: return; // a math type, written above
    }
}

// ---- fields, components and entities

// Writes every field of a component, of a struct inside one or of a form, into the object that is open: a spawn
// time but in a prefab's file.
static void write_fields(const ecs_entity_writing *with, const cog_field *fields, uint32_t field_count,
                         const uint8_t *value) {
    for (uint32_t i = 0; i < field_count; i++) {
        const cog_field *field = &fields[i];
        const uint8_t *at = value + field->offset;
        if (field->kind == COG_FIELD_KIND_SPAWN_TIME && !with->is_save && !with->shown) continue;
        if (field->count == 1) {
            write_item(with, field, field->name, at);
            continue;
        }
        cog_json_writer_begin_array(with->out, field->name);
        for (uint32_t item = 0; item < field->count; item++, at += field->size) write_item(with, field, nullptr, at);
        cog_json_writer_end_array(with->out);
    }
}

bool ecs_component_write_fields(const ecs_entity_writing *with, const char *name, const cog_field *fields,
                                uint32_t field_count, const void *value) {
    uint32_t depth = with->out->depth;
    cog_json_writer_begin_object(with->out, name);
    if (with->out->depth == depth) return false; // refused, saying why
    write_fields(with, fields, field_count, value);
    cog_json_writer_end_object(with->out);
    return true;
}

void ecs_entity_write_json(ecs_entity_writing *with, uint64_t number, const char *name,
                           const cog_component *components, const void *const *values, uint32_t count) {
    with->number = number;
    with->name = name;
    cog_json_writer_begin_object(with->out, nullptr);
    cog_json_write_uint64(with->out, "entity", number);
    if (name) cog_json_write_string(with->out, "name", name);
    for (uint32_t i = 0; i < count; i++) {
        cog_component_desc desc;
        if (!ecs_component_get_file_desc(components[i], &desc)) continue;
        ecs_component_info(components[i], &with->component, nullptr);
        ecs_component_write_fields(with, with->component, desc.fields, desc.field_count, values[i]);
    }
    cog_json_writer_end_object(with->out);
}
