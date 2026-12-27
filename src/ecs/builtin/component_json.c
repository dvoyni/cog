// cog_component_read_json, one component's value read from JSON by its description (architecture.md, ECS, Described
// components and A prefab's file), in an object file of its own: the loader of prefabs' files calls it, and so may a
// loader of another format, in a game that leaves that one out.

#include "ecs/builtin/ecs.h"
#include "core/api.h"
#include "cog/json.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// What every value of a component is read with.
typedef struct value_reading {
    cog_json *in;
    cog_component_reading *reading;
    const char *component; // its name
    bool is_in_form;       // it is what a resource is made from, whose strings last until it is made
} value_reading;

// What a file wrote as a name, cut to fit a message.
#define NAME_FORMAT "\"%.*s\""
#define NAME_ARGS(name) (name).size < 64 ? (int)(name).size : 64, (name).ptr

[[gnu::format(printf, 2, 3)]] static void warn(const value_reading *with, const char *fmt, ...) {
    char text[COG_JSON_PROBLEM_SIZE];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    with->reading->warn(with->reading->payload, with->in, text);
}

// ---- values, each of one item

// Reads a whole number that size bytes hold.
static uint64_t read_whole_number(cog_json *in, uint32_t size, bool is_signed) {
    uint32_t unused_bits = 64 - 8 * size;
    if (!is_signed) {
        uint64_t value = cog_json_read_uint64(in), most = UINT64_MAX >> unused_bits;
        if (value > most) cog_json_fail(in, "expected a whole number from 0 to %" PRIu64, most);
        return value;
    }
    int64_t value = cog_json_read_int64(in), most = INT64_MAX >> unused_bits;
    if (value > most || value < -most - 1)
        cog_json_fail(in, "expected a whole number from %" PRId64 " to %" PRId64, -most - 1, most);
    return (uint64_t)value;
}

// The index of the name due among a field's; its name_count, failing the reading, where it has none such.
static uint32_t read_name(const value_reading *with, const cog_field *field) {
    cog_json_string name = cog_json_read_string(with->in);
    uint32_t index = 0;
    while (index < field->name_count && !(field->names[index] && cog_json_is_equal(name, field->names[index]))) index++;
    if (index == field->name_count)
        cog_json_fail(with->in, "%s's \"%s\" has no value " NAME_FORMAT, with->component, field->name, NAME_ARGS(name));
    return index;
}

static uint64_t read_enum(const value_reading *with, const cog_field *field) {
    if (cog_json_get_type(with->in) != COG_JSON_NUMBER) return read_name(with, field);
    // An enum's type may be signed or not, which its description does not tell.
    cog_json unsigned_reading = *with->in;
    uint64_t value = read_whole_number(&unsigned_reading, field->size, false);
    if (unsigned_reading.problem[0]) return read_whole_number(with->in, field->size, true);
    *with->in = unsigned_reading;
    return value;
}

static uint64_t read_bits(const value_reading *with, const cog_field *field) {
    uint64_t bits = 0;
    cog_json_begin_array(with->in);
    while (cog_json_take_item(with->in)) {
        if (cog_json_get_type(with->in) == COG_JSON_NUMBER) {
            bits |= read_whole_number(with->in, field->size, false);
            continue;
        }
        uint32_t bit = read_name(with, field);
        if (bit < 8 * field->size) bits |= UINT64_C(1) << bit;
    }
    return bits;
}

// Reads an array of exactly count numbers.
static void read_floats(cog_json *in, float *floats, uint32_t count) {
    uint32_t taken = 0;
    cog_json_begin_array(in);
    for (; cog_json_take_item(in); taken++) {
        float value = cog_json_read_float(in);
        if (taken < count) floats[taken] = value;
    }
    if (taken != count) cog_json_fail(in, "expected %" PRIu32 " numbers", count);
}

static int read_hex_digit(char c) {
    char letter = (char)(c | 0x20);
    return c >= '0' && c <= '9' ? c - '0' : letter >= 'a' && letter <= 'f' ? letter - 'a' + 10 : -1;
}

// Reads "#ffcc00", its alpha then full, or "#ffcc00ff".
static cog_color read_color(cog_json *in) {
    cog_json_string string = cog_json_read_string(in);
    uint8_t channels[4] = {0, 0, 0, 255};
    size_t digit_count = string.size ? string.size - 1 : 0;
    bool is_color = (digit_count == 6 || digit_count == 8) && string.ptr[0] == '#';
    for (size_t i = 0; is_color && i < digit_count; i += 2) {
        int high = read_hex_digit(string.ptr[i + 1]), low = read_hex_digit(string.ptr[i + 2]);
        is_color = high >= 0 && low >= 0;
        channels[i / 2] = (uint8_t)(high << 4 | low);
    }
    if (!is_color) cog_json_fail(in, "expected a colour, \"#ffcc00\" or \"#ffcc00ff\"");
    return (cog_color){channels[0], channels[1], channels[2], channels[3]};
}

// Reads a string into the thread's arena; NULL for null, and once the reading has failed.
static char *read_string(cog_json *in) {
    if (cog_json_get_type(in) == COG_JSON_NULL) {
        cog_json_read_null(in);
        return nullptr;
    }
    cog_json_string string = cog_json_read_string(in);
    char *text = core_api->arena_alloc(core_api->get_thread_arena(), string.size + 1, 1);
    cog_json_copy_string(in, string, text, string.size + 1);
    return in->problem[0] ? nullptr : text;
}

static void read_fields(const value_reading *with, const cog_field *fields, uint32_t field_count, uint8_t *value);

// Makes a resource of the form due, under the id being loaded. Its handle.
static uint64_t read_form(const value_reading *with, const cog_field *field) {
    const cog_resource_form *form = field->form;
    cog_json *in = with->in;
    const char *loading = core_api->resource_id_of(with->reading->res.id);
    if (!loading) {
        cog_json_fail(in, "%s's \"%s\" is written in place, but no id is being loaded", with->component, field->name);
        return 0;
    }
    cog_arena *arena = core_api->get_thread_arena();
    size_t mark = core_api->arena_mark(arena);
    void *value = core_api->arena_alloc_zero(arena, form->size, alignof(max_align_t));
    value_reading in_form = *with;
    in_form.is_in_form = true;
    read_fields(&in_form, form->fields, form->field_count, value);
    cog_resource res = {};
    if (!in->problem[0]) {
        size_t size = strlen(loading) + strlen(form->label) + sizeof "#/4294967295";
        char *id = core_api->arena_alloc(arena, size, 1);
        snprintf(id, size, "%s#%s/%" PRIu32, loading, form->label, with->reading->made++);
        res = core_api->resource_id(id);
        if (!form->make(form->payload, res, value))
            cog_json_fail(in, "%s's \"%s\" makes no %s", with->component, field->name, form->label);
    }
    core_api->arena_reset_to(arena, mark);
    return res.id;
}

// The handle of the resource due: loaded for the id being loaded, or, a prefab, only named.
static uint64_t read_resource(const value_reading *with, const cog_field *field) {
    if (field->form && cog_json_get_type(with->in) == COG_JSON_OBJECT) return read_form(with, field);
    const char *id = read_string(with->in);
    if (!id) return 0;
    if (field->kind == COG_FIELD_KIND_RESOURCE) core_api->resources_load(&id, 1);
    return core_api->resource_id(id).id;
}

// Reads one item of field into at. Once the reading has failed what is written there is dropped with the file.
static void read_item(const value_reading *with, const cog_field *field, uint8_t *at) {
    cog_json *in = with->in;
    uint32_t float_count = ecs_field_get_float_count(field);
    if (float_count) {
        float floats[16];
        read_floats(in, floats, float_count);
        if (!in->problem[0]) memcpy(at, floats, field->size);
        return;
    }
    uint64_t whole = 0; // its low bytes are the item's: every system cog runs on puts them first
    switch ((cog_field_kind)field->kind) {
    case COG_FIELD_KIND_STRUCT: read_fields(with, field->fields, field->field_count, at); return;
    case COG_FIELD_KIND_FLOAT: *(float *)at = cog_json_read_float(in); return;
    case COG_FIELD_KIND_DOUBLE: *(double *)at = cog_json_read_double(in); return;
    case COG_FIELD_KIND_COLOR: *(cog_color *)at = read_color(in); return;
    case COG_FIELD_KIND_BOOL: *(bool *)at = cog_json_read_bool(in); return;
    case COG_FIELD_KIND_ENTITY: {
        cog_entity entity = {};
        if (cog_json_get_type(in) == COG_JSON_NULL) cog_json_read_null(in);
        else entity = with->reading->read_entity(with->reading->payload, in);
        *(cog_entity *)at = entity;
        return;
    }
    case COG_FIELD_KIND_INT8:
    case COG_FIELD_KIND_INT16:
    case COG_FIELD_KIND_INT32:
    case COG_FIELD_KIND_INT64: whole = read_whole_number(in, field->size, true); break;
    case COG_FIELD_KIND_UINT8:
    case COG_FIELD_KIND_UINT16:
    case COG_FIELD_KIND_UINT32:
    case COG_FIELD_KIND_UINT64: whole = read_whole_number(in, field->size, false); break;
    case COG_FIELD_KIND_ENUM: whole = read_enum(with, field); break;
    case COG_FIELD_KIND_BITS: whole = read_bits(with, field); break;
    case COG_FIELD_KIND_RESOURCE:
    case COG_FIELD_KIND_PREFAB: whole = read_resource(with, field); break;
    case COG_FIELD_KIND_STRING_REF: {
        const char *text = read_string(in);
        *(const char **)at = with->is_in_form ? text : core_api->string_keep(text);
        return;
    }
    case COG_FIELD_KIND_STRING_COPY: *(char **)at = read_string(in); return;
    default: return; // a math type, read above, and a spawn time, which no file names
    }
    memcpy(at, &whole, field->size);
}

// ---- fields

// Reads the array due into the field's items, those the file lacks left as they are.
static void read_items(const value_reading *with, const cog_field *field, uint8_t *at) {
    uint32_t taken = 0;
    cog_json_begin_array(with->in);
    for (; cog_json_take_item(with->in); taken++) {
        if (taken < field->count) {
            read_item(with, field, at + (size_t)taken * field->size);
            continue;
        }
        if (taken == field->count)
            warn(with, "%s's \"%s\" holds no more than %" PRIu32 " items", with->component, field->name, field->count);
        cog_json_skip(with->in);
    }
}

// The field of a table that a file names; NULL for none, and for a spawn time, which no file holds.
static const cog_field *find_field(const cog_field *fields, uint32_t field_count, cog_json_string name) {
    for (uint32_t i = 0; i < field_count; i++)
        if (fields[i].kind != COG_FIELD_KIND_SPAWN_TIME && cog_json_is_equal(name, fields[i].name)) return &fields[i];
    return nullptr;
}

// Reads the object due over a component, or a struct inside one, whose table fields is.
static void read_fields(const value_reading *with, const cog_field *fields, uint32_t field_count, uint8_t *value) {
    cog_json_string name;
    cog_json_begin_object(with->in);
    while (cog_json_take_field(with->in, &name)) {
        const cog_field *field = find_field(fields, field_count, name);
        if (!field) {
            warn(with, "%s has no field " NAME_FORMAT, with->component, NAME_ARGS(name));
            cog_json_skip(with->in);
        } else if (field->count > 1) {
            read_items(with, field, value + field->offset);
        } else {
            read_item(with, field, value + field->offset);
        }
    }
}

bool cog_component_read_json(cog_component component, cog_json *in, void *value, cog_component_reading *reading) {
    if (!reading || !reading->read_entity || !reading->warn) {
        core_api->fail_at_call("cog_component_read_json",
                               reading ? "reading lacks read_entity or warn" : "reading is NULL");
        cog_json_skip(in);
        return false;
    }
    cog_component_desc desc;
    value_reading with = {.in = in, .reading = reading};
    if (!ecs_component_info(component, &with.component, nullptr) || !ecs_component_get_file_desc(component, &desc)) {
        cog_json_skip(in);
        return false;
    }
    read_fields(&with, desc.fields, desc.field_count, value);
    return true;
}
