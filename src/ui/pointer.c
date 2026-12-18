// The pointer (api.md, ui; architecture.md, UI, Pointer and touch): hit tests against the last layout, the interactions
// cog_ui_input finds in platform's ordered events, the states hovered and pressed cog_ui_update gives, the settings, and
// cog_test_ui_click.
//
// ui follows the mouse alone, which the first finger drives. Each press and release is tested where it happened, as
// Go's ApplyInput at 6986f91c tests them, and what is hovered, whether a hold has become a long press and the dwell
// once the update's events are taken. Times are the loop's clock, cog_get_time() under cog_run and the steps' under
// cog_test_run, read once at each cog_ui_input, so every event of an update happens at one time.

#include "core/core.h"
#include "platform/platform.h"
#include "scene/scene.h"
#include "ui/ui.h"
#include "cog.h"
#include "cog_test.h"

#include <math.h>

// Go's defaults: the drag threshold in points, and the double-click time in seconds.
static const float default_threshold = 4, default_double_click_time = 0.5f;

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

// Whether the item at a draws above the one at b, by scene's own order: their cameras' orders, then their cameras',
// their cog_draw_order, then the tree, which the flat array is in under each camera.
static bool draws_above(const ui_object *u, uint32_t a, uint32_t b) {
    const ui_item *first = &u->items[a], *second = &u->items[b];
    const ui_root *first_root = &u->roots[first->root], *second_root = &u->roots[second->root];
    if (first_root->camera_order != second_root->camera_order)
        return first_root->camera_order > second_root->camera_order;
    if (first_root->camera_index != second_root->camera_index)
        return first_root->camera_index > second_root->camera_index;
    if (first->draw_order != second->draw_order) return first->draw_order > second->draw_order;
    return a > b;
}

uint32_t ui_hit(const ui_object *u, cog_vec2 point, bool *blocked) {
    if (blocked) *blocked = false;
    // The topmost that takes the pointer, below the last that let it through.
    for (uint32_t below = UINT32_MAX;;) {
        uint32_t topmost = UINT32_MAX;
        for (uint32_t i = 0; i < u->count; i++) {
            const ui_item *item = &u->items[i];
            const ui_root *root = &u->roots[item->root];
            if (!item->shows && !(item->flags & COG_UI_TARGET)) continue;
            if (!root->takes_pointer || !holds_point(root->view.viewport, point)) continue;
            if (!holds_point(shown_of(item), to_root(root->view, point))) continue;
            if (below != UINT32_MAX && !draws_above(u, below, i)) continue;
            if (topmost == UINT32_MAX || draws_above(u, i, topmost)) topmost = i;
        }
        if (topmost == UINT32_MAX) return UINT32_MAX;
        // Its target is the nearest target at or around it, unless one that lets the pointer through comes first.
        uint32_t at = topmost;
        while (at != UINT32_MAX && !(u->items[at].flags & (COG_UI_TARGET | COG_UI_PASS_POINTER))) at = u->parents[at];
        if (at != UINT32_MAX && u->items[at].flags & COG_UI_PASS_POINTER) {
            below = topmost;
            continue;
        }
        if (blocked) *blocked = true;
        return at;
    }
}

// entity's item in the last layout, at hint where it still is there, UINT32_MAX where it is gone.
static uint32_t find_item(const ui_object *u, cog_entity entity, uint32_t hint) {
    if (hint < u->count && scene_same_entity(u->items[hint].entity, entity)) return hint;
    for (uint32_t i = 0; i < u->count; i++)
        if (scene_same_entity(u->items[i].entity, entity)) return i;
    return UINT32_MAX;
}

// The drag threshold in window pixels.
static float threshold_of(const ui_object *u) {
    return (u->settings.drag_threshold ? u->settings.drag_threshold : default_threshold) * cog_get_window_scale();
}

// Whether seconds have passed from then to now, compared as the setting is, so a time a whole number of steps long is
// reached in the step it ends.
static bool has_passed(double then, double now, float seconds) {
    return (float)(now - then) >= seconds;
}

static void tell(ui_object *u, cog_entity entity, cog_ui_interaction_kind kind, uint8_t button, cog_vec2 position) {
    u->interactions =
        ui_grow(u->interactions, &u->interaction_capacity, u->interaction_count + 1, sizeof *u->interactions);
    u->interactions[u->interaction_count++] =
        (cog_ui_interaction){.entity = entity, .kind = (uint8_t)kind, .button = button, .position = position};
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
    tell(u, hold.entity, COG_UI_CANCEL, hold.button, to_root(hold.view, u->pointer.position));
}

// The hold of button, the pointer's index of it, the hold count where none holds it.
static uint32_t hold_of(const ui_pointer *pointer, uint8_t button) {
    uint32_t index = 0;
    while (index < pointer->hold_count && pointer->holds[index].button != button) index++;
    return index;
}

// Finds hold's target in the last layout, keeping where it is: false where it is gone, out of the pointer's reach or
// disabled.
static bool follow(ui_object *u, ui_hold *hold) {
    uint32_t item = find_item(u, hold->entity, hold->item);
    if (item == UINT32_MAX) return false;
    const ui_root *root = &u->roots[u->items[item].root];
    hold->item = item;
    hold->view = root->view;
    return root->takes_pointer && !u->items[item].disabled;
}

// Has hold follow the pointer, now: one never past the drag threshold, held for the long-press time, is a long press.
static void follow_pointer(ui_object *u, ui_hold *hold, double now) {
    cog_vec2 position = u->pointer.position;
    hold->past_threshold |= hypotf(position.x - hold->point.x, position.y - hold->point.y) > threshold_of(u);
    float time = u->settings.long_press_time;
    if (!time || hold->long_press || hold->past_threshold || !has_passed(hold->time, now, time)) return;
    hold->long_press = true;
    tell(u, hold->entity, COG_UI_LONG_PRESS, hold->button, to_root(hold->view, position));
}

// The press of button where the pointer is, now: the target there holds it, unless there is none or it is disabled. A
// press soon after a click of the same button on the same target, near it, counts on from that click.
static void press(ui_object *u, uint8_t button, double now) {
    ui_pointer *pointer = &u->pointer;
    // A button pressed again was released unseen.
    uint32_t held = hold_of(pointer, button);
    if (held < pointer->hold_count) cancel(u, held);
    bool clicked = pointer->clicked;
    pointer->clicked = false;
    u->focus.clicked = false;
    uint32_t target = ui_hit(u, pointer->position, nullptr);
    if (target == UINT32_MAX || u->items[target].disabled) return;
    ui_hold hold = {.entity = u->items[target].entity,
                    .item = target,
                    .view = u->roots[u->items[target].root].view,
                    .button = button,
                    .point = pointer->position,
                    .time = now,
                    .clicks = 1};
    const ui_hold *earlier = &pointer->last_click;
    float double_click_time = u->settings.double_click_time ? u->settings.double_click_time : default_double_click_time;
    if (clicked && scene_same_entity(earlier->entity, hold.entity) && earlier->button == button &&
        (float)(now - earlier->time) <= double_click_time &&
        hypotf(hold.point.x - earlier->point.x, hold.point.y - earlier->point.y) <= threshold_of(u))
        hold.clicks = earlier->clicks + 1;
    pointer->holds[pointer->hold_count++] = hold;
    tell(u, hold.entity, COG_UI_DOWN, button, to_root(hold.view, pointer->position));
}

// The release of button where the pointer is, now: what held it is told of its release, after its long press where
// the hold became one by now, and clicked where it is the target there and the hold no long press, a double click the
// second of two.
static void release(ui_object *u, uint8_t button, double now) {
    ui_pointer *pointer = &u->pointer;
    uint32_t index = hold_of(pointer, button);
    if (index == pointer->hold_count) return;
    ui_hold hold = remove_hold(pointer, index);
    follow_pointer(u, &hold, now);
    tell(u, hold.entity, COG_UI_UP, button, to_root(hold.view, pointer->position));
    uint32_t target = ui_hit(u, pointer->position, nullptr);
    if (hold.long_press || target == UINT32_MAX || u->items[target].disabled ||
        !scene_same_entity(u->items[target].entity, hold.entity))
        return;
    cog_vec2 position = to_root(u->roots[u->items[target].root].view, pointer->position);
    tell(u, hold.entity, COG_UI_CLICK, button, position);
    if (hold.clicks % 2 == 0) tell(u, hold.entity, COG_UI_DOUBLE_CLICK, button, position);
    pointer->last_click = hold;
    pointer->clicked = true;
    ui_focus_clicked(u, target);
}

// Takes the target under the pointer, unless it is disabled, as what it is over, now, and tells of its leaving the one
// it was over, its arriving at this one, and its dwell.
static void hover(ui_object *u, double now) {
    ui_pointer *pointer = &u->pointer;
    uint32_t target = pointer->known ? ui_hit(u, pointer->position, &pointer->over) : UINT32_MAX;
    if (!pointer->known) pointer->over = false;
    if (target != UINT32_MAX && u->items[target].disabled) target = UINT32_MAX;
    cog_entity entity = target == UINT32_MAX ? (cog_entity){} : u->items[target].entity;
    if (pointer->hovered.index && !scene_same_entity(pointer->hovered, entity)) {
        // Told where it is now, or where it last was.
        uint32_t item = find_item(u, pointer->hovered, pointer->hovered_item);
        if (item != UINT32_MAX) pointer->hovered_view = u->roots[u->items[item].root].view;
        tell(u, pointer->hovered, COG_UI_OUT, 0, to_root(pointer->hovered_view, pointer->position));
        pointer->hovered = (cog_entity){};
    }
    if (target == UINT32_MAX) return;
    pointer->hovered_item = target;
    pointer->hovered_view = u->roots[u->items[target].root].view;
    cog_vec2 position = to_root(pointer->hovered_view, pointer->position);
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

void cog_ui_input(cog_ui id) {
    ui_object *u = ui_usable(id, __func__);
    if (!u) return;
    u->interaction_count = 0;
    ui_pointer *pointer = &u->pointer;
    double now = cog_hooks.clock();
    ui_focus_begin(u);
    for (uint32_t i = 0; i < pointer->hold_count;)
        if (follow(u, &pointer->holds[i])) i++;
        else cancel(u, i);
    uint32_t count;
    const cog_input_event *events = cog_get_input_events(&count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_input_event *event = &events[i];
        if (event->kind >= COG_INPUT_KEY_PRESS && event->kind <= COG_INPUT_KEY_CANCEL) ui_focus_key(u, event, now);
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
            break;
        case COG_INPUT_POINTER_PRESS:
            u->focus.shown = false;
            pointer->known = true;
            pointer->position = event->position;
            press(u, event->button, now);
            break;
        case COG_INPUT_POINTER_RELEASE:
            pointer->position = event->position;
            release(u, event->button, now);
            // A finger lifted leaves, until the mouse moves again.
            pointer->known = !event->touch;
            break;
        case COG_INPUT_POINTER_CANCEL: {
            uint32_t held = hold_of(pointer, event->button);
            if (held < pointer->hold_count) cancel(u, held);
            if (event->touch) pointer->known = false;
            break;
        }
        default:
            break;
        }
    }
    ui_focus_end(u, now);
    hover(u, now);
    for (uint32_t i = 0; i < pointer->hold_count; i++) follow_pointer(u, &pointer->holds[i], now);
}

const cog_ui_interaction *cog_ui_get_interactions(cog_ui id, uint32_t *count) {
    ui_object *u = ui_usable(id, __func__);
    if (count) *count = u ? u->interaction_count : 0;
    return u ? u->interactions : nullptr;
}

bool cog_ui_is_pointer_taken(cog_ui id) {
    ui_object *u = ui_usable(id, __func__);
    return u && (u->pointer.over || u->pointer.hold_count);
}

// Gives entity, an element, at hint in the flat array where it still is there, ui's own states, beside the others it
// is in: recorded into u's buffer where they change. Whether it recorded any.
static bool mark(ui_object *u, cog_entity entity, uint32_t hint, uint32_t states) {
    const cog_ui_state *state = cog_entity_read(u->world, entity, cog_ui_state_component());
    uint32_t before = state ? state->states : 0;
    uint32_t after = (before & ~(uint32_t)(COG_UI_HOVERED | COG_UI_PRESSED | COG_UI_FOCUSED)) | states;
    uint32_t item = find_item(u, entity, hint);
    if (item != UINT32_MAX) u->items[item].ui_states = after;
    if (after == before || !cog_entity_read(u->world, entity, cog_ui_element_component())) return false;
    cog_command_buffer_set_or_add(u->buffer, &entity, 1, cog_ui_state_component(), &(cog_ui_state){after});
    return true;
}

// Adds states to entity's among marked, count of them.
static void add_mark(ui_marked *marked, uint32_t *count, cog_entity entity, uint32_t item, uint32_t states) {
    for (uint32_t i = 0; i < *count; i++) {
        if (!scene_same_entity(marked[i].entity, entity)) continue;
        marked[i].states |= states;
        return;
    }
    marked[(*count)++] = (ui_marked){entity, item, states};
}

bool ui_settle_states(ui_object *u) {
    const ui_pointer *pointer = &u->pointer;
    ui_marked marked[COG_MOUSE_BUTTON_COUNT + 3];
    uint32_t count = 0;
    uint32_t target = pointer->known ? ui_hit(u, pointer->position, nullptr) : UINT32_MAX;
    if (target != UINT32_MAX && !u->items[target].disabled)
        add_mark(marked, &count, u->items[target].entity, target, COG_UI_HOVERED);
    for (uint32_t i = 0; i < pointer->hold_count; i++) {
        uint32_t item = find_item(u, pointer->holds[i].entity, pointer->holds[i].item);
        if (item != UINT32_MAX && !u->items[item].disabled)
            add_mark(marked, &count, pointer->holds[i].entity, item, COG_UI_PRESSED);
    }
    const ui_focus *focus = &u->focus;
    if (focus->press.entity.index) {
        uint32_t item = find_item(u, focus->press.entity, focus->press.item);
        if (item != UINT32_MAX && !u->items[item].disabled)
            add_mark(marked, &count, focus->press.entity, item, COG_UI_PRESSED);
    }
    if (ui_focus_shown(u)) {
        uint32_t item = find_item(u, focus->entity, focus->item);
        if (item != UINT32_MAX) add_mark(marked, &count, focus->entity, item, COG_UI_FOCUSED);
    }
    bool written = false;
    // Those that are neither any longer.
    for (uint32_t i = 0; i < u->marked_count; i++) {
        bool kept = false;
        for (uint32_t j = 0; j < count && !kept; j++) kept = scene_same_entity(marked[j].entity, u->marked[i].entity);
        if (!kept) written |= mark(u, u->marked[i].entity, u->marked[i].item, 0);
    }
    for (uint32_t i = 0; i < count; i++) {
        written |= mark(u, marked[i].entity, marked[i].item, marked[i].states);
        u->marked[i] = marked[i];
    }
    u->marked_count = count;
    return written;
}

cog_rect cog_ui_get_window_rect(cog_ui id, cog_entity entity) {
    ui_object *u = ui_usable(id, __func__);
    uint32_t item = u ? find_item(u, entity, UINT32_MAX) : UINT32_MAX;
    if (item == UINT32_MAX) return (cog_rect){};
    const ui_root *root = &u->roots[u->items[item].root];
    if (!root->takes_pointer) return (cog_rect){};
    cog_rect shown = shown_of(&u->items[item]);
    float pixels = root->view.pixels;
    cog_rect window = ui_intersection((cog_rect){root->view.viewport.x + shown.x * pixels,
                                                 root->view.viewport.y + shown.y * pixels, shown.w * pixels,
                                                 shown.h * pixels},
                                      root->view.viewport);
    return window.w > 0 && window.h > 0 ? window : (cog_rect){};
}

cog_entity cog_ui_get_target_at(cog_ui id, cog_vec2 window_point) {
    ui_object *u = ui_usable(id, __func__);
    uint32_t target = u ? ui_hit(u, window_point, nullptr) : UINT32_MAX;
    return target == UINT32_MAX ? (cog_entity){} : u->items[target].entity;
}

cog_ui_settings cog_ui_get_settings(cog_ui id) {
    ui_object *u = ui_usable(id, __func__);
    return u ? u->settings : (cog_ui_settings){};
}

void cog_ui_set_settings(cog_ui id, const cog_ui_settings *settings) {
    ui_object *u = ui_usable(id, __func__);
    if (!u) return;
    if (!settings) {
        cog_fail_at_call(__func__, "settings is NULL");
        return;
    }
    const float values[] = {settings->drag_threshold,     settings->double_click_time,
                            settings->long_press_time,    settings->dwell_time,
                            settings->focus_repeat_delay, settings->focus_repeat_interval,
                            settings->stick_threshold};
    for (uint32_t i = 0; i < sizeof values / sizeof values[0]; i++) {
        if (isfinite(values[i]) && values[i] >= 0) continue;
        cog_fail_at_call(__func__, "a setting of %g: each is 0 or more, and finite", (double)values[i]);
        return;
    }
    u->settings = *settings;
}

bool cog_test_ui_click(cog_ui id, cog_entity entity) {
    ui_object *u = ui_usable(id, __func__);
    if (!u) return false;
    cog_rect rect = cog_ui_get_window_rect(id, entity);
    if (rect.w <= 0 || rect.h <= 0) {
        cog_fail_at_call(__func__, "entity %u is out of sight", entity.index);
        return false;
    }
    cog_vec2 centre = {rect.x + rect.w / 2, rect.y + rect.h / 2};
    uint32_t target = ui_hit(u, centre, nullptr);
    if (target == UINT32_MAX || !scene_same_entity(u->items[target].entity, entity)) {
        cog_fail_at_call(__func__, "entity %u: at its centre the pointer would hit %s", entity.index,
                         target == UINT32_MAX ? "no target" : "another target");
        return false;
    }
    cog_test_mouse_move(centre);
    cog_test_mouse_button_down(COG_MOUSE_LEFT);
    cog_test_mouse_button_up(COG_MOUSE_LEFT);
    return true;
}

// ---- shared with focus.c

cog_vec2 ui_to_root(ui_view view, cog_vec2 point) {
    return to_root(view, point);
}

uint32_t ui_find_item(const ui_object *u, cog_entity entity, uint32_t hint) {
    return find_item(u, entity, hint);
}

void ui_tell(ui_object *u, cog_entity entity, cog_ui_interaction_kind kind, uint8_t button, cog_vec2 position) {
    tell(u, entity, kind, button, position);
}
