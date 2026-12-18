// ui's private header: the layout function over its flat array, and the count of ui's allocations, which ui's tests
// reach (architecture.md, UI and Testing).

#ifndef COG_UI_H
#define COG_UI_H

#include "cog.h"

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

// How many times ui has allocated memory so far, across every ui object: for tests, which see a still screen allocate
// nothing after its first update.
uint64_t ui_allocations(void);

#endif // COG_UI_H
