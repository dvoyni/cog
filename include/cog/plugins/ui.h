// cog/plugins/ui.h: ui's part of the Cog API: elements as scene entities, their layout and interaction. Transcribed
// from docs/api.md, ui; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_UI_H
#define COG_PUBLIC_UI_H

#include "../core.h"
#include "../math.h"
#include "gfx.h"
#include "ecs.h"
#include "scene.h"
#include "text_input.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cog_ui { uint64_t id; } cog_ui;

// An element's flags, each a role ui gives it:
#define COG_UI_AUTO_WIDTH        (1u << 0)    // as wide as its content
#define COG_UI_AUTO_HEIGHT       (1u << 1)    // as high as its content
#define COG_UI_AUTO_SIZE         (COG_UI_AUTO_WIDTH | COG_UI_AUTO_HEIGHT)
#define COG_UI_LEFT              (1u << 2)    // that edge is set, at edges and edges_share
#define COG_UI_RIGHT             (1u << 3)
#define COG_UI_TOP               (1u << 4)
#define COG_UI_BOTTOM            (1u << 5)
#define COG_UI_FILL_X            (COG_UI_LEFT | COG_UI_RIGHT)   // both opposite edges set, giving the parent nothing
#define COG_UI_FILL_Y            (COG_UI_TOP | COG_UI_BOTTOM)
#define COG_UI_FILL              (COG_UI_FILL_X | COG_UI_FILL_Y)
#define COG_UI_WRAP              (1u << 6)    // a horizontal breaks into lines, a vertical of a set height into columns, a text wraps
#define COG_UI_FLOATING          (1u << 7)    // out of its parent's line
#define COG_UI_STAY_ON_SCREEN    (1u << 8)    // floating, and slid back into its root's area once placed
#define COG_UI_COVER_SCREEN      (1u << 9)    // a root that ignores the safe area
#define COG_UI_KEEP_WIDTH        (1u << 10)   // never shrunk
#define COG_UI_KEEP_HEIGHT       (1u << 11)
#define COG_UI_IGNORE_SPRITE     (1u << 12)   // its sprite gives it no size and no ratio
#define COG_UI_IGNORE_CHILDREN   (1u << 13)   // its children give it no size
#define COG_UI_TARGET            (1u << 14)   // gets interactions; what is inside it and no target gives it its presses
#define COG_UI_PASS_POINTER      (1u << 15)   // lets the pointer through to what lies beneath, though it draws, with what is inside it and no target
#define COG_UI_FOCUSABLE         (1u << 16)   // takes focus, and is a target
#define COG_UI_DRAGGABLE         (1u << 17)   // is dragged, and is a target: past the drag threshold COG_UI_DRAG_START, _DRAG and _DRAG_END, never a click
#define COG_UI_OWN_CURSOR        (1u << 18)   // the pointer has its cursor's shape over it and what is inside it; without, its parent's
#define COG_UI_SCROLL_X          (1u << 19)   // a scroll area along X, its content moved by its cog_ui_scroll
#define COG_UI_SCROLL_Y          (1u << 20)
#define COG_UI_CARET             (1u << 21)   // a text field's caret: at its caret, as high as its line, while it is edited and not blinking off; hidden otherwise
#define COG_UI_FOCUS_FIRST       (1u << 22)   // takes focus first inside the focus keeper around it
#define COG_UI_KEEP_FOCUS_INSIDE (1u << 23)   // a focus keeper, such as a dialog: navigation stays inside, and cancel dismisses it
#define COG_UI_ADJUSTABLE_X      (1u << 24)   // takes left and right as COG_UI_ADJUST while focused, not focusable by itself
#define COG_UI_ADJUSTABLE_Y      (1u << 25)   // takes up and down so
#define COG_UI_DRAG_SCROLL       (1u << 26)   // on a scroll area: the left button drags its content past the drag threshold, which then coasts
#define COG_UI_TRACK_X           (1u << 27)   // a child of a scroll area: its scrollbar's track along X, at its bottom, a target ui sizes, places and hides
#define COG_UI_TRACK_Y           (1u << 28)   // its track along Y, at its right
#define COG_UI_THUMB             (1u << 29)   // a child of a track: its thumb, a target ui sizes and places, dragged by the left button
#define COG_UI_SELECTION         (1u << 30)   // a child of a text field: a rectangle of its selection, the first, the block of whole lines or the last, in order, while it is edited; hidden otherwise. Drawn over the text, so translucent
#define COG_UI_COMPOSITION       (1u << 31)   // a child of a text field: a rectangle of the IME's composition, the first, the block of whole lines or the last, in order, while it is edited and composing; hidden otherwise. Its underline

// An element's states, rising: of two, the higher is later here, and the game's own are above them all. The game's are
// in cog_ui_element's states, ui's in cog_ui_state; an element is in its own, ui's and its parent's, a COG_UI_FLOATING
// one in none of its anchor's.
#define COG_UI_DISABLED   (1u << 0)   // the game's: switched off
#define COG_UI_ACTIVE     (1u << 1)   // the game's: switched on or chosen, as an open tab
#define COG_UI_FOCUSED    (1u << 2)   // ui's: what keys and gamepad buttons act on, while the focused look shows
#define COG_UI_HOVERED    (1u << 3)   // ui's: under the pointer
#define COG_UI_PRESSED    (1u << 4)   // ui's: held by a press
#define COG_UI_EDITING    (1u << 5)   // ui's: a text field being typed into
#define COG_UI_GAME_STATE (1u << 6)   // the lowest of the game's own; its others are the bits above it

// An element's layout, how it places its children: an overlay in its content box, a horizontal from left to right, a
// vertical from top to bottom, a grid in cells.
enum { COG_UI_OVERLAY, COG_UI_HORIZONTAL, COG_UI_VERTICAL, COG_UI_GRID };

// An alignment, where children sit in the room their parent has to spare along an axis and how it is spread among
// them; along a horizontal's or vertical's main axis its own, and across it, or in an overlay, each child's as a line
// of one. 0 is start in align_x and align_y, and the parent's in align_self_x and align_self_y.
enum {
    COG_UI_START = 1,
    COG_UI_CENTER,
    COG_UI_END,
    COG_UI_STRETCH,         // along: AUTO children with no share and no stretch weight stretch by 1; across: they fill
    COG_UI_SPACE_BETWEEN,   // across: stretch
    COG_UI_SPACE_AROUND,    // across: centre
    COG_UI_BASELINE,        // across a horizontal: on one baseline, one with none centred; elsewhere: centre
};

// How an element's sprite lies in its content box: stretched over it, contained, as large as fits with its ratio, in its
// middle, or covering it, as small as covers it with its ratio, in its middle, and cut to it.
enum { COG_UI_FIT_STRETCH, COG_UI_FIT_CONTAIN, COG_UI_FIT_COVER };

// Written by the game, beside cog_node. Sizes are in the world units of the camera its root is under. Zero is zero:
// with no COG_UI_AUTO_* flag a size of 0 is 0, so a zeroed element is 0×0. An element whose parent is an orthographic
// camera is a root, laid out in that camera's viewport, inside the window's safe area where the camera draws into the
// window.
typedef struct cog_ui_element {
    cog_gfx_sprite sprite;                     // shows one or the other
    cog_gfx_text   text;                       // the game's own: it makes, updates and destroys it
    cog_color      color;                      // multiplies them, 0 = white; with neither, a colour panel over its box
    uint32_t       flags;                      // COG_UI_*
    uint32_t       states;                     // the game's: COG_UI_DISABLED, COG_UI_ACTIVE and its own from COG_UI_GAME_STATE
    uint8_t        layout;                     // COG_UI_OVERLAY, _HORIZONTAL, _VERTICAL or _GRID; 0 = overlay
    uint8_t        align_x, align_y;           // its children's, COG_UI_START to COG_UI_BASELINE; 0 = start
    uint8_t        align_self_x, align_self_y; // its own across its parent's line; 0 = as its parent says
    uint16_t       columns, rows;              // a grid's; 0 = it chooses
    float          width, height, width_share, height_share;   // an exact value is added to its share of the parent
    float          min_width, min_height, min_width_share, min_height_share;   // 0 = its content's
    float          max_width, max_height, max_width_share, max_height_share;   // 0 = none
    cog_insets     padding, edges, edges_share;
    float          gap_x, gap_y, stretch_x, stretch_y;
    float          aspect;                     // width to height; 0 = its sprite's
    cog_vec2       pivot, offset;              // pivot: shares of its size; offset: slides it and all inside it after layout, unrounded
    cog_material   material;                   // for the sprites inside it, inherited down; 0 = its parent's
    cog_material   text_material;              // for the texts inside it, inherited down; 0 = its parent's
    cog_color      tint;                       // multiplies its colour and every colour inside it; 0 = white
    uint8_t        fit;                        // COG_UI_FIT_STRETCH, _CONTAIN or _COVER; 0 = stretch
    uint8_t        cursor;                     // a cog_cursor, the shape over it with COG_UI_OWN_CURSOR
} cog_ui_element;

// Derived by ui_api->update, which the game reads but never writes: an element's box in its root's space, +Y down from
// the top left of its root's area, under an orthographic camera its viewport's, and its content box, inside its
// padding. Stamped only where it changed; removing cog_ui_element takes it away. ui also writes the position alone of
// each element's cog_transform, adding one where it has none, turned over to +Y up: its box's top left, or where its
// sprite's or text's pivot lies where it shows one; scale and rotation stay the game's, and removing cog_ui_element
// leaves the transform.
typedef struct cog_ui_box {
    cog_rect rect;
    cog_rect content;
} cog_ui_box;

// Derived by ui_api->update, which the game reads but never writes: the element's own COG_UI_FOCUSED, _HOVERED,
// _PRESSED and _EDITING, stamped only where they change and kept out of the element, so a hover marks no element
// changed; an element without it is in none. Removing cog_ui_element takes it away.
typedef struct cog_ui_state {
    uint32_t states;
} cog_ui_state;

// Written by the game beside an element: what it shows in its states. An entry counts for every state in its mask, and
// the highest state the element is in with an entry wins, the last entry for it among several: its sprite replaces the
// sprite ui derives, a sprite's or a colour panel's, and its colour the element's, 0 keeping the element's own. A look
// never changes a size: layout reads the element's own sprite.
typedef struct cog_ui_look {
    uint32_t       states;   // COG_UI_DISABLED and the rest; 0 = an entry unused
    cog_color      color;    // times the tints it is in, as the element's
    cog_gfx_sprite sprite;   // nothing on a text
} cog_ui_look;

typedef struct cog_ui_looks {
    cog_ui_look looks[4];
} cog_ui_looks;

// Written by the game beside a focusable element where the laid-out rectangles mislead: the element each direction
// moves focus onto from it, {0} for the nearest that way. One focus cannot move onto counts as {0}; the element itself
// keeps focus there.
typedef struct cog_ui_neighbours {
    cog_entity up, down, left, right;
} cog_ui_neighbours;

// Written by the game beside an element, for an agent to find it by, whatever the language (see MCP): no player sees it,
// ui does nothing with it, and several elements may share one.
typedef struct cog_ui_name {
    const char *name;   // shared, not copied: a literal, or what core_api->string_keep gives
} cog_ui_name;

// On a scroll area, an element with COG_UI_SCROLL_X or _SCROLL_Y, added by ui_api->update as cog_ui_box is: how far its
// content is scrolled from its start, in its root's units, and how far it can go, which ui writes. The game writes
// position to jump, ending any glide or coast along that axis; ui holds it within range, a position past the end meaning the
// end, so FLT_MAX follows a log's end, and one not finite counts as 0, logged. Stamped only where it changed.
typedef struct cog_ui_scroll {
    cog_vec2 position;
    cog_vec2 range;
} cog_ui_scroll;

// What happened to a target, an element with COG_UI_TARGET, in the order it happened:
typedef enum cog_ui_interaction_kind {
    COG_UI_DOWN,           // a press on it
    COG_UI_UP,             // the release of a press on it, wherever the pointer is
    COG_UI_CLICK,          // a release over it, after its COG_UI_UP, unless the press became a long press or a drag
    COG_UI_DOUBLE_CLICK,   // after a COG_UI_CLICK: the second of two whose presses came within the double-click time and the drag threshold
    COG_UI_LONG_PRESS,     // a press held within the drag threshold for the long-press time
    COG_UI_IN,             // the pointer coming onto it
    COG_UI_OUT,            // the pointer leaving it, or it being disabled or gone under the pointer
    COG_UI_CANCEL,         // a press lost without a release: cancelled by platform, the target disabled or gone, the button pressed again, or a COG_UI_DRAG_SCROLL area's content dragged
    COG_UI_DWELL,          // once, when the pointer has rested on it for the dwell time
    COG_UI_FOCUS_IN,       // focus coming onto it
    COG_UI_FOCUS_OUT,      // focus leaving it
    COG_UI_DRAG_START,     // a COG_UI_DRAGGABLE target's hold first past the drag threshold, as an update ends or at its release
    COG_UI_DRAG,           // after COG_UI_DRAG_START, as each update ends until the release, though nothing moved
    COG_UI_DRAG_END,       // the release of a drag, before its COG_UI_UP, and no COG_UI_CLICK
    COG_UI_EDIT_START,     // a text field starting to be edited
    COG_UI_EDIT,           // a text field's string changed by editing
    COG_UI_SUBMIT,         // a text field submitted, by Enter or the press action, before its COG_UI_EDIT_END
    COG_UI_EDIT_END,       // a text field no longer edited
    COG_UI_DISMISS,        // cancel, or ui_api->dismiss, reaching it, the innermost focus keeper, not disabled
    COG_UI_ADJUST,         // a direction it took, focused and adjustable along it, at the press and each repeat
} cog_ui_interaction_kind;

typedef struct cog_ui_interaction {
    cog_entity entity;     // the target
    uint8_t    kind;       // cog_ui_interaction_kind
    uint8_t    button;     // cog_mouse_button; a finger is the left one; COG_UI_IN, _OUT, _DWELL, _FOCUS_*, _EDIT_*, _EDIT, _SUBMIT, _DISMISS and _ADJUST: 0
    cog_vec2   position;   // the pointer, in the target's root's units, +Y down from its top left, as cog_ui_box; a press by the bindings: the target's centre
    cog_vec2   moved;      // drags: since the last report, in the target's root's units; COG_UI_DRAG_START: 0; COG_UI_ADJUST: the direction, -1 or 1 along its axis
    cog_entity over;       // drags: the target under the pointer, disabled or not, the drop target; {0} for none
} cog_ui_interaction;

// What a player asks of focus, by the keys and gamepad buttons bound to it:
typedef enum cog_ui_action {
    COG_UI_ACTION_UP, COG_UI_ACTION_DOWN, COG_UI_ACTION_LEFT, COG_UI_ACTION_RIGHT,   // to the nearest that way
    COG_UI_ACTION_NEXT, COG_UI_ACTION_PREVIOUS,   // in tree order, wrapping; Shift held turns next into previous
    COG_UI_ACTION_PRESS,                          // a left press and release of what has focus
    COG_UI_ACTION_DISMISS,                        // cancel
    COG_UI_ACTION_PAGE_UP, COG_UI_ACTION_PAGE_DOWN,
    COG_UI_ACTION_COUNT
} cog_ui_action;

// A stick bound whole, to the directions or to scrolling:
enum { COG_UI_STICK_NONE, COG_UI_STICK_LEFT, COG_UI_STICK_RIGHT };

#define COG_UI_ANY_GAMEPAD UINT32_MAX   // the bindings' gamepad: a pad in any slot drives ui

typedef struct cog_ui_binding {
    uint16_t keys[4];   // cog_key; COG_KEY_UNKNOWN = none
    uint32_t buttons;   // 1 << cog_gamepad_button for each bound
} cog_ui_binding;

// ui's bindings, each action's keys and gamepad buttons, with no chords and no mouse buttons. Defaults: the arrows,
// the d-pad and the left stick move, Enter and COG_GAMEPAD_SOUTH press, Escape and COG_GAMEPAD_EAST dismiss, Tab is
// next and Shift+Tab previous, Page Up and Page Down page, the right stick scrolls, any gamepad. A held gamepad button
// or stick repeats its action on ui's timing, a key on the system's; press and dismiss act once a press.
typedef struct cog_ui_bindings {
    cog_ui_binding actions[COG_UI_ACTION_COUNT];   // by cog_ui_action
    uint8_t        move_stick, scroll_stick;       // COG_UI_STICK_NONE, _LEFT or _RIGHT
    uint32_t       gamepad;                        // a slot, or COG_UI_ANY_GAMEPAD
} cog_ui_bindings;

// ui's settings, each 0 for its default.
typedef struct cog_ui_settings {
    float drag_threshold;      // points, times the window's scale; 0 = 4
    float double_click_time;   // seconds from press to press; 0 = 0.5
    float long_press_time;     // seconds; 0 = off
    float dwell_time;          // seconds; 0 = off
    float focus_repeat_delay;      // seconds a held gamepad button or stick waits before its action repeats; 0 = 0.4
    float focus_repeat_interval;   // seconds between its repeats; 0 = 0.1
    float stick_threshold;         // how far a stick is pushed to count as a direction, 0 to 1; 0 = 0.5
    bool  always_show_focus;       // the focused look shows while the pointer is in use too
    float scroll_step;             // units a notch of the wheel scrolls; 0 = 60
    float scroll_glide;            // seconds a notch or ui_api->scroll_into_view glides for, slowing by the square of the time left; 0 = 0.1
    bool  instant;                 // nothing glides or coasts: a scroll is where it is headed at once
    float caret_blink_time;        // seconds a text field's caret shows, then hides, solid while typing; 0 = 0.53
    bool  steady_caret;            // the caret never blinks
    float stick_scroll_speed;      // units a second the scroll stick scrolls at, pushed to its end; 0 = 800
    float scroll_coast;            // seconds content dragged by COG_UI_DRAG_SCROLL coasts for once released, slowing evenly; 0 = 0.5
    float text_drag_scroll_time;   // seconds a drag past a text field's side takes to select on as far as the pointer is past it; 0 = 0.2
} cog_ui_settings;

// A text field: an element that also carries the game's cog_ui_field, focusable, and so a target, as though it had
// COG_UI_FOCUSABLE, and showing the text cursor shape unless it has COG_UI_OWN_CURSOR. Its string is its own: ui writes
// an edit into it and tells COG_UI_EDIT, so typing costs the game no calls; the game reads it when it cares, through
// ecs_api->entity_read, and may set it at any time by ecs_api->string_set, the caret staying where it was, or at the
// end where that is past it. The element's text gives the font and the style alone, its own string shown nowhere: any
// number of fields may share one, but no label that wraps, whose width ui writes into its style. From it ui makes each
// field the text it draws at the first ui_api->update to lay it out, follows a change of either, and destroys it once
// the field is gone or no field, or with the ui; a field whose element has no text shows none and cannot be edited.
// Typing, Backspace and Delete go by gfx's characters, a code point with the combining marks after it; control
// characters and line and paragraph separators are never typed. The text never sets its width, but sets its height: a
// single line sits in the middle of its content box and, while it is edited, slides across just far enough to keep the
// caret in view; a multi-line field's text sits at the top and wraps, as COG_UI_WRAP has it, and the field is a scroll
// area along Y, as COG_UI_SCROLL_Y has it, growing up to its maximum height and then scrolling, at once, just far
// enough to keep the caret in view as it is typed at or moved.
#define COG_UI_FIELD_MULTILINE       (1u << 0)   // many lines, wrapping and scrolling along Y; Enter breaks a line, a line break counting as a character
#define COG_UI_FIELD_SUBMIT_ON_ENTER (1u << 1)   // a multi-line field submits on Enter, and Shift+Enter breaks a line

typedef struct cog_ui_field {
    char    *string;       // UTF-8, what the player has typed, the entity's own, a COG_FIELD_STRING_COPY: changed in a living field by ecs_api->string_set alone; NULL = empty. A command and a prefab copy what they are given
    uint32_t flags;        // its COG_UI_FIELD_* flags; 0 for one line
    uint32_t max_length;   // in characters; 0 = none. An insert takes the whole characters that fit once the selection is gone; where none fit nothing changes
    uint8_t  kind;         // the cog_text_input turned on while it is edited; COG_TEXT_INPUT_OFF = text, or password where its text's style has a mask
    bool   (*allow)(void *payload, uint32_t code_point);   // asked of each code point typed, before ui writes; NULL allows everything. No file or tool knows of it or its payload, so the game gives them again to a field it loads
    void    *allow_payload;
} cog_ui_field;

// Added by ui to a field as it starts being edited, and written by the game to set it: the selection, in bytes into
// the string, equal for a bare caret. It is kept once editing ends, so editing resumes where it was. An offset past
// the end stands for the end, and one inside a character for its start.
typedef struct cog_ui_selection {
    uint32_t anchor, caret;
} cog_ui_selection;

COG_STATIC_ASSERT(sizeof(cog_ui_element) == 200 && offsetof(cog_ui_element, color) == 16 &&
                  offsetof(cog_ui_element, flags) == 20 && offsetof(cog_ui_element, states) == 24 &&
                  offsetof(cog_ui_element, layout) == 28 && offsetof(cog_ui_element, columns) == 34 &&
                  offsetof(cog_ui_element, width) == 40 && offsetof(cog_ui_element, min_width) == 56 &&
                  offsetof(cog_ui_element, max_width) == 72 && offsetof(cog_ui_element, padding) == 88 &&
                  offsetof(cog_ui_element, gap_x) == 136 && offsetof(cog_ui_element, aspect) == 152 &&
                  offsetof(cog_ui_element, pivot) == 156 && offsetof(cog_ui_element, offset) == 164 &&
                  offsetof(cog_ui_element, material) == 176 && offsetof(cog_ui_element, text_material) == 184 &&
                  offsetof(cog_ui_element, tint) == 192 && offsetof(cog_ui_element, fit) == 196 &&
                  offsetof(cog_ui_element, cursor) == 197, "cog_ui_element's layout");
COG_STATIC_ASSERT(sizeof(cog_ui_box) == 32 && offsetof(cog_ui_box, content) == 16, "cog_ui_box's layout");
COG_STATIC_ASSERT(sizeof(cog_ui_state) == 4 && sizeof(cog_ui_look) == 16 && offsetof(cog_ui_look, sprite) == 8 &&
                  sizeof(cog_ui_looks) == 64, "cog_ui_state's and cog_ui_looks' layout");
COG_STATIC_ASSERT(sizeof(cog_ui_interaction) == 36 && offsetof(cog_ui_interaction, kind) == 8 &&
                  offsetof(cog_ui_interaction, button) == 9 && offsetof(cog_ui_interaction, position) == 12 &&
                  offsetof(cog_ui_interaction, moved) == 20 && offsetof(cog_ui_interaction, over) == 28,
                  "cog_ui_interaction's layout");
COG_STATIC_ASSERT(sizeof(cog_ui_neighbours) == 32 && sizeof(cog_ui_binding) == 12 && sizeof(cog_ui_bindings) == 128 &&
                  offsetof(cog_ui_bindings, move_stick) == 120 && offsetof(cog_ui_bindings, gamepad) == 124,
                  "cog_ui_neighbours' and cog_ui_bindings' layout");
COG_STATIC_ASSERT(sizeof(cog_ui_scroll) == 16 && offsetof(cog_ui_scroll, range) == 8, "cog_ui_scroll's layout");
COG_STATIC_ASSERT(sizeof(cog_ui_settings) == 64 && offsetof(cog_ui_settings, always_show_focus) == 28 &&
                  offsetof(cog_ui_settings, scroll_step) == 32 && offsetof(cog_ui_settings, instant) == 40 &&
                  offsetof(cog_ui_settings, caret_blink_time) == 44 && offsetof(cog_ui_settings, steady_caret) == 48 &&
                  offsetof(cog_ui_settings, stick_scroll_speed) == 52 &&
                  offsetof(cog_ui_settings, scroll_coast) == 56 &&
                  offsetof(cog_ui_settings, text_drag_scroll_time) == 60,
                  "cog_ui_settings' layout");
COG_STATIC_ASSERT(offsetof(cog_ui_field, flags) == sizeof(char *) &&
                  offsetof(cog_ui_field, max_length) == sizeof(char *) + 4 &&
                  offsetof(cog_ui_field, kind) == sizeof(char *) + 8 && sizeof(cog_ui_selection) == 8,
                  "cog_ui_field's and cog_ui_selection's layout");

typedef struct cog_ui_api {
    // Objects and updates.
    // One ui object over a scene, one per scene; {0} for a scene that cannot be used or has one already. The scene
    // knows nothing of it: whoever creates it destroys it, before its scene. Destroying it leaves the entities as they
    // are, but takes off each text field the text ui made it.
    cog_ui (*create)(cog_scene scene);
    void (*destroy)(cog_ui ui);
    // An update with UI: ui_api->input, which takes the update's input against the last layout; the game, which reacts,
    // writes its elements and drains its buffers; ui_api->update, which lays the tree out and derives;
    // scene_api->update. Neither drains the game's buffers. ui_api->update may run twice in an update.
    void (*input)(cog_ui ui);
    void (*update)(cog_ui ui);

    // ui's components' ids, there from cog_ui_builtin_register on, before any world, which registers and describes them.
    // A game registers its own after:
    cog_component (*element_component)(void);   // holds a cog_ui_element
    cog_component (*box_component)(void);       // holds a cog_ui_box
    cog_component (*state_component)(void);     // holds a cog_ui_state
    cog_component (*looks_component)(void);     // holds a cog_ui_looks
    cog_component (*neighbours_component)(void); // holds a cog_ui_neighbours
    cog_component (*scroll_component)(void);    // holds a cog_ui_scroll
    cog_component (*field_component)(void);      // holds a cog_ui_field
    cog_component (*selection_component)(void);  // holds a cog_ui_selection

    // Interactions, the pointer and focus.
    // This update's interactions, as ui_api->input found them, in the order they happened; valid until the next
    // ui_api->input. Each press and release is tested where it happened against the last layout, and the pointer's
    // arriving and leaving where it is once the update's input is taken.
    const cog_ui_interaction *(*get_interactions)(cog_ui ui, uint32_t *count);
    // Whether the pointer is over something that blocks it, as the last ui_api->input left it, or a press is held on a
    // target: the game then keeps the click and the wheel from its world.
    bool (*is_pointer_taken)(cog_ui ui);
    // entity's visible box in window pixels, as the last ui_api->update laid it out: its box cut by its clip and its
    // camera's viewport; {0} where it is out of sight, wholly clipped away, drawn into a texture, or no element laid
    // out.
    cog_rect (*get_window_rect)(cog_ui ui, cog_entity entity);
    // The target the pointer would hit at window_point, as the last ui_api->update laid it out, disabled or not; {0}
    // where nothing takes the pointer there, or what does is in no target.
    cog_entity (*get_target_at)(cog_ui ui, cog_vec2 window_point);
    // Glides every scroll area around entity, from the innermost outwards, just far enough for it to show, at the next
    // ui_api->update, by where that update places it; at once with instant. Nothing for one not laid out.
    void (*scroll_into_view)(cog_ui ui, cog_entity entity);

    // Moves focus to entity, an element with COG_UI_FOCUSABLE, or a text field, as the world holds it now, disabled or
    // not, or clears it for {0}: fails for any other, changing nothing. Its COG_UI_FOCUS_OUT and COG_UI_FOCUS_IN are
    // told first at the next ui_api->input, as are those of focus passed on by a layout.
    void (*focus)(cog_ui ui, cog_entity entity);
    // What has focus, {0} for nothing. Each ui_api->update passes focus on an element destroyed, without its flag, or
    // out of sight to the nearest that navigation can move onto, by the straight distance between their rectangles.
    cog_entity (*get_focus)(cog_ui ui);
    // Whether something had focus during this update's ui_api->input, so ui read its bindings: true for the rest of the
    // update though the game clears focus. While it is true the game reads none of its own buttons, keys and
    // sticks.
    bool (*is_navigation_taken)(cog_ui ui);
    // Whether the focused look shows, cog_ui_state's COG_UI_FOCUSED on what has focus: while something has focus and
    // ui's bindings were the last input used, or always with always_show_focus.
    bool (*is_focus_shown)(cog_ui ui);
    // Sends COG_UI_DISMISS to the innermost focus keeper, told at the next ui_api->input, which a
    // platform_api->on_window_close callback, as Android's Back calls, comes before: whether there is one, so the
    // callback quits where there is none. A disabled keeper counts, and is told nothing.
    bool (*dismiss)(cog_ui ui);

    // Bindings.
    cog_ui_bindings (*get_bindings)(cog_ui ui);
    // A key past cog_key's, a button past cog_gamepad_button's, an unknown stick or a slot past the last fails the
    // call, which then changes nothing.
    void (*set_bindings)(cog_ui ui, const cog_ui_bindings *bindings);

    // Settings.
    cog_ui_settings (*get_settings)(cog_ui ui);
    // A setting below 0 or not finite fails the call, which then changes nothing.
    void (*set_settings)(cog_ui ui, const cog_ui_settings *settings);

    // Text fields.
    // Editing is apart from focus, one field at a time. A left press on a field starts it, placing the caret, and the
    // press action on a focused one at its release, the caret at the end. A press anywhere else, focus moving, dismiss,
    // and the field disabled, gone or out of sight end it; Enter, or the press action on the field edited, submits and
    // ends it, but in a multi-line field, where Enter breaks the line and the press action ends it unsubmitted, unless
    // it has COG_UI_FIELD_SUBMIT_ON_ENTER; a repeat never submits. A key held as it starts types nothing until it is
    // released. Focus a click gave the field goes back as editing ends. ui turns text input on, of the
    // field's kind, as editing starts, and off as it ends. ui_api->start_editing and ui_api->stop_editing move no
    // focus, and what they do is told at the next ui_api->input.
    void (*start_editing)(cog_ui ui, cog_entity entity);   // a field the last ui_api->update laid out in sight; nothing for a disabled one; fails for what is no field
    void (*stop_editing)(cog_ui ui);
    cog_entity (*get_editing)(cog_ui ui);   // the field edited, {0} for none

    // The game driving a field, as an on-screen keyboard of its own does: what typing and Backspace do, limits
    // included, at the caret of the field edited, the selection a field kept, or the end of one never edited, in the
    // order called, at the next ui_api->input, before the player's input, which tells each COG_UI_EDIT. A disabled
    // field takes none. Each fails for what is no field.
    void (*insert_text)(cog_ui ui, cog_entity entity, const char *utf8);
    void (*delete_backward)(cog_ui ui, cog_entity entity);

    // Tests: clicks entity's centre with the left button, as ui_api->get_window_rect gives it from the last layout:
    // injects a mouse move there, a press and a release, through platform_api's test_mouse_move,
    // test_mouse_button_down and test_mouse_button_up, which the next step's ui_api->input takes as a click in one
    // update. False, failing, injecting nothing, where entity is out of sight, or the pointer would hit another target
    // or none there.
    bool (*test_click)(cog_ui ui, cog_entity entity);

    // Every ui there is, in the order made; valid until the next ui_api->create or ui_api->destroy.
    const cog_ui *(*get_uis)(uint32_t *count);
    cog_scene (*get_scene)(cog_ui ui);   // the scene it was made over
    cog_component (*name_component)(void);   // holds a cog_ui_name; its id, as ui's other components'
} cog_ui_api;

#define COG_UI_API         "cog.ui"
#define COG_UI_API_VERSION COG_VERSION_NUM(2, 0, 0)

static inline const cog_ui_api *cog_ui_api_get(void);   // the registered ui at this header's version, or NULL

// Registers ui's plugin, which cog_plugin_register_builtins does after scene's: cog's ui, under COG_UI_API, in the
// place of whatever is there. Requires core, ecs, scene, gfx, platform and text_input. It registers ui's components with
// ecs, so ecs's and scene's plugins come before it, and a game's own components after: without either, or with a
// component of one of their names, it ends the process with a fatal log.
COG_API void cog_ui_builtin_register(void);

// Registers ui's tool for agents, ui_elements, with MCP: called after MCP's plugin is registered and before cog_run;
// without MCP registered it ends the game with a fatal log. A game that does not call it links none of it. Requires
// ui and mcp.
COG_API void cog_ui_mcp_register(void);

static inline const cog_ui_api *cog_ui_api_get(void) {
    return (const cog_ui_api *)cog_api_get(COG_UI_API, COG_UI_API_VERSION);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_UI_H
