// ui's private header: the layout function over its flat array, and the count of ui's allocations, which ui's tests
// reach (architecture.md, UI and Testing).

#ifndef COG_UI_H
#define COG_UI_H

#include "cog.h"

#include <stdint.h>

// An element of the flat array: the tree under a root depth first, each element with its children's count and its
// subtree's length, so a(b(d), c(e, f)) is [a(2), b(1), d, c(2), e, f], a's length 6. An element's first child is the
// item after it, and each next child the item after its previous sibling's subtree.
typedef struct ui_item {
    cog_entity entity;
    const cog_ui_element *element; // what the game wrote, read for the layout alone
    uint32_t children;             // its children's count
    uint32_t length;               // its subtree's, itself included
    cog_ui_box box;                // what the layout gives it
    // The layout's own between its loops, along x, then y:
    float room[2];          // its parent's content length where known before layout, -1 where it waits for layout
    float content[2];       // what its children give it, with its padding
    float content_least[2]; // the least they can be, with its padding
    float size[2];          // what it counts towards its parent: its length with its set edges
    float least[2];         // the least it counts towards its parent's minimum
} ui_item;

// Lays out the subtree of items[0], a root, its items[0].length items, in area, the root's area in its own units, +Y
// down: gives each its box, in the space area is in. A value that is not finite counts as 0, and the first is logged
// with its entity unless *logged says one was already, which it then does. Allocates nothing.
void ui_layout(ui_item *items, cog_rect area, bool *logged);

// How many times ui has allocated memory so far, across every ui object: for tests, which see a still screen allocate
// nothing after its first update.
uint64_t ui_allocations(void);

#endif // COG_UI_H
