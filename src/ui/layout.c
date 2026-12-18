// Layout over the flat array (architecture.md, UI, Layout): each element sized on each axis by Go's rules as cog
// changes them, and placed in its parent's content box by its edges and pivot, a root in its area as in an overlay.
//
// Three loops over the array, with no recursion: the first, parents before their children, finds each element's room,
// its parent's content length where it is known before layout; the second, from the last item back, what each counts
// towards its parent; the third, parents before their children again, the final sizes and places. What counts towards
// the parent and what is taken from it are kept apart: the exact value, or the content with AUTO, counts; a share is of
// the parent once it is sized, and adds to the exact value. Mistakes stop nothing: a negative size counts as 0 once its
// share is added, a negative limit or padding as 0, and a value that is not finite as 0, the first logged.

#include "ui/ui.h"
#include "cog.h"

#include <math.h>
#include <stddef.h>

enum { X, Y };

// An element's values along one axis, each finite.
typedef struct axis {
    bool automatic, start, end; // AUTO, and its edges at the start and the end set
    float exact, share, least, least_share, most, most_share;
    float padding_start, padding_end; // no less than 0
    float edge_start, edge_end, edge_share_start, edge_share_end, pivot;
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
    FIELD(edges_share.right, edges_share.bottom), FIELD(pivot.x, pivot.y),
};
#undef FIELD

// Where in fields each one is.
enum { EXACT, SHARE, LEAST, LEAST_SHARE, MOST, MOST_SHARE, PADDING_START, PADDING_END, EDGE_START, EDGE_END,
       EDGE_SHARE_START, EDGE_SHARE_END, PIVOT, FIELD_COUNT };

// item's field along the axis at axis_index, or 0 where it is NaN or infinite, which is logged with item's entity
// unless *logged says one was already.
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

static float positive(float value) {
    return value > 0 ? value : 0;
}

// item's values along the axis at axis_index.
static axis axis_of(const ui_item *item, uint32_t axis_index, bool *logged) {
    const cog_ui_element *element = item->element;
    const uint32_t start = axis_index == X ? COG_UI_LEFT : COG_UI_TOP;
    const uint32_t end = axis_index == X ? COG_UI_RIGHT : COG_UI_BOTTOM;
    float value[FIELD_COUNT];
    for (uint32_t field = 0; field < FIELD_COUNT; field++) value[field] = finite(item, field, axis_index, logged);
    return (axis){
        .automatic = element->flags & (axis_index == X ? COG_UI_AUTO_WIDTH : COG_UI_AUTO_HEIGHT),
        .start = element->flags & start,
        .end = element->flags & end,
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

// The minimum of an element sized by its content, whose least is content_least: the game's, or the content's within the
// game's maximum.
static float content_minimum(const axis *along, float room, float content_least) {
    return least_set(along) ? least_in(along, room) : fminf(content_least, most_in(along, room));
}

// An edge's length in room, its exact value added to its share.
static float edge_in(float exact, float share, float room) {
    return exact + (room >= 0 ? share * room : 0);
}

// The element's length known before layout in room, its parent's content length, or -1 where it waits for layout: an
// exact one, or a share of a room known.
static float known_length(const axis *along, float room) {
    if (along->start && along->end) return -1;
    float length;
    if (along->share != 0) {
        if (room < 0) return -1;
        length = along->share * room + (along->automatic ? 0 : along->exact);
    } else if (along->automatic) {
        return -1;
    } else {
        length = along->exact;
    }
    return limit(positive(length), least_in(along, room), most_in(along, room));
}

// Records along the axis at axis_index what item counts towards its parent: its length with its set edges, and its
// minimum with them.
static void count(ui_item *item, const axis *along, uint32_t axis_index) {
    float room = item->room[axis_index], content = item->content[axis_index];
    float most = most_in(along, room), least = least_in(along, room);
    // Between two edges the length the game set, or its content with AUTO, counts alone, and only the game's minimum.
    if (along->start && along->end) {
        item->size[axis_index] = limit(along->automatic ? content : positive(along->exact), least, most);
        item->least[axis_index] = least;
        return;
    }
    float length = known_length(along, room);
    if (length < 0 && along->automatic) {
        least = content_minimum(along, room, item->content_least[axis_index]);
        length = limit(content, least, most);
    } else if (length < 0) {
        length = limit(positive(along->exact), least, most);
    }
    float edge = 0;
    if (along->start) edge = positive(edge_in(along->edge_start, along->edge_share_start, room));
    if (along->end) edge = positive(edge_in(along->edge_end, along->edge_share_end, room));
    item->size[axis_index] = length + edge;
    item->least[axis_index] = least + edge;
}

// The final length of item, whose parent's content box is room long.
static float final_length(const ui_item *item, const axis *along, uint32_t axis_index, float room) {
    float most = most_in(along, room);
    if (along->start && along->end) {
        float between = room - edge_in(along->edge_start, along->edge_share_start, room) -
                        edge_in(along->edge_end, along->edge_share_end, room);
        return limit(positive(between), content_minimum(along, room, item->content_least[axis_index]), most);
    }
    if (along->share != 0) {
        float shared = along->share * room + (along->automatic ? 0 : along->exact);
        return limit(positive(shared), least_in(along, room), most);
    }
    if (along->automatic)
        return limit(item->content[axis_index], content_minimum(along, room, item->content_least[axis_index]), most);
    return limit(positive(along->exact), least_in(along, room), most);
}

// Where an element of length starts in a parent's content box from origin, room long: its set edge places it, the
// point its pivot names lying there, counted in from that side; with no edge, at the start.
static float place(const axis *along, float origin, float room, float length) {
    float pivot = along->pivot * length;
    if (along->start)
        return origin + edge_in(along->edge_start, along->edge_share_start, room) - (along->end ? 0 : pivot);
    if (along->end) return origin + room - edge_in(along->edge_end, along->edge_share_end, room) - length + pivot;
    return origin;
}

// Sizes and places item in its parent's content box, or a root's area, giving its box.
static void lay(ui_item *item, cog_rect parent, bool *logged) {
    float origin[2] = {parent.x, parent.y}, room[2] = {parent.w, parent.h}, start[2], length[2], inner[2][2];
    for (uint32_t i = X; i <= Y; i++) {
        axis along = axis_of(item, i, logged);
        length[i] = final_length(item, &along, i, room[i]);
        start[i] = place(&along, origin[i], room[i], length[i]);
        inner[i][0] = start[i] + along.padding_start;
        inner[i][1] = positive(length[i] - along.padding_start - along.padding_end);
    }
    item->box = (cog_ui_box){
        .rect = {start[X], start[Y], length[X], length[Y]},
        .content = {inner[X][0], inner[Y][0], inner[X][1], inner[Y][1]},
    };
}

// Each child of items[i], by index: its first is the item after it, and each next one the item after the subtree of
// the one before.
#define EACH_CHILD(items, i, child)                                                                                    \
    for (uint32_t child = (i) + 1, child##_n = 0; child##_n < (items)[i].children;                                     \
         child += (items)[child].length, child##_n++)

void ui_layout(ui_item *items, cog_rect area, bool *logged) {
    uint32_t length = items[0].length;
    // Rooms known before layout, parents first: a root's is its area.
    items[0].room[X] = area.w;
    items[0].room[Y] = area.h;
    for (uint32_t i = 0; i < length; i++) {
        for (uint32_t axis_index = X; axis_index <= Y; axis_index++) {
            axis values = axis_of(&items[i], axis_index, logged);
            float known = known_length(&values, items[i].room[axis_index]);
            float inside = known < 0 ? -1 : positive(known - values.padding_start - values.padding_end);
            EACH_CHILD(items, i, child) items[child].room[axis_index] = inside;
        }
    }
    // What each counts towards its parent, children first: its content is its children's largest, with its padding.
    for (uint32_t i = length; i-- > 0;) {
        for (uint32_t axis_index = X; axis_index <= Y; axis_index++) {
            axis values = axis_of(&items[i], axis_index, logged);
            float content = 0, content_least = 0;
            if (!(items[i].element->flags & COG_UI_IGNORE_CHILDREN)) {
                EACH_CHILD(items, i, child) {
                    content = fmaxf(content, items[child].size[axis_index]);
                    content_least = fmaxf(content_least, items[child].least[axis_index]);
                }
            }
            items[i].content[axis_index] = content + values.padding_start + values.padding_end;
            items[i].content_least[axis_index] = content_least + values.padding_start + values.padding_end;
            count(&items[i], &values, axis_index);
        }
    }
    // Final sizes and places, parents first.
    lay(&items[0], area, logged);
    for (uint32_t i = 0; i < length; i++) EACH_CHILD(items, i, child) lay(&items[child], items[i].box.content, logged);
}
