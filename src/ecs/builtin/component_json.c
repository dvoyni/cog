// cog_component_read_json, one component's value read from JSON by its description (architecture.md, ECS, Described
// components and A prefab's file), in an object file of its own: the loader of prefabs' files calls it, and so may a
// loader of another format, in a game that leaves that one out.
//
// In no loader, as a caller's with keep_made and a world's save, which cog_world_read_json reads by it, a resource
// named is held as by a get, and one in place is made under a handle of its own, or warned of and none. In a save a
// spawn time is read too.
//
// A value that is wrong for its field is warned of and passed over, and the reading goes on; what is no JSON, and, in a
// loader, a resource in place that cannot be made, fail it.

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
    const cog_field **read_field; // where the entity field being read is told; NULL for nowhere
    ecs_save_reading *save; // NULL in a loader
    bool is_in_form;       // it is what a resource is made from, whose strings last until it is made
} value_reading;

// What a file wrote as a name, cut to fit a message.
#define NAME_FORMAT "\"%.*s\""
#define NAME_ARGS(name) (name).size < 64 ? (int)(name).size : 64, (name).ptr

// Warns of what in, the reading or a copy of it, reached last.
[[gnu::format(printf, 3, 4)]] static void warn(const value_reading *with, cog_json *in, const char *fmt, ...) {
    char text[COG_JSON_PROBLEM_SIZE];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    with->reading->warn(with->reading->payload, in, text);
}

// Passes over the value due, which field cannot take, and warns of it, unless it is no JSON, which fails the reading.
static void skip_wrong_value(const value_reading *with, const cog_field *field, const char *problem) {
    cog_json wrong = *with->in;
    cog_json_skip(with->in);
    if (!with->in->problem[0]) warn(with, &wrong, "%s's \"%s\": %s", with->component, field->name, problem);
}

// Whether the value due is an array, or else an object; one that is not is passed over.
static bool is_container_due(const value_reading *with, const cog_field *field, cog_json_type type) {
    if (cog_json_get_type(with->in) == type) return true;
    skip_wrong_value(with, field, type == COG_JSON_ARRAY ? "expected an array" : "expected an object");
    return false;
}

// Reads the value due into to, failing the reading where field cannot take it, to then being anything.
typedef void (*value_read_fn)(const value_reading *with, const cog_field *field, void *to);

// Reads the value due by read, or passes over it. Whether it was read.
static bool try_value(const value_reading *with, const cog_field *field, value_read_fn read, void *to) {
    cog_json *in = with->in, start = *in;
    // A problem's line is counted from here, not from the file's start, since its words alone are taken. An entity's
    // is the caller's to read, and to ask the line of.
    if (field->kind != COG_FIELD_KIND_ENTITY) in->file = in->at;
    read(with, field, to);
    in->file = start.file;
    if (!in->problem[0]) return true;
    char problem[COG_JSON_PROBLEM_SIZE];
    snprintf(problem, sizeof problem, "%s", strstr(in->problem, ": ") + 2); // past "line 1: "
    *in = start;
    skip_wrong_value(with, field, problem);
    return false;
}

// ---- plain values, read by try_value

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
        cog_json_fail(with->in, "no value of it is named " NAME_FORMAT, NAME_ARGS(name));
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

// Adds one bit, or a number's, to the uint64_t at to.
static void read_bit(const value_reading *with, const cog_field *field, void *to) {
    uint64_t added = 0;
    if (cog_json_get_type(with->in) == COG_JSON_NUMBER) {
        added = read_whole_number(with->in, field->size, false);
    } else {
        uint32_t bit = read_name(with, field);
        if (bit < 8 * field->size) added = UINT64_C(1) << bit;
    }
    if (!with->in->problem[0]) *(uint64_t *)to |= added;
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
        if (is_color) channels[i / 2] = (uint8_t)(high << 4 | low);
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

// Whether text is what cog_component_write_json writes for a resource with no id.
static bool is_resource_number(const char *text) {
    return strlen(text) == 18 && strncmp(text, "0x", 2) == 0 && strspn(text + 2, "0123456789abcdef") == 16;
}

// Reads the handle of the resource of the id due: loaded for the id being loaded, in no loader as by a get, or, a
// prefab, only named.
static uint64_t read_resource_id(const value_reading *with, const cog_field *field) {
    const char *id = read_string(with->in);
    if (!id) return 0;
    if (with->reading->keep_made && is_resource_number(id)) {
        cog_json_fail(with->in, "expected an id, and \"%s\" is the number of a resource with none", id);
        return 0;
    }
    if (field->kind == COG_FIELD_KIND_RESOURCE) {
        if (with->save) return core_api->resource_get(id, nullptr, nullptr, nullptr).id;
        core_api->resources_load(&id, 1);
    }
    return core_api->resource_id(id).id;
}

static void read_plain_value(const value_reading *with, const cog_field *field, void *to) {
    cog_json *in = with->in;
    uint32_t float_count = ecs_field_get_float_count(field);
    if (float_count) {
        read_floats(in, to, float_count);
        return;
    }
    uint64_t whole = 0; // its low bytes are the item's: every system cog runs on puts them first
    switch ((cog_field_kind)field->kind) {
    case COG_FIELD_KIND_FLOAT: *(float *)to = cog_json_read_float(in); return;
    case COG_FIELD_KIND_DOUBLE: *(double *)to = cog_json_read_double(in); return;
    case COG_FIELD_KIND_COLOR: *(cog_color *)to = read_color(in); return;
    case COG_FIELD_KIND_BOOL: *(bool *)to = cog_json_read_bool(in); return;
    case COG_FIELD_KIND_ENTITY: {
        cog_entity entity = {};
        if (with->read_field) *with->read_field = field;
        if (cog_json_get_type(in) == COG_JSON_NULL) cog_json_read_null(in);
        else entity = with->reading->read_entity(with->reading->payload, in);
        *(cog_entity *)to = entity;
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
    case COG_FIELD_KIND_RESOURCE:
    case COG_FIELD_KIND_PREFAB: whole = read_resource_id(with, field); break;
    case COG_FIELD_KIND_STRING_REF: {
        const char *text = read_string(in);
        *(const char **)to = with->is_in_form ? text : core_api->string_keep(text);
        return;
    }
    case COG_FIELD_KIND_STRING_COPY: *(char **)to = read_string(in); return;
    case COG_FIELD_KIND_SPAWN_TIME: *(float *)to = -cog_json_read_float(in); return; // an age, told from the drain
    default: return; // a math type, read above; a struct and bits, read by read_item
    }
    memcpy(to, &whole, sizeof whole);
}

// ---- fields, whose values go over what is there

static void read_fields(const value_reading *with, const cog_field *fields, uint32_t field_count, uint8_t *value);

// Notes a resource made for save's entity, or the handle one is about to be made under.
static void note_made(ecs_save_reading *save, uint64_t resource) {
    if (save->made_count == save->made_capacity) {
        save->made_capacity = save->made_capacity ? save->made_capacity * 2 : 16;
        save->made = core_api->realloc(save->made, save->made_capacity * sizeof *save->made);
    }
    save->made[save->made_count++] = (ecs_made_resource){resource, save->entity};
}

void ecs_save_drop_made(ecs_save_reading *save, uint32_t kept_count) {
    while (save->made_count > kept_count)
        core_api->resource_destroy(save->made[--save->made_count].resource, nullptr, nullptr);
}

// The sub-id of the id being loaded that the next resource of form is made under, in the thread's arena.
static cog_resource number_resource(const value_reading *with, const cog_resource_form *form, const char *loading) {
    size_t size = strlen(loading) + strlen(form->label) + sizeof "#/4294967295";
    char *id = core_api->arena_alloc(core_api->get_thread_arena(), size, 1);
    snprintf(id, size, "%s#%s/%" PRIu32, loading, form->label, with->reading->made++);
    return core_api->resource_id(id);
}

// Makes a resource of the form due, under the id being loaded, and gives its handle; fails the reading where it cannot.
// In no loader it is made under a handle of its own, and is none, warned of, where it cannot be.
static uint64_t read_form(const value_reading *with, const cog_field *field) {
    const cog_resource_form *form = field->form;
    cog_json *in = with->in;
    ecs_save_reading *save = with->save;
    if (save && !form) {
        skip_wrong_value(with, field, "written in place, but it takes an id alone");
        return 0;
    }
    const char *loading = core_api->resource_id_of(with->reading->res.id);
    if (!save && (!form || !loading)) {
        cog_json_fail(in, "%s's \"%s\" is written in place, but %s", with->component, field->name,
                      form ? "no id is being loaded" : "it takes an id alone");
        return 0;
    }
    cog_arena *arena = core_api->get_thread_arena();
    size_t mark = core_api->arena_mark(arena);
    void *value = core_api->arena_alloc_zero(arena, form->size, alignof(max_align_t));
    value_reading in_form = *with;
    in_form.is_in_form = true;
    uint32_t made_before = save ? save->made_count : 0;
    read_fields(&in_form, form->fields, form->field_count, value);
    cog_resource res = {};
    if (!in->problem[0]) {
        res = save ? core_api->new_resource_id() : number_resource(with, form, loading);
        if (save) note_made(save, res.id);
        if (!form->make(form->payload, res, value)) {
            if (save) {
                warn(with, in, "%s's \"%s\" makes no %s, so it is none", with->component, field->name, form->label);
                ecs_save_drop_made(save, made_before);
                res = (cog_resource){};
            } else {
                cog_json_fail(in, "%s's \"%s\" makes no %s", with->component, field->name, form->label);
            }
        }
    }
    core_api->arena_reset_to(arena, mark);
    return res.id;
}

// Reads the array due, its names and numbers each a bit or more; one that field cannot take is left out alone.
static void read_bits(const value_reading *with, const cog_field *field, uint8_t *at) {
    if (!is_container_due(with, field, COG_JSON_ARRAY)) return;
    uint64_t bits = 0;
    cog_json_begin_array(with->in);
    while (cog_json_take_item(with->in)) try_value(with, field, read_bit, &bits);
    memcpy(at, &bits, field->size);
}

// Reads one item of field over the one at at, which stays where field cannot take what is due.
static void read_item(const value_reading *with, const cog_field *field, uint8_t *at) {
    bool is_resource = field->kind == COG_FIELD_KIND_RESOURCE || field->kind == COG_FIELD_KIND_PREFAB;
    if (field->kind == COG_FIELD_KIND_STRUCT) {
        if (is_container_due(with, field, COG_JSON_OBJECT)) read_fields(with, field->fields, field->field_count, at);
    } else if (field->kind == COG_FIELD_KIND_BITS) {
        read_bits(with, field, at);
    } else if (is_resource && cog_json_get_type(with->in) == COG_JSON_OBJECT) {
        uint64_t made = read_form(with, field);
        memcpy(at, &made, sizeof made);
    } else {
        alignas(8) uint8_t value[16 * sizeof(float)]; // the largest, a matrix
        if (try_value(with, field, read_plain_value, value)) memcpy(at, value, field->size);
    }
}

// Reads the array due into the field's items, those the file lacks left as they are.
static void read_items(const value_reading *with, const cog_field *field, uint8_t *at) {
    if (!is_container_due(with, field, COG_JSON_ARRAY)) return;
    uint32_t taken = 0;
    cog_json_begin_array(with->in);
    for (; cog_json_take_item(with->in); taken++) {
        if (taken < field->count) {
            read_item(with, field, at + (size_t)taken * field->size);
            continue;
        }
        if (taken == field->count)
            warn(with, with->in, "%s's \"%s\" holds no more than %" PRIu32 " items", with->component, field->name,
                 field->count);
        cog_json_skip(with->in);
    }
}

// The field of a table that a file names; NULL for none.
static const cog_field *find_field(const cog_field *fields, uint32_t field_count, cog_json_string name) {
    for (uint32_t i = 0; i < field_count; i++)
        if (cog_json_is_equal(name, fields[i].name)) return &fields[i];
    return nullptr;
}

// Reads the object due over a component, or a struct inside one, whose table fields is.
static void read_fields(const value_reading *with, const cog_field *fields, uint32_t field_count, uint8_t *value) {
    cog_json_string name;
    cog_json_begin_object(with->in);
    while (cog_json_take_field(with->in, &name)) {
        const cog_field *field = find_field(fields, field_count, name);
        if (!field) {
            warn(with, with->in, "%s has no field " NAME_FORMAT, with->component, NAME_ARGS(name));
            cog_json_skip(with->in);
        } else if (field->kind == COG_FIELD_KIND_SPAWN_TIME && (!with->save || with->reading->keep_made)) {
            cog_json_skip(with->in); // a save's, of which nothing else makes any: ecs fills it
        } else if (field->count > 1) {
            read_items(with, field, value + field->offset);
        } else {
            read_item(with, field, value + field->offset);
        }
    }
}

bool ecs_component_read_json(cog_component component, cog_json *in, void *value, cog_component_reading *reading,
                             const cog_field **read_field, ecs_save_reading *save) {
    if (!reading || !reading->read_entity || !reading->warn) {
        core_api->fail_at_call("cog_component_read_json",
                               reading ? "reading lacks read_entity or warn" : "reading is NULL");
        cog_json_skip(in);
        return false;
    }
    cog_component_desc desc;
    value_reading with = {.in = in, .reading = reading, .read_field = read_field, .save = save};
    if (!ecs_component_info(component, &with.component, nullptr) || !ecs_component_get_file_desc(component, &desc)) {
        cog_json_skip(in);
        return false;
    }
    if (cog_json_get_type(in) == COG_JSON_OBJECT) {
        read_fields(&with, desc.fields, desc.field_count, value);
        return true;
    }
    cog_json wrong = *in;
    cog_json_skip(in);
    if (!in->problem[0]) warn(&with, &wrong, "%s: expected an object", with.component);
    return true;
}

bool cog_component_read_json(cog_component component, cog_json *in, void *value, cog_component_reading *reading) {
    ecs_save_reading made = {};
    bool is_loader = !reading || !reading->keep_made;
    bool is_read = ecs_component_read_json(component, in, value, reading, nullptr, is_loader ? nullptr : &made);
    for (uint32_t i = 0; i < made.made_count; i++)
        reading->keep_made(reading->payload, (cog_resource){made.made[i].resource});
    core_api->free(made.made);
    return is_read;
}
