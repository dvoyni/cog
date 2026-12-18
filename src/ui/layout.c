// Layout over the flat array (architecture.md, UI, Layout): each element sized on each axis by Go's rules as cog
// changes them, an overlay's children placed in its content box by their edges, pivots and alignment, a root in its
// area as in an overlay, and a horizontal's or vertical's children one after another along its main axis, with its
// gaps, stretched or shrunk to fit and spread by its alignment, and aligned across it, a horizontal's on a baseline.
//
// Five loops over the array, with no recursion, in Go's order: the first, parents before their children, finds each
// element's room, its parent's content length where it is known before layout; then along X, and then along Y, so that
// a height can follow the final width, one from the last item back finds what each counts towards its parent, and its
// baseline along Y, and one with parents before their children again the final lengths and places.
// What counts towards the parent and what is taken from it are kept apart: the exact value, or the content with AUTO,
// counts; a share is of the parent once it is sized, and adds to the exact value. Mistakes stop nothing: a negative
// size counts as 0 once its share is added, a negative limit, padding or weight as 0, and a value that is not finite,
// or a layout or alignment that is none of cog's, as 0, the first logged.
//
// A text an element shows is content as its children are (architecture.md, UI, Text in layout): its line, or wrapping
// its whole line or the width its aspect chose, at least its widest word, and its height at its content box's final
// width, which it is wrapped at; its block sits in the content box by the element's alignment.

#include "ui/ui.h"
#include "cog.h"

#include <math.h>
#include <stddef.h>

enum { X, Y };

cog_gfx_text_info (*ui_text_get_info)(cog_gfx_text text) = cog_gfx_text_get_info;
void (*ui_text_update)(cog_gfx_text text, const char *string, const cog_gfx_text_style *style) = cog_gfx_text_update;

// An element's values along one axis, each finite and known.
typedef struct axis {
    bool automatic, start, end, keep; // AUTO, its edges at the start and the end set, and KEEP
    float exact, share, least, least_share, most, most_share;
    float padding_start, padding_end; // no less than 0
    float edge_start, edge_end, edge_share_start, edge_share_end, pivot;
    float gap, stretch;                // stretch no less than 0
    uint8_t align, align_self;         // its children's and its own, 0 where it is not set
} axis;

// The fields axis reads, in its order: each one's offset in cog_ui_element along x and y, and its names, for the log.
#define FIELD(x, y) {{offsetof(cog_ui_element, x), offsetof(cog_ui_element, y)}, {#x, #y}}
static const struct {
    size_t offset[2];
    const char *name[2];
} fields[] = {
    FIELD(width, height),           FIELD(width_share, height_share),     FIELD(min_width, min_height),
    FIELD(min_width_share, min_height_share), FIELD(max_width, max_height), FIELD(max_width_share, max_height_share),
    FIELD(padding.left, padding.top), FIELD(padding.right, padding.bottom), FIELD(edges.left, edges.top),
    FIELD(edges.right, edges.bottom), FIELD(edges_share.left, edges_share.top),
    FIELD(edges_share.right, edges_share.bottom), FIELD(pivot.x, pivot.y), FIELD(gap_x, gap_y),
    FIELD(stretch_x, stretch_y),
};
#undef FIELD

// Where in fields each one is.
enum { EXACT, SHARE, LEAST, LEAST_SHARE, MOST, MOST_SHARE, PADDING_START, PADDING_END, EDGE_START, EDGE_END,
       EDGE_SHARE_START, EDGE_SHARE_END, PIVOT, GAP, STRETCH, FIELD_COUNT };

// Logs a mistake of item's, value standing for what, unless *logged says one was already.
static void mistake(const ui_item *item, const char *what, bool *logged) {
    if (*logged) return;
    cog_log(COG_LOG_ERROR, "cog_ui_update: entity %u: %s, counted as 0", item->entity.index, what);
    *logged = true;
}

// item's field along the axis at axis_index, or 0 where it is NaN or infinite, which is logged.
static float finite(const ui_item *item, uint32_t field, uint32_t axis_index, bool *logged) {
    float value = *(const float *)((const char *)item->element + fields[field].offset[axis_index]);
    if (isfinite(value)) return value;
    if (!*logged) {
        cog_log(COG_LOG_ERROR, "cog_ui_update: entity %u: %s is not a finite number, counted as 0", item->entity.index,
                fields[field].name[axis_index]);
        *logged = true;
    }
    return 0;
}

// item's layout, or COG_UI_OVERLAY where it is none of cog's, which is logged.
static uint8_t layout_of(const ui_item *item, bool *logged) {
    if (item->element->layout <= COG_UI_GRID) return item->element->layout;
    mistake(item, "its layout is none of COG_UI_OVERLAY to COG_UI_GRID", logged);
    return COG_UI_OVERLAY;
}

// An alignment of item's, or 0 where it is none of cog's, which is logged.
static uint8_t alignment_of(const ui_item *item, uint8_t alignment, bool *logged) {
    if (alignment <= COG_UI_BASELINE) return alignment;
    mistake(item, "an alignment is none of COG_UI_START to COG_UI_BASELINE", logged);
    return 0;
}

// The axis a layout puts its children one after another along, or -1 for none, an overlay's and, until it is built, a
// grid's.
static int main_axis(uint8_t layout) {
    return layout == COG_UI_HORIZONTAL ? X : layout == COG_UI_VERTICAL ? Y : -1;
}

static float positive(float value) {
    return value > 0 ? value : 0;
}

// item's values along the axis at axis_index: its edges unset where it is in a line.
static axis axis_of(const ui_item *item, uint32_t axis_index, bool *logged) {
    const cog_ui_element *element = item->element;
    const uint32_t start = axis_index == X ? COG_UI_LEFT : COG_UI_TOP;
    const uint32_t end = axis_index == X ? COG_UI_RIGHT : COG_UI_BOTTOM;
    float value[FIELD_COUNT];
    for (uint32_t field = 0; field < FIELD_COUNT; field++) value[field] = finite(item, field, axis_index, logged);
    return (axis){
        .automatic = element->flags & (axis_index == X ? COG_UI_AUTO_WIDTH : COG_UI_AUTO_HEIGHT),
        .start = !item->in_line && (element->flags & start),
        .end = !item->in_line && (element->flags & end),
        .keep = element->flags & (axis_index == X ? COG_UI_KEEP_WIDTH : COG_UI_KEEP_HEIGHT),
        .exact = value[EXACT],
        .share = value[SHARE],
        .least = positive(value[LEAST]),
        .least_share = positive(value[LEAST_SHARE]),
        .most = positive(value[MOST]),
        .most_share = positive(value[MOST_SHARE]),
        .padding_start = positive(value[PADDING_START]),
        .padding_end = positive(value[PADDING_END]),
        .edge_start = value[EDGE_START],
        .edge_end = value[EDGE_END],
        .edge_share_start = value[EDGE_SHARE_START],
        .edge_share_end = value[EDGE_SHARE_END],
        .pivot = value[PIVOT],
        .gap = value[GAP],
        .stretch = positive(value[STRETCH]),
        .align = alignment_of(item, axis_index == X ? element->align_x : element->align_y, logged),
        .align_self = alignment_of(item, axis_index == X ? element->align_self_x : element->align_self_y, logged),
    };
}

// Whether the game set a minimum, which then holds in place of the content's.
static bool least_set(const axis *along) {
    return along->least > 0 || along->least_share > 0;
}

// The game's minimum in room, its parent's content length, or -1 while that waits for layout, where a share waits too.
static float least_in(const axis *along, float room) {
    return fmaxf(along->least, room >= 0 ? along->least_share * room : 0);
}

// The game's maximum in room, as least_in: INFINITY for none.
static float most_in(const axis *along, float room) {
    float most = along->most > 0 ? along->most : INFINITY;
    return along->most_share > 0 && room >= 0 ? fminf(most, along->most_share * room) : most;
}

// size within least and most, the minimum beating the maximum.
static float limit(float size, float least, float most) {
    return fmaxf(fminf(size, most), least);
}

// The length the game set in room, as least_in: its share of a room known added to its exact value, or its exact value
// alone, no less than 0; INFINITY where its content gives it, with AUTO and no share of a room known.
static float set_length(const axis *along, float room) {
    if (along->share != 0 && room >= 0) return positive(along->share * room + (along->automatic ? 0 : along->exact));
    return along->automatic ? INFINITY : positive(along->exact);
}

// The least an element can be in room, as least_in, whose content's least is content_least and whose set length is
// set: the game's minimum, or else its content's, no more than the length it set nor its maximum.
static float minimum(const axis *along, float room, float content_least, float set) {
    if (least_set(along)) return least_in(along, room);
    return fminf(fminf(content_least, set), most_in(along, room));
}

// An edge's length in room, its exact value added to its share.
static float edge_in(float exact, float share, float room) {
    return exact + (room >= 0 ? share * room : 0);
}

// The element's length known before layout in room, its parent's content length, or -1 where it waits for layout: an
// exact one, or a share of a room known.
static float known_length(const axis *along, float room) {
    if (along->start && along->end) return -1;
    if (along->share != 0 && room < 0) return -1;
    float set = set_length(along, room);
    if (set == INFINITY) return -1;
    return limit(set, least_in(along, room), most_in(along, room));
}

// Records along the axis at axis_index what item counts towards its parent: its length with its set edges, and its
// minimum with them: gives its length without them.
static float count(ui_item *item, const axis *along, uint32_t axis_index) {
    float room = item->room[axis_index], content = item->content[axis_index];
    float most = most_in(along, room);
    // Between two edges the length the game set, or its content with AUTO, counts alone, and only the game's minimum.
    if (along->start && along->end) {
        float least = least_in(along, room);
        item->size[axis_index] = limit(along->automatic ? content : positive(along->exact), least, most);
        item->least[axis_index] = least;
        return item->size[axis_index];
    }
    float set = set_length(along, room);
    float least = minimum(along, room, item->content_least[axis_index], set);
    float length = known_length(along, room);
    if (length < 0) length = limit(set == INFINITY ? content : set, least, most);
    float edge = 0;
    if (along->start) edge = positive(edge_in(along->edge_start, along->edge_share_start, room));
    if (along->end) edge = positive(edge_in(along->edge_end, along->edge_share_end, room));
    item->size[axis_index] = length + edge;
    item->least[axis_index] = least + edge;
    return length;
}

// The length item has in room, its parent's content length, before stretching and shrinking, and in *least the least
// it can be there; with no fill.
static float base_length(const ui_item *item, const axis *along, uint32_t axis_index, float room, float *least) {
    float set = set_length(along, room);
    *least = minimum(along, room, item->content_least[axis_index], set);
    return limit(set == INFINITY ? item->content[axis_index] : set, *least, most_in(along, room));
}

// How an element sits along an axis along which it shares its room with no sibling: by its own alignment, or else
// parent_align, its parent's for its children, start where neither is set. Space between is stretch, space around is
// centre, and a baseline is centre but across a horizontal.
static uint8_t alignment_across(const axis *along, uint8_t parent_align, uint8_t parent_layout, uint32_t axis_index) {
    uint8_t alignment = along->align_self ? along->align_self : parent_align ? parent_align : COG_UI_START;
    if (alignment == COG_UI_SPACE_BETWEEN) return COG_UI_STRETCH;
    if (alignment == COG_UI_SPACE_AROUND) return COG_UI_CENTER;
    if (alignment == COG_UI_BASELINE && (axis_index != Y || parent_layout != COG_UI_HORIZONTAL)) return COG_UI_CENTER;
    return alignment;
}

// The final length of item across a line, in an overlay or as a root, where its parent's content box, or its area, is
// containing long and room is what it has of that, less where it sits on a baseline: between two edges what they leave;
// otherwise stretched to the room by its weight, or by stretch alignment where it is AUTO with no share, unless one
// edge places it, and shrunk to the room unless KEEP; within its limits.
static float across_length(const ui_item *item, const axis *along, uint32_t axis_index, float containing, float room,
                           uint8_t alignment) {
    float most = most_in(along, containing);
    if (along->start && along->end) {
        float between = containing - edge_in(along->edge_start, along->edge_share_start, containing) -
                        edge_in(along->edge_end, along->edge_share_end, containing);
        return limit(positive(between), minimum(along, containing, item->content_least[axis_index], INFINITY), most);
    }
    float least, length = base_length(item, along, axis_index, containing, &least);
    bool stretches = along->stretch > 0 || (alignment == COG_UI_STRETCH && along->automatic && along->share == 0);
    if (stretches && !along->start && !along->end) length = fmaxf(length, room);
    if (length > room && !along->keep) length = room;
    return limit(length, least, most);
}

// How far into free, the room an element or a line of count leaves, alignment puts the first, in *before, and how much
// it puts between one and the next beside their gap, in *between.
static void spread(uint8_t alignment, float free, uint32_t count, float *before, float *between) {
    *before = *between = 0;
    if (alignment == COG_UI_CENTER || alignment == COG_UI_BASELINE) *before = free / 2;
    if (alignment == COG_UI_END) *before = free;
    if (alignment == COG_UI_SPACE_BETWEEN && count > 1) *between = free / (float)(count - 1);
    if (alignment == COG_UI_SPACE_AROUND) {
        *between = free / (float)count;
        *before = *between / 2;
    }
}

// Where an element of length starts in a parent's content box from origin, room long: its set edge places it, the
// point its pivot names lying there, counted in from that side; with no edge, alignment does, what has no room to
// spare lying at the start.
static float place(const axis *along, float origin, float room, float length, uint8_t alignment) {
    float pivot = along->pivot * length;
    if (along->start)
        return origin + edge_in(along->edge_start, along->edge_share_start, room) - (along->end ? 0 : pivot);
    if (along->end) return origin + room - edge_in(along->edge_end, along->edge_share_end, room) - length + pivot;
    float before, between;
    spread(alignment, fmaxf(room - length, 0), 1, &before, &between);
    return origin + before;
}

static float *rect_start(cog_rect *rect, uint32_t axis_index) {
    return axis_index == X ? &rect->x : &rect->y;
}

static float *rect_length(cog_rect *rect, uint32_t axis_index) {
    return axis_index == X ? &rect->w : &rect->h;
}

// item's length in its box along the axis at axis_index.
static float length_of(const ui_item *item, uint32_t axis_index) {
    return axis_index == X ? item->box.rect.w : item->box.rect.h;
}

// Each child of items[i], by index: its first is the item after it, and each next one the item after the subtree of
// the one before.
#define EACH_CHILD(items, i, child)                                                                                    \
    for (uint32_t child = (i) + 1, child##_n = 0; child##_n < (items)[i].children;                                     \
         child += (items)[child].length, child##_n++)

// The baseline a horizontal whose children align on baselines by parent_align sits child on, from its top, or -1 where
// it sits it on none: one aligned on it that neither stretches across nor has a share of the height, and has one.
static float sitting_baseline(const ui_item *child, uint8_t parent_align, bool *logged) {
    axis along = axis_of(child, Y, logged);
    if (alignment_across(&along, parent_align, COG_UI_HORIZONTAL, Y) != COG_UI_BASELINE || along.stretch > 0 ||
        along.share != 0)
        return -1;
    return child->first_baseline;
}

// How far the children of a horizontal reach from the baseline those sitting on it share, at the heights they count.
typedef struct extents {
    bool shared; // whether any sits on it
    float ascent, descent, least_descent;
} extents;

static extents find_extents(const ui_item *items, uint32_t i, uint8_t align_y, bool *logged) {
    extents found = {0};
    EACH_CHILD(items, i, child) {
        float baseline = sitting_baseline(&items[child], align_y, logged);
        if (baseline < 0) continue;
        found.shared = true;
        found.ascent = fmaxf(found.ascent, baseline);
        found.descent = fmaxf(found.descent, items[child].size[Y] - baseline);
        found.least_descent = fmaxf(found.least_descent, items[child].least[Y] - baseline);
    }
    return found;
}

// items[i]'s first baseline from its top, at the height it counts, its children's found, along being its values along
// Y and shared what its children reach from the baseline they share where it is a horizontal: its text's below its top
// padding; else a vertical's first child's, or a horizontal's, the one its children sit on, or where none does its first
// child's where that child will lie across it; -1 for none, as an overlay's and a grid's.
static float find_baseline(const ui_item *items, uint32_t i, uint8_t layout, const axis *along_y,
                           const extents *shared, bool *logged) {
    const ui_item *item = &items[i];
    const axis along = *along_y;
    if (item->baseline >= 0) return along.padding_start + item->baseline;
    if (main_axis(layout) < 0 || item->children == 0) return -1;
    const ui_item *first = &items[i + 1];
    if (layout == COG_UI_VERTICAL)
        return first->first_baseline < 0 ? -1 : along.padding_start + first->first_baseline;
    if (shared->shared) return along.padding_start + shared->ascent;
    if (first->first_baseline < 0) return -1;
    float room = positive(item->size[Y] - along.padding_start - along.padding_end);
    axis first_along = axis_of(first, Y, logged);
    uint8_t alignment = alignment_across(&first_along, along.align, layout, Y);
    float length = across_length(first, &first_along, Y, room, room, alignment);
    return place(&first_along, along.padding_start, room, length, alignment) + first->first_baseline;
}

// Grows the lengths of items[i]'s children along the axis at axis_index by spare, split by their weights, none past
// its most, what one cannot take going to the others.
static void stretch_line(ui_item *items, uint32_t i, uint32_t axis_index, float spare) {
    while (spare > 0) {
        float total = 0;
        EACH_CHILD(items, i, child) {
            ui_item *line_item = &items[child];
            if (line_item->line_weight > 0 && length_of(line_item, axis_index) < line_item->line_most) total += line_item->line_weight;
        }
        if (total == 0) return;
        float per_weight = spare / total;
        // Those whose part reaches past their most stop there, and the rest is split again among the others.
        bool reached = false;
        EACH_CHILD(items, i, child) {
            ui_item *line_item = &items[child];
            float *length = rect_length(&line_item->box.rect, axis_index);
            if (line_item->line_weight > 0 && *length < line_item->line_most && line_item->line_most - *length <= per_weight * line_item->line_weight) {
                spare -= line_item->line_most - *length;
                *length = line_item->line_most;
                reached = true;
            }
        }
        if (reached) continue;
        EACH_CHILD(items, i, child) {
            ui_item *line_item = &items[child];
            float *length = rect_length(&line_item->box.rect, axis_index);
            if (line_item->line_weight > 0 && *length < line_item->line_most) *length += per_weight * line_item->line_weight;
        }
        return;
    }
}

// A child's length held to ceiling, as far as it can shrink.
static float under(const ui_item *child, uint32_t axis_index, float ceiling) {
    float length = length_of(child, axis_index);
    return length <= ceiling || length <= child->line_least ? length : fmaxf(ceiling, child->line_least);
}

// Shrinks the lengths of items[i]'s children along the axis at axis_index, too long together for room, to fill it as
// far as their minimums let them: the largest come down until they match the next, and so on, all alike.
static void shrink_line(ui_item *items, uint32_t i, uint32_t axis_index, float room) {
    // The ceiling all are held to comes down from the largest, past each length and minimum below it in turn: between
    // two of those, what they add up to falls by the ceiling's fall times the count of those held to it.
    float ceiling = 0;
    EACH_CHILD(items, i, child) ceiling = fmaxf(ceiling, length_of(&items[child], axis_index));
    while (ceiling > 0) {
        float total = 0, next = 0, held = 0;
        EACH_CHILD(items, i, child) {
            const ui_item *line_item = &items[child];
            float length = length_of(line_item, axis_index);
            total += under(line_item, axis_index, ceiling);
            if (length < ceiling) next = fmaxf(next, length);
            if (line_item->line_least < ceiling) next = fmaxf(next, line_item->line_least);
            if (length >= ceiling && line_item->line_least < ceiling) held++;
        }
        if (total <= room) break;
        if (total - held * (ceiling - next) <= room) {
            ceiling -= (total - room) / held;
            break;
        }
        ceiling = next;
    }
    EACH_CHILD(items, i, child) {
        float *length = rect_length(&items[child].box.rect, axis_index);
        *length = under(&items[child], axis_index, ceiling);
    }
}

// Sizes and places items[i]'s children along its main axis, at axis_index, in its content box from origin, room long:
// one after another with its gap between, stretched or shrunk to fit, and spread by its alignment there.
static void lay_line(ui_item *items, uint32_t i, const axis *parent, uint32_t axis_index, float origin, float room,
                     bool *logged) {
    uint32_t count = items[i].children;
    float gaps = parent->gap * (float)(count - 1), total = 0;
    EACH_CHILD(items, i, child) {
        ui_item *line_item = &items[child];
        axis along = axis_of(line_item, axis_index, logged);
        float least, length = base_length(line_item, &along, axis_index, room, &least);
        line_item->line_least = along.keep ? length : least;
        line_item->line_most = most_in(&along, room);
        bool stretched = parent->align == COG_UI_STRETCH && along.automatic && along.share == 0;
        line_item->line_weight = along.stretch > 0 ? along.stretch : stretched ? 1 : 0;
        *rect_length(&line_item->box.rect, axis_index) = length;
        total += length;
    }
    if (total < room - gaps) stretch_line(items, i, axis_index, room - gaps - total);
    if (total > room - gaps) shrink_line(items, i, axis_index, room - gaps);
    float used = gaps;
    EACH_CHILD(items, i, child) used += length_of(&items[child], axis_index);
    float before, between;
    spread(parent->align ? parent->align : COG_UI_START, fmaxf(room - used, 0), count, &before, &between);
    float position = origin;
    uint32_t index = 0;
    EACH_CHILD(items, i, child) {
        cog_rect *rect = &items[child].box.rect;
        *rect_start(rect, axis_index) = position + before + (float)index++ * between;
        position += *rect_length(rect, axis_index) + parent->gap;
    }
}

// Sizes and places item along the axis at axis_index in its parent's content box, or a root's area, from origin and
// containing long, where its parent of parent_layout aligns its children by parent_align; on a baseline shared at ascent
// from origin where it sits on one at its own sitting.
static void lay_across(ui_item *item, uint32_t axis_index, float origin, float containing, uint8_t parent_layout,
                       uint8_t parent_align, float ascent, float sitting, bool *logged) {
    axis along = axis_of(item, axis_index, logged);
    uint8_t alignment = alignment_across(&along, parent_align, parent_layout, axis_index);
    float room = sitting >= 0 ? containing - (ascent - sitting) : containing;
    float length = across_length(item, &along, axis_index, containing, room, alignment);
    *rect_length(&item->box.rect, axis_index) = length;
    *rect_start(&item->box.rect, axis_index) =
        sitting >= 0 ? origin + ascent - sitting : place(&along, origin, containing, length, alignment);
}

// The text item shows, {0} for none: a sprite shows in its place.
static cog_gfx_text text_of(const ui_item *item) {
    return item->element->sprite.id ? (cog_gfx_text){} : item->element->text;
}

static bool wraps(const ui_item *item) {
    return item->element->flags & COG_UI_WRAP;
}

// The ratio item wraps its text to, width to height, or 0 where it wraps none to one: its aspect, on a wrapping text
// with AUTO_WIDTH. One that is not finite counts as 0, which is logged.
static float ratio_of(const ui_item *item, bool *logged) {
    float aspect = item->element->aspect;
    if (!wraps(item) || !(item->element->flags & COG_UI_AUTO_WIDTH)) return 0;
    if (isfinite(aspect)) return positive(aspect);
    mistake(item, "aspect is not a finite number", logged);
    return 0;
}

// text's height wrapped at width, written as its style's max_width.
static float height_at(cog_gfx_text text, cog_gfx_text_style style, float width) {
    style.max_width = width;
    ui_text_update(text, nullptr, &style);
    return ui_text_get_info(text).size.y;
}

// How close the search for a width to wrap to a ratio comes to where a text's lines break, in its units.
static const float closeness = 1.0f / 64;

// The narrowest width item's text, of info, wraps to whose block is at least ratio wide to its height: between its
// widest word and its whole line, within the element's maximum and its room, along being its values along X. Kept with
// the text's revision and the room, and searched again only when either changes, by trying widths through the text,
// the block's height falling as its width grows.
static float ratio_width(ui_item *item, const axis *along, cog_gfx_text text, const cog_gfx_text_info *info,
                         float ratio) {
    float room = item->room[X];
    if (item->ratio.revision == info->revision && item->ratio.room == room) return item->ratio.width;
    float padding = along->padding_start + along->padding_end;
    float low = info->word_width, high = fminf(info->unwrapped_size.x, most_in(along, room) - padding);
    if (room >= 0) high = fminf(high, room - padding);
    float width;
    if (high <= low) {
        width = positive(high);
    } else if (low >= ratio * height_at(text, info->style, low)) {
        width = low;
    } else if (high < ratio * height_at(text, info->style, high)) {
        width = high;
    } else {
        // low is too narrow and high wide enough: close in on where one turns into the other, then take the width the
        // ratio gives the height found there, where that is wide enough at that height.
        while (high - low > closeness) {
            float middle = (low + high) / 2;
            if (middle >= ratio * height_at(text, info->style, middle))
                high = middle;
            else
                low = middle;
        }
        float exact = ratio * height_at(text, info->style, high);
        width = exact > low && exact <= high && exact >= ratio * height_at(text, info->style, exact) ? exact : high;
    }
    item->ratio = (ui_ratio){.room = room, .width = width};
    return width;
}

// Adds to *content and *least, along the axis at axis_index, what the text item shows needs: along X its line, or
// wrapping its whole line or the width its ratio chose, at least its widest word; along Y its height at its content
// box's width, which it is wrapped at first, written only where that is new. Its block's size too, and along Y the
// baseline it has at length, the height it counts, sitting in its content box by its alignment.
static void count_text(ui_item *item, const axis *along, uint32_t axis_index, float *content, float *least,
                       bool *logged) {
    cog_gfx_text text = text_of(item);
    item->text_size[axis_index] = 0;
    if (axis_index == Y) item->wrapped = -1;
    if (!text.id) return;
    cog_gfx_text_info info = ui_text_get_info(text);
    float ratio = ratio_of(item, logged), length, at_least;
    if (axis_index == X) {
        length = at_least = info.size.x;
        if (wraps(item)) {
            at_least = info.word_width;
            length = ratio > 0 ? ratio_width(item, along, text, &info, ratio) : info.unwrapped_size.x;
        }
    } else {
        float width = item->box.content.w;
        if (wraps(item) && info.style.max_width != width) {
            cog_gfx_text_style style = info.style;
            style.max_width = width;
            ui_text_update(text, nullptr, &style);
            info = ui_text_get_info(text);
            item->wrapped = width;
        }
        if (ratio > 0) item->ratio.revision = info.revision;
        length = at_least = info.size.y;
        item->baseline = info.size.y > 0 ? info.baseline : -1;
    }
    item->text_size[axis_index] = length;
    *content = fmaxf(*content, length);
    *least = fmaxf(*least, at_least);
}

// How far into a content box room long the block of item's text lies along the axis at axis_index, by the element's
// alignment there, a block with no room to spare at the start.
static float text_before(const ui_item *item, const axis *along, uint32_t axis_index, float room) {
    float before, between;
    spread(along->align, fmaxf(room - item->text_size[axis_index], 0), 1, &before, &between);
    return before;
}

// Gives item its content box along the axis at axis_index, inside its padding, its box being final along it.
static void pad(ui_item *item, uint32_t axis_index, bool *logged) {
    axis along = axis_of(item, axis_index, logged);
    float start = *rect_start(&item->box.rect, axis_index), length = *rect_length(&item->box.rect, axis_index);
    *rect_start(&item->box.content, axis_index) = start + along.padding_start;
    *rect_length(&item->box.content, axis_index) = positive(length - along.padding_start - along.padding_end);
    // The block of its text sits in its content box by its alignment, a wrapped one as wide as the box.
    if (!text_of(item).id) return;
    if (axis_index == X && wraps(item)) item->text_size[X] = item->box.content.w;
    float room = *rect_length(&item->box.content, axis_index);
    *rect_start(&item->text, axis_index) =
        *rect_start(&item->box.content, axis_index) + text_before(item, &along, axis_index, room);
    *rect_length(&item->text, axis_index) = item->text_size[axis_index];
}

// Sizes and places items[i]'s children along the axis at axis_index in its content box, its box being final along it.
static void lay_children(ui_item *items, uint32_t i, uint32_t axis_index, bool *logged) {
    if (items[i].children == 0) return;
    uint8_t layout = layout_of(&items[i], logged);
    axis parent = axis_of(&items[i], axis_index, logged);
    cog_rect content = items[i].box.content;
    float origin = *rect_start(&content, axis_index), room = *rect_length(&content, axis_index);
    if ((int)axis_index == main_axis(layout)) {
        lay_line(items, i, &parent, axis_index, origin, room, logged);
    } else {
        extents shared = {0};
        if (layout == COG_UI_HORIZONTAL) shared = find_extents(items, i, parent.align, logged);
        EACH_CHILD(items, i, child) {
            float sitting = shared.shared ? sitting_baseline(&items[child], parent.align, logged) : -1;
            lay_across(&items[child], axis_index, origin, room, layout, parent.align, shared.ascent, sitting, logged);
        }
    }
    EACH_CHILD(items, i, child) pad(&items[child], axis_index, logged);
}

// Records along the axis at axis_index what items[i] counts towards its parent, its children's counted: its content is
// its children's largest, or along a line their sum with the gaps between, and across a horizontal what those on its
// baseline need; with its padding. Along Y, its baseline too.
static void count_item(ui_item *items, uint32_t i, uint32_t axis_index, bool *logged) {
    uint8_t layout = layout_of(&items[i], logged);
    extents shared = {0};
    if (layout == COG_UI_HORIZONTAL && axis_index == Y)
        shared = find_extents(items, i, alignment_of(&items[i], items[i].element->align_y, logged), logged);
    axis values = axis_of(&items[i], axis_index, logged);
    float content = 0, content_least = 0;
    if (!(items[i].element->flags & COG_UI_IGNORE_CHILDREN) && items[i].children > 0) {
        bool along = (int)axis_index == main_axis(layout);
        EACH_CHILD(items, i, child) {
            float size = items[child].size[axis_index], least = items[child].least[axis_index];
            content = along ? content + size : fmaxf(content, size);
            content_least = along ? content_least + least : fmaxf(content_least, least);
        }
        if (along) {
            content += values.gap * (float)(items[i].children - 1);
            content_least += values.gap * (float)(items[i].children - 1);
        }
        if (layout == COG_UI_HORIZONTAL && axis_index == Y) {
            content = fmaxf(content, shared.ascent + shared.descent);
            content_least = fmaxf(content_least, shared.ascent + shared.least_descent);
        }
    }
    content = positive(content);
    content_least = positive(content_least);
    count_text(&items[i], &values, axis_index, &content, &content_least, logged);
    items[i].content[axis_index] = content + values.padding_start + values.padding_end;
    items[i].content_least[axis_index] = content_least + values.padding_start + values.padding_end;
    float length = count(&items[i], &values, axis_index);
    if (axis_index == Y && items[i].text_size[Y] > 0) {
        // Its text's baseline at the height it counts, its block sitting in its content box by its alignment.
        items[i].baseline += text_before(&items[i], &values, Y, length - values.padding_start - values.padding_end);
    }
    if (axis_index == Y) items[i].first_baseline = find_baseline(items, i, layout, &values, &shared, logged);
}

void ui_layout(ui_item *items, cog_rect area, bool *logged) {
    uint32_t length = items[0].length;
    // Rooms known before layout, parents first: a root's is its area.
    items[0].room[X] = area.w;
    items[0].room[Y] = area.h;
    items[0].in_line = false;
    for (uint32_t i = 0; i < length; i++) {
        bool lines = main_axis(layout_of(&items[i], logged)) >= 0;
        for (uint32_t axis_index = X; axis_index <= Y; axis_index++) {
            axis values = axis_of(&items[i], axis_index, logged);
            float known = known_length(&values, items[i].room[axis_index]);
            float inside = known < 0 ? -1 : positive(known - values.padding_start - values.padding_end);
            EACH_CHILD(items, i, child) {
                items[child].room[axis_index] = inside;
                items[child].in_line = lines;
            }
        }
    }
    // Then each axis, widths before heights, so a height can follow the final width: what each counts towards its
    // parent, children first, then the final lengths and places, parents first, a root in its area as an overlay
    // places a child.
    for (uint32_t axis_index = X; axis_index <= Y; axis_index++) {
        for (uint32_t i = length; i-- > 0;) count_item(items, i, axis_index, logged);
        float origin = axis_index == X ? area.x : area.y, room = axis_index == X ? area.w : area.h;
        lay_across(&items[0], axis_index, origin, room, COG_UI_OVERLAY, 0, 0, -1, logged);
        pad(&items[0], axis_index, logged);
        for (uint32_t i = 0; i < length; i++) lay_children(items, i, axis_index, logged);
    }
}
