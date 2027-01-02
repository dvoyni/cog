// ui's components, registered and described as ui is, and the tables of all of cog's own described components, scene's
// and ui's: a value of each, every field given, is written through its component's table and read back into the
// default value, so a field missing from a table, or one whose name or kind loses it, shows as a difference.

#include "test.h"

#include "cog.h"

#include <string.h>

// ---- a value written and read back through a table

static void write_fields(cog_json_writer *out, const cog_field *fields, uint32_t count, const char *value);

// How many floats a kind made of nothing else holds in size bytes, 0 for another kind.
static uint32_t count_floats(const cog_field *field) {
    switch (field->kind) {
    case COG_FIELD_KIND_FLOAT: case COG_FIELD_KIND_VEC2: case COG_FIELD_KIND_VEC3: case COG_FIELD_KIND_VEC4:
    case COG_FIELD_KIND_QUAT: case COG_FIELD_KIND_MAT4: case COG_FIELD_KIND_RECT: case COG_FIELD_KIND_INSETS:
    case COG_FIELD_KIND_SPAWN_TIME:
        return field->size / sizeof(float);
    default: return 0;
    }
}

// A value or a bit with no name is written as its number, and so is every kind that is neither floats, a string, names
// nor a struct, whose bytes are one integer's.
static void write_item(cog_json_writer *out, const cog_field *field, const char *item) {
    if (field->kind == COG_FIELD_KIND_STRING_REF || field->kind == COG_FIELD_KIND_STRING_COPY) {
        cog_json_write_string(out, nullptr, *(const char *const *)item);
        return;
    }
    uint32_t floats = count_floats(field);
    uint64_t number = 0;
    if (floats) {
        cog_json_writer_begin_array(out, nullptr);
        for (uint32_t i = 0; i < floats; i++) cog_json_write_float(out, nullptr, ((const float *)item)[i]);
        cog_json_writer_end_array(out);
        return;
    }
    if (field->kind == COG_FIELD_KIND_STRUCT) {
        write_fields(out, field->fields, field->field_count, item);
        return;
    }
    memcpy(&number, item, field->size);
    if (field->kind == COG_FIELD_KIND_BITS) {
        cog_json_writer_begin_array(out, nullptr);
        for (uint32_t bit = 0; bit < 64; bit++) {
            if (!(number >> bit & 1)) continue;
            if (bit < field->name_count) cog_json_write_string(out, nullptr, field->names[bit]);
            else cog_json_write_uint64(out, nullptr, UINT64_C(1) << bit);
        }
        cog_json_writer_end_array(out);
    } else if (field->kind == COG_FIELD_KIND_ENUM && number < field->name_count && field->names[number]) {
        cog_json_write_string(out, nullptr, field->names[number]);
    } else {
        cog_json_write_uint64(out, nullptr, number);
    }
}

static void write_fields(cog_json_writer *out, const cog_field *fields, uint32_t count, const char *value) {
    cog_json_writer_begin_array(out, nullptr);
    for (uint32_t i = 0; i < count; i++)
        for (uint32_t item = 0; item < fields[i].count; item++)
            write_item(out, &fields[i], value + fields[i].offset + item * fields[i].size);
    cog_json_writer_end_array(out);
}

static void read_fields(cog_json *in, const cog_field *fields, uint32_t count, char *value);

// The number of the name in stands at, among field's, or the number in its place.
static uint64_t read_named(cog_json *in, const cog_field *field) {
    if (cog_json_get_type(in) != COG_JSON_STRING) return cog_json_read_uint64(in);
    cog_json_string name = cog_json_read_string(in);
    for (uint32_t i = 0; i < field->name_count; i++)
        if (field->names[i] && cog_json_is_equal(name, field->names[i]))
            return field->kind == COG_FIELD_KIND_BITS ? UINT64_C(1) << i : i;
    cog_json_fail(in, "no such name");
    return 0;
}

static void read_item(cog_json *in, const cog_field *field, char *item) {
    if (field->kind == COG_FIELD_KIND_STRING_REF || field->kind == COG_FIELD_KIND_STRING_COPY) {
        char name[32];
        cog_json_copy_string(in, cog_json_read_string(in), name, sizeof name);
        *(const char **)item = core_api->string_keep(name);
        return;
    }
    uint64_t number = 0;
    if (count_floats(field)) {
        cog_json_begin_array(in);
        for (float *at = (float *)item; cog_json_take_item(in);) *at++ = cog_json_read_float(in);
        return;
    }
    if (field->kind == COG_FIELD_KIND_STRUCT) {
        read_fields(in, field->fields, field->field_count, item);
        return;
    }
    if (field->kind == COG_FIELD_KIND_BITS) {
        cog_json_begin_array(in);
        while (cog_json_take_item(in)) number |= read_named(in, field);
    } else {
        number = read_named(in, field);
    }
    memcpy(item, &number, field->size);
}

static void read_fields(cog_json *in, const cog_field *fields, uint32_t count, char *value) {
    cog_json_begin_array(in);
    for (uint32_t i = 0; i < count; i++)
        for (uint32_t item = 0; item < fields[i].count && cog_json_take_item(in); item++)
            read_item(in, &fields[i], value + fields[i].offset + item * fields[i].size);
    CHECK(!cog_json_take_item(in));
}

// Whether value, of size bytes, of component comes back from its tables, the main one's and the inspected one's, read
// over the component's default.
static bool is_read_back(cog_component component, const void *value, uint32_t size) {
    cog_component_desc desc;
    if (!ecs_api->component_get_desc(component, &desc)) return false;
    char read[256];
    if (size > sizeof read) return false;
    memcpy(read, desc.default_value, size);
    const struct {
        const cog_field *fields;
        uint32_t count;
    } tables[] = {{desc.fields, desc.field_count}, {desc.inspected, desc.inspected_count}};
    for (int i = 0; i < 2; i++) {
        cog_json_writer out = {};
        write_fields(&out, tables[i].fields, tables[i].count, value);
        cog_json in = cog_json_open((cog_bytes){out.ptr, out.size});
        read_fields(&in, tables[i].fields, tables[i].count, read);
        bool is_whole = cog_json_close(&in);
        core_api->free(out.ptr);
        if (!is_whole) return false;
    }
    return memcmp(read, value, size) == 0;
}

// ---- cog's components

// A component and a value of it, each of its fields a file or a tool knows of given, and unlike its default.
#define VALUE(api, id, type, ...) {#type, api->id##_component(), &(const type){__VA_ARGS__}, sizeof(type)}

TEST(every_described_component_of_cogs_is_written_and_read_back_through_its_tables) {
    const struct {
        const char *name;
        cog_component component;
        const void *value;
        uint32_t size;
    } values[] = {
        VALUE(scene_api, transform, cog_transform, {1, 2, 3}, {4, 5, 6, 7}, {8, 9, 10}),
        VALUE(scene_api, node, cog_node, {1, 2}, {3, 4}, {5, 6}, {7, 8}, {9, 10}),
        VALUE(scene_api, visibility, cog_visibility, false, 6),
        VALUE(scene_api, draw_order, cog_draw_order, -3),
        VALUE(scene_api, mesh, cog_mesh, 11),
        VALUE(scene_api, material, cog_material, 12),
        VALUE(scene_api, camera, cog_camera, COG_CAMERA_ORTHOGRAPHIC, 1, 2, 3, 4, {5}, {6, 7, 8, 9}, 10, -11,
              {12, 13, 14, 15}, true, true),
        VALUE(scene_api, light, cog_light, COG_LIGHT_SPOT, {1, 2, 3}, 4, 5, 6, 7, true, 8),
        VALUE(scene_api, sprite, cog_sprite, {1}, {2, 3}, {4, 5, 6, 7}),
        VALUE(scene_api, text, cog_text, {1}, {2, 3, 4, 5}, {6, 7, 8, 9}, 10),
        VALUE(scene_api, animation_state, cog_animation_state, {{1}, 2, 3, 4}, {{5}, 6, 7, 8}, 9, 10, 11),
        VALUE(scene_api, clip, cog_clip, {1, 2, 3, 4}),
        VALUE(scene_api, tint, cog_tint, {5, 6, 7, 8}),
        VALUE(scene_api, local_bounds, cog_local_bounds, {{1, 2, 3}, {4, 5, 6}}),
        VALUE(scene_api, smallest_size, cog_smallest_size, 7),
        VALUE(scene_api, camera_shadows, cog_camera_shadows, 1, 2, 3, {4, 5, 6}, 7, 8, 9, .spot_lights = true),
        VALUE(scene_api, fog, cog_fog, COG_FOG_LINEAR, 1, 2, 3, {4, 5, 6, 7}, 8, 9, true),
        VALUE(scene_api, world_transform, cog_world_transform,
              {{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}}, true),
        VALUE(scene_api, bounds, cog_bounds, {{1, 2, 3}, {4, 5, 6}}),
        VALUE(scene_api, sprite_data, cog_sprite_data, {1, 2, 3, 4}, {5, 6, 7, 8}, {9, 10}, {11, 12}, 13,
              COG_GFX_SPRITE_WRAP | 1u << 31, {14, 15, 16, 17}, {18, 19}),
        VALUE(scene_api, text_data, cog_text_data, {1, 2, 3, 4}, {5, 6, 7, 8}, 9, 10, COG_GFX_FONT_PIXEL),
        VALUE(ui_api, element, cog_ui_element, .sprite = {1}, .text = {2}, .color = {3, 4, 5, 6}, .flags = UINT32_MAX,
              .states = COG_UI_DISABLED | COG_UI_GAME_STATE << 1, .layout = COG_UI_GRID, .align_x = COG_UI_BASELINE,
              .align_y = COG_UI_SPACE_AROUND, .align_self_x = COG_UI_STRETCH, .align_self_y = COG_UI_START,
              .columns = 7, .rows = 8, .width = 9, .height = 10, .width_share = 11, .height_share = 12,
              .min_width = 13, .min_height = 14, .min_width_share = 15, .min_height_share = 16, .max_width = 17,
              .max_height = 18, .max_width_share = 19, .max_height_share = 20, .padding = {21, 22, 23, 24},
              .edges = {25, 26, 27, 28}, .edges_share = {29, 30, 31, 32}, .gap_x = 33, .gap_y = 34, .stretch_x = 35,
              .stretch_y = 36, .aspect = 37, .pivot = {38, 39}, .offset = {40, 41}, .material = {42},
              .text_material = {43}, .tint = {44, 45, 46, 47}, .fit = COG_UI_FIT_COVER, .cursor = COG_CURSOR_MOVE),
        VALUE(ui_api, looks, cog_ui_looks,
              {{COG_UI_HOVERED, {1, 2, 3, 4}, {5}}, {COG_UI_PRESSED, {6, 7, 8, 9}, {10}},
               {COG_UI_EDITING, {11, 12, 13, 14}, {15}}, {COG_UI_GAME_STATE, {16, 17, 18, 19}, {20}}}),
        VALUE(ui_api, neighbours, cog_ui_neighbours, {1, 2}, {3, 4}, {5, 6}, {7, 8}),
        VALUE(ui_api, name, cog_ui_name, core_api->string_keep("start button")),
        VALUE(ui_api, field, cog_ui_field, .string = (char *)core_api->string_keep("typed"), .flags = COG_UI_FIELD_MULTILINE | COG_UI_FIELD_SUBMIT_ON_ENTER,
              .max_length = 1, .kind = COG_TEXT_INPUT_PASSWORD),
        VALUE(ui_api, scroll, cog_ui_scroll, {1, 2}, {3, 4}),
        VALUE(ui_api, box, cog_ui_box, {1, 2, 3, 4}, {5, 6, 7, 8}),
        VALUE(ui_api, state, cog_ui_state, COG_UI_FOCUSED | COG_UI_HOVERED | COG_UI_PRESSED),
        VALUE(ui_api, selection, cog_ui_selection, 1, 2),
    };
    for (size_t i = 0; i < sizeof values / sizeof *values; i++) // by its name, which a failure then shows
        CHECK_EQ_STR(values[i].name, is_read_back(values[i].component, values[i].value, values[i].size)
                                         ? values[i].name
                                         : "another value");
}

// ---- the order of registration

TEST_CHILD(registers_ui_before_scene) {
    cog_core_builtin_register();
    cog_ecs_builtin_register();
    cog_ui_builtin_register();
}

TEST(ui_registered_before_scene_ends_the_process) {
    struct test_child child;
    SPAWN(registers_ui_before_scene, &child);
    CHECK(child.aborted);
    CHECK(strstr(child.output, "FATAL: cog requires " COG_SCENE_API ", which is not registered"));
}
