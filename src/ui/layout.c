// Layout over the flat array (architecture.md, UI, Layout): each element sized on each axis by Go's rules as cog
// changes them, an overlay's children placed in its content box by their edges, pivots and alignment, a root in its
// area as in an overlay, a horizontal's or vertical's children one after another along its main axis, with its gaps,
// stretched or shrunk to fit and spread by its alignment, and aligned across it, a horizontal's on a baseline, and a
// grid's in its cells, its columns and rows as long as what they hold, its shape chosen where neither is set. A
// wrapping horizontal breaks into lines at its final width, and a wrapping vertical of a set height into columns by
// its children's heights with nothing wrapped, each line stretching, shrinking and aligning its own children.
// What floats, or stays on screen, is out of its parent's lines and cells, placed in its whole box as an overlay places
// a child, and what stays on screen is slid back into its root's area. A ratio, its sprite's or aspect, fills the axis
// an element is AUTO along alone. Under an orthographic camera layout works in whole pixels, Go's: what the game sets
// and shares round up, a line's lengths, a grid's strips and a wrapping vertical's columns round together, places round
// down; a free root rounds nothing.
//
// Five loops over the array, with no recursion, in Go's order: the first, parents before their children, finds each
// element's room, its parent's content length where it is known before layout, reading its values along each axis once;
// then along X, and then along Y, so that a height can follow the final width, one from the last item back finds what
// each counts towards its parent, and its baseline along Y, and one with parents before their children again the final
// lengths and places. Counting along X counts the heights with nothing wrapped too where they are read: those a
// wrapping vertical breaks its columns by and a grid chooses its shape by, with all inside them, and a scroll area's
// along X that sizes the sprite whose ratio it keeps. What counts towards the parent and what is taken from it are kept apart: the exact value, or the content
// with AUTO, counts; a share is of the parent once it is sized, and adds to the exact value. Mistakes stop nothing: a
// negative size counts as 0 once its share is added, a negative limit, padding or weight as 0, and a value that is not
// finite, or a layout or alignment that is none of cog's, as 0, the first logged.
//
// A text an element shows is content as its children are (architecture.md, UI, Text in layout): its line, or wrapping
// its whole line or the width its aspect chose, at least its widest word, and its height at its content box's final
// width, which it is wrapped at; its block sits in the content box by the element's alignment. Its info is asked once a
// layout, along X, unless layout wraps a text anew.

#include "gfx/api.h"
#include "ui/ui.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <stddef.h>

enum { X, Y };

// gfx's, through the registry, until a test puts its own in their place.
static cog_gfx_text_info text_get_info(cog_gfx_text text) {
    return gfx_api->text_get_info(text);
}

static void text_update(cog_gfx_text text, const char *string, const cog_gfx_text_style *style) {
    gfx_api->text_update(text, string, style);
}

cog_gfx_text_info (*ui_text_get_info)(cog_gfx_text text) = text_get_info;
void (*ui_text_update)(cog_gfx_text text, const char *string, const cog_gfx_text_style *style) = text_update;

// What arithmetic leaves past a room and still fits it, Go's: a hundredth of a unit.
#define STICK_OUT 0.01f
// How far a grid's width may be from the one it asked for and still be it, Go's: a thousandth of a unit.
#define HAIR 0.001f

// An element's values along one axis (ui.h).
typedef ui_axis axis;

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
    core_api->log(COG_LOG_ERROR, "cog_ui_update: entity %u: %s, counted as 0", item->entity.index, what);
    *logged = true;
}

// item's field along the axis at axis_index, or 0 where it is NaN or infinite, which is logged.
static float finite(const ui_item *item, uint32_t field, uint32_t axis_index, bool *logged) {
    float value = *(const float *)((const char *)item->element + fields[field].offset[axis_index]);
    if (isfinite(value)) return value;
    if (!*logged) {
        core_api->log(COG_LOG_ERROR, "cog_ui_update: entity %u: %s is not a finite number, counted as 0", item->entity.index,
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

// The axis a layout puts its children one after another along, or -1 for none, an overlay's and a grid's.
static int main_axis(uint8_t layout) {
    return layout == COG_UI_HORIZONTAL ? X : layout == COG_UI_VERTICAL ? Y : -1;
}

static float positive(float value) {
    return value > 0 ? value : 0;
}

// How far from a whole pixel arithmetic may leave a length that still counts as that pixel, as Go's roundingTolerance.
static const float tolerance = 0.001f;

// A length in pixels rounded up to a whole one where whole says lengths are whole, as what the game sets is.
static float round_up(float length, bool whole) {
    return whole ? ceilf(length - tolerance) : length;
}

// A length in pixels rounded down to a whole one where whole says lengths are whole, as a place is.
static float round_down(float length, bool whole) {
    return whole ? floorf(length + tolerance) : length;
}

// The fields that are lengths, which are in pixels once scaled, and rounded up where lengths are whole.
static const bool length_field[FIELD_COUNT] = {
    [EXACT] = true,        [LEAST] = true,    [MOST] = true, [PADDING_START] = true, [PADDING_END] = true,
    [EDGE_START] = true,   [EDGE_END] = true, [GAP] = true,
};

// item's values along the axis at axis_index, its lengths in pixels where its root is laid out at some: its edges unset
// where it is in a line.
static axis read_axis(const ui_item *item, uint32_t axis_index, bool *logged) {
    const cog_ui_element *element = item->element;
    const uint32_t start = axis_index == X ? COG_UI_LEFT : COG_UI_TOP;
    const uint32_t end = axis_index == X ? COG_UI_RIGHT : COG_UI_BOTTOM;
    bool whole = item->pixels > 0;
    float value[FIELD_COUNT];
    for (uint32_t field = 0; field < FIELD_COUNT; field++) {
        value[field] = finite(item, field, axis_index, logged);
        if (whole && length_field[field]) value[field] = round_up(value[field] * item->pixels, true);
    }
    return (axis){
        .automatic = element->flags & (axis_index == X ? COG_UI_AUTO_WIDTH : COG_UI_AUTO_HEIGHT),
        .whole = whole,
        .start = !item->in_line && (element->flags & start),
        .end = !item->in_line && (element->flags & end),
        .keep = element->flags & (axis_index == X ? COG_UI_KEEP_WIDTH : COG_UI_KEEP_HEIGHT),
        .scrolls = ui_layout_flags(item) & (axis_index == X ? COG_UI_SCROLL_X : COG_UI_SCROLL_Y),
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

// Reads item's values along each axis, once its pixels and whether it is in a line are known, and its layout: the first
// mistake among them logged, in the order layout first meets them, Y's, its layout's, then X's.
static void read_axes(ui_item *item, bool *logged) {
    item->axes[Y] = read_axis(item, Y, logged);
    item->layout = layout_of(item, logged);
    item->axes[X] = read_axis(item, X, logged);
}

// item's values along the axis at axis_index, as read_axes read them.
static const axis *axis_of(const ui_item *item, uint32_t axis_index) {
    return &item->axes[axis_index];
}

// Whether the game set a minimum, which then holds in place of the content's.
static bool least_set(const axis *along) {
    return along->least > 0 || along->least_share > 0;
}

// The game's minimum in room, its parent's content length, or -1 while that waits for layout, where a share waits too.
static float least_in(const axis *along, float room) {
    return fmaxf(along->least, room >= 0 ? round_up(along->least_share * room, along->whole) : 0);
}

// The game's maximum in room, as least_in: INFINITY for none.
static float most_in(const axis *along, float room) {
    float most = along->most > 0 ? along->most : INFINITY;
    return along->most_share > 0 && room >= 0 ? fminf(most, round_up(along->most_share * room, along->whole)) : most;
}

// size within least and most, the minimum beating the maximum.
static float limit(float size, float least, float most) {
    return fmaxf(fminf(size, most), least);
}

// The length the game set in room, as least_in: its share of a room known added to its exact value, or its exact value
// alone, no less than 0; INFINITY where its content gives it, with AUTO and no share of a room known.
static float set_length(const axis *along, float room) {
    if (along->share != 0 && room >= 0)
        return positive(round_up(along->share * room, along->whole) + (along->automatic ? 0 : along->exact));
    return along->automatic ? INFINITY : positive(along->exact);
}

// The least an element can be in room, as least_in, whose content's least is content_least and whose set length is
// set: the game's minimum, or else its content's, no more than the length it set nor its maximum.
static float minimum(const axis *along, float room, float content_least, float set) {
    if (least_set(along)) return least_in(along, room);
    return fminf(fminf(content_least, set), most_in(along, room));
}

// An edge's length in room, its exact value added to its share, rounded up where whole says lengths are whole.
static float edge_in(float exact, float share, float room, bool whole) {
    return exact + (room >= 0 ? round_up(share * room, whole) : 0);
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
// The length item asks for along the axis at axis_index, its set edges aside, and in *least the least it can be:
// between two edges the length the game set, or its content with AUTO, and only the game's minimum.
static float asked_length(const ui_item *item, const axis *along, uint32_t axis_index, float *least) {
    float room = item->room[axis_index], content = item->content[axis_index];
    float most = most_in(along, room);
    if (along->start && along->end) {
        *least = least_in(along, room);
        return limit(along->automatic ? content : positive(along->exact), *least, most);
    }
    float set = set_length(along, room);
    *least = minimum(along, room, item->content_least[axis_index], set);
    float length = known_length(along, room);
    return length >= 0 ? length : limit(set == INFINITY ? content : set, *least, most);
}

// Records along the axis at axis_index what item counts towards its parent: its length with its set edges, and its
// minimum with them, between two edges the length alone: gives its length without them.
static float count(ui_item *item, const axis *along, uint32_t axis_index) {
    float least, length = asked_length(item, along, axis_index, &least);
    float edge = 0, room = item->room[axis_index];
    if (along->start && !along->end)
        edge = positive(edge_in(along->edge_start, along->edge_share_start, room, along->whole));
    if (along->end && !along->start)
        edge = positive(edge_in(along->edge_end, along->edge_share_end, room, along->whole));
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

// The length of item's content box along the axis at axis_index where it is known before layout, its padding taken
// from the length it has then, or -1.
static float set_content_length(const ui_item *item, const axis *along, uint32_t axis_index) {
    float known = known_length(along, item->room[axis_index]);
    return known < 0 ? -1 : positive(known - along->padding_start - along->padding_end);
}

// Whether items[i], of layout, breaks its children into lines, each with its own room across its main axis: a
// wrapping horizontal, and a wrapping vertical whose height is known before layout.
static bool breaks_lines(const ui_item *items, uint32_t i, uint8_t layout) {
    if (!(items[i].element->flags & COG_UI_WRAP)) return false;
    if (layout == COG_UI_HORIZONTAL) return true;
    if (layout != COG_UI_VERTICAL) return false;
    const axis *along = axis_of(&items[i], Y);
    return set_content_length(&items[i], along, Y) >= 0;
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

// The final length of item across a line, in an overlay, in a grid's cell or as a root, where its parent's content
// box, its cell or its area is containing long and room is what it has of that, less where it sits on a baseline:
// between two edges what they leave; otherwise stretched to the room by its weight, or by stretch alignment where it
// is AUTO with no share, unless one edge places it, and shrunk to the room unless KEEP; within its limits.
static float across_length(const ui_item *item, const axis *along, uint32_t axis_index, float containing, float room,
                           uint8_t alignment) {
    float most = most_in(along, containing);
    if (along->start && along->end) {
        float between = containing - edge_in(along->edge_start, along->edge_share_start, containing, along->whole) -
                        edge_in(along->edge_end, along->edge_share_end, containing, along->whole);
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
// spare lying at the start unless it overhangs, as what floats does, centred or at the end past both sides. Rounded
// down to a whole pixel where lengths are whole, origin being whole.
static float place(const axis *along, float origin, float room, float length, uint8_t alignment, bool overhangs) {
    float pivot = along->pivot * length, offset;
    if (along->start)
        offset = edge_in(along->edge_start, along->edge_share_start, room, along->whole) - (along->end ? 0 : pivot);
    else if (along->end)
        offset = room - edge_in(along->edge_end, along->edge_share_end, room, along->whole) - length + pivot;
    else {
        float between;
        spread(alignment, overhangs ? room - length : fmaxf(room - length, 0), 1, &offset, &between);
    }
    return origin + round_down(offset, along->whole);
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

// The first child from the one at child to before the item at end that is in its parent's lines or cells, those that
// float being out of them, or end where none is.
static uint32_t in_line_from(const ui_item *items, uint32_t child, uint32_t end) {
    while (child < end && ui_floats(&items[child])) child += items[child].length;
    return child;
}

// The item after the last child of items[i]'s line that begins with the child at first: the next child that starts a
// line, or the end of items[i]'s subtree.
static uint32_t line_end(const ui_item *items, uint32_t i, uint32_t first) {
    uint32_t end = i + items[i].length;
    if (first >= end) return end;
    for (uint32_t child = first + items[first].length; child < end; child += items[child].length)
        if (items[child].starts_line) return child;
    return end;
}

// Each line of items[i]'s children, from the child at first to before the item at end: all of them one line unless
// items[i] breaks them into lines.
#define EACH_LINE(items, i, first, end)                                                                                \
    for (uint32_t first = in_line_from(items, (i) + 1, (i) + (items)[i].length), end = line_end(items, i, first);      \
         first < (i) + (items)[i].length; first = end, end = line_end(items, i, first))

// Each child of a line, by index, from the child at first to before the item at end, but those that float.
#define EACH_IN_LINE(items, first, end, child)                                                                         \
    for (uint32_t child = in_line_from(items, first, end); child < (end);                                             \
         child = in_line_from(items, child + (items)[child].length, end))

// The baseline a horizontal whose children align on baselines by parent_align sits child on, from its top, or -1 where
// it sits it on none: one in its line aligned on it that neither stretches across nor has a share of the height, and
// has one.
static float sitting_baseline(const ui_item *child, uint8_t parent_align) {
    if (ui_floats(child)) return -1;
    const axis *along = axis_of(child, Y);
    if (alignment_across(along, parent_align, COG_UI_HORIZONTAL, Y) != COG_UI_BASELINE || along->stretch > 0 ||
        along->share != 0)
        return -1;
    return child->first_baseline;
}

// How far the children of a line of a horizontal reach from the baseline those sitting on it share, at the heights
// they count.
typedef struct extents {
    bool shared; // whether any sits on it
    float ascent, descent, least_descent;
} extents;

static extents find_extents(const ui_item *items, uint32_t first, uint32_t end, uint8_t align_y) {
    extents found = {0};
    EACH_IN_LINE(items, first, end, child) {
        float baseline = sitting_baseline(&items[child], align_y);
        if (baseline < 0) continue;
        found.shared = true;
        found.ascent = fmaxf(found.ascent, baseline);
        found.descent = fmaxf(found.descent, items[child].size[Y] - baseline);
        found.least_descent = fmaxf(found.least_descent, items[child].least[Y] - baseline);
    }
    return found;
}

// How long the line from the child at first to before the item at end is along its parent's main axis, at the lengths
// its children count, one after another with gap between, and in *least the least it can be: where the parent is a
// wrapping horizontal its widest child's least, since a narrower one only breaks into more lines.
static float line_along(const ui_item *items, uint32_t first, uint32_t end, uint32_t axis_index, float gap,
                        bool wrapping_horizontal, float *least) {
    // The sums are doubles, as Go's are: in a room of thousands, a float's sum of a long line's fractions is off by
    // more than a line's break forgives.
    double length = 0, sum_least = 0;
    float widest = 0;
    uint32_t count = 0;
    EACH_IN_LINE(items, first, end, child) {
        length += items[child].size[axis_index];
        sum_least += items[child].least[axis_index];
        widest = fmaxf(widest, items[child].least[axis_index]);
        count++;
    }
    double gaps = count > 1 ? (double)gap * (count - 1) : 0;
    *least = wrapping_horizontal ? widest : (float)(sum_least + gaps);
    return (float)(length + gaps);
}

// How long the line from the child at first to before the item at end is across its parent's main axis, at the
// lengths its children count, and in *least the least it can be: its longest child, or across a horizontal aligning on
// baselines by align_y what those on its baseline need; where the horizontal wraps its least is its length, since its
// lines never get shorter.
static float line_across(const ui_item *items, uint32_t first, uint32_t end, uint32_t axis_index, uint8_t layout,
                         uint8_t align_y, bool wraps, float *least) {
    float length = 0;
    *least = 0;
    EACH_IN_LINE(items, first, end, child) {
        length = fmaxf(length, items[child].size[axis_index]);
        *least = fmaxf(*least, items[child].least[axis_index]);
    }
    if (layout != COG_UI_HORIZONTAL || axis_index != Y) return length;
    extents shared = find_extents(items, first, end, align_y);
    length = fmaxf(length, shared.ascent + shared.descent);
    *least = wraps ? length : fmaxf(*least, shared.ascent + shared.least_descent);
    return length;
}

// What the lines of items[i]'s children, of layout, give it along the axis at axis_index, in *content, and the least
// they let it be, in *least, its values along that axis being values: along its main axis its longest line, and
// across it its lines one after another with its gap between.
static void measure_lines(const ui_item *items, uint32_t i, uint8_t layout, const axis *values, uint32_t axis_index,
                          float *content, float *least) {
    bool wraps = items[i].element->flags & COG_UI_WRAP, along = (int)axis_index == main_axis(layout);
    uint32_t lines = 0;
    EACH_LINE(items, i, first, end) {
        float line_least, length;
        if (along) {
            length = line_along(items, first, end, axis_index, values->gap, wraps && layout == COG_UI_HORIZONTAL,
                                &line_least);
            *content = fmaxf(*content, length);
            *least = fmaxf(*least, line_least);
        } else {
            length = line_across(items, first, end, axis_index, layout, values->align, wraps, &line_least);
            *content += length;
            *least += line_least;
        }
        lines++;
    }
    if (!along && lines > 1) {
        *content += values->gap * (float)(lines - 1);
        *least += values->gap * (float)(lines - 1);
    }
}

// Marks which of items[i]'s children begin a line after the first, along the axis at axis_index, its main one: each
// line holds as many as their lengths before stretching and shrinking and gap between them fit into room, its content
// length, what sticks out by arithmetic's hair still fitting, and one at least.
static void break_lines(ui_item *items, uint32_t i, uint32_t axis_index, float room, float gap) {
    double used = 0;
    uint32_t count = 0;
    EACH_IN_LINE(items, i + 1, i + items[i].length, child) {
        axis along = *axis_of(&items[child], axis_index);
        along.whole = false; // its shares as they come, as lay_line takes them
        float least, length = base_length(&items[child], &along, axis_index, room, &least);
        // Lengths are summed first and gaps after, in doubles, as a line is measured, so that what arithmetic leaves
        // breaks no element sized to its own content.
        items[child].starts_line = count > 0 && used + length + (double)gap * count > (double)room + STICK_OUT;
        if (items[child].starts_line) used = 0, count = 0;
        used += length;
        count++;
    }
}

// items[i]'s first baseline from its top, at the height it counts, its children's found, along_y being its values
// along Y: its text's below its top padding; else a vertical's first child's, or a horizontal's, the one the children
// of its first line sit on, or where none does its first child's where that child will lie across that line; -1 for
// none, as an overlay's and a grid's.
static float find_baseline(const ui_item *items, uint32_t i, uint8_t layout, const axis *along_y) {
    const ui_item *item = &items[i];
    const axis along = *along_y;
    if (item->baseline >= 0) return along.padding_start + item->baseline;
    uint32_t start = in_line_from(items, i + 1, i + item->length);
    if (main_axis(layout) < 0 || start == i + item->length) return -1;
    const ui_item *first = &items[start];
    if (layout == COG_UI_VERTICAL)
        return first->first_baseline < 0 ? -1 : along.padding_start + first->first_baseline;
    uint32_t end = line_end(items, i, start);
    extents shared = find_extents(items, start, end, along.align);
    if (shared.shared) return along.padding_start + shared.ascent;
    if (first->first_baseline < 0) return -1;
    float room = positive(item->size[Y] - along.padding_start - along.padding_end), line = room, least;
    if (item->element->flags & COG_UI_WRAP)
        line = line_across(items, start, end, Y, layout, along.align, true, &least);
    const axis *first_along = axis_of(first, Y);
    uint8_t alignment = alignment_across(first_along, along.align, layout, Y);
    float length = across_length(first, first_along, Y, room, line, alignment);
    return place(first_along, along.padding_start, line, length, alignment, false) + first->first_baseline;
}

// ---- whole pixels

// The item after current of the items whose lengths round together under items[bound], or of a line ending at bound.
typedef uint32_t (*next_item)(const ui_item *items, uint32_t bound, uint32_t current);

// Where an item keeps the length that rounds: its box's, or a strip's or a column's it holds.
typedef float *(*length_at)(ui_item *item, uint32_t axis_index);

static float *box_length(ui_item *item, uint32_t axis_index) {
    return rect_length(&item->box.rect, axis_index);
}

static float *held_length(ui_item *item, uint32_t axis_index) {
    (void)axis_index;
    return &item->strip_length;
}

// The child of a line after current, ending at bound, those that float aside.
static uint32_t next_in_line(const ui_item *items, uint32_t bound, uint32_t current) {
    return in_line_from(items, current + items[current].length, bound);
}

// Makes the count lengths along the axis at axis_index of the items from first on, each next one by next under bound,
// whole, adding up to what they added up to, rounded up: each rounded down, and the pixels left over given to those
// that lost most, the earlier first, as Go's roundSizes.
static void round_together(ui_item *items, uint32_t bound, uint32_t first, uint32_t count, next_item next,
                           length_at length_of_item, uint32_t axis_index) {
    float lost = 0;
    uint32_t item = first;
    for (uint32_t n = 0; n < count; n++, item = next(items, bound, item)) {
        float *length = length_of_item(&items[item], axis_index), rounded = round_down(*length, true);
        items[item].line_lost = *length - rounded;
        lost += items[item].line_lost;
        *length = rounded;
    }
    for (float left = ceilf(lost - tolerance); left > 0; left--) {
        // The one that lost most, those within the tolerance of each other counting as equal, the earlier winning.
        ui_item *most = nullptr;
        item = first;
        for (uint32_t n = 0; n < count; n++, item = next(items, bound, item))
            if (!most || items[item].line_lost > most->line_lost + tolerance) most = &items[item];
        *length_of_item(most, axis_index) += 1;
        most->line_lost = -1;
    }
}

// ---- grids

// Each cell of the grid items[i], by index: its children but those left out and those that float.
static uint32_t cell_from(const ui_item *items, uint32_t i, uint32_t child) {
    uint32_t end = i + items[i].length;
    while (child < end && (items[child].left_out || ui_floats(&items[child]))) child += items[child].length;
    return child;
}

static uint32_t next_cell(const ui_item *items, uint32_t i, uint32_t child) {
    return cell_from(items, i, child + items[child].length);
}

#define EACH_CELL(items, i, child)                                                                                     \
    for (uint32_t child = cell_from(items, i, (i) + 1); child < (i) + (items)[i].length;                               \
         child = cell_from(items, i, child + (items)[child].length))

// Each cell holding one of the first held strips of the grid items[i], by index: the strip's own first cell.
#define EACH_HOLDER(items, i, held, holder)                                                                            \
    for (uint32_t holder = cell_from(items, i, (i) + 1), holder##_n = 0; holder##_n < (held);                          \
         holder = cell_from(items, i, holder + (items)[holder].length), holder##_n++)

static uint32_t count_cells(const ui_item *items, uint32_t i) {
    uint32_t cells = 0;
    EACH_CELL(items, i, child) cells++;
    return cells;
}

// Gives the grid item the shape of cells children in the columns and rows of given, those the game set or those it
// chose: a count of 0 is as many as the children take, and with both 0 it has one column.
static void make_shape(ui_item *item, const uint32_t given[2], uint32_t cells) {
    uint32_t taken = cells > 0 ? cells - 1 : 0;
    item->strips[X] = given[X], item->strips[Y] = given[Y];
    item->fill_axis = X;
    if (given[X] > 0 && given[Y] > 0) return;
    if (given[Y] > 0) {
        item->fill_axis = Y;
        item->strips[X] = taken / given[Y] + 1;
        return;
    }
    item->strips[X] = given[X] > 0 ? given[X] : 1;
    item->strips[Y] = taken / item->strips[X] + 1;
}

// How many columns of cells children make a room's cells nearest the largest child's shape, as Go's: of the count
// nearest the ideal one and two on either side of it, the gaps aside.
static uint32_t best_fit_columns(uint32_t cells, const float room[2], const float largest[2]) {
    double ideal = sqrt((double)cells * room[X] * largest[Y] / ((double)room[Y] * largest[X]));
    // Every count past the children's is theirs, so an ideal one is held near them.
    int64_t nearest = (int64_t)fmin(round(ideal), (double)cells + 2);
    uint32_t best = 1;
    double smallest = INFINITY;
    for (int64_t candidate = nearest - 2; candidate <= nearest + 2; candidate++) {
        uint32_t columns = (uint32_t)(candidate < 1 ? 1 : candidate > cells ? cells : candidate);
        uint32_t rows = (cells > 0 ? cells - 1 : 0) / columns + 1;
        double ratio = ((double)room[X] / columns) / ((double)room[Y] / rows);
        double difference = fabs(log(ratio / ((double)largest[X] / largest[Y])));
        if (difference < smallest) best = columns, smallest = difference;
    }
    return best;
}

// How many columns or rows length long fit side by side in room with gap between: what sticks out by arithmetic's
// hair still fitting, one at least, and one for each child at most.
static uint32_t fitting_strips(uint32_t cells, float room, float length, float gap) {
    double fitting = cells;
    // A gap as far below zero as the length is long lets any number fit.
    if (length + gap > 0) fitting = fmin(((double)room + gap + STICK_OUT) / ((double)length + gap), fitting);
    return fitting < 1 ? 1 : (uint32_t)fitting;
}

// Gives the grid items[i], with neither columns nor rows set, the shape it chooses going by width, its content box's,
// or -1 for none, and by the height set on it, from its children's widths and heights as they count (Go's table):
// cells shaped like its largest child where both are known, as many columns or rows of it as fit where one is, and
// near square where neither is or its children give no size to go by.
static void choose_shape(ui_item *items, uint32_t i, float width) {
    uint32_t cells = 0;
    float largest[2] = {0, 0};
    EACH_CELL(items, i, child) {
        largest[X] = fmaxf(largest[X], items[child].size[X]);
        largest[Y] = fmaxf(largest[Y], items[child].size[Y]);
        cells++;
    }
    const axis *along_x = axis_of(&items[i], X), *along_y = axis_of(&items[i], Y);
    float height = set_content_length(&items[i], along_y, Y);
    uint32_t chosen[2] = {0, 0};
    if (width > 0 && height > 0 && largest[X] > 0 && largest[Y] > 0)
        chosen[X] = best_fit_columns(cells, (float[2]){width, height}, largest);
    else if (width >= 0 && height < 0 && largest[X] > 0)
        chosen[X] = fitting_strips(cells, width, largest[X], along_x->gap);
    else if (height >= 0 && width < 0 && largest[Y] > 0)
        chosen[Y] = fitting_strips(cells, height, largest[Y], along_y->gap);
    else
        chosen[X] = (uint32_t)ceil(sqrt((double)cells));
    make_shape(&items[i], chosen, cells);
}

// Gives the grid items[i] its shape for the children in it: the columns and rows set on it, or else those it chooses,
// by the width of its content box set on it, or where none is its maximum.
static void shape_grid(ui_item *items, uint32_t i) {
    const cog_ui_element *element = items[i].element;
    if (element->columns || element->rows) {
        make_shape(&items[i], (uint32_t[2]){element->columns, element->rows}, count_cells(items, i));
        return;
    }
    const axis *along = axis_of(&items[i], X);
    float width = set_content_length(&items[i], along, X), most = most_in(along, items[i].room[X]);
    if (width < 0 && most < INFINITY) {
        float set = limit(most, least_in(along, items[i].room[X]), most);
        width = positive(set - along->padding_start - along->padding_end);
    }
    choose_shape(items, i, width);
}

// Which strip along the axis at axis_index, a column along X or a row along Y, the grid item's cellth cell lies in.
static uint32_t strip_of(const ui_item *item, uint32_t axis_index, uint32_t cell) {
    uint32_t along_fill = item->strips[item->fill_axis];
    return axis_index == item->fill_axis ? cell % along_fill : cell / along_fill;
}

// How many of the grid item's strips along the axis at axis_index hold a cell of its cells.
static uint32_t strips_held(const ui_item *item, uint32_t axis_index, uint32_t cells) {
    if (cells == 0) return 0;
    uint32_t along_fill = item->strips[item->fill_axis];
    return axis_index == item->fill_axis ? (cells < along_fill ? cells : along_fill) : (cells - 1) / along_fill + 1;
}

// A walk over a grid's cells that finds, for each, the cell holding its strip: the strip's own first cell, whose index
// is the strip's.
typedef struct strip_walk {
    uint32_t holder, held; // the holding cell, and the strip it holds
} strip_walk;

static uint32_t holder_of(const ui_item *items, uint32_t i, uint32_t axis_index, uint32_t cell, strip_walk *walk) {
    uint32_t strip = strip_of(&items[i], axis_index, cell);
    if (strip < walk->held) *walk = (strip_walk){cell_from(items, i, i + 1), 0};
    while (walk->held < strip) {
        walk->holder = cell_from(items, i, walk->holder + items[walk->holder].length);
        walk->held++;
    }
    return walk->holder;
}

// Gives each strip of the grid items[i] along the axis at axis_index, through the cell holding it, the length of its
// longest child and the largest least, as they count, and answers how many cells the grid has.
static uint32_t fill_strips(ui_item *items, uint32_t i, uint32_t axis_index) {
    uint32_t cells = 0;
    EACH_CELL(items, i, child) {
        items[child].strip_length = items[child].strip_least = 0;
        cells++;
    }
    strip_walk walk = {cell_from(items, i, i + 1), 0};
    uint32_t cell = 0;
    EACH_CELL(items, i, child) {
        ui_item *holder = &items[holder_of(items, i, axis_index, cell++, &walk)];
        holder->strip_length = fmaxf(holder->strip_length, items[child].size[axis_index]);
        holder->strip_least = fmaxf(holder->strip_least, items[child].least[axis_index]);
    }
    return cells;
}

// What the strips of the grid items[i] along the axis at axis_index give it, in *content, and the least they let it
// be, in *least: all of them side by side, those no child reaches too, with gap between; a grid that chooses its
// shape can be left with one column, so its least width is its widest column's.
static void measure_strips(ui_item *items, uint32_t i, uint32_t axis_index, float gap, float *content, float *least) {
    uint32_t cells = fill_strips(items, i, axis_index), held = strips_held(&items[i], axis_index, cells);
    float gaps = gap * (float)(items[i].strips[axis_index] - 1), widest = 0;
    *content = *least = gaps;
    EACH_HOLDER(items, i, held, holder) {
        *content += items[holder].strip_length;
        *least += items[holder].strip_least;
        widest = fmaxf(widest, items[holder].strip_least);
    }
    const cog_ui_element *element = items[i].element;
    if (axis_index == X && !element->columns && !element->rows) *least = widest;
}

// Fits the strips of the grid items[i] along the axis at axis_index into room, its content length, with gap between,
// and finds where each starts: room to spare is added to each by its length, in equal shares where none has any, and a
// shortfall is taken from each by its room above its least, but in a scroll area along the axis, scrolls says; then
// made whole pixels where whole says lengths are. Their lengths and the gaps between them, summed.
static float fit_strips(ui_item *items, uint32_t i, uint32_t axis_index, float room, float gap, bool whole,
                       bool scrolls) {
    uint32_t cells = fill_strips(items, i, axis_index), held = strips_held(&items[i], axis_index, cells);
    uint32_t total = items[i].strips[axis_index];
    float free = room - gap * (float)(total - 1), used = 0, above = 0;
    EACH_HOLDER(items, i, held, index) {
        used += items[index].strip_length;
        above += items[index].strip_length - items[index].strip_least;
    }
    EACH_HOLDER(items, i, held, index) {
        ui_item *holder = &items[index];
        if (used < free) holder->strip_length = used == 0 ? free / (float)total : holder->strip_length * free / used;
        else if (used > free && scrolls) continue;
        else if (used > free && above <= used - free) holder->strip_length = holder->strip_least;
        else if (used > free)
            holder->strip_length -= (holder->strip_length - holder->strip_least) * (used - free) / above;
    }
    uint32_t first = cell_from(items, i, i + 1);
    if (whole) round_together(items, i, first, held, next_cell, held_length, axis_index);
    float start = 0, extent = gap * (float)(total - 1);
    EACH_HOLDER(items, i, held, index) {
        items[index].strip_start = start;
        start += items[index].strip_length + gap;
        extent += items[index].strip_length;
    }
    return extent;
}

// ---- lines

// Grows the lengths of the children of the line from first to before end along the axis at axis_index by spare, split
// by their weights, none past its most, what one cannot take going to the others.
static void stretch_line(ui_item *items, uint32_t first, uint32_t end, uint32_t axis_index, float spare) {
    while (spare > 0) {
        float total = 0;
        EACH_IN_LINE(items, first, end, child) {
            ui_item *line_item = &items[child];
            if (line_item->line_weight > 0 && length_of(line_item, axis_index) < line_item->line_most)
                total += line_item->line_weight;
        }
        if (total == 0) return;
        float per_weight = spare / total;
        // Those whose part reaches past their most stop there, and the rest is split again among the others.
        bool reached = false;
        EACH_IN_LINE(items, first, end, child) {
            ui_item *line_item = &items[child];
            float *length = rect_length(&line_item->box.rect, axis_index);
            if (line_item->line_weight > 0 && *length < line_item->line_most &&
                line_item->line_most - *length <= per_weight * line_item->line_weight) {
                spare -= line_item->line_most - *length;
                *length = line_item->line_most;
                reached = true;
            }
        }
        if (reached) continue;
        EACH_IN_LINE(items, first, end, child) {
            ui_item *line_item = &items[child];
            float *length = rect_length(&line_item->box.rect, axis_index);
            if (line_item->line_weight > 0 && *length < line_item->line_most)
                *length += per_weight * line_item->line_weight;
        }
        return;
    }
}

// A child's length held to ceiling, as far as it can shrink.
static float under(const ui_item *child, uint32_t axis_index, float ceiling) {
    float length = length_of(child, axis_index);
    return length <= ceiling || length <= child->line_least ? length : fmaxf(ceiling, child->line_least);
}

// Shrinks the lengths of the children of the line from first to before end along the axis at axis_index, too long
// together for room, to fill it as far as their minimums let them: the largest come down until they match the next,
// and so on, all alike.
static void shrink_line(ui_item *items, uint32_t first, uint32_t end, uint32_t axis_index, float room) {
    // The ceiling all are held to comes down from the largest, past each length and minimum below it in turn: between
    // two of those, what they add up to falls by the ceiling's fall times the count of those held to it.
    float ceiling = 0;
    EACH_IN_LINE(items, first, end, child) ceiling = fmaxf(ceiling, length_of(&items[child], axis_index));
    while (ceiling > 0) {
        float total = 0, next = 0, held = 0;
        EACH_IN_LINE(items, first, end, child) {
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
    EACH_IN_LINE(items, first, end, child) {
        float *length = rect_length(&items[child].box.rect, axis_index);
        *length = under(&items[child], axis_index, ceiling);
    }
}

// Sizes and places the children of the line from first to before end along their parent's main axis, at axis_index,
// in its content box from origin, room long, parent being the parent's values: one after another with its gap
// between, stretched or shrunk to fit, whole pixels where lengths are whole, and spread by its alignment there.
static void lay_line(ui_item *items, uint32_t first, uint32_t end, const axis *parent, uint32_t axis_index,
                     float origin, float room) {
    uint32_t count = 0;
    float total = 0;
    EACH_IN_LINE(items, first, end, child) {
        ui_item *line_item = &items[child];
        axis along = *axis_of(line_item, axis_index);
        // Shares along a line stay as they come, as Go's: the line rounds its lengths together.
        along.whole = false;
        float least, length = base_length(line_item, &along, axis_index, room, &least);
        line_item->line_least = along.keep ? length : least;
        line_item->line_most = most_in(&along, room);
        bool stretched = parent->align == COG_UI_STRETCH && along.automatic && along.share == 0;
        line_item->line_weight = along.stretch > 0 ? along.stretch : stretched ? 1 : 0;
        *rect_length(&line_item->box.rect, axis_index) = length;
        total += length;
        count++;
    }
    float gaps = parent->gap * (float)(count - 1);
    if (total < room - gaps) stretch_line(items, first, end, axis_index, room - gaps - total);
    // A scroll area's content is never shrunk along the axis it scrolls.
    if (total > room - gaps && !parent->scrolls) shrink_line(items, first, end, axis_index, room - gaps);
    if (parent->whole) round_together(items, end, first, count, next_in_line, box_length, axis_index);
    float used = gaps;
    EACH_IN_LINE(items, first, end, child) used += length_of(&items[child], axis_index);
    float before, between;
    spread(parent->align ? parent->align : COG_UI_START, fmaxf(room - used, 0), count, &before, &between);
    float position = origin;
    uint32_t index = 0;
    EACH_IN_LINE(items, first, end, child) {
        cog_rect *rect = &items[child].box.rect;
        // What is spread is rounded down as a whole at each child, so the room splits into whole pixels.
        *rect_start(rect, axis_index) = position + round_down(before + (float)index++ * between, parent->whole);
        position += *rect_length(rect, axis_index) + parent->gap;
    }
}

// Sizes and places item along the axis at axis_index where it shares its room with no sibling: in its parent's
// content box, its cell or a root's area, from origin and containing long, its shares of that, and in its line, from
// origin too and line long, its parent of parent_layout aligning its children by parent_align; on a baseline shared at
// ascent from origin where it sits on one at its own sitting. Never shrunk where unshrunk says its line is the visible
// box of an area scrolling along the axis.
static void lay_across(ui_item *item, uint32_t axis_index, float origin, float containing, float line,
                       uint8_t parent_layout, uint8_t parent_align, float ascent, float sitting, bool unshrunk) {
    axis along = *axis_of(item, axis_index);
    along.keep |= unshrunk;
    uint8_t alignment = alignment_across(&along, parent_align, parent_layout, axis_index);
    float room = sitting >= 0 ? line - (ascent - sitting) : line;
    float length = across_length(item, &along, axis_index, containing, room, alignment);
    *rect_length(&item->box.rect, axis_index) = length;
    *rect_start(&item->box.rect, axis_index) =
        sitting >= 0 ? origin + ascent - sitting : place(&along, origin, line, length, alignment, false);
}

// Sizes and places the children of items[i], of layout, across its lines, along the axis at axis_index, in its
// content box from origin, room long, parent being its values there: where it breaks them into lines, each line as
// long as its longest child, kept by its first child, a wrapping vertical's columns narrowed by their room above their
// least where they are too wide together and made whole pixels where lengths are whole, and the lines one after
// another from the start with its gap between; otherwise one line, room long. A horizontal's line puts what sits on
// its baseline there.
static void lay_lines_across(ui_item *items, uint32_t i, uint8_t layout, const axis *parent, uint32_t axis_index,
                             float origin, float room) {
    bool breaks = breaks_lines(items, i, layout), wraps = items[i].element->flags & COG_UI_WRAP;
    if (breaks) {
        uint32_t lines = 0, start = in_line_from(items, i + 1, i + items[i].length);
        float shortfall = -room, above = 0;
        EACH_LINE(items, i, first, end) {
            ui_item *holder = &items[first];
            holder->strip_length = line_across(items, first, end, axis_index, layout, parent->align, wraps,
                                               &holder->strip_least);
            shortfall += holder->strip_length + (lines++ > 0 ? parent->gap : 0);
            above += holder->strip_length - holder->strip_least;
        }
        if (layout == COG_UI_VERTICAL) {
            // Columns never widen into room to spare, as a grid's do, and are never narrowed in a scroll area.
            if (shortfall > 0 && !parent->scrolls) {
                EACH_LINE(items, i, first, end) {
                    ui_item *holder = &items[first];
                    float spare = holder->strip_length - holder->strip_least;
                    holder->strip_length -= above <= shortfall ? spare : spare * shortfall / above;
                }
            }
            if (parent->whole) round_together(items, i, start, lines, line_end, held_length, axis_index);
        }
    }
    float position = origin;
    EACH_LINE(items, i, first, end) {
        float line = breaks ? items[first].strip_length : room;
        extents shared = {0};
        if (layout == COG_UI_HORIZONTAL) shared = find_extents(items, first, end, parent->align);
        EACH_IN_LINE(items, first, end, child) {
            float sitting = shared.shared ? sitting_baseline(&items[child], parent->align) : -1;
            lay_across(&items[child], axis_index, position, room, line, layout, parent->align, shared.ascent, sitting,
                       parent->scrolls && !breaks);
        }
        position += line + parent->gap;
    }
}

// The ratio item keeps, width to height, 0 for none: its aspect, of its whole box, or else its sprite's, of its content
// box, unless it ignores its sprite; in *whole_box which. An aspect that is not finite counts as 0, logged.
static float kept_ratio(const ui_item *item, bool *whole_box, bool *logged) {
    float aspect = item->element->aspect;
    if (!isfinite(aspect)) {
        mistake(item, "aspect is not a finite number", logged);
        aspect = 0;
    }
    *whole_box = aspect > 0;
    if (aspect > 0) return aspect;
    if (item->element->flags & COG_UI_IGNORE_SPRITE) return 0;
    return item->visual_ratio > 0 && isfinite(item->visual_ratio) ? item->visual_ratio : 0;
}

// item's content along the axis at axis_index where a ratio it keeps gives it, from other, its length along the other
// axis: where it is AUTO along this axis alone; rounded up. -1 where it keeps none there, or other is -1, for a
// wrapping text, whose aspect picks the width it wraps at instead (#1769), and for a scrollbar's part, which keeps none.
static float ratio_content(const ui_item *item, uint32_t axis_index, float other, bool *logged) {
    uint32_t flags = item->element->flags & COG_UI_AUTO_SIZE;
    if (other < 0 || item->part || flags != (axis_index == X ? COG_UI_AUTO_WIDTH : COG_UI_AUTO_HEIGHT)) return -1;
    if (item->element->text.id && (ui_layout_flags(item) & COG_UI_WRAP)) return -1;
    bool whole_box;
    float ratio = kept_ratio(item, &whole_box, logged);
    if (ratio == 0) return -1;
    const axis *along = axis_of(item, axis_index), *across = axis_of(item, axis_index == X ? Y : X);
    float factor = axis_index == X ? ratio : 1 / ratio;
    float length = whole_box ? other * factor
                             : positive(other - across->padding_start - across->padding_end) * factor +
                                   along->padding_start + along->padding_end;
    return round_up(length, along->whole);
}

// The height item has before any width, in its room, its parent's content length or its whole box's where it floats,
// its parent being of parent_layout: one set on it, held within its limits and, across its parent, shrunk or stretched
// into a room known; or one two opposite edges give in a room known. -1 where none is known: a share of a room not
// known, or AUTO. Never shrunk where unshrunk says its room is the visible box of an area scrolling along Y.
static float height_before_widths(const ui_item *item, uint8_t parent_layout, bool unshrunk) {
    const axis *along = axis_of(item, Y);
    float room = item->room[Y];
    if (along->start && along->end) {
        if (room < 0) return -1;
        float between = room - edge_in(along->edge_start, along->edge_share_start, room, along->whole) -
                        edge_in(along->edge_end, along->edge_share_end, room, along->whole);
        return limit(positive(between), least_in(along, room), most_in(along, room));
    }
    float length = known_length(along, room);
    if (length < 0 || ui_floats(item) || room < 0 || parent_layout == COG_UI_VERTICAL || parent_layout == COG_UI_GRID)
        return length;
    if (along->stretch > 0 && !along->start) length = fmaxf(length, room);
    if (length > room && !along->keep && !unshrunk) length = room;
    return limit(length, least_in(along, room), most_in(along, room));
}

// Sizes and places item, out of its parent's line, along the axis at axis_index in its parent's whole box, from origin
// and containing long, where its parent aligns its children by parent_align: as an overlay places a child, but
// neither stretched nor shrunk, and centred or at the end even where it is the larger.
static void lay_floating(ui_item *item, uint32_t axis_index, float origin, float containing, uint8_t parent_align) {
    const axis *along = axis_of(item, axis_index);
    uint8_t alignment = alignment_across(along, parent_align, COG_UI_OVERLAY, axis_index);
    if (alignment == COG_UI_STRETCH) alignment = COG_UI_START;
    float least = 0, length = along->start && along->end
                              ? across_length(item, along, axis_index, containing, containing, alignment)
                              : base_length(item, along, axis_index, containing, &least);
    *rect_length(&item->box.rect, axis_index) = length;
    *rect_start(&item->box.rect, axis_index) = place(along, origin, containing, length, alignment, true);
}

// Slides item back into area along the axis at axis_index where it stays on screen and sticks out of it, what is
// larger than area lying at its start.
static void stay_on_screen(ui_item *item, uint32_t axis_index, cog_rect area) {
    if (!(item->element->flags & COG_UI_STAY_ON_SCREEN)) return;
    float *start = rect_start(&item->box.rect, axis_index), length = *rect_length(&item->box.rect, axis_index);
    float area_start = *rect_start(&area, axis_index), area_end = area_start + *rect_length(&area, axis_index);
    if (*start + length > area_end) *start = area_end - length;
    if (*start < area_start) *start = area_start;
}

// The text item shows, {0} for none: a sprite shows in its place.
static cog_gfx_text text_of(const ui_item *item) {
    return item->element->sprite.id ? (cog_gfx_text){} : item->element->text;
}

// Whether item wraps its text: with COG_UI_WRAP, or as a multi-line field.
static bool wraps(const ui_item *item) {
    return ui_layout_flags(item) & COG_UI_WRAP;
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

// How many times layout has updated a text, by which an info read before tells it is still the text's.
static uint64_t text_updates;

// Writes style on text, counted.
static void update_text(cog_gfx_text text, const cog_gfx_text_style *style) {
    ui_text_update(text, nullptr, style);
    text_updates++;
}

// The info of text, the one item shows: read along X, and along Y as read then where layout has updated no text since,
// so that each text is asked once a layout where nothing wraps anew.
static cog_gfx_text_info info_of(ui_item *item, cog_gfx_text text, uint32_t axis_index) {
    if (axis_index == X || item->text_read != text_updates) {
        item->text_info = ui_text_get_info(text);
        item->text_read = text_updates;
    }
    return item->text_info;
}

// text's height wrapped at width, written as its style's max_width: rounded up to a whole pixel where layout rounds at
// pixels to a unit, as the height it counts is, so the ratio holds of the box too.
static float height_at(cog_gfx_text text, cog_gfx_text_style style, float width, float pixels) {
    style.max_width = width;
    update_text(text, &style);
    float height = ui_text_get_info(text).size.y;
    return pixels > 0 ? round_up(height * pixels, true) / pixels : height;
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
    // The room, the maximum and the padding are layout's, in pixels where it rounds; the text's are in units.
    float scale = item->pixels > 0 ? item->pixels : 1;
    float padding = along->padding_start + along->padding_end;
    float low = info->word_width, high = fminf(info->unwrapped_size.x, (most_in(along, room) - padding) / scale);
    if (room >= 0) high = fminf(high, (room - padding) / scale);
    float width;
    if (high <= low) {
        width = positive(high);
    } else if (low >= ratio * height_at(text, info->style, low, item->pixels)) {
        width = low;
    } else if (high < ratio * height_at(text, info->style, high, item->pixels)) {
        width = high;
    } else {
        // low is too narrow and high wide enough: close in on where one turns into the other, then take the width the
        // ratio gives the height found there, where that is wide enough at that height.
        while (high - low > closeness) {
            float middle = (low + high) / 2;
            if (middle >= ratio * height_at(text, info->style, middle, item->pixels))
                high = middle;
            else
                low = middle;
        }
        float exact = ratio * height_at(text, info->style, high, item->pixels);
        bool fits = exact > low && exact <= high && exact >= ratio * height_at(text, info->style, exact, item->pixels);
        width = fits ? exact : high;
    }
    item->ratio = (ui_ratio){.room = room, .width = width};
    return width;
}

// The width item's text wraps at: its content box's, or in an area scrolling along X, its content's where that is
// wider, as long as the text asks to be.
static float wrap_width(const ui_item *item) {
    float width = item->box.content.w;
    if (item->element->flags & COG_UI_SCROLL_X)
        width = fmaxf(width, item->content[X] - (item->box.rect.w - item->box.content.w));
    return width;
}

// Adds to *content and *least, along the axis at axis_index, what the text item shows needs: along X its line, or
// wrapping its whole line or the width its ratio chose, at least its widest word; along Y its height at its content
// box's width, which it is wrapped at first, written only where that is new, or where unwrapped says no width is final
// yet its height with nothing wrapped, writing nothing. Its block's size too, and along Y the baseline it has at length,
// the height it counts, sitting in its content box by its alignment. A field's text adds nothing along X.
static void count_text(ui_item *item, const axis *along, uint32_t axis_index, bool unwrapped, float *content,
                       float *least, bool *logged) {
    cog_gfx_text text = text_of(item);
    item->text_size[axis_index] = 0;
    if (axis_index == Y && !unwrapped) item->wrapped = -1;
    if (!text.id) return;
    cog_gfx_text_info info = info_of(item, text, axis_index);
    // The text speaks units, and layout pixels where it rounds: what the text gives is scaled and rounded up, and a
    // width it is told scaled back.
    float scale = item->pixels > 0 ? item->pixels : 1;
    float ratio = ratio_of(item, logged), length, at_least;
    if (axis_index == X) {
        length = at_least = info.size.x;
        if (wraps(item)) {
            at_least = info.word_width;
            length = ratio > 0 ? ratio_width(item, along, text, &info, ratio) : info.unwrapped_size.x;
        }
        length = round_up(length * scale, along->whole);
        at_least = round_up(at_least * scale, along->whole);
    } else if (unwrapped) {
        length = at_least = round_up(info.unwrapped_size.y * scale, along->whole);
        item->baseline = length > 0 ? round_up(info.baseline * scale, along->whole) : -1;
    } else {
        float width = wrap_width(item) / scale;
        if (wraps(item) && info.style.max_width != width) {
            cog_gfx_text_style style = info.style;
            style.max_width = width;
            update_text(text, &style);
            info = info_of(item, text, axis_index);
            item->wrapped = width;
        }
        if (ratio > 0) item->ratio.revision = info.revision;
        length = at_least = round_up(info.size.y * scale, along->whole);
        item->baseline = info.size.y > 0 ? round_up(info.baseline * scale, along->whole) : -1;
    }
    item->text_size[axis_index] = length;
    // A field's text never sets its width.
    if (axis_index == X && item->field) return;
    *content = fmaxf(*content, length);
    *least = fmaxf(*least, at_least);
}

// How far into a content box room long the block of item's text lies along the axis at axis_index, by the element's
// alignment there, but a field's along Y, a block with no room to spare at the start.
static float text_before(const ui_item *item, const axis *along, uint32_t axis_index, float room) {
    float before, between;
    // A field's single line sits in the middle, and a multi-line field's text at the top.
    uint8_t align = axis_index == Y && item->field ? (item->multiline ? COG_UI_START : COG_UI_CENTER) : along->align;
    spread(align, fmaxf(room - item->text_size[axis_index], 0), 1, &before, &between);
    return round_down(before, along->whole);
}

// Gives item its content box along the axis at axis_index, inside its padding, its box being final along it.
static void pad(ui_item *item, uint32_t axis_index) {
    const axis *along = axis_of(item, axis_index);
    float start = *rect_start(&item->box.rect, axis_index), length = *rect_length(&item->box.rect, axis_index);
    *rect_start(&item->box.content, axis_index) = start + along->padding_start;
    *rect_length(&item->box.content, axis_index) = positive(length - along->padding_start - along->padding_end);
    *rect_start(&item->inner, axis_index) = *rect_start(&item->box.content, axis_index);
    *rect_length(&item->inner, axis_index) = *rect_length(&item->box.content, axis_index);
    // The block of its text sits in its content box by its alignment, a wrapped one as wide as it wraps.
    if (!text_of(item).id) return;
    if (axis_index == X && wraps(item)) item->text_size[X] = wrap_width(item);
    float room = *rect_length(&item->box.content, axis_index);
    *rect_start(&item->text, axis_index) =
        *rect_start(&item->box.content, axis_index) + text_before(item, along, axis_index, room);
    *rect_length(&item->text, axis_index) = item->text_size[axis_index];
}

// Records along the axis at axis_index what items[i] counts towards its parent, its children's counted, and answers
// its length without its set edges: its content is what its lines, or a grid's strips, give it, and its sprite, with
// its padding, or where a ratio it keeps gives it, a width from the height it has before any width, or a height from
// width, the one it has. Along X a grid first finds its shape, and a wrapping vertical breaks its columns, by its
// children's heights with nothing wrapped, which unwrapped asks for along Y before any width is final. Along Y, its
// baseline too.
static float count_item(ui_item *items, uint32_t i, uint32_t axis_index, bool unwrapped, float width, bool *logged) {
    ui_item *item = &items[i];
    uint8_t layout = item->layout;
    if (axis_index == X && layout == COG_UI_GRID) shape_grid(items, i);
    if (axis_index == X && layout == COG_UI_VERTICAL && breaks_lines(items, i, layout)) {
        const axis *along_y = axis_of(item, Y);
        break_lines(items, i, Y, set_content_length(item, along_y, Y), along_y->gap);
    }
    const axis *values = axis_of(item, axis_index);
    float content = 0, content_least = 0;
    if (!(item->element->flags & COG_UI_IGNORE_CHILDREN)) {
        if (layout == COG_UI_GRID) measure_strips(items, i, axis_index, values->gap, &content, &content_least);
        else measure_lines(items, i, layout, values, axis_index, &content, &content_least);
    }
    if (!(item->element->flags & COG_UI_IGNORE_SPRITE)) {
        float visual = axis_index == X ? item->visual.x : item->visual.y;
        if (isfinite(visual) && visual > 0)
            content = fmaxf(content, round_up(visual * (values->whole ? item->pixels : 1), values->whole));
    }
    content = positive(content);
    content_least = positive(content_least);
    count_text(item, values, axis_index, unwrapped, &content, &content_least, logged);
    item->content[axis_index] = content + values->padding_start + values->padding_end;
    // Along an axis it scrolls, its parent sees its content and nothing of its least, which is 0.
    item->content_least[axis_index] = values->scrolls ? 0 : content_least + values->padding_start + values->padding_end;
    float from_ratio = ratio_content(item, axis_index, axis_index == X ? item->height_known : width, logged);
    if (from_ratio >= 0) item->content[axis_index] = from_ratio;
    float length = count(item, values, axis_index);
    if (axis_index == Y && item->text_size[Y] > 0) {
        // Its text's baseline at the height it counts, its block sitting in its content box by its alignment.
        item->baseline += text_before(item, values, Y, length - values->padding_start - values->padding_end);
    }
    if (axis_index == Y) item->first_baseline = find_baseline(items, i, layout, values);
    return length;
}

// How far what items[i], a scroll area, holds reaches along the axis at axis_index from origin, its content box's
// start, in pixels where its root rounds, its children placed there from it: as far as its children in its lines and
// cells do, a grid's strips with their gaps, strips being how long those are, its text's block and its sprite, unless
// it ignores it, one keeping its ratio as long as the ratio makes it from its content box across, where that is not
// scrolled. What lies before the start reaches nothing.
static float content_reach(const ui_item *items, uint32_t i, uint32_t axis_index, float origin, float strips) {
    const ui_item *item = &items[i];
    float reach = strips;
    EACH_CHILD(items, i, child) {
        if (ui_floats(&items[child]) || items[child].left_out) continue;
        cog_rect rect = items[child].box.rect;
        reach = fmaxf(reach, *rect_start(&rect, axis_index) + *rect_length(&rect, axis_index) - origin);
    }
    reach = fmaxf(reach, item->text_size[axis_index]);
    if (item->element->flags & COG_UI_IGNORE_SPRITE) return reach;
    float visual = (axis_index == X ? item->visual.x : item->visual.y) * (item->pixels > 0 ? item->pixels : 1);
    uint32_t across = axis_index == X ? COG_UI_SCROLL_Y : COG_UI_SCROLL_X;
    if (item->visual_ratio > 0 && !(ui_layout_flags(item) & across)) {
        // Along X the height is not final yet: the one known before any width, else the content's.
        const axis *along_y = axis_of(item, Y);
        float padding = along_y->padding_start + along_y->padding_end;
        float height = item->height_known >= 0 ? item->height_known : item->content[Y];
        float other = axis_index == X ? positive(height - padding) : item->box.content.w;
        visual = axis_index == X ? other * item->visual_ratio : other / item->visual_ratio;
    }
    return isfinite(visual) && visual > 0 ? fmaxf(reach, visual) : reach;
}

// Settles the position of items[i], a scroll area along the axis at axis_index, its children placed from origin, its
// content box's start, room long, as if it were at its start: finds how far it can go, what its content reaches past
// room, but for arithmetic's hair, holds its position within that, and moves its children but those that float, its
// text's block and what it shows by the position on whole pixels, where its root rounds.
static void settle_scroll(ui_item *items, uint32_t i, uint32_t axis_index, float origin, float room, float strips) {
    ui_item *item = &items[i];
    float scale = item->pixels > 0 ? item->pixels : 1;
    float reach = content_reach(items, i, axis_index, origin, strips);
    float hidden = reach - room > STICK_OUT ? reach - room : 0;
    float *range = axis_index == X ? &item->range.x : &item->range.y;
    float *position = axis_index == X ? &item->scroll.x : &item->scroll.y;
    float *scrolled = axis_index == X ? &item->scrolled.x : &item->scrolled.y;
    *range = hidden / scale;
    *position = cog_clamp(*position, 0, *range);
    float moved = item->pixels > 0 ? roundf(*position * scale) : *position;
    *scrolled = moved / scale;
    EACH_CHILD(items, i, child) {
        if (!ui_floats(&items[child]) && !items[child].left_out)
            *rect_start(&items[child].box.rect, axis_index) -= moved;
    }
    *rect_start(&item->text, axis_index) -= moved;
    *rect_start(&item->inner, axis_index) = origin - moved;
    *rect_length(&item->inner, axis_index) = fmaxf(room, reach);
}

// Sizes and places items[i]'s children along the axis at axis_index in its content box, and those that float in its
// whole box, its box being final there: a grid's in their cells, choosing its shape again along X where it chose one
// and got another width than it asked for; along a main axis line by line, a wrapping horizontal's broken into lines
// at its final width first; across one by lay_lines_across. Slides those that stay on screen back into area, the
// root's.
static void lay_children(ui_item *items, uint32_t i, uint32_t axis_index, cog_rect area) {
    uint8_t layout = items[i].layout;
    const cog_ui_element *element = items[i].element;
    const axis *parent = axis_of(&items[i], axis_index);
    float origin = *rect_start(&items[i].box.content, axis_index);
    float room = *rect_length(&items[i].box.content, axis_index);
    float strips = 0; // how long a grid's strips are with their gaps
    EACH_CHILD(items, i, child) {
        if (ui_floats(&items[child]))
            lay_floating(&items[child], axis_index, *rect_start(&items[i].box.rect, axis_index),
                         *rect_length(&items[i].box.rect, axis_index), parent->align);
    }
    if (layout == COG_UI_GRID) {
        float least;
        if (axis_index == X && !element->columns && !element->rows &&
            fabsf(items[i].box.rect.w - asked_length(&items[i], parent, X, &least)) > HAIR)
            choose_shape(items, i, room);
        strips = fit_strips(items, i, axis_index, room, parent->gap, parent->whole, parent->scrolls);
        strip_walk walk = {cell_from(items, i, i + 1), 0};
        uint32_t cell = 0;
        EACH_CELL(items, i, child) {
            const ui_item *holder = &items[holder_of(items, i, axis_index, cell++, &walk)];
            lay_across(&items[child], axis_index, origin + holder->strip_start, holder->strip_length,
                       holder->strip_length, layout, parent->align, 0, -1, false);
        }
    } else if ((int)axis_index == main_axis(layout)) {
        if (layout == COG_UI_HORIZONTAL && breaks_lines(items, i, layout))
            break_lines(items, i, X, room, parent->gap);
        EACH_LINE(items, i, first, end) lay_line(items, first, end, parent, axis_index, origin, room);
    } else {
        lay_lines_across(items, i, layout, parent, axis_index, origin, room);
    }
    if (parent->scrolls) settle_scroll(items, i, axis_index, origin, room, strips);
    EACH_CHILD(items, i, child) {
        if (items[child].left_out) continue;
        stay_on_screen(&items[child], axis_index, area);
        pad(&items[child], axis_index);
    }
}

// The axis of items[i], a scrollbar's track: X with COG_UI_TRACK_X, else Y.
static uint32_t track_axis(const ui_item *items, uint32_t i) {
    return items[i].element->flags & COG_UI_TRACK_X ? X : Y;
}

// Leaves out items[i] and all inside it, with no box: a bar with nothing to scroll.
static void hide(ui_item *items, uint32_t i) {
    for (uint32_t j = i; j < i + items[i].length; j++) {
        items[j].left_out = true;
        items[j].box = (cog_ui_box){0};
    }
}

// How thick items[i], a track of the element at owner, is along the axis at axis_index, across its own: as the game
// sets it in its owner's box, a share of that too, or with AUTO as what is inside it is, within its limits.
static float track_thickness(const ui_item *items, uint32_t i, uint32_t owner, uint32_t axis_index) {
    const axis *along = axis_of(&items[i], axis_index);
    float least;
    return base_length(&items[i], along, axis_index, length_of(&items[owner], axis_index), &least);
}

// Sizes and places items[t]'s thumbs, items[t] being a track of the element at owner, laid out along the axis at
// axis_index, as Go's sizeThumb and placeThumb: along the track, as much of its content box as shows of the owner's
// content, rounded up, no shorter than the minimum the game set, or else than the track is thick and what is inside it
// lets it be, nor longer than its maximum, which only the game's minimum beats, nor than the track; as far along it as
// the owner has scrolled, on a whole pixel where its root rounds. Across it, it fills the track's content box, unless
// the game sets its length there, exact or a share of that box.
static void lay_thumbs(ui_item *items, uint32_t t, uint32_t owner, uint32_t axis_index) {
    const ui_item *track = &items[t], *area = &items[owner];
    uint32_t along_axis = track_axis(items, t);
    float start = *rect_start((cog_rect *)&track->box.content, axis_index);
    float room = *rect_length((cog_rect *)&track->box.content, axis_index);
    EACH_CHILD(items, t, child) {
        ui_item *thumb = &items[child];
        if (!thumb->part || thumb->left_out) continue;
        const axis *along = axis_of(thumb, axis_index);
        float length, least = 0, offset = 0;
        if (axis_index == along_axis) {
            float visible = *rect_length((cog_rect *)&area->box.content, axis_index);
            float content = *rect_length((cog_rect *)&area->inner, axis_index);
            float scroll = axis_index == X ? area->scroll.x : area->scroll.y;
            float range = axis_index == X ? area->range.x : area->range.y;
            length = content > 0 ? round_up(room * visible / content, along->whole) : room;
            // A minimum the game set beats its maximum, and the one it did not set does not.
            float most = most_in(along, room);
            if (least_set(along)) {
                least = least_in(along, room);
                most = fmaxf(most, least);
            } else {
                least = fmaxf(track_thickness(items, t, owner, axis_index ^ 1), thumb->content_least[axis_index]);
            }
            length = fminf(fminf(fmaxf(length, least), most), room);
            offset = range > 0 ? (room - length) * scroll / range : 0;
            if (along->whole) offset = roundf(offset);
        } else if (along->exact != 0 || along->share != 0) {
            length = base_length(thumb, along, axis_index, room, &least);
        } else {
            length = limit(room, least_in(along, room), most_in(along, room));
        }
        *rect_start(&thumb->box.rect, axis_index) = start + offset;
        *rect_length(&thumb->box.rect, axis_index) = length;
        pad(thumb, axis_index);
    }
}

// Lays out the scrollbars among items[i]'s children, its own layout final, as Go's sizeTracks and placeTracks: hides
// each along an axis items[i] has nothing to scroll along, and gives each that shows its place over items[i]'s edge,
// at its bottom along X and its right along Y, as long as items[i] but for the other bar where that shows, and as
// thick as track_thickness says, with its thumbs and all inside it laid out anew in it, along X and then, with heights
// counted at the final widths, along Y. Nothing else the game sets places them or makes them longer.
static void lay_bars(ui_item *items, uint32_t i, cog_rect area, bool *logged) {
    bool any = false;
    EACH_CHILD(items, i, child) {
        if (!ui_is_track(&items[child])) continue;
        float range = track_axis(items, child) == X ? items[i].range.x : items[i].range.y;
        if (range > 0) any = true;
        else hide(items, child);
    }
    if (!any) return;
    for (uint32_t axis_index = X; axis_index <= Y; axis_index++) {
        float start = *rect_start(&items[i].box.rect, axis_index), whole = length_of(&items[i], axis_index);
        if (axis_index == Y) {
            EACH_CHILD(items, i, child) {
                if (!ui_is_track(&items[child]) || items[child].left_out) continue;
                for (uint32_t j = child + items[child].length; j-- > child;)
                    if (!items[j].left_out) count_item(items, j, Y, false, items[j].box.rect.w, logged);
            }
        }
        // Those across the axis first, which those along it stop short of.
        float across = 0;
        EACH_CHILD(items, i, child) {
            if (!ui_is_track(&items[child]) || items[child].left_out) continue;
            if (track_axis(items, child) == axis_index) continue;
            float thickness = track_thickness(items, child, i, axis_index);
            *rect_start(&items[child].box.rect, axis_index) = start + whole - thickness;
            *rect_length(&items[child].box.rect, axis_index) = thickness;
            across = fmaxf(across, thickness);
        }
        EACH_CHILD(items, i, child) {
            if (!ui_is_track(&items[child]) || items[child].left_out) continue;
            if (track_axis(items, child) == axis_index) {
                *rect_start(&items[child].box.rect, axis_index) = start;
                *rect_length(&items[child].box.rect, axis_index) = positive(whole - across);
            }
            pad(&items[child], axis_index);
            // What is inside it, its thumbs placed by their own rules once the rest of its children are.
            if (items[child].children > 0) {
                lay_children(items, child, axis_index, area);
                lay_thumbs(items, child, i, axis_index);
            }
            for (uint32_t j = child + 1; j < child + items[child].length; j++)
                if (!items[j].left_out && items[j].children > 0) lay_children(items, j, axis_index, area);
        }
    }
}

// Whether item reads its own height with nothing wrapped while laid out along X: a scroll area along X sizing the
// sprite whose ratio it keeps from its height, where none is known before any width.
static bool reads_own_unwrapped(const ui_item *item) {
    return (item->element->flags & COG_UI_SCROLL_X) && item->visual_ratio > 0;
}

// Whether item reads its children's heights with nothing wrapped while counted or laid out along X: a wrapping vertical
// breaking its columns by them, and a grid choosing its shape by them.
static bool reads_children_unwrapped(const ui_item *item) {
    return item->layout == COG_UI_GRID || (item->layout == COG_UI_VERTICAL && (ui_layout_flags(item) & COG_UI_WRAP));
}

// Lays out the subtree of items[0] as ui_layout says, or, where given, as ui_layout_within says, area then items[0]'s
// own box.
static void lay_out(ui_item *items, cog_rect area, float pixels, bool given, bool *logged) {
    uint32_t length = items[0].length;
    bool free_root = !(pixels > 0);
    for (uint32_t i = 0; i < length; i++) items[i].pixels = free_root ? 0 : pixels;
    // The area in whole pixels from the viewport's top left, cut inward to them.
    if (!free_root) {
        float left = round_up(area.x * pixels, true), top = round_up(area.y * pixels, true);
        area = (cog_rect){left, top, fmaxf(round_down((area.x + area.w) * pixels, true) - left, 0),
                          fmaxf(round_down((area.y + area.h) * pixels, true) - top, 0)};
    }
    // Rooms known before layout, parents first: a root's is its area, and a free root's none, where its edges do
    // nothing; a grid's cells are not known before layout, and what floats has its parent's whole box. A grid with
    // columns and rows set leaves out the children in its cells past its last, and all inside them. With the rooms,
    // the height each has before any width. A given box is known, whatever its element says.
    items[0].room[X] = free_root && !given ? -1 : area.w;
    items[0].room[Y] = free_root && !given ? -1 : area.h;
    items[0].in_line = free_root;
    read_axes(&items[0], logged);
    items[0].left_out = items[0].starts_line = items[0].part = false;
    items[0].floats = items[0].element->flags & (COG_UI_FLOATING | COG_UI_STAY_ON_SCREEN);
    items[0].counts_unwrapped = reads_own_unwrapped(&items[0]);
    items[0].height_known = height_before_widths(&items[0], COG_UI_OVERLAY, false);
    bool parts = false;
    for (uint32_t i = 0; i < length; i++) {
        uint8_t layout = items[i].layout;
        const cog_ui_element *element = items[i].element;
        uint32_t cells = layout == COG_UI_GRID && element->columns && element->rows
                             ? (uint32_t)element->columns * element->rows
                             : UINT32_MAX;
        uint32_t cell = 0;
        EACH_CHILD(items, i, child) {
            uint32_t flags = items[child].element->flags;
            items[child].part = (flags & UI_TRACKS) ||
                                ((flags & COG_UI_THUMB) && items[i].part && (element->flags & UI_TRACKS));
            parts |= items[child].part;
            items[child].floats = (flags & (COG_UI_FLOATING | COG_UI_STAY_ON_SCREEN)) || items[child].part;
            bool out = items[child].floats;
            items[child].in_line = layout != COG_UI_OVERLAY && !out;
            items[child].counts_unwrapped =
                items[i].counts_unwrapped || reads_children_unwrapped(&items[i]) || reads_own_unwrapped(&items[child]);
            read_axes(&items[child], logged);
            items[child].left_out = items[i].left_out || (!out && cell++ >= cells);
            items[child].starts_line = false;
            if (items[child].left_out) items[child].box = (cog_ui_box){0};
        }
        if (items[i].left_out) continue;
        for (uint32_t axis_index = X; axis_index <= Y; axis_index++) {
            const axis *values = axis_of(&items[i], axis_index);
            float known = i == 0 && given ? items[0].room[axis_index] : known_length(values, items[i].room[axis_index]);
            float inside = known < 0 ? -1 : positive(known - values->padding_start - values->padding_end);
            if (layout == COG_UI_GRID) inside = -1;
            EACH_CHILD(items, i, child) items[child].room[axis_index] = ui_floats(&items[child]) ? known : inside;
        }
        // A child of an area scrolling along Y is not shrunk into it, but into a line its wrapping horizontal breaks.
        bool unshrunk = (ui_layout_flags(&items[i]) & COG_UI_SCROLL_Y) &&
                        !(layout == COG_UI_HORIZONTAL && (element->flags & COG_UI_WRAP));
        EACH_CHILD(items, i, child)
            items[child].height_known = height_before_widths(&items[child], layout, unshrunk);
    }
    // Then each axis, widths before heights, so a height can follow the final width: what each counts towards its
    // parent, children first, along X its height with nothing wrapped too, then the final lengths and places, parents
    // first, a root in its area as an overlay places a child, unless it floats, and a free root at its own size from
    // the origin, its box then its area.
    for (uint32_t axis_index = X; axis_index <= Y; axis_index++) {
        for (uint32_t i = length; i-- > 0;) {
            if (items[i].left_out) continue;
            float counted = count_item(items, i, axis_index, false, items[i].box.rect.w, logged);
            if (axis_index == X && items[i].counts_unwrapped) count_item(items, i, Y, true, counted, logged);
        }
        float origin = axis_index == X ? area.x : area.y, room = axis_index == X ? area.w : area.h;
        if (given) {
            *rect_start(&items[0].box.rect, axis_index) = origin;
            *rect_length(&items[0].box.rect, axis_index) = room;
        } else if (free_root) {
            const axis *along = axis_of(&items[0], axis_index);
            float least;
            *rect_start(&items[0].box.rect, axis_index) = 0;
            *rect_length(&items[0].box.rect, axis_index) = base_length(&items[0], along, axis_index, -1, &least);
            *rect_start(&area, axis_index) = 0;
            *rect_length(&area, axis_index) = *rect_length(&items[0].box.rect, axis_index);
        } else if (ui_floats(&items[0])) {
            lay_floating(&items[0], axis_index, origin, room, 0);
        } else {
            lay_across(&items[0], axis_index, origin, room, room, COG_UI_OVERLAY, 0, 0, -1, false);
        }
        stay_on_screen(&items[0], axis_index, area);
        pad(&items[0], axis_index);
        // A scroll area with nothing inside still scrolls what it shows.
        const uint32_t scrolling = axis_index == X ? COG_UI_SCROLL_X : COG_UI_SCROLL_Y;
        for (uint32_t i = 0; i < length; i++) {
            if (axis_index == X) {
                items[i].range = items[i].scrolled = (cog_vec2){0, 0};
                // Along an axis it does not scroll, it is at its start.
                if (!(ui_layout_flags(&items[i]) & COG_UI_SCROLL_X)) items[i].scroll.x = 0;
                if (!(ui_layout_flags(&items[i]) & COG_UI_SCROLL_Y)) items[i].scroll.y = 0;
            }
            if (!items[i].left_out && (items[i].children > 0 || (ui_layout_flags(&items[i]) & scrolling)))
                lay_children(items, i, axis_index, area);
        }
    }
    // The scrollbars, where there are any.
    for (uint32_t i = 0; parts && i < length; i++)
        if (!items[i].left_out && items[i].children > 0) lay_bars(items, i, area, logged);
    // Back from pixels to units, which at a pixel a unit they are.
    if (free_root || pixels == 1) return;
    for (uint32_t i = 0; i < length; i++) {
        cog_rect *rects[] = {&items[i].box.rect, &items[i].box.content, &items[i].text, &items[i].inner};
        for (uint32_t r = 0; r < 4; r++)
            *rects[r] = (cog_rect){rects[r]->x / pixels, rects[r]->y / pixels, rects[r]->w / pixels,
                                   rects[r]->h / pixels};
    }
}

void ui_layout(ui_item *items, cog_rect area, float pixels, bool *logged) {
    lay_out(items, area, pixels, false, logged);
}

void ui_layout_within(ui_item *items, cog_rect box, bool *logged) {
    lay_out(items, box, 0, true, logged);
}
