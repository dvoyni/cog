// cog_prefab_serialize, a prefab written as its file's JSON (architecture.md, ECS, A prefab's file), in an object file
// of its own, for its callers alone. Its entities are written by entity_write_json.c.

#include "ecs/builtin/ecs.h"
#include "core/api.h"
#include "cog/json.h"

#include <string.h>

// An entity's number is its position in tree order, from 1; the position of one not there, UINT32_MAX, comes round to
// 0.
static uint64_t get_prefab_number(const void *payload, const cog_field *, cog_entity entity) {
    return ecs_prefab_get_position(payload, entity) + 1;
}

static void write_prefab(const ecs_prefab *prefab, cog_json_writer *out) {
    cog_arena *arena = core_api->get_thread_arena();
    ecs_entity_writing with = {
        .call = "cog_prefab_serialize", .out = out, .get_number = get_prefab_number, .payload = prefab};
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
        ecs_entity_write_json(&with, (uint64_t)position + 1, is_named ? name : nullptr, components, values, count);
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
