// The pointer (api.md, ui; architecture.md, UI, Pointer and touch): hit tests against the last layout, through the
// cameras drawing into the window, topmost first, a free root by the camera's ray onto its plane, the interactions
// ui_api->input finds in platform's ordered events, drags among them, the states hovered and pressed and the cursor's
// shape ui_api->update gives, the settings, and ui_api->test_click.
//
// ui follows the mouse alone, which the first finger drives. Each press and release is tested where it happened, as
// Go's ApplyInput at 6986f91c tests them, and what is hovered, whether a hold has become a long press or a drag, and
// the dwell once the update's events are taken. Times are the loop's, platform_api->loop_time, which stands still while
// the loop is paused and the app suspended, read once at each ui_api->input, so every event of an update happens at one
// time.

#include "ecs/api.h"
#include "platform/api.h"
#include "scene/api.h"
#include "ui/builtin/ui.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>

// Go's defaults: the drag threshold in points, and the double-click time in seconds.
static const float default_threshold = 4, default_double_click_time = 0.5f;

static cog_kept_metric update_time = {"cog.ui.update", COG_METRIC_SECONDS, false}; // ui.c's too

// Whether point lies in rect, whose far edges lie outside it, so that an edge two rectangles share is one's.
static bool holds_point(cog_rect rect, cog_vec2 point) {
    return point.x >= rect.x && point.x < rect.x + rect.w && point.y >= rect.y && point.y < rect.y + rect.h;
}

// point, in window pixels, in the units of a root in view, +Y down from its viewport's top left, as its boxes are.
static cog_vec2 to_root(ui_view view, cog_vec2 point) {
    float unit = view.pixels ? 1 / view.pixels : 1;
    return (cog_vec2){(point.x - view.viewport.x) * unit, (point.y - view.viewport.y) * unit};
}

// The part of item's box that shows: its box cut by its clip, of no area where it is wholly clipped away.
static cog_rect shown_of(const ui_item *item) {
    return item->clipped ? ui_intersection(item->box.rect, item->clip) : item->box.rect;
}

// One root a camera under the pointer shows: the root's index, the camera's rank among the window's, 0 the topmost, how
// the pointer reaches the root, where it is in the root's units, and how far along the camera's ray.
typedef struct ui_seen {
    uint32_t root, rank;
    ui_sight sight;
    cog_vec2 at;
    float depth;
} ui_seen;

// Where point, in window pixels, lies in sight's root's units, +Y down from its top left, into *at, and how far along the
// camera's ray into *depth, where not NULL: false where the ray meets a free root's plane behind its start, *at given
// all the same, or never meets it, or the camera is gone, *at left as it is.
static bool locate(const ui_object *u, const ui_sight *sight, cog_vec2 point, cog_vec2 *at, float *depth) {
    if (!sight->plane) {
        *at = to_root(sight->view, point);
        if (depth) *depth = sight->view.depth;
        return true;
    }
    cog_ray ray;
    if (!ecs_api->entity_read(u->world, sight->camera, ui_scene.camera)) return false;
    scene_api->camera_get_ray(u->scene, sight->camera, point, &ray);
    // An affine map keeps how far along the ray a point is, so the distance found in the root's space is the world's.
    cog_vec3 origin = cog_mat4_transform_point(sight->to_root, ray.origin);
    cog_vec3 direction = cog_mat4_transform_direction(sight->to_root, ray.direction);
    if (direction.z == 0) return false;
    float distance = -origin.z / direction.z;
    *at = (cog_vec2){sight->anchor.x + origin.x + distance * direction.x,
                     sight->anchor.y - (origin.y + distance * direction.y)};
    if (depth) *depth = distance;
    return distance >= 0;
}

// point, in window pixels, in sight's root's units, +Y down from its top left; 0 where the ray never meets its plane.
static cog_vec2 position_in(const ui_object *u, const ui_sight *sight, cog_vec2 point) {
    cog_vec2 at = {};
    locate(u, sight, point, &at, nullptr);
    return at;
}

// How the pointer reaches the index'th root through camera: false where that camera draws into no window, is not the
// root's own, or does not show it on its layers.
static bool sight_of(const ui_object *u, uint32_t root, cog_entity camera, ui_sight *sight) {
    const ui_root *r = &u->roots[root];
    if (r->camera.index && !cog_entity_equal(r->camera, camera)) return false;
    const ui_camera *seen = nullptr;
    for (uint32_t i = 0; i < u->window_camera_count && !seen; i++)
        if (cog_entity_equal(u->window_cameras[i].entity, camera)) seen = &u->window_cameras[i];
    if (!seen || !(seen->layers & r->layers)) return false;
    *sight = (ui_sight){.camera = camera, .view = r->view};
    if (r->camera.index) return true;
    sight->plane = true;
    sight->to_root = cog_mat4_invert(scene_api->entity_world_transform(u->world, u->items[r->start].entity));
    sight->anchor = u->items[r->start].anchor;
    return true;
}

// An item as one camera sees it: the index of its root's entry among those seen, and its own in the flat array.
typedef struct ui_sighted {
    uint32_t seen, item;
} ui_sighted;

// Whether a draws above b, by scene's own order: their cameras', then their cog_draw_order, then how far along the
// camera's ray, then the tree, which the flat array is in.
static bool draws_above(const ui_object *u, ui_sighted a, ui_sighted b) {
    const ui_seen *first = &u->seen[a.seen], *second = &u->seen[b.seen];
    if (first->rank != second->rank) return first->rank < second->rank;
    const ui_item *upper = &u->items[a.item], *lower = &u->items[b.item];
    if (upper->draw_order != lower->draw_order) return upper->draw_order > lower->draw_order;
    if (first->depth != second->depth) return first->depth < second->depth;
    return a.item > b.item;
}

// Gathers into u's scratch each root a camera under point shows, with where point lies in it, the topmost camera's
// first: their count.
static uint32_t gather_seen(ui_object *u, cog_vec2 point) {
    uint32_t count = 0;
    for (uint32_t rank = 0; rank < u->window_camera_count; rank++) {
        const ui_camera *camera = &u->window_cameras[rank];
        if (!holds_point(camera->viewport, point)) continue;
        for (uint32_t root = 0; root < u->root_count; root++) {
            ui_seen seen = {.root = root, .rank = rank};
            if (!sight_of(u, root, camera->entity, &seen.sight) ||
                !locate(u, &seen.sight, point, &seen.at, &seen.depth))
                continue;
            u->seen = ui_grow(u->seen, &u->seen_capacity, count + 1, sizeof *u->seen);
            u->seen[count++] = seen;
        }
    }
    return count;
}

// The topmost item of the roots gather_seen found, seen_count of them, that shows something or has any of flags,
// below below where it is one: {UINT32_MAX, UINT32_MAX} for none.
static ui_sighted topmost_seen(const ui_object *u, uint32_t seen_count, uint32_t flags, ui_sighted below) {
    ui_sighted topmost = {UINT32_MAX, UINT32_MAX};
    for (uint32_t s = 0; s < seen_count; s++) {
        const ui_seen *seen = &u->seen[s];
        uint32_t start = u->roots[seen->root].start;
        for (uint32_t i = start; i < start + u->items[start].length; i++) {
            const ui_item *item = &u->items[i];
            if (!item->shows && !(item->flags & flags)) continue;
            if (!holds_point(shown_of(item), seen->at)) continue;
            ui_sighted candidate = {s, i};
            if (below.item != UINT32_MAX && !draws_above(u, below, candidate)) continue;
            if (topmost.item == UINT32_MAX || draws_above(u, candidate, topmost)) topmost = candidate;
        }
    }
    return topmost;
}

// The nearest item at or around the one at i with any of flags or COG_UI_PASS_POINTER, UINT32_MAX for none.
static uint32_t around(const ui_object *u, uint32_t i, uint32_t flags) {
    while (i != UINT32_MAX && !(u->items[i].flags & (flags | COG_UI_PASS_POINTER))) i = u->parents[i];
    return i;
}

uint32_t ui_hit(ui_object *u, cog_vec2 point, bool *blocked, uint32_t *topmost_item, ui_sight *sight) {
    if (blocked) *blocked = false;
    if (topmost_item) *topmost_item = UINT32_MAX;
    uint32_t seen_count = gather_seen(u, point);
    // The topmost that takes the pointer, below the last that let it through.
    for (ui_sighted below = {UINT32_MAX, UINT32_MAX};;) {
        ui_sighted topmost = topmost_seen(u, seen_count, COG_UI_TARGET, below);
        if (topmost.item == UINT32_MAX) return UINT32_MAX;
        // Its target is the nearest target at or around it, unless one that lets the pointer through comes first.
        uint32_t at = around(u, topmost.item, COG_UI_TARGET);
        if (at != UINT32_MAX && u->items[at].flags & COG_UI_PASS_POINTER) {
            below = topmost;
            continue;
        }
        if (blocked) *blocked = true;
        if (topmost_item) *topmost_item = topmost.item;
        if (sight) *sight = u->seen[topmost.seen].sight;
        return at;
    }
}

uint32_t ui_wheel_hit(ui_object *u, cog_vec2 point) {
    uint32_t seen_count = gather_seen(u, point);
    for (ui_sighted below = {UINT32_MAX, UINT32_MAX};;) {
        ui_sighted topmost = topmost_seen(u, seen_count, COG_UI_TARGET | UI_SCROLLS, below);
        uint32_t at = topmost.item == UINT32_MAX ? UINT32_MAX : around(u, topmost.item, COG_UI_TARGET | UI_SCROLLS);
        if (at == UINT32_MAX || !(u->items[at].flags & COG_UI_PASS_POINTER)) return topmost.item;
        below = topmost;
    }
}

// entity's item in the last layout, at hint where it still is there, UINT32_MAX where it is gone.
static uint32_t find_item(const ui_object *u, cog_entity entity, uint32_t hint) {
    if (hint < u->count && cog_entity_equal(u->items[hint].entity, entity)) return hint;
    for (uint32_t i = 0; i < u->count; i++)
        if (cog_entity_equal(u->items[i].entity, entity)) return i;
    return UINT32_MAX;
}

// The drag threshold in window pixels.
static float threshold_of(const ui_object *u) {
    return (u->settings.drag_threshold ? u->settings.drag_threshold : default_threshold) * platform_api->get_window_scale();
}

// Whether seconds have passed from then to now, compared as the setting is, so a time a whole number of steps long is
// reached in the step it ends.
static bool has_passed(double then, double now, float seconds) {
    return (float)(now - then) >= seconds;
}

// Appends an interaction, giving it, valid until the next is told, for a drag's movement and drop target.
static cog_ui_interaction *tell(ui_object *u, cog_entity entity, cog_ui_interaction_kind kind, uint8_t button,
                                cog_vec2 position) {
    u->interactions =
        ui_grow(u->interactions, &u->interaction_capacity, u->interaction_count + 1, sizeof *u->interactions);
    cog_ui_interaction *told = &u->interactions[u->interaction_count++];
    *told = (cog_ui_interaction){.entity = entity, .kind = (uint8_t)kind, .button = button, .position = position};
    return told;
}

// Takes the index'th hold out of the pointer's, giving it, the others kept in their order.
static ui_hold remove_hold(ui_pointer *pointer, uint32_t index) {
    ui_hold hold = pointer->holds[index];
    for (uint32_t i = index + 1; i < pointer->hold_count; i++) pointer->holds[i - 1] = pointer->holds[i];
    pointer->hold_count--;
    return hold;
}

// Ends the index'th hold, lost without a release, telling its cancel.
static void cancel(ui_object *u, uint32_t index) {
    ui_hold hold = remove_hold(&u->pointer, index);
    tell(u, hold.entity, COG_UI_CANCEL, hold.button, position_in(u, &hold.sight, u->pointer.position));
}

// The hold of button, the pointer's index of it, the hold count where none holds it.
static uint32_t hold_of(const ui_pointer *pointer, uint8_t button) {
    uint32_t index = 0;
    while (index < pointer->hold_count && pointer->holds[index].button != button) index++;
    return index;
}

// Finds hold's target in the last layout, keeping where it is: false where it is gone, out of the pointer's reach
// through the camera it was pressed through, or disabled.
static bool follow(ui_object *u, ui_hold *hold) {
    uint32_t item = find_item(u, hold->entity, hold->item);
    if (item == UINT32_MAX) return false;
    hold->item = item;
    return sight_of(u, u->items[item].root, hold->sight.camera, &hold->sight) && !u->items[item].disabled;
}

// The shape the item at index gives the cursor, its own or that of the nearest around it with one, a text field's the
// text shape without its own, into *cursor: false where none has one.
static bool cursor_of(const ui_object *u, uint32_t index, uint8_t *cursor) {
    for (; index != UINT32_MAX; index = u->parents[index]) {
        const ui_item *item = &u->items[index];
        if (!(item->flags & COG_UI_OWN_CURSOR) && !item->field) continue;
        *cursor = item->flags & COG_UI_OWN_CURSOR ? item->cursor : (uint8_t)COG_CURSOR_TEXT;
        return true;
    }
    return false;
}

// Tells of hold's drag where the pointer is now, by kind, COG_UI_DRAG or COG_UI_DRAG_END: its start first, where it has
// not started, then what moved since it was last told of, or since its press, and what it is over.
static void drag(ui_object *u, ui_hold *hold, cog_ui_interaction_kind kind) {
    cog_vec2 point = u->pointer.position;
    cog_vec2 position = position_in(u, &hold->sight, point);
    // The pointer as it was, through the camera as it is now, so a camera that moves moves no pointer.
    cog_vec2 before = position_in(u, &hold->sight, hold->reported);
    uint32_t target = ui_hit(u, point, nullptr, nullptr, nullptr);
    cog_entity over = target == UINT32_MAX ? (cog_entity){} : u->items[target].entity;
    if (!hold->dragging) {
        hold->dragging = true;
        tell(u, hold->entity, COG_UI_DRAG_START, hold->button, position)->over = over;
    }
    cog_ui_interaction *told = tell(u, hold->entity, kind, hold->button, position);
    told->moved = (cog_vec2){position.x - before.x, position.y - before.y};
    told->over = over;
    hold->reported = point;
}

// Has hold follow the pointer, now: a thumb it holds moves, and one never past the drag threshold, held for the
// long-press time, is a long press.
static void follow_pointer(ui_object *u, ui_hold *hold, double now) {
    if (hold->thumb) ui_move_thumb(u, hold);
    cog_vec2 position = u->pointer.position;
    hold->past_threshold |= hypotf(position.x - hold->point.x, position.y - hold->point.y) > threshold_of(u);
    float time = u->settings.long_press_time;
    if (!time || hold->long_press || hold->past_threshold || !has_passed(hold->time, now, time)) return;
    hold->long_press = true;
    tell(u, hold->entity, COG_UI_LONG_PRESS, hold->button, position_in(u, &hold->sight, position));
}

// The press of button where the pointer is, with modifiers held, now: the target there holds it, unless there is none, it is disabled, or
// the press stops a coast of an area around what it is on, and is on no scrollbar. A press soon after a click of the
// same button on the same target, near it, counts on from that click. The left button begins a drag of content beside
// the press, unless what holds it is draggable, a text field or a scrollbar's part, and on a part holds its bar's thumb.
static void press(ui_object *u, uint8_t button, uint8_t modifiers, double now) {
    ui_pointer *pointer = &u->pointer;
    // A button pressed again was released unseen.
    uint32_t held = hold_of(pointer, button);
    if (held < pointer->hold_count) cancel(u, held);
    bool clicked = pointer->clicked;
    pointer->clicked = false;
    u->focus.clicked = false;
    ui_sight sight;
    uint32_t target = ui_hit(u, pointer->position, nullptr, nullptr, &sight);
    uint32_t topmost = ui_wheel_hit(u, pointer->position);
    bool stopped = ui_stop_coasts(u, topmost);
    bool on_part = target != UINT32_MAX && u->items[target].part;
    bool holds = target != UINT32_MAX && !u->items[target].disabled && (!stopped || on_part);
    if (button == COG_MOUSE_LEFT) {
        ui_end_content_drag(u);
        const ui_item *item = holds ? &u->items[target] : nullptr;
        if (!item || !(item->flags & COG_UI_DRAGGABLE || item->field || on_part))
            ui_press_content(u, topmost, pointer->position);
    }
    if (!holds) {
        ui_field_pressed(u, UINT32_MAX, button, 1, modifiers, now);
        return;
    }
    ui_hold hold = {.entity = u->items[target].entity,
                    .item = target,
                    .sight = sight,
                    .button = button,
                    .point = pointer->position,
                    .time = now,
                    .clicks = 1,
                    .draggable = u->items[target].flags & COG_UI_DRAGGABLE,
                    .reported = pointer->position};
    if (button == COG_MOUSE_LEFT && on_part) ui_grab_thumb(u, &hold);
    const ui_hold *earlier = &pointer->last_click;
    float double_click_time = u->settings.double_click_time ? u->settings.double_click_time : default_double_click_time;
    if (clicked && cog_entity_equal(earlier->entity, hold.entity) && earlier->button == button &&
        (float)(now - earlier->time) <= double_click_time &&
        hypotf(hold.point.x - earlier->point.x, hold.point.y - earlier->point.y) <= threshold_of(u))
        hold.clicks = earlier->clicks + 1;
    pointer->holds[pointer->hold_count++] = hold;
    tell(u, hold.entity, COG_UI_DOWN, button, position_in(u, &hold.sight, pointer->position));
    ui_field_pressed(u, target, button, hold.clicks, modifiers, now);
}

// The release of button where the pointer is, now, passed seconds after the last ui_api->input: what held it selects up
// to there in a field, and is told of its release, after its long press where the hold became one by now, or the end
// of its drag where it dragged, and clicked where it is the target there and the
// hold neither, a double click the second of two.
static void release(ui_object *u, uint8_t button, float passed, double now) {
    ui_pointer *pointer = &u->pointer;
    uint32_t index = hold_of(pointer, button);
    if (index == pointer->hold_count) return;
    ui_hold hold = remove_hold(pointer, index);
    follow_pointer(u, &hold, now);
    ui_field_drag(u, &hold, passed, now);
    bool dragged = hold.draggable && hold.past_threshold;
    if (dragged) drag(u, &hold, COG_UI_DRAG_END);
    tell(u, hold.entity, COG_UI_UP, button, position_in(u, &hold.sight, pointer->position));
    ui_sight sight;
    uint32_t target = ui_hit(u, pointer->position, nullptr, nullptr, &sight);
    if (dragged || hold.long_press || target == UINT32_MAX || u->items[target].disabled ||
        !cog_entity_equal(u->items[target].entity, hold.entity))
        return;
    cog_vec2 position = position_in(u, &sight, pointer->position);
    tell(u, hold.entity, COG_UI_CLICK, button, position);
    if (hold.clicks % 2 == 0) tell(u, hold.entity, COG_UI_DOUBLE_CLICK, button, position);
    pointer->last_click = hold;
    pointer->clicked = true;
    ui_field_clicked(u, target);
    ui_focus_clicked(u, target);
}

// Takes the target under the pointer, unless it is disabled, as what it is over, now, and tells of its leaving the one
// it was over, its arriving at this one, and its dwell.
static void hover(ui_object *u, double now) {
    ui_pointer *pointer = &u->pointer;
    ui_sight sight;
    uint32_t target = pointer->known ? ui_hit(u, pointer->position, &pointer->over, nullptr, &sight) : UINT32_MAX;
    if (!pointer->known) pointer->over = false;
    if (target != UINT32_MAX && u->items[target].disabled) target = UINT32_MAX;
    cog_entity entity = target == UINT32_MAX ? (cog_entity){} : u->items[target].entity;
    if (pointer->hovered.index && !cog_entity_equal(pointer->hovered, entity)) {
        // Told where it is now, or where it last was.
        uint32_t item = find_item(u, pointer->hovered, pointer->hovered_item);
        if (item != UINT32_MAX)
            sight_of(u, u->items[item].root, pointer->hovered_sight.camera, &pointer->hovered_sight);
        tell(u, pointer->hovered, COG_UI_OUT, 0, position_in(u, &pointer->hovered_sight, pointer->position));
        pointer->hovered = (cog_entity){};
    }
    if (target == UINT32_MAX) return;
    pointer->hovered_item = target;
    pointer->hovered_sight = sight;
    cog_vec2 position = position_in(u, &sight, pointer->position);
    if (!pointer->hovered.index) {
        pointer->hovered = entity;
        pointer->hovered_since = now;
        pointer->dwelt = false;
        tell(u, entity, COG_UI_IN, 0, position);
    }
    float dwell = u->settings.dwell_time;
    if (dwell && !pointer->dwelt && has_passed(pointer->hovered_since, now, dwell)) {
        pointer->dwelt = true;
        tell(u, entity, COG_UI_DWELL, 0, position);
    }
}

void ui_input(cog_ui id) {
    ui_object *u = ui_usable(id, "ui_api->input");
    if (!u) return;
    double began = metric_begin_timing(&update_time);
    u->interaction_count = 0;
    ui_pointer *pointer = &u->pointer;
    double now = platform_api->loop_time();
    float passed = u->timed ? (float)(now - u->time) : 0;
    ui_field_begin(u);
    ui_focus_begin(u, now);
    ui_settle_content_drag(u);
    ui_step_glides(u, now);
    for (uint32_t i = 0; i < pointer->hold_count;)
        if (follow(u, &pointer->holds[i])) i++;
        else cancel(u, i);
    uint32_t count;
    const cog_input_event *events = platform_api->get_input_events(&count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_input_event *event = &events[i];
        if (event->kind >= COG_INPUT_KEY_PRESS && event->kind <= COG_INPUT_KEY_CANCEL && !ui_field_key(u, event, now))
            ui_focus_key(u, event, now);
        if (event->kind == COG_INPUT_TEXT) ui_field_text(u, event, now);
        if (event->kind == COG_INPUT_COMPOSITION) ui_field_composition(u, event, now);
        if (!event->mouse) continue;
        switch (event->kind) {
        case COG_INPUT_POINTER_MOVE:
        case COG_INPUT_WHEEL:
            // The pointer moving hides the focused look.
            if (event->kind == COG_INPUT_POINTER_MOVE &&
                (!pointer->known || pointer->position.x != event->position.x ||
                 pointer->position.y != event->position.y))
                u->focus.shown = false;
            pointer->known = true;
            pointer->position = event->position;
            if (event->kind == COG_INPUT_WHEEL) ui_wheel(u, event);
            break;
        case COG_INPUT_POINTER_PRESS:
            u->focus.shown = false;
            pointer->known = true;
            pointer->position = event->position;
            press(u, event->button, event->modifiers, now);
            break;
        case COG_INPUT_POINTER_RELEASE:
            pointer->position = event->position;
            if (event->button == COG_MOUSE_LEFT) ui_release_content(u, passed);
            release(u, event->button, passed, now);
            // A finger lifted leaves, until the mouse moves again.
            pointer->known = !event->touch;
            break;
        case COG_INPUT_POINTER_CANCEL: {
            if (event->button == COG_MOUSE_LEFT) ui_end_content_drag(u);
            ui_cancel_button(u, event->button);
            if (event->touch) pointer->known = false;
            break;
        }
        default:
            break;
        }
    }
    ui_focus_end(u, now);
    u->focus.taken |= ui_field_end(u);
    hover(u, now);
    ui_follow_content(u, passed);
    for (uint32_t i = 0; i < pointer->hold_count; i++) {
        ui_hold *hold = &pointer->holds[i];
        follow_pointer(u, hold, now);
        ui_field_drag(u, hold, passed, now);
        if (hold->draggable && hold->past_threshold) drag(u, hold, COG_UI_DRAG);
    }
    metric_end_timing(&update_time, began);
}

const cog_ui_interaction *ui_get_interactions(cog_ui id, uint32_t *count) {
    ui_object *u = ui_usable(id, "ui_api->get_interactions");
    if (count) *count = u ? u->interaction_count : 0;
    return u ? u->interactions : nullptr;
}

bool ui_is_pointer_taken(cog_ui id) {
    ui_object *u = ui_usable(id, "ui_api->is_pointer_taken");
    return u && (u->pointer.over || u->pointer.hold_count || u->drag.area_count);
}

// Gives entity, an element, at hint in the flat array where it still is there, ui's own states, beside the others it
// is in: recorded into u's buffer where they change. Whether it recorded any.
static bool mark(ui_object *u, cog_entity entity, uint32_t hint, uint32_t states) {
    const cog_ui_state *state = ecs_api->entity_read(u->world, entity, ui_state_component());
    uint32_t before = state ? state->states : 0;
    uint32_t after = (before & ~(uint32_t)(COG_UI_HOVERED | COG_UI_PRESSED | COG_UI_FOCUSED | COG_UI_EDITING)) | states;
    uint32_t item = find_item(u, entity, hint);
    if (item != UINT32_MAX) u->items[item].ui_states = after;
    if (after == before || !ecs_api->entity_read(u->world, entity, ui_element_component())) return false;
    ecs_api->command_buffer_set_or_add(u->buffer, &entity, 1, ui_state_component(), &(cog_ui_state){after});
    return true;
}

// Adds states to entity's among marked, count of them.
static void add_mark(ui_marked *marked, uint32_t *count, cog_entity entity, uint32_t item, uint32_t states) {
    for (uint32_t i = 0; i < *count; i++) {
        if (!cog_entity_equal(marked[i].entity, entity)) continue;
        marked[i].states |= states;
        return;
    }
    marked[(*count)++] = (ui_marked){entity, item, states};
}

bool ui_settle_states(ui_object *u) {
    const ui_pointer *pointer = &u->pointer;
    ui_marked marked[COG_MOUSE_BUTTON_COUNT + 4];
    uint32_t count = 0;
    uint32_t target = pointer->known ? ui_hit(u, pointer->position, nullptr, nullptr, nullptr) : UINT32_MAX;
    if (target != UINT32_MAX && !u->items[target].disabled)
        add_mark(marked, &count, u->items[target].entity, target, COG_UI_HOVERED);
    for (uint32_t i = 0; i < pointer->hold_count; i++) {
        uint32_t item = find_item(u, pointer->holds[i].entity, pointer->holds[i].item);
        if (item != UINT32_MAX && !u->items[item].disabled)
            add_mark(marked, &count, pointer->holds[i].entity, item, COG_UI_PRESSED);
    }
    const ui_focus_state *focus = &u->focus;
    if (focus->press.entity.index) {
        uint32_t item = find_item(u, focus->press.entity, focus->press.item);
        if (item != UINT32_MAX && !u->items[item].disabled)
            add_mark(marked, &count, focus->press.entity, item, COG_UI_PRESSED);
    }
    if (ui_focus_shown(u)) {
        uint32_t item = find_item(u, focus->entity, focus->item);
        if (item != UINT32_MAX) add_mark(marked, &count, focus->entity, item, COG_UI_FOCUSED);
    }
    const ui_editing *editing = &u->editing;
    if (editing->entity.index) {
        uint32_t item = find_item(u, editing->entity, editing->item);
        if (item != UINT32_MAX && !u->items[item].disabled)
            add_mark(marked, &count, editing->entity, item, COG_UI_EDITING);
    }
    bool written = false;
    // Those that are neither any longer.
    for (uint32_t i = 0; i < u->marked_count; i++) {
        bool kept = false;
        for (uint32_t j = 0; j < count && !kept; j++) kept = cog_entity_equal(marked[j].entity, u->marked[i].entity);
        if (!kept) written |= mark(u, u->marked[i].entity, u->marked[i].item, 0);
    }
    for (uint32_t i = 0; i < count; i++) {
        written |= mark(u, marked[i].entity, marked[i].item, marked[i].states);
        u->marked[i] = marked[i];
    }
    u->marked_count = count;
    return written;
}

void ui_give_cursor_back(ui_object *u) {
    if (!u->showing_cursor) return;
    u->showing_cursor = false;
    // A shape the game set meanwhile stays.
    if (platform_api->get_cursor() == u->shown_cursor) platform_api->set_cursor(u->game_cursor);
}

void ui_settle_cursor(ui_object *u) {
    ui_pointer *pointer = &u->pointer;
    bool shows = false;
    uint8_t shape = 0;
    if (pointer->hold_count) {
        // The first held's alone.
        uint32_t item = find_item(u, pointer->holds[0].entity, pointer->holds[0].item);
        shows = item != UINT32_MAX && cursor_of(u, item, &shape);
    } else if (pointer->known) {
        uint32_t topmost;
        ui_hit(u, pointer->position, nullptr, &topmost, nullptr);
        shows = topmost != UINT32_MAX && cursor_of(u, topmost, &shape);
    }
    if (!shows) {
        ui_give_cursor_back(u);
        return;
    }
    // The game's is the shape set before ui's, or one the game set since, which differs from ui's.
    cog_cursor now = platform_api->get_cursor();
    if (!u->showing_cursor || now != u->shown_cursor) u->game_cursor = now;
    if (now != (cog_cursor)shape) platform_api->set_cursor((cog_cursor)shape);
    u->showing_cursor = true;
    u->shown_cursor = (cog_cursor)shape;
}

uint32_t ui_root_rank(const ui_object *u, uint32_t root, ui_sight *sight) {
    ui_sight found;
    for (uint32_t rank = 0; rank < u->window_camera_count; rank++) {
        if (!sight_of(u, root, u->window_cameras[rank].entity, &found)) continue;
        if (sight) *sight = found;
        return rank;
    }
    return UINT32_MAX;
}

bool ui_window_rect_of(const ui_object *u, uint32_t root, cog_rect rect, cog_rect *window) {
    ui_sight sight;
    if (ui_root_rank(u, root, &sight) == UINT32_MAX) return false;
    if (!sight.plane) {
        float pixels = sight.view.pixels;
        *window = (cog_rect){sight.view.viewport.x + rect.x * pixels, sight.view.viewport.y + rect.y * pixels,
                             rect.w * pixels, rect.h * pixels};
        return true;
    }
    // The bounding rectangle of its corners as the camera shows them.
    cog_mat4 to_world = scene_api->entity_world_transform(u->world, u->items[u->roots[root].start].entity);
    float left = INFINITY, top = INFINITY, right = -INFINITY, bottom = -INFINITY;
    for (uint32_t corner = 0; corner < 4; corner++) {
        float x = rect.x + (corner & 1 ? rect.w : 0), y = rect.y + (corner & 2 ? rect.h : 0);
        cog_vec3 local = {x - sight.anchor.x, sight.anchor.y - y, 0};
        cog_vec2 pixel;
        scene_api->camera_get_target_pixel(u->scene, sight.camera, cog_mat4_transform_point(to_world, local), &pixel);
        left = fminf(left, pixel.x), top = fminf(top, pixel.y);
        right = fmaxf(right, pixel.x), bottom = fmaxf(bottom, pixel.y);
    }
    *window = (cog_rect){left, top, right - left, bottom - top};
    return true;
}

cog_rect ui_get_window_rect(cog_ui id, cog_entity entity) {
    ui_object *u = ui_usable(id, "ui_api->get_window_rect");
    uint32_t item = u ? find_item(u, entity, UINT32_MAX) : UINT32_MAX;
    if (item == UINT32_MAX) return (cog_rect){};
    // Through the topmost camera that shows its root, cut to that camera's viewport.
    uint32_t root = u->items[item].root;
    cog_rect shown = shown_of(&u->items[item]), window;
    uint32_t rank = ui_root_rank(u, root, nullptr);
    if (shown.w <= 0 || shown.h <= 0 || !ui_window_rect_of(u, root, shown, &window)) return (cog_rect){};
    window = ui_intersection(window, u->window_cameras[rank].viewport);
    return window.w > 0 && window.h > 0 ? window : (cog_rect){};
}

cog_entity ui_get_target_at(cog_ui id, cog_vec2 window_point) {
    ui_object *u = ui_usable(id, "ui_api->get_target_at");
    uint32_t target = u ? ui_hit(u, window_point, nullptr, nullptr, nullptr) : UINT32_MAX;
    return target == UINT32_MAX ? (cog_entity){} : u->items[target].entity;
}

cog_ui_settings ui_get_settings(cog_ui id) {
    ui_object *u = ui_usable(id, "ui_api->get_settings");
    return u ? u->settings : (cog_ui_settings){};
}

void ui_set_settings(cog_ui id, const cog_ui_settings *settings) {
    ui_object *u = ui_usable(id, "ui_api->set_settings");
    if (!u) return;
    if (!settings) {
        core_api->fail_at_call("ui_api->set_settings", "settings is NULL");
        return;
    }
    const float values[] = {settings->drag_threshold,     settings->double_click_time,
                            settings->long_press_time,    settings->dwell_time,
                            settings->focus_repeat_delay, settings->focus_repeat_interval,
                            settings->stick_threshold,    settings->scroll_step,
                            settings->scroll_glide,       settings->caret_blink_time,
                            settings->stick_scroll_speed,
                            settings->scroll_coast,       settings->text_drag_scroll_time};
    for (uint32_t i = 0; i < sizeof values / sizeof values[0]; i++) {
        if (isfinite(values[i]) && values[i] >= 0) continue;
        core_api->fail_at_call("ui_api->set_settings", "a setting of %g: each is 0 or more, and finite", (double)values[i]);
        return;
    }
    u->settings = *settings;
}

bool ui_test_click(cog_ui id, cog_entity entity) {
    static const char call[] = "ui_api->test_click";
    if (!platform_api->test_body_ok(call)) return false;
    ui_object *u = ui_usable(id, call);
    if (!u) return false;
    cog_rect rect = ui_get_window_rect(id, entity);
    if (rect.w <= 0 || rect.h <= 0) {
        core_api->fail_at_call(call, "entity %u is out of sight", entity.index);
        return false;
    }
    cog_vec2 centre = {rect.x + rect.w / 2, rect.y + rect.h / 2};
    uint32_t target = ui_hit(u, centre, nullptr, nullptr, nullptr);
    if (target == UINT32_MAX || !cog_entity_equal(u->items[target].entity, entity)) {
        core_api->fail_at_call(call, "entity %u: at its centre the pointer would hit %s", entity.index,
                         target == UINT32_MAX ? "no target" : "another target");
        return false;
    }
    platform_api->test_mouse_move(centre);
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
    return true;
}

// ---- shared with focus.c and drag_scroll.c

float ui_drag_threshold(const ui_object *u) {
    return threshold_of(u);
}

void ui_cancel_button(ui_object *u, uint8_t button) {
    uint32_t held = hold_of(&u->pointer, button);
    if (held < u->pointer.hold_count) cancel(u, held);
}

cog_vec2 ui_position_in(const ui_object *u, const ui_sight *sight, cog_vec2 point) {
    return position_in(u, sight, point);
}

uint32_t ui_find_item(const ui_object *u, cog_entity entity, uint32_t hint) {
    return find_item(u, entity, hint);
}

cog_ui_interaction *ui_tell(ui_object *u, cog_entity entity, cog_ui_interaction_kind kind, uint8_t button,
                            cog_vec2 position) {
    return tell(u, entity, kind, button, position);
}
