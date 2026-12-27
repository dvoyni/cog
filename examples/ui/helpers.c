// The helpers a game copies (helpers.h).

#include "helpers.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

bool same_entity(cog_entity one, cog_entity other) {
    return one.index == other.index && one.generation == other.generation;
}

void begin_building(screen_builder *builder) {
    builder->buffer = ecs_api->world_get_command_buffer(builder->world);
}

void end_building(screen_builder *builder) {
    ecs_api->world_submit(builder->world, builder->buffer);
    ecs_api->world_drain_buffers(builder->world);
    builder->buffer = (cog_command_buffer){};
}

cog_entity add_element(screen_builder *builder, cog_entity parent, cog_ui_element element) {
    cog_entity entity;
    const cog_node node = {.parent = parent};
    const cog_visibility visibility = {.visible = true, .layers = builder->layers};
    ecs_api->command_buffer_create_entities(
        builder->buffer, 1,
        (const cog_component[]){scene_api->node_component(), ui_api->element_component(), scene_api->visibility_component()},
        (const void *const[]){&node, &element, &visibility}, 3, &entity);
    return entity;
}

cog_entity add_label(screen_builder *builder, cog_entity parent, const char *string, float size, cog_color color) {
    cog_gfx_text text =
        gfx_api->text_create(core_api->new_resource_id(), builder->font, string, &(cog_gfx_text_style){.size = size});
    return add_element(builder, parent, (cog_ui_element){.text = text, .color = color, .flags = COG_UI_AUTO_SIZE});
}

cog_entity add_labelled(screen_builder *builder, cog_entity parent, cog_ui_element element, const char *string,
                        float size, cog_color color) {
    element.align_x = COG_UI_CENTER;
    element.align_y = COG_UI_CENTER;
    cog_entity entity = add_element(builder, parent, element);
    add_label(builder, entity, string, size, color);
    return entity;
}

void add_looks(screen_builder *builder, cog_entity entity, cog_ui_looks looks) {
    ecs_api->command_buffer_add(builder->buffer, &entity, 1, ui_api->looks_component(), &looks);
}

cog_gfx_text text_of(cog_world world, cog_entity element) {
    const cog_ui_element *shown = ecs_api->entity_read(world, element, ui_api->element_component());
    return shown ? shown->text : (cog_gfx_text){};
}

const char *get_typed_string(cog_world world, cog_entity field) {
    const cog_ui_field *typed = ecs_api->entity_read(world, field, ui_api->field_component());
    return typed && typed->string ? typed->string : "";
}

void set_label(cog_world world, cog_entity element, const char *format, ...) {
    char string[128];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(string, sizeof string, format, arguments);
    va_end(arguments);
    cog_gfx_text text = text_of(world, element);
    if (text.id && strcmp(gfx_api->text_get_info(text).string, string) != 0) gfx_api->text_update(text, string, nullptr);
}

// Destroys the texts entity and everything below it show.
static void destroy_texts(cog_world world, cog_entity entity) {
    cog_gfx_text text = text_of(world, entity);
    if (text.id) gfx_api->text_destroy(text);
    for (cog_entity child = scene_api->node_get_first_child(world, entity); child.index;
         child = scene_api->node_get_next_sibling(world, child))
        destroy_texts(world, child);
}

void destroy_tree(screen_builder *builder, cog_entity entity) {
    destroy_texts(builder->world, entity);
    scene_api->node_destroy_subtree(builder->world, builder->buffer, entity);
}

void order_children(cog_world world, cog_entity parent, const cog_entity *children, uint32_t count) {
    cog_entity after = {};
    for (uint32_t i = 0; i < count; after = children[i++])
        if (!same_entity(scene_api->node_get_prev_sibling(world, children[i]), after))
            scene_api->node_set_parent_after(world, children[i], parent, after);
}

void show(cog_world world, cog_entity entity, bool shown) {
    const cog_visibility *visibility = ecs_api->entity_read(world, entity, scene_api->visibility_component());
    if (visibility && visibility->visible != shown)
        ((cog_visibility *)ecs_api->entity_write(world, entity, scene_api->visibility_component()))->visible = shown;
}

void add_field_parts(screen_builder *builder, cog_entity field, float width, cog_color caret_color,
                     cog_color selection_color, cog_color composition_color) {
    add_element(builder, field, (cog_ui_element){.flags = COG_UI_CARET, .width = width, .color = caret_color});
    for (int i = 0; i < 3; i++) {
        add_element(builder, field, (cog_ui_element){.flags = COG_UI_SELECTION, .color = selection_color});
        add_element(builder, field, (cog_ui_element){.flags = COG_UI_COMPOSITION, .color = composition_color});
    }
}

void add_scrollbars(screen_builder *builder, cog_entity area, uint32_t axes, float thickness, cog_color track_color,
                    cog_color thumb_color) {
    if (axes & COG_UI_TRACK_X) {
        cog_entity track =
            add_element(builder, area,
                        (cog_ui_element){.flags = COG_UI_TRACK_X, .height = thickness, .color = track_color});
        add_element(builder, track, (cog_ui_element){.flags = COG_UI_THUMB, .color = thumb_color});
    }
    if (axes & COG_UI_TRACK_Y) {
        cog_entity track =
            add_element(builder, area,
                        (cog_ui_element){.flags = COG_UI_TRACK_Y, .width = thickness, .color = track_color});
        add_element(builder, track, (cog_ui_element){.flags = COG_UI_THUMB, .color = thumb_color});
    }
}
