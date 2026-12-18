// ui's private header: the layout function over its flat array, and the count of ui's allocations, which ui's tests
// reach (architecture.md, UI and Testing).

#ifndef COG_UI_H
#define COG_UI_H

#include "cog.h"

#include <stddef.h>
#include <stdint.h>

// The width an element wrapping its text to its aspect chose, kept between updates while the same entity is at the
// same place in the flat array, with what it was chosen for: the text's revision after ui's last write and the room.
typedef struct ui_ratio {
    uint64_t revision; // 0 before any choice
    float room, width;
} ui_ratio;

// An element of the flat array: the tree under a root depth first, each element with its children's count and its
// subtree's length, so a(b(d), c(e, f)) is [a(2), b(1), d, c(2), e, f], a's length 6. An element's first child is the
// item after it, and each next child the item after its previous sibling's subtree.
typedef struct ui_item {
    cog_entity entity;
    const cog_ui_element *element; // what the game wrote, read for the layout alone
    uint32_t children;             // its children's count
    uint32_t length;               // its subtree's, itself included
    cog_ui_box box;                // what the layout gives it
    float baseline; // its first baseline down from its content box's top, -1 for none: its text's, which layout finds,
                    // and tests set it on elements with no text as Go's stand-ins did
    ui_ratio ratio; // where it wraps its text to its aspect
    cog_rect text;  // where layout puts the block of the text it shows, in the space of its box
    float wrapped;  // the max_width layout wrote on its text, -1 where it wrote none
    cog_vec2 visual;    // the size its sprite gives it, in its root's units, 0 for none: ui reads it from the sprite
    float visual_ratio; // the width to height its sprite keeps, 0 for none, as a sprite with a 9-slice keeps
    // What ui_clip gives it: whether it is cut, its box sticking out of what the elements around it leave to be seen,
    // and where clipped, that rectangle, in the space its box is in, of no area where it is wholly clipped away.
    bool clipped;
    cog_rect clip;
    // The layout's own between its loops, along x, then y:
    float room[2];          // its parent's content length where known before layout, -1 where it waits for layout
    float content[2];       // what its children give it, with its padding
    float content_least[2]; // the least they can be, with its padding
    float size[2];          // what it counts towards its parent: its length with its set edges
    float least[2];         // the least it counts towards its parent's minimum
    float text_size[2];     // the block of the text it shows, 0 for none
    float first_baseline;   // its first baseline down from its top at the height it counts, -1 for none
    bool in_line;           // a child of a horizontal, vertical or grid but one that floats, or a free root, where
                            // edges do nothing
    float pixels;           // the pixels to a unit its root is laid out at, 0 where nothing is rounded
    float height_known;     // the height it has known before any width, which a ratio takes a width from; -1 for none
    bool left_out;          // past the last cell of a grid with columns and rows set, or inside such: not laid out
    bool starts_line;       // the first of a line after the first, in a wrapping horizontal or vertical
    // While its line is fitted along its parent's main axis: the least it can shrink to, the most it can stretch to,
    // and its stretch weight.
    float line_least, line_most, line_weight;
    float line_lost; // what rounding its length, its strip's or its column's down to a whole pixel took off it
    // A grid's columns and rows, and the axis along which one child follows the next: X fills it row by row, Y
    // column by column.
    uint32_t strips[2];
    uint8_t fill_axis;
    // As its grid's nth cell, the grid's nth column or row along the axis being laid out, while the grid's strips are
    // fitted: its length, the least it can be, and where it starts in the grid's content box. As the first child of a
    // line of a wrapping horizontal or vertical, the line's length across it and its least, while the lines are laid.
    float strip_length, strip_least, strip_start;
    // What ui.c derives once the root is laid out, a parent's before its children's: the colour its own tint and its
    // ancestors' multiply to, the point, in its root's space, its transform lies at, the states it is in, its own, ui's
    // and its parent's, and the indices of the items nearest at or above it that set a material and a text material,
    // UINT32_MAX for none.
    cog_color tint;
    cog_vec2 anchor;
    uint32_t states;
    uint32_t material_from, text_material_from;
    // What ui.c reads once the root is laid out, kept for cog_ui_input's hit tests, which never read the element: how
    // far its offset and its ancestors' slid it, its flags, whether it shows something, a sprite, a text or a colour,
    // whether it is disabled, by its own states or its parent's, its cog_draw_order, 0 for none, the index of its root
    // in the object's roots, and ui's own states for it, which cog_ui_state holds.
    cog_vec2 slid;
    uint32_t flags;
    bool shows, disabled;
    int32_t draw_order;
    uint32_t root;
    uint32_t ui_states;
} ui_item;

// How layout reaches a text: gfx's own calls, unless a test puts stand-ins in place.
extern cog_gfx_text_info (*ui_text_get_info)(cog_gfx_text text);
extern void (*ui_text_update)(cog_gfx_text text, const char *string, const cog_gfx_text_style *style);

// Lays out the subtree of items[0], a root, its items[0].length items, in area, the root's area in its own units, +Y
// down from the top left of its viewport, with pixels to a unit: gives each its box, in the space area is in, on whole
// pixels counted from that top left, area cut inward to them, and the block of the text it shows. A text on an element
// with COG_UI_WRAP is wrapped at its content box's width, written as its style's max_width where that differs. pixels 0
// lays out a free root, at its own size from the origin, its own box its area, rounding nothing, where area does
// nothing. A value that is not finite counts as 0, and the first is logged with its entity unless *logged says one was
// already, which it then does. Allocates nothing.
void ui_layout(ui_item *items, cog_rect area, float pixels, bool *logged);

// Gives each item of the subtree of items[0], a root laid out, its clip: one whose box sticks out of the boxes of
// those around it, the intersection of theirs, is cut to it, and a COG_UI_FLOATING one is cut by none of them. The root
// is cut by nothing.
void ui_clip(ui_item *items);

// Where a and b overlap: a rectangle of no area where they do not.
cog_rect ui_intersection(cog_rect a, cog_rect b);

// Where a root's area lies: its camera's viewport, from its top left in the camera's units, the area within it, the
// whole viewport, which a root that covers the screen has, half the viewport's size, which turns a root's box into its
// position under the camera, the pixels to a unit, by which boxes lie on whole pixels, and the viewport in window
// pixels, through which the pointer reaches the root.
typedef struct ui_view {
    cog_rect area, whole;
    cog_vec2 half;
    float pixels;
    cog_rect viewport;
} ui_view;

// A root of the flat array: its item's index, its view, whether the window's pointer reaches it, as it does a root under
// an orthographic camera drawing into the window, and its camera's order and entity index, by which roots under
// several cameras are on top of one another.
typedef struct ui_root {
    uint32_t start;
    ui_view view;
    bool takes_pointer;
    int32_t camera_order;
    uint32_t camera_index;
} ui_root;

// A press ui holds on a target: the target and its item in the last layout, a hint that may be stale, the view of its
// root as last found, the button, where in window pixels and when by the steps' or real clock it was pressed, how many
// clicks, each soon after the one before, its click makes, whether the pointer has been past the drag threshold, and
// whether it was told to be a long press.
typedef struct ui_hold {
    cog_entity entity;
    uint32_t item;
    ui_view view;
    uint8_t button;
    cog_vec2 point;
    double time;
    uint32_t clicks;
    bool past_threshold, long_press;
} ui_hold;

// The pointer, the mouse that the first finger drives: whether ui knows where it is, from the mouse's first event until
// a finger lifts, and again from the next, where it is in window pixels, the target it was over as the last cog_ui_input
// ended, with the view of its root, since when, and whether its dwell was told, whether it was over something that
// blocks it then, the presses held in the order made, and the last that clicked, for a double click.
typedef struct ui_pointer {
    bool known;
    cog_vec2 position;
    cog_entity hovered;
    uint32_t hovered_item;
    ui_view hovered_view;
    double hovered_since;
    bool dwelt;
    bool over;
    ui_hold holds[COG_MOUSE_BUTTON_COUNT];
    uint32_t hold_count;
    ui_hold last_click;
    bool clicked;
} ui_pointer;

// An entity cog_ui_update gave hovered or pressed, which it takes away once it no longer is, with its item in the flat
// array then, a hint that may be stale.
typedef struct ui_marked {
    cog_entity entity;
    uint32_t item;
    uint32_t states;
} ui_marked;

// A gamepad's hold of an action, its buttons or its stick held: whether it is held, whether it acts, which a hold made
// while nothing had focus, or held as focus went, never does until it is held anew, and when it acts again, by the
// steps' or real clock.
typedef struct ui_action_hold {
    bool held, live;
    double due;
} ui_action_hold;

// Focus: what has it, {0} for nothing, with its item in the last layout, a hint that may be stale, and its box in window
// pixels where it was last laid out in sight, from which focus passes to the nearest where it goes, placed saying
// whether there is one; what the game was last told has it, with its item and its root's view as last found; whether
// the focused look shows, ui's bindings having been the last input used; whether something had focus during this
// update's cog_ui_input; the bindings and the gamepads' holds of their actions; the press the press action holds, its
// entity {0} for none, at its target's centre in its root's units, and the last that clicked, for a double click.
typedef struct ui_focus {
    cog_entity entity;
    uint32_t item;
    cog_rect rect;
    bool placed;
    cog_entity told;
    uint32_t told_item;
    ui_view told_view;
    bool shown, taken;
    cog_ui_bindings bindings;
    ui_action_hold actions[COG_UI_ACTION_COUNT];
    ui_hold press;
    cog_vec2 press_at;
    ui_hold last_click;
    bool clicked;
} ui_focus;

typedef struct ui_object {
    cog_ui handle;
    cog_scene scene;
    cog_world world;
    cog_command_buffer buffer;
    cog_query cameras;  // cog_camera and cog_node, read-only
    cog_query removed;  // the rows that lost cog_ui_element
    cog_query elements; // cog_ui_element and cog_node, read-only, among which free roots are found
    ui_item *items;     // the flat array, every root's subtree after the one before
    uint32_t *parents;  // each item's parent's index, UINT32_MAX for a root
    uint32_t count, capacity, parent_capacity;
    uint32_t kept; // the items the last update left in the array, whose widths wrapped to a ratio are kept
    ui_root *roots; // the roots of the flat array, in its order
    uint32_t root_count, root_capacity;
    bool logged;          // whether a mistake in an element was logged: only the first is
    bool logged_widths;   // whether one text wrapped at two widths was logged: only the first is
    cog_gfx_sprite white; // cog:sprites/white, which colour panels show, got at the first
    cog_ui_settings settings;
    ui_pointer pointer;
    cog_ui_interaction *interactions; // the last cog_ui_input's
    uint32_t interaction_count, interaction_capacity;
    ui_marked marked[COG_MOUSE_BUTTON_COUNT + 3]; // what the last cog_ui_update gave hovered, pressed or focused
    uint32_t marked_count;
    ui_focus focus;
} ui_object;

// The object id names, with its scene usable: NULL otherwise, silently for 0, and failing call for a stale one.
ui_object *ui_usable(cog_ui id, const char *call);

// Grows an array of capacity items of size to hold count, counting the allocation.
void *ui_grow(void *items, uint32_t *capacity, uint32_t count, size_t size);

// What the pointer would hit at point, in window pixels, in the flat array as the last layout left it: the index of the
// target, UINT32_MAX for none, and in *blocked, where not NULL, whether anything takes the pointer there.
uint32_t ui_hit(const ui_object *u, cog_vec2 point, bool *blocked);

// point, in window pixels, in the units of a root in view, +Y down from its viewport's top left, as its boxes are.
cog_vec2 ui_to_root(ui_view view, cog_vec2 point);

// entity's item in the last layout, at hint where it still is there, UINT32_MAX where it is gone.
uint32_t ui_find_item(const ui_object *u, cog_entity entity, uint32_t hint);

// Appends to this update's interactions one of kind on entity.
void ui_tell(ui_object *u, cog_entity entity, cog_ui_interaction_kind kind, uint8_t button, cog_vec2 position);

// Gives f, a new object's focus, the default bindings.
void ui_focus_init(ui_focus *f);

// Begins cog_ui_input's reading of the bindings: tells first of focus the game or a layout moved since the last,
// and cancels the press action's hold on a target gone, out of sight or disabled.
void ui_focus_begin(ui_object *u);

// Takes a key's event of the update's ordered ones, now, as the bindings say.
void ui_focus_key(ui_object *u, const cog_input_event *event, double now);

// Ends cog_ui_input's reading of the bindings, now: takes the gamepads' buttons and sticks, and their holds' repeats.
void ui_focus_end(ui_object *u, double now);

// The click of the target at item, just told: focus moves onto it where something has focus and it is focusable.
void ui_focus_clicked(ui_object *u, uint32_t item);

// Passes focus on, once the flat array is laid out, from an element gone, without its flag or out of sight, to the
// nearest that navigation can move onto.
void ui_focus_settle(ui_object *u);

// Whether the focused look shows.
bool ui_focus_shown(const ui_object *u);

// Gives the items of the flat array, just laid out, ui's own hovered, for the target under the pointer unless it is
// disabled, pressed, for what holds a press, the pointer's or the press action's, unless it is disabled, and focused,
// for what has focus while the focused look shows, beside ui's others, which it leaves: recorded into u's buffer where
// cog_ui_state changes. Whether it recorded any.
bool ui_settle_states(ui_object *u);

// How many times ui has allocated memory so far, across every ui object: for tests, which see a still screen allocate
// nothing after its first update.
uint64_t ui_allocations(void);

#endif // COG_UI_H
