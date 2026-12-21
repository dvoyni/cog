// What each element of a laid-out root is cut to (architecture.md, UI, Drawing, Clips): every element clips what is
// inside it, so an element is cut only where its box sticks out of what the elements around it leave to be seen, the
// intersection of their boxes, and a floating one escapes them all. As the Go engine's settleClip at 6986f91c, but
// that the screen cuts nothing: the camera's viewport shows nothing past itself anyway.

#include "ui/builtin/ui.h"

#include <math.h>

// How far a box may lie past what is left to be seen and still fit: sums of shares can come out a hair past a box's
// end, as Go's stickOutTolerance allows.
static const float tolerance = 0.01f;

cog_rect ui_intersection(cog_rect a, cog_rect b) {
    float left = fmaxf(a.x, b.x), top = fmaxf(a.y, b.y);
    return (cog_rect){left, top, fmaxf(fminf(a.x + a.w, b.x + b.w) - left, 0),
                      fmaxf(fminf(a.y + a.h, b.y + b.h) - top, 0)};
}

// Gives item, a child, its clip where its box sticks out of bounds, what those around it leave: bounds itself, or an
// empty one where it is wholly clipped away, bounds having no area, the box lying wholly outside it, or the item left
// out of layout, as a scrollbar with nothing to scroll is. A box only touching bounds is not clipped away, as one of no
// area inside it is not.
static void cut(ui_item *item, cog_rect bounds) {
    cog_rect box = item->box.rect;
    item->clipped = false;
    if ((item->element->flags & COG_UI_FLOATING) && !item->left_out) return;
    if (item->left_out || bounds.w <= 0 || bounds.h <= 0 || box.x > bounds.x + bounds.w || box.x + box.w < bounds.x ||
        box.y > bounds.y + bounds.h || box.y + box.h < bounds.y) {
        item->clipped = true;
        item->clip = (cog_rect){0};
        return;
    }
    if (box.x < bounds.x - tolerance || box.y < bounds.y - tolerance ||
        box.x + box.w > bounds.x + bounds.w + tolerance || box.y + box.h > bounds.y + bounds.h + tolerance) {
        item->clipped = true;
        item->clip = bounds;
    }
}

void ui_clip(ui_item *items) {
    items[0].clipped = items[0].in_scroll = false;
    ui_clip_inside(items);
}

void ui_clip_inside(ui_item *items) {
    for (uint32_t i = 0; i < items[0].length; i++) {
        const ui_item *item = &items[i];
        // What it leaves its children to be seen: its box, cut to its own clip.
        cog_rect inside = item->clipped ? ui_intersection(item->box.rect, item->clip) : item->box.rect;
        bool in_scroll = item->in_scroll || item->range.x > 0 || item->range.y > 0;
        for (uint32_t child = i + 1, counted = 0; counted < item->children; counted++, child += items[child].length) {
            cut(&items[child], inside);
            items[child].in_scroll = in_scroll;
        }
    }
}
