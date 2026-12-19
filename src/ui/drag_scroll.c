// What the pointer drags to scroll (api.md, ui; architecture.md, UI, Scroll areas): the content of an area with
// COG_UI_DRAG_SCROLL, which coasts on once released, and a scrollbar's thumb. As the Go engine's ui at 6986f91c
// (libs/ui/contentdrag.go, thumbroom.go and interface.go's dragContent, startCoast, grabThumb and moveThumb), with
// entities for its IDs and parts, and one pointer for its windows' own.
//
// A left press on what areas of COG_UI_DRAG_SCROLL hold begins a drag of content beside the press, unless what then
// holds the button is draggable, a text field or a scrollbar's part. Once the pointer is past the drag threshold along
// an axis an area can still move along, the innermost such area takes the drag, and what holds the left button is
// cancelled; from then on the content follows the pointer, through the camera its root is seen through, until the
// release, which sets off a coast at the pointer's speed, measured as Go's: each update's movement counting the less
// the longer ago.

#include "scene/scene.h"
#include "ui/ui.h"
#include "cog.h"

#include <math.h>

// Go's: the coast's time in seconds, how long ago the pointer's movement counts a third of what it does now, and how
// far a coast goes at least, in window pixels, since a press stops it.
static const float default_coast = 0.5f, speed_time = 0.05f, shortest_coast = 1;

uint32_t ui_track_of(const ui_object *u, uint32_t part, uint8_t *axis) {
    uint32_t track = u->items[part].flags & UI_TRACKS ? part : u->parents[part];
    // The flags prepare copied: the element itself is out of reach between updates.
    if (track == UINT32_MAX || !u->items[track].part || !(u->items[track].flags & UI_TRACKS)) return UINT32_MAX;
    *axis = u->items[track].flags & COG_UI_TRACK_X ? 0 : 1;
    return track;
}

// The movement in its root's units of the pointer moving from point by movement, both in window pixels, through sight;
// and in *per_pixel, where not NULL, the root's units a window pixel is along each of its axes there.
static cog_vec2 in_units(const ui_object *u, const ui_sight *sight, cog_vec2 point, cog_vec2 movement,
                         cog_vec2 *per_pixel) {
    cog_vec2 from = ui_position_in(u, sight, point);
    cog_vec2 to = ui_position_in(u, sight, (cog_vec2){point.x + movement.x, point.y + movement.y});
    if (per_pixel) {
        cog_vec2 x = ui_position_in(u, sight, (cog_vec2){point.x + 1, point.y});
        cog_vec2 y = ui_position_in(u, sight, (cog_vec2){point.x, point.y + 1});
        *per_pixel = (cog_vec2){hypotf(x.x - from.x, y.x - from.x), hypotf(x.y - from.y, y.y - from.y)};
    }
    return (cog_vec2){to.x - from.x, to.y - from.y};
}

// ---- dragged content

void ui_end_content_drag(ui_object *u) {
    ui_content_drag *drag = &u->drag;
    drag->area_count = 0;
    drag->dragged = (cog_entity){};
}

void ui_press_content(ui_object *u, uint32_t topmost, cog_vec2 point) {
    ui_content_drag *drag = &u->drag;
    for (uint32_t i = topmost; i != UINT32_MAX; i = u->parents[i]) {
        if (!(u->items[i].flags & COG_UI_DRAG_SCROLL) || !(u->items[i].flags & UI_SCROLLS)) continue;
        drag->areas = ui_grow(drag->areas, &drag->area_capacity, drag->area_count + 1, sizeof *drag->areas);
        drag->areas[drag->area_count++] = u->items[i].entity;
    }
    drag->pressed = drag->point = point;
    drag->movement = (cog_vec2){};
    drag->seconds = 0;
}

void ui_settle_content_drag(ui_object *u) {
    ui_content_drag *drag = &u->drag;
    if (!drag->dragged.index) return;
    drag->dragged_item = ui_find_item(u, drag->dragged, drag->dragged_item);
    if (drag->dragged_item != UINT32_MAX && u->items[drag->dragged_item].disabled) ui_end_content_drag(u);
}

// Whether the item at i, a scroll area at position along axis, can be moved on the way distance's sign says.
static bool can_move(const ui_object *u, uint32_t i, uint8_t axis, float position, float distance) {
    float range = axis ? u->items[i].range.y : u->items[i].range.x;
    return (distance < 0 && position > 0) || (distance > 0 && position < range);
}

// The item of the area whose content the press begins to drag with the pointer at point, in window pixels, UINT32_MAX
// where it drags none yet: of the areas around the press, the innermost not disabled that the pointer is past the drag
// threshold along an axis of, and that can move that way, the axis it has moved further along tried first.
static uint32_t find_dragged(ui_object *u, cog_vec2 point) {
    ui_content_drag *drag = &u->drag;
    cog_vec2 movement = {point.x - drag->pressed.x, point.y - drag->pressed.y};
    for (int lesser = 0; lesser < 2; lesser++) {
        for (uint32_t a = 0; a < drag->area_count; a++) {
            uint32_t i = ui_find_item(u, drag->areas[a], UINT32_MAX);
            ui_sight sight;
            if (i == UINT32_MAX || u->items[i].disabled || ui_root_rank(u, u->items[i].root, &sight) == UINT32_MAX)
                continue;
            // Along the area's own axes, in window pixels.
            cog_vec2 per_pixel, moved = in_units(u, &sight, drag->pressed, movement, &per_pixel);
            cog_vec2 pixels = {per_pixel.x > 0 ? moved.x / per_pixel.x : 0,
                               per_pixel.y > 0 ? moved.y / per_pixel.y : 0};
            uint8_t axis = (fabsf(pixels.y) > fabsf(pixels.x)) != (lesser != 0);
            float distance = *ui_along(&pixels, axis);
            if (fabsf(distance) > ui_drag_threshold(u) &&
                can_move(u, i, axis, ui_scroll_position(u, i, axis), -distance))
                return i;
        }
    }
    return UINT32_MAX;
}

// Has the pointer's speed follow it to point, in window pixels, passed seconds after it was last followed.
static void follow_speed(ui_content_drag *drag, cog_vec2 point, float passed) {
    cog_vec2 movement = {point.x - drag->point.x, point.y - drag->point.y};
    drag->point = point;
    // How long it lay still tells nothing of how fast it then moves.
    if (!movement.x && !movement.y && !drag->movement.x && !drag->movement.y) return;
    float kept = expf(-passed / speed_time);
    drag->movement = (cog_vec2){drag->movement.x * kept + movement.x, drag->movement.y * kept + movement.y};
    drag->seconds = drag->seconds * kept + passed;
}

void ui_follow_content(ui_object *u, float passed) {
    ui_content_drag *drag = &u->drag;
    if (!drag->area_count) return;
    cog_vec2 point = u->pointer.position, earlier = drag->point;
    follow_speed(drag, point, passed);
    if (drag->dragged.index) {
        drag->dragged_item = ui_find_item(u, drag->dragged, drag->dragged_item);
    } else {
        // Nothing moves before the pointer does.
        if (point.x == drag->pressed.x && point.y == drag->pressed.y) return;
        uint32_t found = find_dragged(u, point);
        if (found == UINT32_MAX) return;
        drag->dragged = u->items[found].entity;
        drag->dragged_item = found;
        // The first movement is all since the press, and what held the left button lets go of it.
        earlier = drag->pressed;
        ui_cancel_button(u, COG_MOUSE_LEFT);
    }
    uint32_t i = drag->dragged_item;
    ui_sight sight;
    if (i == UINT32_MAX || ui_root_rank(u, u->items[i].root, &sight) == UINT32_MAX) return;
    // What was pressed stays under the pointer: the content moves against the pointer's way.
    cog_vec2 moved = in_units(u, &sight, earlier, (cog_vec2){point.x - earlier.x, point.y - earlier.y}, nullptr);
    for (uint8_t axis = 0; axis < 2; axis++) {
        float by = *ui_along(&moved, axis);
        if (by) ui_scroll_jump(u, i, axis, ui_scroll_position(u, i, axis) - by);
    }
}

void ui_release_content(ui_object *u, float passed) {
    ui_content_drag *drag = &u->drag;
    if (!drag->area_count) return;
    ui_follow_content(u, passed);
    uint32_t i = drag->dragged.index ? drag->dragged_item : UINT32_MAX;
    ui_sight sight;
    float time = u->settings.instant ? 0 : u->settings.scroll_coast ? u->settings.scroll_coast : default_coast;
    if (i != UINT32_MAX && drag->seconds > 0 && ui_root_rank(u, u->items[i].root, &sight) != UINT32_MAX) {
        // It goes on as fast as the pointer moved, slowing evenly, so half as far as that speed takes it in the time.
        cog_vec2 speed = {drag->movement.x / drag->seconds, drag->movement.y / drag->seconds}, per_pixel;
        cog_vec2 units = in_units(u, &sight, drag->point, speed, &per_pixel);
        for (uint8_t axis = 0; axis < 2; axis++) {
            float distance = -*ui_along(&units, axis) * time / 2;
            bool seen = fabsf(distance) >= shortest_coast * *ui_along(&per_pixel, axis);
            if (seen && can_move(u, i, axis, ui_scroll_position(u, i, axis), distance))
                ui_scroll_coast(u, i, axis, distance, time);
        }
    }
    ui_end_content_drag(u);
}

// ---- thumbs

// The room the thumb of the bar whose track is at track moves in along axis, in its root's units: where the track's
// content box starts and how long it is, how long its first thumb is, 0 for none, and how far its area can go.
typedef struct ui_thumb_room {
    float start, length, thumb, furthest;
} ui_thumb_room;

static ui_thumb_room room_of(const ui_object *u, uint32_t track, uint8_t axis) {
    const ui_item *item = &u->items[track];
    cog_rect content = item->box.content;
    ui_thumb_room room = {axis ? content.y : content.x, axis ? content.h : content.w, 0,
                          axis ? u->items[u->parents[track]].range.y : u->items[u->parents[track]].range.x};
    for (uint32_t child = track + 1, n = 0; n < item->children; n++, child += u->items[child].length) {
        if (!u->items[child].part) continue;
        room.thumb = axis ? u->items[child].box.rect.h : u->items[child].box.rect.w;
        break;
    }
    return room;
}

// Scrolls the area of the bar whose track is at track along axis to where the pointer, holding the thumb grab into
// it at along, has the thumb, where the thumb has anywhere to go.
static void scroll_thumb_to(ui_object *u, uint32_t track, uint8_t axis, float grab, float along) {
    ui_thumb_room room = room_of(u, track, axis);
    float free = room.length - room.thumb;
    if (free <= 0) return;
    ui_scroll_jump(u, u->parents[track], axis, cog_clamp((along - grab - room.start) / free, 0, 1) * room.furthest);
}

void ui_grab_thumb(ui_object *u, ui_hold *hold) {
    uint8_t axis;
    uint32_t track = ui_track_of(u, hold->item, &axis);
    if (track == UINT32_MAX) return;
    cog_vec2 position = ui_position_in(u, &hold->sight, u->pointer.position);
    ui_thumb_room room = room_of(u, track, axis);
    hold->thumb = true;
    hold->along = *ui_along(&position, axis);
    if (track == hold->item) {
        // On the track, the thumb's middle comes to the pointer.
        hold->grab = room.thumb / 2;
        scroll_thumb_to(u, track, axis, hold->grab, hold->along);
        return;
    }
    // It stays where a glide has got to, which is not where it was drawn.
    uint32_t area = u->parents[track];
    float at = ui_scroll_position(u, area, axis);
    ui_scroll_jump(u, area, axis, at);
    float offset = room.furthest > 0 ? (room.length - room.thumb) * at / room.furthest : 0;
    hold->grab = hold->along - room.start - offset;
}

void ui_move_thumb(ui_object *u, ui_hold *hold) {
    uint8_t axis;
    uint32_t track = ui_track_of(u, hold->item, &axis);
    if (track == UINT32_MAX) return;
    cog_vec2 position = ui_position_in(u, &hold->sight, u->pointer.position);
    // Held still, it moves nothing, though what is under it grew or moved.
    if (*ui_along(&position, axis) == hold->along) return;
    hold->along = *ui_along(&position, axis);
    scroll_thumb_to(u, track, axis, hold->grab, hold->along);
}
