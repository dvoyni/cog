// ui's private header: its api's functions, the layout function over its flat array, and the count of ui's
// allocations, which ui's tests reach (architecture.md, UI and Testing).

#ifndef COG_UI_H
#define COG_UI_H

#include "cog.h"

#include <stddef.h>
#include <stdint.h>

// ui's api's functions, which api.c puts in its struct (api.md, ui), named ui_<field>. ui's own files call them
// directly; a game reaches them through the registry.
cog_ui ui_create(cog_scene scene);
void ui_destroy(cog_ui ui);
void ui_input(cog_ui ui);
void ui_update(cog_ui ui);
const cog_ui *ui_get_uis(uint32_t *count);
cog_scene ui_get_scene(cog_ui ui);
cog_component ui_element_component(void);
cog_component ui_box_component(void);
cog_component ui_state_component(void);
cog_component ui_looks_component(void);
cog_component ui_neighbours_component(void);
cog_component ui_name_component(void);
cog_component ui_scroll_component(void);
cog_component ui_field_component(void);
cog_component ui_selection_component(void);
const cog_ui_interaction *ui_get_interactions(cog_ui ui, uint32_t *count);
bool ui_is_pointer_taken(cog_ui ui);
cog_rect ui_get_window_rect(cog_ui ui, cog_entity entity);
cog_entity ui_get_target_at(cog_ui ui, cog_vec2 window_point);
void ui_scroll_into_view(cog_ui ui, cog_entity entity);
void ui_focus(cog_ui ui, cog_entity entity);
cog_entity ui_get_focus(cog_ui ui);
bool ui_is_navigation_taken(cog_ui ui);
bool ui_is_focus_shown(cog_ui ui);
bool ui_dismiss(cog_ui ui);
cog_ui_bindings ui_get_bindings(cog_ui ui);
void ui_set_bindings(cog_ui ui, const cog_ui_bindings *bindings);
cog_ui_settings ui_get_settings(cog_ui ui);
void ui_set_settings(cog_ui ui, const cog_ui_settings *settings);
void ui_start_editing(cog_ui ui, cog_entity entity);
void ui_stop_editing(cog_ui ui);
cog_entity ui_get_editing(cog_ui ui);
void ui_insert_text(cog_ui ui, cog_entity entity, const char *utf8);
void ui_delete_backward(cog_ui ui, cog_entity entity);
bool ui_test_click(cog_ui ui, cog_entity entity);

// The width an element wrapping its text to its aspect chose, kept between updates while the same entity is at the
// same place in the flat array, with what it was chosen for: the text's revision after ui's last write, its whole line
// and widest word, and the room.
typedef struct ui_ratio {
    uint64_t revision; // 0 before any choice, and where the text's measures changed meanwhile, on another thread
    float room, width, unwrapped_width, word_width;
} ui_ratio;

// An element's values along one axis, as layout reads them once a layout, each finite and known.
typedef struct ui_axis {
    bool automatic, start, end, keep; // AUTO, its edges at the start and the end set, and KEEP
    bool scrolls;                     // whether it is a scroll area along it
    bool whole;                       // whether its lengths are rounded to whole pixels, all in pixels then
    float exact, share, least, least_share, most, most_share;
    float padding_start, padding_end; // no less than 0
    float edge_start, edge_end, edge_share_start, edge_share_end, pivot;
    float gap, stretch;                // stretch no less than 0
    uint8_t align, align_self;         // its children's and its own, 0 where it is not set
} ui_axis;

// An element of the flat array: the tree under a root depth first, each element with its children's count and its
// subtree's length, so a(b(d), c(e, f)) is [a(2), b(1), d, c(2), e, f], a's length 6. An element's first child is the
// item after it, and each next child the item after its previous sibling's subtree.
typedef struct ui_item {
    cog_entity entity;
    const cog_ui_element *element; // what the game wrote, read for the layout alone
    cog_entity next_sibling;       // its node's, from which gathering goes on
    const cog_record *record;      // its entity's in the world, found as it is gathered, read until the update ends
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
    bool in_scroll;    // inside a scroll area that can move: it keeps a cog_clip, so scrolling moves no row (ui.c)
    bool out_of_sight; // wholly clipped away, with all inside it: its transform is left as it is (ui.c)
    // A scroll area's, one with COG_UI_SCROLL_X or _SCROLL_Y: how far it is scrolled from its content's start, in its
    // root's units, which ui_layout is given and holds within its range, how far it can go, which ui_layout finds, 0
    // along an axis it does not scroll, how far its content is moved, the position on whole pixels where its root
    // rounds, and where what it shows itself lies: its content box, as long as what it holds along a scrolled axis and
    // moved there.
    cog_vec2 scroll, range, scrolled;
    cog_rect inner;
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
    bool part;              // a scrollbar's part: a track, a child with COG_UI_TRACK_X or _TRACK_Y, or a track's child
                            // with COG_UI_THUMB, its thumb; out of its parent's lines, as what floats is, and sized and
                            // placed by the bar's rules
    bool floats;            // out of its parent's line, as ui_floats says
    float pixels;           // the pixels to a unit its root is laid out at, 0 where nothing is rounded
    ui_axis axes[2];        // its element's values along x and y, read once its pixels and in_line are known
    uint8_t layout;         // its element's layout, read with them, COG_UI_OVERLAY for one that is none of cog's
    bool counts_unwrapped;  // whether its height with nothing wrapped is counted along X, where it or an element around
                            // it reads it (layout.c)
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
    // The info of the text it shows as layout last read it, and how many texts layout had updated then (layout.c).
    cog_gfx_text_info text_info;
    uint64_t text_read;
    // What ui.c derives once the root is laid out, a parent's before its children's: the colour its own tint and its
    // ancestors' multiply to, the point, in its root's space, its transform lies at, the states it is in, its own, ui's
    // and its parent's, and the indices of the items nearest at or above it that set a material and a text material,
    // UINT32_MAX for none.
    cog_color tint;
    cog_vec2 anchor;
    uint32_t states;
    uint32_t material_from, text_material_from;
    // What ui.c reads once the root is laid out, kept for ui_api->input's hit tests, which never read the element: how
    // far its offset and its ancestors' slid it, its flags, whether it shows something, a sprite, a text or a colour,
    // whether it is disabled, by its own states or its parent's, its cog_draw_order, 0 for none, the index of its root
    // in the object's roots, ui's own states for it, which cog_ui_state holds, and its own cursor's shape, a cog_cursor,
    // where its flags have COG_UI_OWN_CURSOR.
    cog_vec2 slid;
    uint32_t flags;
    bool shows, disabled;
    bool field;     // whether it carries cog_ui_field, which gather reads, as layout needs it
    bool multiline; // whether that has COG_UI_FIELD_MULTILINE, which wraps it and scrolls it along Y
    cog_gfx_text field_text; // a field's, the text ui made it, shown in its element's place: {0} where that gives no font
    int32_t draw_order;
    uint32_t root;
    uint32_t ui_states;
    uint8_t cursor;
} ui_item;

// Lays out the subtree of items[0], a root, its items[0].length items, in area, the root's area in its own units, +Y
// down from the top left of its viewport, with pixels to a unit: gives each its box, in the space area is in, on whole
// pixels counted from that top left, area cut inward to them, and the block of the text it shows. A text on an element
// with COG_UI_WRAP, or on a multi-line field, is wrapped at its content box's width, written as its style's max_width
// where that differs. A field's text sets no width, and sits in the middle of its content box, or at the top of a
// multi-line field's, which is a scroll area along Y. pixels 0
// lays out a free root, at its own size from the origin, its own box its area, rounding nothing, where area does
// nothing. A value that is not finite counts as 0, and the first is logged with its entity unless *logged says one was
// already, which it then does. Allocates nothing.
void ui_layout(ui_item *items, cog_rect area, float pixels, bool *logged);

// Lays out the subtree of items[0], an element of a root laid out, as ui_layout would have, had items[0] been given
// box, in its root's units: box is its box, and what is inside it is laid out in it, rounding nothing, as box is
// unrounded, and what stays on screen slid back into it.
void ui_layout_within(ui_item *items, cog_rect box, bool *logged);

// Gives each item of the subtree of items[0], a root laid out, its clip: one whose box sticks out of the boxes of
// those around it, the intersection of theirs, is cut to it, and a COG_UI_FLOATING one is cut by none of them. The root
// is cut by nothing.
void ui_clip(ui_item *items);

// Gives each item inside items[0], laid out, its clip as ui_clip does, cut first to items[0]'s own clip.
void ui_clip_inside(ui_item *items);

// Where a and b overlap: a rectangle of no area where they do not.
cog_rect ui_intersection(cog_rect a, cog_rect b);

// Where a root's area lies: its camera's viewport, from its top left in the camera's units, the area within it, the
// whole viewport, which a root that covers the screen has, half the viewport's size, which turns a root's box into its
// position under the camera, the pixels to a unit, by which boxes lie on whole pixels, the viewport in window pixels,
// through which the pointer reaches the root, and how far along an orthographic camera's rays, which start on its near
// plane, the root lies, in the camera's own plane.
typedef struct ui_view {
    cog_rect area, whole;
    cog_vec2 half;
    float pixels;
    cog_rect viewport;
    float depth;
} ui_view;

// A root of the flat array: its item's index, its view, the orthographic camera it is under, {0} for a free root, and
// the layers its entity is drawn on, which a camera shows it on where they share a bit with the camera's.
typedef struct ui_root {
    uint32_t start;
    ui_view view;
    cog_entity camera;
    uint32_t layers;
} ui_root;

// A camera drawing into the window, through which the pointer reaches roots: its entity, its order, its layers, 0 read
// as 1, and its viewport in window pixels. The object keeps them topmost first, by order descending, then by entity
// index descending, as scene draws the later on top.
typedef struct ui_camera {
    cog_entity entity;
    int32_t order;
    uint32_t layers;
    cog_rect viewport;
} ui_camera;

// How window pixels reach a root through a camera: a root under an orthographic camera by its view, a free root by the
// camera's ray onto its plane, the plane z = 0 of its transform, with the matrix from the world into that transform's
// space and the point of its root's space, +Y down, where that transform lies.
typedef struct ui_sight {
    cog_entity camera;
    bool plane;
    ui_view view;
    cog_mat4 to_root;
    cog_vec2 anchor;
} ui_sight;

// A press ui holds on a target: the target and its item in the last layout, a hint that may be stale, how the pointer
// reaches its root, through the camera it was pressed through, as last found, the button, where in window pixels and
// when by the loop's time it was pressed, how many clicks, each soon after the one before, its click makes,
// whether the pointer has been past the drag threshold, and whether it was told to be a long press. Whether its target
// was COG_UI_DRAGGABLE as it was pressed, whether its drag has started, and where in window pixels the pointer was as
// its drag was last told of, or as it was pressed. Whether it moves a scrollbar's thumb, a left press on a part, with
// how far into the thumb the pointer holds it and where along the bar the pointer last was, in its root's units.
typedef struct ui_hold {
    cog_entity entity;
    uint32_t item;
    ui_sight sight;
    uint8_t button;
    cog_vec2 point;
    double time;
    uint32_t clicks;
    bool past_threshold, long_press;
    bool draggable, dragging;
    cog_vec2 reported;
    bool thumb;
    float grab, along;
} ui_hold;

// The pointer, the mouse that the first finger drives: whether ui knows where it is, from the mouse's first event until
// a finger lifts, and again from the next, where it is in window pixels, the target it was over as the last ui_api->input
// ended, with how the pointer reached its root, since when, and whether its dwell was told, whether it was over
// something that blocks it then, the presses held in the order made, and the last that clicked, for a double click.
typedef struct ui_pointer {
    bool known;
    cog_vec2 position;
    cog_entity hovered;
    uint32_t hovered_item;
    ui_sight hovered_sight;
    double hovered_since;
    bool dwelt;
    bool over;
    ui_hold holds[COG_MOUSE_BUTTON_COUNT];
    uint32_t hold_count;
    ui_hold last_click;
    bool clicked;
} ui_pointer;

// An entity ui_api->update gave hovered or pressed, which it takes away once it no longer is, with its item in the flat
// array then, a hint that may be stale.
typedef struct ui_marked {
    cog_entity entity;
    uint32_t item;
    uint32_t states;
} ui_marked;

// A gamepad's hold of an action, its buttons or its stick held: whether it is held, whether it acts, which a hold made
// while nothing had focus, or held as focus went, never does until it is held anew, and when it acts again, by the
// loop's time.
typedef struct ui_action_hold {
    bool held, live;
    double due;
} ui_action_hold;

// What has focus, or has it again once a focus keeper goes: the element, {0} for nothing, its item in the last layout,
// a hint that may be stale, and its box in window pixels where it was last laid out in sight, from which focus passes to
// the nearest where it goes, placed saying whether there is one.
typedef struct ui_followed {
    cog_entity entity;
    uint32_t item;
    cog_rect rect;
    bool placed;
} ui_followed;

// A focus keeper that has appeared: its element, its item in the last layout, and what had focus as it took it, which
// has it again once it goes.
typedef struct ui_keeper {
    cog_entity entity;
    uint32_t item;
    ui_followed earlier;
} ui_keeper;

// Focus: what has it, {0} for nothing, with its item in the last layout, a hint that may be stale, and its box in window
// pixels where it was last laid out in sight, from which focus passes to the nearest where it goes, placed saying
// whether there is one; what the game was last told has it, with its item and how the pointer reached its root as last
// found; whether
// the focused look shows, ui's bindings having been the last input used; whether something had focus during this
// update's ui_api->input; the bindings and the gamepads' holds of their actions; the press the press action holds, its
// entity {0} for none, at its target's centre in its root's units, and the last that clicked, for a double click; the
// focus keepers, outermost first, whether the game moved focus by ui_api->focus since the last layout and what had it
// before, which a keeper appearing around what the game focused gives it back to, the dismissals ui_api->dismiss asked
// for since the last ui_api->input, and the seconds that passed between the last two, by which the stick scrolls.
typedef struct ui_focus_state {
    cog_entity entity;
    uint32_t item;
    cog_rect rect;
    bool placed;
    cog_entity told;
    uint32_t told_item;
    ui_sight told_sight;
    bool shown, taken;
    cog_ui_bindings bindings;
    ui_action_hold actions[COG_UI_ACTION_COUNT];
    ui_hold press;
    cog_vec2 press_at;
    ui_hold last_click;
    bool clicked;
    ui_keeper *keepers;
    uint32_t keeper_count, keeper_capacity;
    bool asked;
    ui_followed asked_from;
    uint32_t dismissals;
    float passed;
} ui_focus_state;

// The flags that make a scroll area, and those of a scrollbar's track.
#define UI_SCROLLS (COG_UI_SCROLL_X | COG_UI_SCROLL_Y)
#define UI_TRACKS (COG_UI_TRACK_X | COG_UI_TRACK_Y)

// The flags layout reads of item: its element's, with a multi-line field's, which wraps as COG_UI_WRAP does and is a
// scroll area along Y.
static inline uint32_t ui_layout_flags(const ui_item *item) {
    return item->element->flags | (item->multiline ? COG_UI_WRAP | COG_UI_SCROLL_Y : 0);
}

// The text item shows where no sprite does, {0} for none: its element's, or a field's own.
static inline cog_gfx_text ui_item_get_text(const ui_item *item) {
    return item->field ? item->field_text : item->element->text;
}

// Whether item, laid out in this update, is a scrollbar's track: a part of one with a track's flag.
static inline bool ui_is_track(const ui_item *item) {
    return item->part && (item->element->flags & UI_TRACKS);
}

// Whether item, laid out in this update, is out of its parent's line, as Go's IgnoreLayout: floating, staying on
// screen, or a scrollbar's part.
static inline bool ui_floats(const ui_item *item) {
    return item->floats;
}

// vector's component along axis, 0 for X and 1 for Y.
static inline float *ui_along(cog_vec2 *vector, uint8_t axis) {
    return axis ? &vector->y : &vector->x;
}

// A scroll area's move along one axis that ui holds until a ui_api->update writes it: a glide, or where time_left is 0 a
// jump. The area, its item in the last layout, a hint that may be stale, the axis, whether the player set it off, by
// the wheel or a drag, so that it stops while the area is disabled, whether it is a coast, which ends at an end of the
// content, where ui has the area now and where it is headed, in its root's units, past an end for a coast, the seconds
// left, and the position ui last wrote along the axis, by which a write of the game's, which ends it, is told.
typedef struct ui_glide {
    cog_entity entity;
    uint32_t item;
    uint8_t axis;
    bool players, coast;
    float position, destination, time_left, written;
} ui_glide;
// Editing a text field (field.c): the field edited, {0} for none, with its item in the last layout, a hint that may be
// stale, and what the game was last told is edited; its selection, which ui writes onto the field written names once
// dirty says it changed, recorded saying whether such a write waits in the object's buffer; when it was last typed into or started, from which its caret blinks; whether a click gave it
// focus, and what had it before, which gets it back as editing ends; the keys held, those held as editing started,
// which type nothing until they are released, and the last pressed or repeated, whose typed text follows it; whether
// ui_api->input runs, which tells what editing does at once, where between inputs it is told at the next; whether a
// field was edited during this ui_api->input; the scratch strings an edit is built in; how far across the text, in its
// units, the first of several moves up or down started, which the next goes by, while has_column says the last move
// was one; and the left button's drag selecting in the field: how many clicks its press is the last of, 0 for no drag,
// what the press selected, or where what it extended is selected from, whether the pointer has moved since, and how
// far it last was past the text's side, right where positive, or a multi-line field's top, up where positive, with
// where the drag had got to then, in the text's units; how far a field of one line slides its text to the left to keep
// the caret in view, in its root's units, and whether the caret moved since the last ui_api->update, which brings a
// multi-line field's caret into view; what the game asked of fields with ui_api->insert_text and
// ui_api->delete_backward, in order, each text at its offset in request_text, which the next ui_api->input does; the
// field left mid-composition, which the commit coming as typed text while none is edited goes to, {0} once another
// starts or the composition changes while none is edited; and the IME's
// composition in the field edited, its UTF-8 in composition, "" or NULL for none, the end of its caret or range in it
// in bytes, where the caret stands,
// and the text it was last shown in, {0} for none, which it is taken off as it ends or moves to another.
typedef struct ui_field_request {
    cog_entity entity;
    uint32_t text; // an offset into request_text, UINT32_MAX for a deletion
} ui_field_request;

// The text ui made a field, which draws its string: of font, its element's text's, {0} where that font made none, which
// it is not asked for again until the font changes.
typedef struct ui_own_text {
    cog_entity entity;
    cog_gfx_font font;
    cog_gfx_text text;
} ui_own_text;

typedef struct ui_editing {
    cog_entity entity;
    uint32_t item;
    cog_entity told;
    cog_ui_selection selection;
    cog_entity written;
    bool dirty, recorded;
    double typed_at;
    bool gives_back;
    cog_entity focus_back;
    uint64_t held[(COG_KEY_COUNT + 63) / 64], used[(COG_KEY_COUNT + 63) / 64];
    uint16_t last_key;
    bool in_input, taken;
    char *typed, *result;
    uint32_t typed_capacity, result_capacity;
    float column;
    bool has_column;
    uint32_t drag_clicks;
    cog_ui_selection pressed;
    bool drag_moved;
    float past, reached;
    float slide;
    bool caret_moved;
    ui_field_request *requests;
    uint32_t request_count, request_capacity;
    char *request_text;
    uint32_t request_text_size, request_text_capacity;
    cog_entity last;
    char *composition;
    uint32_t composition_capacity;
    uint32_t composition_end;
    cog_gfx_text composed;
} ui_editing;

// The habits a text field's keys follow, by the system: Linux's, which any other system has, Windows', whose move
// forward by a word goes to the next one's start, and macOS's, of Option and Cmd, whose moves up from the first line and
// down from the last go to the text's ends.
typedef enum ui_habits { UI_HABITS_LINUX, UI_HABITS_WINDOWS, UI_HABITS_MACOS } ui_habits;

// The habits of the system platform_api->get_platform_info names: macOS's on macOS and iOS, and on the web where the
// browser's OS is one of them, Windows' on Windows and on the web where it is, and Linux's everywhere else.
ui_habits ui_read_habits(void);

// The left button's press on what areas of COG_UI_DRAG_SCROLL hold, until its release, and the drag of an area's
// content that comes of it: those areas around what was pressed, the innermost first, none where there is no press;
// the area whose content is dragged, {0} until one is, with its item in the last layout, a hint; where the button was
// pressed, in window pixels; and the pointer's speed: where it last was, how far it has moved since it first did, in
// window pixels, and in how many seconds, both counting the less the longer ago.
typedef struct ui_content_drag {
    cog_entity *areas;
    uint32_t area_count, area_capacity;
    cog_entity dragged;
    uint32_t dragged_item;
    cog_vec2 pressed;
    cog_vec2 point, movement;
    float seconds;
} ui_content_drag;

typedef struct ui_object {
    cog_ui handle;
    cog_scene scene;
    cog_world world;
    const cog_world_head *ecs; // the world's own, which an update reads entities through once it found the world alive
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
    ui_camera *window_cameras; // the cameras drawing into the window, topmost first
    uint32_t window_camera_count, window_camera_capacity;
    // A hit test's scratch: each root a camera under the pointer shows, with how the pointer reaches it, where in its
    // root's units and how far along the camera's ray.
    struct ui_seen *seen;
    uint32_t seen_capacity;
    bool logged;          // whether a mistake in an element was logged: only the first is
    bool logged_widths;   // whether one text wrapped at two widths was logged: only the first is
    cog_gfx_sprite white; // cog:sprites/white, which colour panels show, got at the first
    cog_ui_settings settings;
    ui_habits habits; // its system's, read as it was created
    ui_pointer pointer;
    cog_ui_interaction *interactions; // the last ui_api->input's
    uint32_t interaction_count, interaction_capacity;
    ui_marked marked[COG_MOUSE_BUTTON_COUNT + 4]; // what the last ui_api->update gave hovered, pressed, focused or
                                                  // editing
    uint32_t marked_count;
    ui_focus_state focus;
    // The cursor: whether ui shows a shape of its own, the shape it set, and the game's, which it gives back.
    bool showing_cursor;
    cog_cursor shown_cursor, game_cursor;
    double time; // the loop's time at the last ui_api->input, which glides step from
    bool timed;  // whether there was one
    ui_glide *glides; // at most one an area along an axis
    uint32_t glide_count, glide_capacity;
    cog_entity *into_view; // what ui_api->scroll_into_view asked to show since the last ui_api->update
    uint32_t into_view_count, into_view_capacity;
    ui_own_text *field_texts; // of the fields laid out so far and still fields, by entity index
    uint32_t field_text_count, field_text_capacity;
    cog_query removed_fields; // the entities that lost their cog_ui_field, whose texts go
    ui_editing editing;
    ui_content_drag drag;
} ui_object;

// The object id names, with its scene usable: NULL otherwise, silently for 0, and failing call for a stale one.
ui_object *ui_usable(cog_ui id, const char *call);

// Registers ui's components with ecs, once, describes them and tells ecs which components ui derives (architecture.md,
// ECS, Described components), as ui is registered, so after ecs and scene are: the process ends with a fatal log without
// either, or where a component has a name of theirs already.
void ui_register_components(void);

// ui's mark on an entity it derived a cog_sprite or a cog_text on, which it takes away with them once the element
// shows nothing or loses cog_ui_element, so an entity without it keeps the game's own. A component of ui's own, which
// cog.h leaves out.
typedef struct ui_shown {
    bool clipped;  // whether ui derived its cog_clip too
    bool material; // whether ui derived its cog_material, from a material set at or above it
    cog_component copied; // the instance component ui copied onto it from the element that set it, 0 for none
} ui_shown;

// ui's components' ids, in the order they are registered in: its public ones, which cog.h's id functions give, and
// shown, of its ui_shown.
typedef struct ui_component_ids {
    cog_component element, box, state, looks, neighbours, name, shown, scroll, field, selection;
} ui_component_ids;

extern ui_component_ids ui_components;

// The ids of scene's components ui reads and writes, kept as ui's are registered, so reading an entity's crosses no
// registry (architecture.md, Plugins: No privileged reaches).
typedef struct ui_scene_components {
    cog_component transform, node, visibility, draw_order, material, camera, sprite, text, clip;
} ui_scene_components;

extern ui_scene_components ui_scene;

// ecs_api->entity_read in u's world during ui_api->update, with no lookup of the world's handle.
const void *ui_read(const ui_object *u, cog_entity entity, cog_component component);

// Grows an array of capacity items of size to hold count, counting the allocation.
void *ui_grow(void *items, uint32_t *capacity, uint32_t count, size_t size);

// What the pointer would hit at point, in window pixels, in the flat array as the last layout left it: the index of the
// target, UINT32_MAX for none; in *blocked, where not NULL, whether anything takes the pointer there; in *topmost, where
// not NULL, the index of the topmost that takes it, UINT32_MAX for none; and in *sight, where not NULL and something
// takes it, how the pointer reaches its root.
uint32_t ui_hit(ui_object *u, cog_vec2 point, bool *blocked, uint32_t *topmost, ui_sight *sight);

// point, in window pixels, in sight's root's units, +Y down from its top left, as its boxes are; 0 where the camera's
// ray never meets a free root's plane.
cog_vec2 ui_position_in(const ui_object *u, const ui_sight *sight, cog_vec2 point);

// The rank of the topmost camera drawing into the window that shows the index'th root, 0 the topmost of all, with how
// the pointer reaches the root through it into *sight, where not NULL: UINT32_MAX where none shows it.
uint32_t ui_root_rank(const ui_object *u, uint32_t root, ui_sight *sight);

// rect, in the index'th root's space, in window pixels into *window, through the topmost camera that shows the root,
// the bounding rectangle of its projected corners for a free root: false where no camera shows it.
bool ui_window_rect_of(const ui_object *u, uint32_t root, cog_rect rect, cog_rect *window);

// entity's item in the last layout, at hint where it still is there, UINT32_MAX where it is gone.
uint32_t ui_find_item(const ui_object *u, cog_entity entity, uint32_t hint);

// Appends to this update's interactions one of kind on entity, giving it, valid until the next is told.
cog_ui_interaction *ui_tell(ui_object *u, cog_entity entity, cog_ui_interaction_kind kind, uint8_t button,
                            cog_vec2 position);

// Gives f, a new object's focus, the default bindings.
void ui_focus_init(ui_focus_state *f);

// Begins ui_api->input's reading of the bindings, now: tells first of focus the game or a layout moved since the last,
// and of the dismissals ui_api->dismiss asked for, and cancels the press action's hold on a target gone, out of sight or
// disabled.
void ui_focus_begin(ui_object *u, double now);

// Takes a key's event of the update's ordered ones, now, as the bindings say.
void ui_focus_key(ui_object *u, const cog_input_event *event, double now);

// Whether binding holds key.
bool ui_binds_key(const cog_ui_binding *binding, uint16_t key);

// Ends ui_api->input's reading of the bindings, now: takes the gamepads' buttons and sticks, and their holds' repeats.
void ui_focus_end(ui_object *u, double now);

// The click of the target at item, just told: focus moves onto it where something has focus and it is focusable.
void ui_focus_clicked(ui_object *u, uint32_t item);

// Settles focus once the flat array is laid out: the focus keepers that went give it back and those that appeared take
// it, and it passes from an element gone, without its flag, out of sight or outside the innermost keeper to the nearest
// that navigation can move onto.
void ui_focus_settle(ui_object *u);

// Whether the focused look shows.
bool ui_focus_shown(const ui_object *u);

// Moves focus onto the item at i, UINT32_MAX for nothing, telling of it at once, as navigation does.
void ui_focus_move(ui_object *u, uint32_t i);

// Gives focus to the item at i, UINT32_MAX for nothing, told of at the next ui_api->input, as ui_api->focus does.
void ui_focus_place(ui_object *u, uint32_t i);

// Whether the item at i can keep focus: a focusable element laid out where the window's pointer reaches it, inside the
// innermost focus keeper.
bool ui_focus_can_keep(const ui_object *u, uint32_t i);

// ---- text fields (field.c)

// Reads into item, just gathered, whether it is a field, and a multi-line one, and brings its text up to its string and
// to its element's text's font and style, making it where it has none.
void ui_field_read(ui_object *u, ui_item *item);

// Destroys the text of each field gone, or stripped of its cog_ui_field, since the last ui_api->update, recording into
// u's buffer taking it off an entity that still shows it: whether it recorded any.
bool ui_field_forget_removed(ui_object *u);

// Lets go of what fields hold as u is destroyed: text input turned off where one is edited, the fields' texts, taken
// off their entities where the world is still there, the scratch strings and what the game asked of fields.
void ui_field_destroy(ui_object *u);

// Begins ui_api->input's editing: tells of what the game started and stopped since the last, ends editing where
// the game or a layout moved focus off the field, reads the selection the game may have written, and does what the
// game asked of fields since, in order, now, telling COG_UI_EDIT of each change.
void ui_field_begin(ui_object *u);

// Takes a key's event of the update's ordered ones, now: whether the field edited takes it, which focus then does not.
bool ui_field_key(ui_object *u, const cog_input_event *event, double now);

// Takes typed text of the update's ordered events, now, into the field edited, or where none is, into the field left
// mid-composition, at the selection it kept.
void ui_field_text(ui_object *u, const cog_input_event *event, double now);

// Takes a change of the IME's composition of the update's ordered events, now, into the field edited: one starting over
// a selection deletes the selection first. While none is edited, the field left mid-composition takes no more.
void ui_field_composition(ui_object *u, const cog_input_event *event, double now);

// A press of button where the pointer is, on the target at item, UINT32_MAX for none or a disabled one, just told, the
// last of clicks clicks, with modifiers held, now: a press anywhere but on the field edited ends editing, and the left
// button's on a field starts it, placing the caret, or the second selecting a word and the third on a line, Shift on
// the field edited extending the selection, and starts a drag selecting on from there.
void ui_field_pressed(ui_object *u, uint32_t item, uint8_t button, uint32_t clicks, uint8_t modifiers, double now);

// Has hold, where it is the left button's on the field edited with a drag selecting in it, select up to the pointer
// once it has moved from the press, now, passed seconds after the last ui_api->input: past the side of the field's
// content box it selects on by itself, as far in the text drag scroll time as the pointer is past it.
void ui_field_drag(ui_object *u, const ui_hold *hold, float passed, double now);

// The pointer's click of the target at item, just told, before focus moves onto it: a click on the field edited
// keeps what had focus, to give it back as editing ends.
void ui_field_clicked(ui_object *u, uint32_t item);

// The press action's click of the target at item, now: a field starts being edited, the caret at its end.
void ui_field_focus_clicked(ui_object *u, uint32_t item, double now);

// action pressed, or repeated where repeat says, while a field is edited: whether editing takes it, which focus then
// does not. The press action on the field edited submits and ends editing, and dismiss ends it.
bool ui_field_act(ui_object *u, cog_ui_action action, bool repeat);

// Focus moving onto the item at i, UINT32_MAX for nothing: editing ends unless i is the field edited.
void ui_field_focus_moves(ui_object *u, uint32_t i);

// Ends ui_api->input's editing: shows the composition in the field edited, at its caret, and writes the selection where
// it changed. Whether a field was edited during it.
bool ui_field_end(ui_object *u);

// Settles editing once the flat array is laid out, before focus is passed on: editing ends where the field is gone, no
// field, disabled or out of sight, focus going back where a click gave it the field; and a multi-line field edited
// whose caret moved since scrolls at once just far enough to show it, its root placed anew, once gfx has laid out the
// text as it is, a later update's settling doing it until then.
void ui_field_settle(ui_object *u);

// Places the fields once nothing else lays the flat array out again in this update, now: keeps the field edited clear
// of the on-screen keyboard, its scroll areas scrolling it above the keyboard's top and its root, under an orthographic
// camera and not covering the screen, laid out again higher by what still reaches below it; slides the text of a field
// of one line edited just far enough to keep its caret in view; places the caret children, of COG_UI_CARET, of the
// field edited at its caret, the composition's where it is composing, and hides the others and those of its blinking
// off, the selection children, of COG_UI_SELECTION, of the field edited on its selection, and the composition children,
// of COG_UI_COMPOSITION, on its composition, in order, hiding the rest; and gives platform the field's line and caret
// in window pixels. Records into u's buffer the selection where it changed: whether it recorded it.
bool ui_field_place(ui_object *u, double now);

// Whether item, a field, has its text stick out of its box, which then cuts it.
bool ui_field_cuts_text(const ui_item *item);

// Whether the field edited is entity.
bool ui_field_edits(const ui_object *u, cog_entity entity);

// The point of rect, +Y down, that pivot names: from its centre, in shares of its size, +Y up, as a sprite's or a
// text's.
cog_vec2 ui_pivot_in(cog_rect rect, cog_vec2 pivot);

// Gives the items of the flat array, just laid out, ui's own hovered, for the target under the pointer unless it is
// disabled, pressed, for what holds a press, the pointer's or the press action's, unless it is disabled, focused, for
// what has focus while the focused look shows, and editing, for the field edited unless it is disabled: recorded into
// u's buffer where cog_ui_state changes. Whether it recorded any.
bool ui_settle_states(ui_object *u);

// Sets the cursor's shape that the elements give, through platform_api->set_cursor, where it changes: the first held
// target's, else that of the topmost under the pointer, in the flat array just laid out, each its own or the nearest
// around it that has one; and gives the game's own shape back where neither gives one.
void ui_settle_cursor(ui_object *u);

// Gives the game's own cursor shape back where ui shows one of its own, unless the game set another since.
void ui_give_cursor_back(ui_object *u);

// The topmost item at point, in window pixels, through the window's cameras as the last layout left it, that takes the
// pointer or is a scroll area, below any that lets the pointer through: what the wheel goes up from. UINT32_MAX for none.
uint32_t ui_wheel_hit(ui_object *u, cog_vec2 point);

// Lays out the root at index root of the flat array again where it is, slid and cut, for a scroll moved at once.
void ui_place_root(ui_object *u, uint32_t root);

// Marks each item of the subtree at start, cut, out of sight where it is wholly clipped away with all inside it.
void ui_find_out_of_sight(ui_object *u, uint32_t start);

// Scroll areas (scroll.c). Steps the glides to now, the loop's time at this ui_api->input, those the player set off on
// an area the last layout has disabled stopping, and those of an area gone or whose position the game wrote ending.
void ui_step_glides(ui_object *u, double now);

// Has a turn of the wheel scroll what it was turned over, as the last layout left it.
void ui_wheel(ui_object *u, const cog_input_event *event);

// Has the player scroll the item at i, a scroll area, along axis by distance in its root's units: at once from where it
// is, ending a glide or coast, or where glides says gliding on from where a glide is headed, as a notch does. False, moving
// nothing, where it has nowhere to go that way.
bool ui_scroll_by(ui_object *u, uint32_t i, uint8_t axis, float distance, bool glides);

// The units a notch of the wheel scrolls, by the settings.
float ui_scroll_step(const ui_object *u);

// Gives item, just gathered, its position: its cog_ui_scroll's where it is a scroll area, or where ui moves it, ui's,
// unless the game wrote it since ui did, which ends ui's move along that axis. A position not finite counts as 0,
// logged as a mistake.
void ui_read_scroll(ui_object *u, ui_item *item);

// Brings into view what ui_api->scroll_into_view asked for, by the layout just made, laying out again the roots of an
// area that moved at once.
void ui_settle_into_view(ui_object *u);

// Records into u's buffer the cog_ui_scroll of the item at i, a scroll area, where it changed, and settles ui's moves of
// it, those that have arrived ending: whether it recorded any.
bool ui_write_scroll(ui_object *u, uint32_t i);

// Moves each scroll area around the item at target just far enough for it to show above edge, in its root's units, +Y
// down, which INFINITY leaves out, as ui_api->scroll_into_view does, laying out again the root of an area that moved at
// once. Where it will then show, cut to the areas, into *shown.
void ui_bring_into_view(ui_object *u, uint32_t target, float edge, cog_rect *shown);

// The drag threshold in window pixels.
float ui_drag_threshold(const ui_object *u);

// Cancels the pointer's hold of button, where one holds it.
void ui_cancel_button(ui_object *u, uint8_t button);

// Where the item at i, a scroll area, is along axis as ui has it, within its range.
float ui_scroll_position(const ui_object *u, uint32_t i, uint8_t axis);

// Has the item at i, a scroll area, be at position along axis at once, within its range, ending its glide or coast.
void ui_scroll_jump(ui_object *u, uint32_t i, uint8_t axis, float position);

// Sets the item at i, a scroll area, coasting along axis by distance from where it is, in its root's units, for time
// seconds, slowing evenly, until it gets there or reaches an end. A jump, a glide and the game's write end it.
void ui_scroll_coast(ui_object *u, uint32_t i, uint8_t axis, float distance, float time);

// Ends the coasts of the scroll areas from the item at topmost, UINT32_MAX for none, upwards, where they have got to:
// whether there were any.
bool ui_stop_coasts(ui_object *u, uint32_t topmost);

// Dragged content and thumbs (drag_scroll.c). The index of the track of the scrollbar whose part is at part, with the
// axis it scrolls along in *axis: UINT32_MAX where part is no part.
uint32_t ui_track_of(const ui_object *u, uint32_t part, uint8_t *axis);

// Begins the left button's press on content, at point in window pixels, on the item at topmost, UINT32_MAX for none:
// a drag of the content of the areas of COG_UI_DRAG_SCROLL around it, which none there begins.
void ui_press_content(ui_object *u, uint32_t topmost, cog_vec2 point);

// Ends the left button's press on content with no coast, as a hold lost does.
void ui_end_content_drag(ui_object *u);

// Ends the press on content whose dragged area the last layout disabled.
void ui_settle_content_drag(ui_object *u);

// Has the press on content follow the pointer, passed seconds after this update's last ui_api->input: once it is past
// the drag threshold along an area that can move that way, that area's content is dragged, and what holds the left
// button cancelled.
void ui_follow_content(ui_object *u, float passed);

// Ends the press on content at the left button's release, passed seconds after the last ui_api->input: content it drags
// coasts on as fast as the pointer moved, slowing evenly, along each axis it can.
void ui_release_content(ui_object *u, float passed);

// Has hold, the left button's just pressed on a scrollbar's part, hold the thumb: where it is, or pressed on the track,
// with its middle brought to the pointer.
void ui_grab_thumb(ui_object *u, ui_hold *hold);

// Has the thumb hold holds follow the pointer along its bar, scrolling its area in proportion.
void ui_move_thumb(ui_object *u, ui_hold *hold);

// How many times ui has allocated memory so far, across every ui object: for tests, which see a still screen allocate
// nothing after its first update.
uint64_t ui_allocations(void);

#endif // COG_UI_H
