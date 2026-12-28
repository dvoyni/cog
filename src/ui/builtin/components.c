// ui's components (api.md, ui; architecture.md, UI, and ECS, Described components): registered with ecs and described
// in ui's register function, in this order, and what tells ecs which components of scene's and the game's ui derived.
//
// They have a file of their own since it keeps the ecs and the scene there are as ui is registered: the rest of ui gets
// its own at its first call, so one a game composes after the builtins is the one that goes through.

#include "ecs/api.h"
#include "scene/api.h"
#include "scene/text_form.h"
#include "ui/builtin/ui.h"
#include "cog.h"
#include "core/api.h"

ui_component_ids ui_components;
ui_scene_components ui_scene;

// ---- what the game writes

#define ALIGNMENTS nullptr, "start", "center", "end", "stretch", "space_between", "space_around", "baseline"
#define STATES "disabled", "active", "focused", "hovered", "pressed", "editing" // the game's own, above them, have none

static const cog_field element_fields[] = {
    COG_FIELD_RESOURCE(cog_ui_element, sprite),
    COG_FIELD_RESOURCE_FORM(cog_ui_element, text, &scene_text_form),
    COG_FIELD_COLOR(cog_ui_element, color),
    COG_FIELD_BITS(cog_ui_element, flags, "auto_width", "auto_height", "left", "right", "top", "bottom", "wrap",
                   "floating", "stay_on_screen", "cover_screen", "keep_width", "keep_height", "ignore_sprite",
                   "ignore_children", "target", "pass_pointer", "focusable", "draggable", "own_cursor", "scroll_x",
                   "scroll_y", "caret", "focus_first", "keep_focus_inside", "adjustable_x", "adjustable_y",
                   "drag_scroll", "track_x", "track_y", "thumb", "selection", "composition"),
    COG_FIELD_BITS(cog_ui_element, states, STATES),
    COG_FIELD_ENUM(cog_ui_element, layout, "overlay", "horizontal", "vertical", "grid"),
    COG_FIELD_ENUM(cog_ui_element, align_x, ALIGNMENTS),
    COG_FIELD_ENUM(cog_ui_element, align_y, ALIGNMENTS),
    COG_FIELD_ENUM(cog_ui_element, align_self_x, ALIGNMENTS),
    COG_FIELD_ENUM(cog_ui_element, align_self_y, ALIGNMENTS),
    COG_FIELD_UINT16(cog_ui_element, columns),
    COG_FIELD_UINT16(cog_ui_element, rows),
    COG_FIELD_FLOAT(cog_ui_element, width),
    COG_FIELD_FLOAT(cog_ui_element, height),
    COG_FIELD_FLOAT(cog_ui_element, width_share),
    COG_FIELD_FLOAT(cog_ui_element, height_share),
    COG_FIELD_FLOAT(cog_ui_element, min_width),
    COG_FIELD_FLOAT(cog_ui_element, min_height),
    COG_FIELD_FLOAT(cog_ui_element, min_width_share),
    COG_FIELD_FLOAT(cog_ui_element, min_height_share),
    COG_FIELD_FLOAT(cog_ui_element, max_width),
    COG_FIELD_FLOAT(cog_ui_element, max_height),
    COG_FIELD_FLOAT(cog_ui_element, max_width_share),
    COG_FIELD_FLOAT(cog_ui_element, max_height_share),
    COG_FIELD_INSETS(cog_ui_element, padding),
    COG_FIELD_INSETS(cog_ui_element, edges),
    COG_FIELD_INSETS(cog_ui_element, edges_share),
    COG_FIELD_FLOAT(cog_ui_element, gap_x),
    COG_FIELD_FLOAT(cog_ui_element, gap_y),
    COG_FIELD_FLOAT(cog_ui_element, stretch_x),
    COG_FIELD_FLOAT(cog_ui_element, stretch_y),
    COG_FIELD_FLOAT(cog_ui_element, aspect),
    COG_FIELD_VEC2(cog_ui_element, pivot),
    COG_FIELD_VEC2(cog_ui_element, offset),
    COG_FIELD_RESOURCE(cog_ui_element, material),
    COG_FIELD_RESOURCE(cog_ui_element, text_material),
    COG_FIELD_COLOR(cog_ui_element, tint),
    COG_FIELD_ENUM(cog_ui_element, fit, "stretch", "contain", "cover"),
    COG_FIELD_ENUM(cog_ui_element, cursor, "arrow", "text", "hand", "crosshair", "resize_h", "resize_v", "not_allowed",
                   "wait", "resize_northwest_southeast", "resize_northeast_southwest", "move"),
};

static const cog_field look_fields[] = {
    COG_FIELD_BITS(cog_ui_look, states, STATES),
    COG_FIELD_COLOR(cog_ui_look, color),
    COG_FIELD_RESOURCE(cog_ui_look, sprite),
};
static const cog_field looks_fields[] = {COG_FIELD_STRUCT(cog_ui_looks, looks, cog_ui_look, look_fields)};

static const cog_field neighbours_fields[] = {
    COG_FIELD_ENTITY(cog_ui_neighbours, up),
    COG_FIELD_ENTITY(cog_ui_neighbours, down),
    COG_FIELD_ENTITY(cog_ui_neighbours, left),
    COG_FIELD_ENTITY(cog_ui_neighbours, right),
};

// Its allow and allow_payload are in no table, being the game's own function and pointer.
static const cog_field field_fields[] = {
    COG_FIELD_STRING_COPY(cog_ui_field, string),
    COG_FIELD_BITS(cog_ui_field, flags, "multiline", "submit_on_enter"),
    COG_FIELD_UINT32(cog_ui_field, max_length),
    COG_FIELD_ENUM(cog_ui_field, kind, "off", "text", "number", "decimal", "email", "url", "password"),
};

static const cog_field name_fields[] = {COG_FIELD_STRING_REF(cog_ui_name, name)};

static const cog_field scroll_fields[] = {COG_FIELD_VEC2(cog_ui_scroll, position)};

// ---- what ui derives or keeps

static const cog_field scroll_inspected[] = {COG_FIELD_VEC2(cog_ui_scroll, range)};

static const cog_field box_inspected[] = {COG_FIELD_RECT(cog_ui_box, rect), COG_FIELD_RECT(cog_ui_box, content)};

static const cog_field state_inspected[] = {COG_FIELD_BITS(cog_ui_state, states, STATES)};

static const cog_field selection_inspected[] = {
    COG_FIELD_UINT32(cog_ui_selection, anchor),
    COG_FIELD_UINT32(cog_ui_selection, caret),
};

// ---- the components

#define ROWS(table) table, sizeof table / sizeof *table

static const struct {
    cog_component *id;
    const char *name;
    uint32_t size;
    cog_component_desc desc; // with no field, the component is not described
} components[] = {
    {&ui_components.element, "cog_ui_element", sizeof(cog_ui_element), {ROWS(element_fields)}},
    {&ui_components.box, "cog_ui_box", sizeof(cog_ui_box), {nullptr, 0, ROWS(box_inspected)}},
    {&ui_components.state, "cog_ui_state", sizeof(cog_ui_state), {nullptr, 0, ROWS(state_inspected)}},
    {&ui_components.looks, "cog_ui_looks", sizeof(cog_ui_looks), {ROWS(looks_fields)}},
    {&ui_components.neighbours, "cog_ui_neighbours", sizeof(cog_ui_neighbours), {ROWS(neighbours_fields)}},
    {&ui_components.name, "cog_ui_name", sizeof(cog_ui_name), {ROWS(name_fields)}},
    {&ui_components.shown, "cog_ui_shown", sizeof(ui_shown), {}},
    {&ui_components.scroll, "cog_ui_scroll", sizeof(cog_ui_scroll), {ROWS(scroll_fields), ROWS(scroll_inspected)}},
    {&ui_components.field, "cog_ui_field", sizeof(cog_ui_field), {ROWS(field_fields)}},
    {&ui_components.selection, "cog_ui_selection", sizeof(cog_ui_selection), {nullptr, 0, ROWS(selection_inspected)}},
};

// Tells ecs what ui put on an entity itself, as ui's mark on it says.
static bool is_derived(void *, cog_world world, cog_entity entity, cog_component component) {
    const ui_shown *shown = ecs_api->entity_read(world, entity, ui_components.shown);
    if (!shown) return false;
    if (component == ui_scene.sprite || component == ui_scene.text) return true;
    if (component == ui_scene.clip) return shown->clipped;
    if (component == ui_scene.material) return shown->material;
    return component == shown->copied;
}

void ui_register_components(void) {
    if (ui_components.element) return;
    ui_scene = (ui_scene_components){.transform = scene_api->transform_component(),
                                     .node = scene_api->node_component(),
                                     .visibility = scene_api->visibility_component(),
                                     .draw_order = scene_api->draw_order_component(),
                                     .material = scene_api->material_component(),
                                     .camera = scene_api->camera_component(),
                                     .sprite = scene_api->sprite_component(),
                                     .text = scene_api->text_component(),
                                     .clip = scene_api->clip_component()};
    for (size_t i = 0; i < sizeof components / sizeof *components; i++) {
        const cog_component_desc *desc = &components[i].desc;
        cog_component id = *components[i].id = ecs_api->component_register(components[i].name, components[i].size);
        if (!id || ((desc->fields || desc->inspected) && !ecs_api->component_describe(id, desc)))
            core_api->log(COG_LOG_FATAL, "cog_ui_builtin_register: %s is not registered: a game registers its own "
                                         "components after its plugins", components[i].name);
    }
    ecs_api->derived_check_register(is_derived, nullptr);
}

cog_component ui_element_component(void) {
    return ui_components.element;
}

cog_component ui_box_component(void) {
    return ui_components.box;
}

cog_component ui_state_component(void) {
    return ui_components.state;
}

cog_component ui_looks_component(void) {
    return ui_components.looks;
}

cog_component ui_neighbours_component(void) {
    return ui_components.neighbours;
}

cog_component ui_name_component(void) {
    return ui_components.name;
}

cog_component ui_scroll_component(void) {
    return ui_components.scroll;
}

cog_component ui_field_component(void) {
    return ui_components.field;
}

cog_component ui_selection_component(void) {
    return ui_components.selection;
}
