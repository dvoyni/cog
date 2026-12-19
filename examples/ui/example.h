// The ui example's state, which its tests read too (tests/ui/example_tests.c): the game's own, an inventory and some
// settings that know nothing of any screen, and the entities of the screens that show them (example.c).

#pragma once

#include "helpers.h"

enum { MOST_ITEMS = 12 };

// A slider's track and thumb, in the screen's units, and the steps left and right take along it.
enum { TRACK_WIDTH = 200, THUMB_WIDTH = 12, SLIDER_STEPS = 10 };

// An item the player carries: its id, which a row is tied to, never reused.
typedef struct item {
    uint32_t    id;
    const char *name;
    uint32_t    count;
    cog_color   color;
} item;

// A row of the inventory's list, tied to its item: its entity and the label of its count.
typedef struct row {
    uint32_t   item;
    cog_entity entity, count;
} row;

// A slider: its row, which takes focus and left and right, its track, which takes a press, its thumb, which is
// dragged, and the label of its value, from 0 to 1.
typedef struct slider {
    cog_entity row, track, thumb, label;
    float      value;
} slider;

typedef struct example_state {
    cog_world    world;
    cog_scene    scene;
    cog_ui       ui;
    cog_gfx_font font;

    // The game's own state.
    item     items[MOST_ITEMS];
    uint32_t item_count;
    uint32_t next_id;      // the id the next item gets
    bool     changed;      // the items or their counts changed since the rows last showed them
    uint32_t random;       // the shuffle's state
    bool     music;
    uint32_t presses;      // of the viewport's button
    float    panel_turn;   // the panel's, in radians about Y

    // The cameras: the screen's, on the window's left; the viewport's, top right; and the 3D panel's, bottom right.
    cog_entity screen_camera, viewport_camera, panel_camera;

    // The inventory: its title, its list of rows, its buttons, and the bin a row is dropped on.
    cog_entity title, list, add, loot, shuffle, bin;
    row        rows[MOST_ITEMS];
    uint32_t   row_count;
    // A row being dragged: its item, 0 for none; where the pointer holds it, from its top left, as it was pressed; and
    // its stand-in, which follows the pointer in a root of its own over the screen.
    uint32_t   dragged;
    cog_vec2   grab;
    cog_entity ghost;

    // The form: three fields, each with a placeholder label the game shows while it is empty, a slider, a checkbox,
    // and a label saying what last happened.
    cog_entity name, password, notes;
    cog_entity name_placeholder, password_placeholder, notes_placeholder;
    slider     volume;
    cog_entity checkbox;
    cog_entity last;

    // The scroll area: a grid of tiles, scrolled along both axes by the wheel, its scrollbars and dragging.
    cog_entity tiles;

    // The dialog asking whether to throw an item away: its root, a focus keeper; its question; its buttons; and the
    // item it asks of.
    cog_entity dialog, question, throw_away, keep;
    uint32_t   asked;

    // The screen in a viewport and the panel in 3D, with a button each.
    cog_entity viewport_button, panel, panel_button;
} example_state;

extern example_state example;

// Makes the world, the scene, ui and the screens, and sets the callbacks; cog_run, or a test's cog_test_run, follows.
void example_start(void);
