// Scroll areas (api.md, ui; architecture.md, UI, Scroll areas): where each area is, which is its cog_ui_scroll's, the
// moves ui holds of it until a cog_ui_update writes them, glides, coasts and jumps, the wheel that sets them off, and
// bringing an element into view. A coast is a glide past an end, which ends there. As the Go engine's ui at 6986f91c
// (libs/ui/interface.go, scrollstate.go and scrollglide.go), with the entity for an area's ID and its cog_ui_scroll for
// the positions Go kept.
//
// A glide steps at each cog_ui_input by the time passed since the last, so it has no part in the update that sets it
// off: what is left of its way goes by the square of what is left of its time. ui writes where it has an area at each
// cog_ui_update, which holds it within the area's range, and keeps what it wrote, so a position the game writes in
// between is told by its differing, and ends ui's move along that axis.

#include "scene/scene.h"
#include "ui/ui.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <string.h>

// Go's defaults: a notch's step in units, and a glide's time in seconds.
static const float default_step = 60, default_glide = 0.1f;

static const uint32_t scrolls_along[2] = {COG_UI_SCROLL_X, COG_UI_SCROLL_Y};

// The index of the move ui holds of entity along axis, u->glide_count for none.
static uint32_t find_glide(const ui_object *u, cog_entity entity, uint8_t axis) {
    uint32_t i = 0;
    while (i < u->glide_count && !(u->glides[i].axis == axis && scene_same_entity(u->glides[i].entity, entity)))
        i++;
    return i;
}

static void drop_glide(ui_object *u, uint32_t i) {
    u->glides[i] = u->glides[--u->glide_count];
}

// Whether the item at i, a scroll area, the last layout has disabled.
static bool disabled(const ui_object *u, uint32_t i) {
    return i != UINT32_MAX && u->items[i].disabled;
}

// Whether the pointer drags the scroll area entity along axis: its content, or a thumb of its bar along axis.
static bool dragged(const ui_object *u, cog_entity entity, uint8_t axis) {
    if (u->drag.dragged.index && scene_same_entity(u->drag.dragged, entity)) return true;
    for (uint32_t i = 0; i < u->pointer.hold_count; i++) {
        const ui_hold *hold = &u->pointer.holds[i];
        uint8_t bar_axis;
        uint32_t part = hold->thumb ? ui_find_item(u, hold->entity, hold->item) : UINT32_MAX;
        uint32_t track = part == UINT32_MAX ? UINT32_MAX : ui_track_of(u, part, &bar_axis);
        if (track != UINT32_MAX && bar_axis == axis && scene_same_entity(u->items[u->parents[track]].entity, entity))
            return true;
    }
    return false;
}

void ui_step_glides(ui_object *u, double now) {
    float passed = u->timed ? (float)(now - u->time) : 0;
    u->time = now;
    u->timed = true;
    for (uint32_t i = u->glide_count; i-- > 0;) {
        ui_glide *glide = &u->glides[i];
        const cog_ui_scroll *at = ecs_api->entity_read(u->world, glide->entity, cog_ui_scroll_component());
        cog_vec2 position = at ? at->position : (cog_vec2){};
        if (!at || *ui_along(&position, glide->axis) != glide->written) {
            drop_glide(u, i);
            continue;
        }
        glide->item = ui_find_item(u, glide->entity, glide->item);
        if ((glide->players && disabled(u, glide->item)) || dragged(u, glide->entity, glide->axis)) {
            // It stops where it has got to.
            glide->destination = glide->position;
            glide->time_left = 0;
        }
        if (glide->time_left <= 0) continue;
        float left = fmaxf(glide->time_left - passed, 0), share = left / glide->time_left;
        glide->position = glide->destination + (glide->position - glide->destination) * share * share;
        glide->time_left = left;
    }
}

// ui's move of the item at i, a scroll area, along axis: one already held, or one from where it is.
static ui_glide *glide_of(ui_object *u, uint32_t i, uint8_t axis) {
    ui_item *item = &u->items[i];
    uint32_t index = find_glide(u, item->entity, axis);
    if (index < u->glide_count) return &u->glides[index];
    u->glides = ui_grow(u->glides, &u->glide_capacity, u->glide_count + 1, sizeof *u->glides);
    const cog_ui_scroll *at = ui_read(u, item->entity, cog_ui_scroll_component());
    cog_vec2 written = at ? at->position : item->scroll;
    float position = *ui_along(&item->scroll, axis);
    u->glides[u->glide_count] = (ui_glide){.entity = item->entity,
                                           .item = i,
                                           .axis = axis,
                                           .position = position,
                                           .destination = position,
                                           .written = *ui_along(&written, axis)};
    return &u->glides[u->glide_count++];
}

// Where the item at i, a scroll area, is along axis as ui has it, within its range.
static float position_of(const ui_object *u, uint32_t i, uint8_t axis) {
    ui_item item = u->items[i];
    uint32_t index = find_glide(u, item.entity, axis);
    float position = index < u->glide_count ? u->glides[index].position : *ui_along(&item.scroll, axis);
    return cog_clamp(position, 0, *ui_along(&item.range, axis));
}

// Where the item at i, a scroll area, is headed along axis: where its glide or coast ends, else where it is, within its
// range; where coasts says not, where a coast, which a scroll from there ends, has got to.
static float headed_for(const ui_object *u, uint32_t i, uint8_t axis, bool coasts) {
    ui_item item = u->items[i];
    uint32_t index = find_glide(u, item.entity, axis);
    if (index < u->glide_count && u->glides[index].time_left > 0 && (coasts || !u->glides[index].coast))
        return cog_clamp(u->glides[index].destination, 0, *ui_along(&item.range, axis));
    return position_of(u, i, axis);
}

// Where a scroll of the item at i, a scroll area, along axis goes on from: where its glide is headed, else where it is,
// a coast having got there, within its range.
static float start_of(const ui_object *u, uint32_t i, uint8_t axis) {
    return headed_for(u, i, axis, false);
}

// Has the item at i, a scroll area, be at destination along axis at once, ending its glide or coast: whether it moved
// there.
static bool jump(ui_object *u, uint32_t i, uint8_t axis, float destination) {
    ui_glide *glide = glide_of(u, i, axis);
    bool moved = glide->position != destination;
    glide->position = glide->destination = destination;
    glide->time_left = 0;
    glide->coast = false;
    return moved;
}

// Has the item at i, a scroll area, glide to destination along axis, set off by the player where players says, or be
// there at once where nothing glides: whether it moved at once.
static bool glide_to(ui_object *u, uint32_t i, uint8_t axis, float destination, bool players) {
    float time = u->settings.scroll_glide ? u->settings.scroll_glide : default_glide;
    if (u->settings.instant) return jump(u, i, axis, destination);
    ui_glide *glide = glide_of(u, i, axis);
    glide->destination = destination;
    glide->time_left = time;
    glide->players = players;
    glide->coast = false;
    return false;
}

// Whether the item at i, a scroll area, has somewhere to go along axis, from where it is headed, the way delta's sign
// says.
static bool can_scroll(const ui_object *u, uint32_t i, uint8_t axis, float delta) {
    if (!(u->items[i].flags & scrolls_along[axis])) return false;
    float start = start_of(u, i, axis), range = *ui_along(&u->items[i].range, axis);
    return (delta < 0 && start > 0) || (delta > 0 && start < range);
}

// The scroll area a scroll of delta along wanted, from the item at topmost upwards, moves, and in *axis the axis it
// moves along: the first not disabled that can go that way; or for a notch, by notches, along Y that none can, the
// first that can along X, where none before it, or between, scrolls along Y at all. UINT32_MAX for none.
static uint32_t find_scrolled(const ui_object *u, uint32_t topmost, uint8_t wanted, float delta, bool notches,
                              uint8_t *axis) {
    uint32_t sideways = UINT32_MAX;
    for (uint32_t i = topmost; i != UINT32_MAX; i = u->parents[i]) {
        const ui_item *item = &u->items[i];
        if (!(item->flags & UI_SCROLLS) || item->disabled) continue;
        if (can_scroll(u, i, wanted, delta)) {
            *axis = wanted;
            return i;
        }
        if (!notches) continue;
        if (item->range.y > 0) {
            // It keeps a notch from turning sideways.
            sideways = UINT32_MAX;
            notches = false;
        } else if (sideways == UINT32_MAX && can_scroll(u, i, 0, delta)) {
            sideways = i;
        }
    }
    *axis = 0;
    return sideways;
}

void ui_wheel(ui_object *u, const cog_input_event *event) {
    float step = ui_scroll_step(u);
    // +Y is away from the user, which scrolls back towards the content's start. Shift turns it sideways.
    cog_vec2 distance = {event->notches.x * step, -event->notches.y * step};
    if (event->modifiers & COG_MODIFIER_SHIFT) distance = (cog_vec2){distance.x + distance.y, 0};
    uint32_t topmost = ui_wheel_hit(u, event->position);
    if (topmost == UINT32_MAX) return;
    for (uint8_t wanted = 0; wanted < 2; wanted++) {
        float delta = *ui_along(&distance, wanted);
        uint8_t axis;
        uint32_t area = delta ? find_scrolled(u, topmost, wanted, delta, !event->precise, &axis) : UINT32_MAX;
        // Points are there at once, ending a glide where it is; a notch glides on from where it is headed.
        if (area != UINT32_MAX) ui_scroll_by(u, area, axis, delta, !event->precise);
    }
}

void ui_read_scroll(ui_object *u, ui_item *item) {
    item->scroll = (cog_vec2){};
    if (!(ui_layout_flags(item) & UI_SCROLLS)) return;
    const cog_ui_scroll *at = ui_read(u, item->entity, cog_ui_scroll_component());
    cog_vec2 position = at ? at->position : (cog_vec2){};
    for (uint8_t axis = 0; axis < 2; axis++) {
        uint32_t index = find_glide(u, item->entity, axis);
        if (index == u->glide_count) continue;
        if (*ui_along(&position, axis) != u->glides[index].written) drop_glide(u, index);
        else *ui_along(&position, axis) = u->glides[index].position;
    }
    if (!isfinite(position.x) || !isfinite(position.y)) {
        if (!u->logged) {
            core_api->log(COG_LOG_ERROR, "cog_ui_update: entity %u: a scroll position that is not finite counts as 0",
                    item->entity.index);
            u->logged = true;
        }
        if (!isfinite(position.x)) position.x = 0;
        if (!isfinite(position.y)) position.y = 0;
    }
    item->scroll = position;
}

// Moves each scroll area around the item at target, from the innermost outwards, just far enough for it to show: an
// area shows as much of it as the one inside it does, and takes it to move as its content does, as Go's scrollIntoView.
// What floats on an area, which it does not move, moves none of it, nor does what is in its scrollbar. Shown above edge,
// +Y down, it shows with what of an area's visible box lies below edge, as Go's scrollIntoView. Whether any moved at
// once, and where it will then show, cut to the areas, into *shown.
static bool bring_into_view(ui_object *u, uint32_t target, float edge, cog_rect *shown) {
    bool moved = false;
    cog_rect rect = u->items[target].box.rect;
    for (uint32_t below = target, i = u->parents[target]; i != UINT32_MAX; below = i, i = u->parents[i]) {
        const ui_item *area = &u->items[i];
        if (!(area->flags & UI_SCROLLS) ||
            ui_floats(&u->items[below]))
            continue;
        cog_rect visible = area->box.content;
        for (uint8_t axis = 0; axis < 2; axis++) {
            if (!(area->flags & scrolls_along[axis])) continue;
            float *start = ui_along((cog_vec2 *)&rect, axis), length = axis ? rect.h : rect.w;
            if (axis) length += fmaxf(visible.y + visible.h - fmaxf(edge, visible.y), 0);
            float shown = axis ? visible.h : visible.w, scrolled = *ui_along(&u->items[i].scrolled, axis);
            // Where it lies in the content, from the content's start.
            float in_content = *start - *ui_along((cog_vec2 *)&visible, axis) + scrolled;
            // Where a coast would stop it counts as where a glide is headed.
            float earlier = headed_for(u, i, axis, true), destination = earlier;
            if (length > shown || in_content < earlier) destination = in_content;
            else if (in_content + length > earlier + shown) destination = in_content + length - shown;
            destination = cog_clamp(destination, 0, *ui_along(&u->items[i].range, axis));
            if (destination != earlier && glide_to(u, i, axis, destination, false)) {
                *ui_along(&u->items[i].scroll, axis) = destination;
                moved = true;
            }
            *start -= destination - scrolled;
        }
        rect = ui_intersection(rect, visible);
    }
    *shown = rect;
    return moved;
}

void ui_bring_into_view(ui_object *u, uint32_t target, float edge, cog_rect *shown) {
    if (bring_into_view(u, target, edge, shown)) ui_place_root(u, u->items[target].root);
}

void ui_settle_into_view(ui_object *u) {
    bool moved = false;
    for (uint32_t i = 0; i < u->into_view_count; i++) {
        uint32_t target = ui_find_item(u, u->into_view[i], UINT32_MAX);
        cog_rect shown;
        if (target != UINT32_MAX) moved |= bring_into_view(u, target, INFINITY, &shown);
    }
    u->into_view_count = 0;
    if (!moved) return;
    for (uint32_t r = 0; r < u->root_count; r++) ui_place_root(u, r);
}

bool ui_write_scroll(ui_object *u, uint32_t i) {
    const ui_item *item = &u->items[i];
    for (uint8_t axis = 0; axis < 2; axis++) {
        uint32_t index = find_glide(u, item->entity, axis);
        if (index == u->glide_count) continue;
        ui_glide *glide = &u->glides[index];
        glide->item = i;
        float position = axis ? item->scroll.y : item->scroll.x;
        // A coast held within the range has reached an end, where it stops.
        bool ended = glide->coast && glide->position != position;
        glide->position = glide->written = position;
        if (glide->time_left <= 0 || ended) drop_glide(u, index);
    }
    const cog_ui_scroll scroll = {item->scroll, item->range};
    const cog_ui_scroll *at = ui_read(u, item->entity, cog_ui_scroll_component());
    if (at && !memcmp(at, &scroll, sizeof scroll)) return false;
    ecs_api->command_buffer_set_or_add(u->buffer, &item->entity, 1, cog_ui_scroll_component(), &scroll);
    return true;
}

float ui_scroll_position(const ui_object *u, uint32_t i, uint8_t axis) {
    return position_of(u, i, axis);
}

void ui_scroll_jump(ui_object *u, uint32_t i, uint8_t axis, float position) {
    jump(u, i, axis, cog_clamp(position, 0, *ui_along(&u->items[i].range, axis)));
}

void ui_scroll_coast(ui_object *u, uint32_t i, uint8_t axis, float distance, float time) {
    ui_glide *glide = glide_of(u, i, axis);
    glide->destination = position_of(u, i, axis) + distance;
    glide->time_left = time;
    glide->players = glide->coast = true;
}

bool ui_stop_coasts(ui_object *u, uint32_t topmost) {
    bool stopped = false;
    for (uint32_t i = topmost; i != UINT32_MAX; i = u->parents[i]) {
        if (!(u->items[i].flags & UI_SCROLLS)) continue;
        for (uint8_t axis = 0; axis < 2; axis++) {
            uint32_t index = find_glide(u, u->items[i].entity, axis);
            if (index == u->glide_count || !u->glides[index].coast) continue;
            // It stops where it has got to.
            jump(u, i, axis, u->glides[index].position);
            stopped = true;
        }
    }
    return stopped;
}

void cog_ui_scroll_into_view(cog_ui id, cog_entity entity) {
    ui_object *u = ui_usable(id, __func__);
    if (!u) return;
    u->into_view = ui_grow(u->into_view, &u->into_view_capacity, u->into_view_count + 1, sizeof *u->into_view);
    u->into_view[u->into_view_count++] = entity;
}

float ui_scroll_step(const ui_object *u) {
    return u->settings.scroll_step ? u->settings.scroll_step : default_step;
}

bool ui_scroll_by(ui_object *u, uint32_t i, uint8_t axis, float distance, bool glides) {
    if (!can_scroll(u, i, axis, distance)) return false;
    float range = *ui_along(&u->items[i].range, axis);
    if (glides) glide_to(u, i, axis, cog_clamp(start_of(u, i, axis) + distance, 0, range), true);
    else jump(u, i, axis, cog_clamp(position_of(u, i, axis) + distance, 0, range));
    return true;
}
