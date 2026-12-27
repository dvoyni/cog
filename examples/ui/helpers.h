// The helpers a game copies to write its screens with ui: an element with a label, setting a label's string,
// destroying a tree with its texts, ordering children, a text field's caret and selection children, and a scroll area's
// scrollbars. None is part of cog: each is a few lines over cog.h's public calls, written one element at a time, so the
// code reads like the screen. A game copies them and changes them as it likes.

#pragma once

#include <cog.h>

// The core, the platform, the gfx, the ecs, the scene and the ui the helpers and the example call through: main.c gets
// them right after the composition; the tests' harness fills its own.
extern const cog_core_api *core_api;
extern const cog_platform_api *platform_api;
extern const cog_gfx_api *gfx_api;
extern const cog_ecs_api *ecs_api;
extern const cog_scene_api *scene_api;
extern const cog_ui_api *ui_api;

// What the helpers build into: the world, the command buffer they record into, the cog_visibility layers each element
// they add gets, those of the cameras that show its root, and the font labels are in.
typedef struct screen_builder {
    cog_world          world;
    cog_command_buffer buffer;
    uint32_t           layers;
    cog_gfx_font       font;
} screen_builder;

bool same_entity(cog_entity one, cog_entity other);

// Takes a command buffer to record into, then submits it and drains the world, so what was recorded is there.
void begin_building(screen_builder *builder);
void end_building(screen_builder *builder);

// Records an element under parent, last among its children and shown: its entity, good at once as a parent.
cog_entity add_element(screen_builder *builder, cog_entity parent, cog_ui_element element);
// Records a label under parent, as large as its text: a text of its own in the builder's font at size, which
// destroy_tree takes away with it.
cog_entity add_label(screen_builder *builder, cog_entity parent, const char *string, float size, cog_color color);
// Records element under parent with a label in it, centred, as a button is: the element's entity.
cog_entity add_labelled(screen_builder *builder, cog_entity parent, cog_ui_element element, const char *string,
                        float size, cog_color color);
// Records looks beside entity: what it shows in its states.
void add_looks(screen_builder *builder, cog_entity entity, cog_ui_looks looks);

// The text an element shows, {0} for none.
cog_gfx_text text_of(cog_world world, cog_entity element);
// What the player has typed into a text field, "" for nothing: valid until it changes.
const char *get_typed_string(cog_world world, cog_entity field);
// Sets the string of the text an element shows, printf's way, only where it changed, so a still screen writes nothing.
[[gnu::format(printf, 3, 4)]] void set_label(cog_world world, cog_entity element, const char *format, ...);

// Records the destruction of entity and everything below it, destroying the texts they show, which are the game's.
void destroy_tree(screen_builder *builder, cog_entity entity);

// Puts children, children of parent, first under it in this order, moving only those out of place.
void order_children(cog_world world, cog_entity parent, const cog_entity *children, uint32_t count);

// Shows or hides an entity and all below it, writing only where it changes: a hidden element takes no room, no
// pointer and no focus.
void show(cog_world world, cog_entity entity, bool shown);

// Records a text field's parts under it: its caret, width wide in caret_color; three rectangles of its selection, in
// selection_color, which draws over the text and so is translucent; and three of the IME's composition, in
// composition_color, translucent too, since ui gives them the whole line.
void add_field_parts(screen_builder *builder, cog_entity field, float width, cog_color caret_color,
                     cog_color selection_color, cog_color composition_color);

// Records the scrollbars of a scroll area along axes, COG_UI_TRACK_X, COG_UI_TRACK_Y or both: each a track thickness
// thick in track_color, over the area's bottom or right edge, and its thumb in thumb_color, which ui sizes, places and
// hides while there is nothing to scroll.
void add_scrollbars(screen_builder *builder, cog_entity area, uint32_t axes, float thickness, cog_color track_color,
                    cog_color thumb_color);
