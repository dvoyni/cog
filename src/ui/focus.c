// Focus (api.md, ui; architecture.md, UI, Focus): one element of the object's has it; ui's bindings move it, by
// direction over the laid-out rectangles or in tree order, and press what has it, and the focused look shows while they
// were the last input used.
//
// Go's rules at 6986f91c (libs/ui/directeddistance.go, placedtrees.go and the plugin's navigation input), with entities
// in place of its IDs and one window: a direction goes to the nearest focusable element that way, those in line first,
// next and previous in the order the roots draw, wrapping. Keys come in the update's ordered events, repeating on the
// system's timing; gamepads' buttons and sticks are read once an update, repeating on ui's. What the game or a layout
// does to focus is told first at the next cog_ui_input, as the difference between what the game was last told has
// focus and what has it.

#include "core/core.h"
#include "platform/platform.h"
#include "scene/scene.h"
#include "ui/ui.h"
#include "cog.h"

#include <math.h>

// Go's defaults: a held gamepad action's repeat delay and interval in seconds, the stick's threshold, and the
// double-click time in seconds, as the pointer's.
static const float default_delay = 0.4f, default_interval = 0.1f, default_stick_threshold = 0.5f,
                   default_double_click_time = 0.5f;

// How far apart, in window pixels, two edges that layout put at one place may lie, as arithmetic leaves them: Go's.
static const float even_edge_tolerance = 0.05f;

// How early a hold's repeat may come, in seconds, so a time a whole number of steps long is reached in the step it
// ends, however the float settings round.
static const double repeat_tolerance = 1e-6;

void ui_focus_init(ui_focus *f) {
    cog_ui_binding *actions = f->bindings.actions;
    const uint16_t keys[COG_UI_ACTION_COUNT] = {
        [COG_UI_ACTION_UP] = COG_KEY_UP,           [COG_UI_ACTION_DOWN] = COG_KEY_DOWN,
        [COG_UI_ACTION_LEFT] = COG_KEY_LEFT,       [COG_UI_ACTION_RIGHT] = COG_KEY_RIGHT,
        [COG_UI_ACTION_NEXT] = COG_KEY_TAB,        [COG_UI_ACTION_PRESS] = COG_KEY_ENTER,
        [COG_UI_ACTION_DISMISS] = COG_KEY_ESCAPE,  [COG_UI_ACTION_PAGE_UP] = COG_KEY_PAGE_UP,
        [COG_UI_ACTION_PAGE_DOWN] = COG_KEY_PAGE_DOWN,
    };
    for (uint32_t a = 0; a < COG_UI_ACTION_COUNT; a++) actions[a].keys[0] = keys[a];
    actions[COG_UI_ACTION_UP].buttons = 1u << COG_GAMEPAD_DPAD_UP;
    actions[COG_UI_ACTION_DOWN].buttons = 1u << COG_GAMEPAD_DPAD_DOWN;
    actions[COG_UI_ACTION_LEFT].buttons = 1u << COG_GAMEPAD_DPAD_LEFT;
    actions[COG_UI_ACTION_RIGHT].buttons = 1u << COG_GAMEPAD_DPAD_RIGHT;
    actions[COG_UI_ACTION_PRESS].buttons = 1u << COG_GAMEPAD_SOUTH;
    actions[COG_UI_ACTION_DISMISS].buttons = 1u << COG_GAMEPAD_EAST;
    f->bindings.move_stick = COG_UI_STICK_LEFT;
    f->bindings.scroll_stick = COG_UI_STICK_RIGHT;
    f->bindings.gamepad = COG_UI_ANY_GAMEPAD;
}

// ---- what navigation moves onto

// Whether the item at i can keep focus: a focusable element laid out where the window's pointer reaches it, through a
// camera drawing into the window that shows its root, a free root's included.
static bool in_sight(const ui_object *u, uint32_t i) {
    const ui_item *item = &u->items[i];
    return item->flags & COG_UI_FOCUSABLE && !item->left_out && ui_root_rank(u, item->root, nullptr) != UINT32_MAX;
}

// Whether navigation can move onto the item at i: one in sight and not disabled.
static bool navigable(const ui_object *u, uint32_t i) {
    return in_sight(u, i) && !u->items[i].disabled;
}

// The item at i's box in window pixels, as the topmost camera that shows it shows it, uncut by its clip.
static cog_rect window_rect(const ui_object *u, uint32_t i) {
    cog_rect window = {};
    ui_window_rect_of(u, u->items[i].root, u->items[i].box.rect, &window);
    return window;
}

// How far one rectangle is from another focus may move to: whether the one's side faces the other's, how far apart
// they are, along the direction where they are in line and straight from one to the other where they are not, and how
// far apart their middles are across it.
typedef struct distance {
    bool in_line;
    float gap, offset;
} distance;

// Where rect starts and ends along axis, 0 for X, counted from its far end where backwards.
static void span(cog_rect rect, int axis, bool backwards, float *start, float *end) {
    *start = axis ? rect.y : rect.x;
    *end = *start + (axis ? rect.h : rect.w);
    if (!backwards) return;
    float s = *start;
    *start = -*end;
    *end = -s;
}

// How far to is from from in the direction of action: false where it does not lie that way. One in line may overlap
// from but starts and ends past where from does, and one that is not is wholly past it.
static bool measure_directed(cog_rect from, cog_rect to, cog_ui_action action, distance *out) {
    int along = action == COG_UI_ACTION_UP || action == COG_UI_ACTION_DOWN;
    bool backwards = action == COG_UI_ACTION_UP || action == COG_UI_ACTION_LEFT;
    float from_start, from_end, to_start, to_end;
    span(from, along, backwards, &from_start, &from_end);
    span(to, along, backwards, &to_start, &to_end);
    if (to_start <= from_start + even_edge_tolerance || to_end <= from_end + even_edge_tolerance) return false;
    float from_low, from_high, to_low, to_high;
    span(from, !along, false, &from_low, &from_high);
    span(to, !along, false, &to_low, &to_high);
    float gap = fmaxf(to_start - from_end, 0);
    float across = fmaxf(to_low - from_high, from_low - to_high);
    *out = (distance){.in_line = across < -even_edge_tolerance,
                      .gap = gap,
                      .offset = fabsf((to_low + to_high) - (from_low + from_high)) / 2};
    if (out->in_line) return true;
    out->gap = hypotf(gap, fmaxf(across, 0));
    return to_start >= from_end - even_edge_tolerance;
}

// How far to is from from, whichever way it lies.
static distance measure_straight(cog_rect from, cog_rect to) {
    float gap_x = fmaxf(fmaxf(to.x - (from.x + from.w), from.x - (to.x + to.w)), 0);
    float gap_y = fmaxf(fmaxf(to.y - (from.y + from.h), from.y - (to.y + to.h)), 0);
    float middle_x = (to.x + to.w / 2) - (from.x + from.w / 2), middle_y = (to.y + to.h / 2) - (from.y + from.h / 2);
    return (distance){.gap = hypotf(gap_x, gap_y), .offset = hypotf(middle_x, middle_y)};
}

// Whether what lies at a is to be moved onto rather than what lies at b: what is in line rather than what is not,
// then what is nearer, and of two as near the one whose middle is.
static bool is_nearer(distance a, distance b) {
    if (a.in_line != b.in_line) return a.in_line;
    if (fabsf(a.gap - b.gap) > even_edge_tolerance) return a.gap < b.gap;
    return a.offset < b.offset - even_edge_tolerance;
}

// The navigable item nearest from, that way where directed, straight otherwise, but for the item at skip, the first of
// those as near: UINT32_MAX for none.
static uint32_t nearest(const ui_object *u, cog_rect from, bool directed, cog_ui_action action, uint32_t skip) {
    uint32_t found = UINT32_MAX;
    distance least = {};
    for (uint32_t i = 0; i < u->count; i++) {
        if (i == skip || !navigable(u, i)) continue;
        distance d;
        if (directed) {
            if (!measure_directed(from, window_rect(u, i), action, &d)) continue;
        } else {
            d = measure_straight(from, window_rect(u, i));
        }
        if (found == UINT32_MAX || is_nearer(d, least)) {
            found = i;
            least = d;
        }
    }
    return found;
}

// Whether the item at a draws before the one at b, by scene's order of roots, the topmost cameras that show them, the
// lower drawing first, then the tree, which the flat array is in; the other way where backwards.
static bool draws_before(const ui_object *u, uint32_t a, uint32_t b, bool backwards) {
    uint32_t first = ui_root_rank(u, u->items[a].root, nullptr), second = ui_root_rank(u, u->items[b].root, nullptr);
    bool before = first != second ? first > second : a < b;
    return before != backwards;
}

// The navigable item after the one at from, or before it where backwards, in the order the roots draw and the tree's,
// the first coming after the last: UINT32_MAX where there is no other.
static uint32_t following(const ui_object *u, uint32_t from, bool backwards) {
    uint32_t found = UINT32_MAX;
    bool found_wrapped = false;
    for (uint32_t i = 0; i < u->count; i++) {
        if (i == from || !navigable(u, i)) continue;
        bool wrapped = draws_before(u, i, from, backwards);
        if (found == UINT32_MAX ||
            (wrapped != found_wrapped ? found_wrapped : draws_before(u, i, found, backwards))) {
            found = i;
            found_wrapped = wrapped;
        }
    }
    return found;
}

// ---- telling and moving

// The position focus is told of on the item at i, or through sight where it is gone or no camera shows it: the
// pointer's, in its root's units.
static cog_vec2 pointer_in(const ui_object *u, uint32_t i, ui_sight sight) {
    if (i != UINT32_MAX) ui_root_rank(u, u->items[i].root, &sight);
    return ui_position_in(u, &sight, u->pointer.position);
}

// Tells of focus leaving what the game was last told has it and coming onto what has it, where they differ.
static void tell_moved(ui_object *u) {
    ui_focus *f = &u->focus;
    if (scene_same_entity(f->told, f->entity)) return;
    if (f->told.index) {
        uint32_t item = ui_find_item(u, f->told, f->told_item);
        ui_tell(u, f->told, COG_UI_FOCUS_OUT, 0, pointer_in(u, item, f->told_sight));
    }
    f->told = f->entity;
    if (!f->entity.index) return;
    f->told_item = ui_find_item(u, f->entity, f->item);
    if (f->told_item != UINT32_MAX) ui_root_rank(u, u->items[f->told_item].root, &f->told_sight);
    ui_tell(u, f->entity, COG_UI_FOCUS_IN, 0, pointer_in(u, f->told_item, f->told_sight));
}

// Lets go of what the gamepads hold, until it is held anew.
static void let_go(ui_focus *f) {
    for (uint32_t a = 0; a < COG_UI_ACTION_COUNT; a++) f->actions[a].live = false;
}

// Gives focus to the item at i, laid out in sight, UINT32_MAX for nothing.
static void place(ui_object *u, uint32_t i) {
    ui_focus *f = &u->focus;
    f->entity = i == UINT32_MAX ? (cog_entity){} : u->items[i].entity;
    f->item = i;
    f->placed = i != UINT32_MAX;
    if (f->placed) f->rect = window_rect(u, i);
    else let_go(f);
}

// Moves focus onto the item at i by navigation or a click, or off for UINT32_MAX as editing gives it back, telling of
// it at once, and brings what gets it into view. Editing another field ends first.
static void move_to(ui_object *u, uint32_t i) {
    ui_field_focus_moves(u, i);
    place(u, i);
    tell_moved(u);
    if (i != UINT32_MAX) cog_ui_scroll_into_view(u->handle, u->items[i].entity);
}

// The item navigation by action moves focus onto from the item at from: UINT32_MAX for none.
static uint32_t navigated(const ui_object *u, uint32_t from, cog_ui_action action) {
    if (action == COG_UI_ACTION_NEXT || action == COG_UI_ACTION_PREVIOUS)
        return following(u, from, action == COG_UI_ACTION_PREVIOUS);
    cog_entity entity = u->items[from].entity;
    const cog_ui_neighbours *named = cog_entity_read(u->world, entity, cog_ui_neighbours_component());
    if (named) {
        const cog_entity neighbours[] = {named->up, named->down, named->left, named->right};
        cog_entity neighbour = neighbours[action];
        // An element that names itself keeps focus, and one that cannot be moved onto names nothing.
        if (scene_same_entity(neighbour, entity)) return UINT32_MAX;
        uint32_t item = neighbour.index ? ui_find_item(u, neighbour, UINT32_MAX) : UINT32_MAX;
        if (item != UINT32_MAX && navigable(u, item)) return item;
    }
    return nearest(u, window_rect(u, from), true, action, from);
}

// ---- the press action's hold

// The centre of the item at i's box, in its root's units.
static cog_vec2 centre_of(const ui_object *u, uint32_t i) {
    cog_rect rect = u->items[i].box.rect;
    return (cog_vec2){rect.x + rect.w / 2, rect.y + rect.h / 2};
}

// Ends the press action's hold, lost without a release, telling its cancel.
static void cancel_press(ui_object *u) {
    ui_focus *f = &u->focus;
    ui_tell(u, f->press.entity, COG_UI_CANCEL, COG_MOUSE_LEFT, f->press_at);
    f->press.entity = (cog_entity){};
}

// The press action, now: a left press of what has focus at its centre, unless it is disabled or out of sight. One held
// already is cancelled first, and one soon after a click by the action on the same element counts on from that click.
static void press_focused(ui_object *u, double now) {
    ui_focus *f = &u->focus;
    uint32_t item = ui_find_item(u, f->entity, f->item);
    if (item == UINT32_MAX || !in_sight(u, item) || u->items[item].disabled) return;
    if (f->press.entity.index) cancel_press(u);
    // A press by the action comes between two of the pointer's, which then make no double click, as one of the
    // pointer's between two by the action does.
    bool clicked = f->clicked;
    f->clicked = false;
    u->pointer.clicked = false;
    float double_click_time = u->settings.double_click_time ? u->settings.double_click_time : default_double_click_time;
    f->press = (ui_hold){.entity = f->entity, .item = item, .button = COG_MOUSE_LEFT, .time = now, .clicks = 1};
    if (clicked && scene_same_entity(f->last_click.entity, f->entity) &&
        (float)(now - f->last_click.time) <= double_click_time)
        f->press.clicks = f->last_click.clicks + 1;
    f->press_at = centre_of(u, item);
    ui_tell(u, f->entity, COG_UI_DOWN, COG_MOUSE_LEFT, f->press_at);
}

// The press action's release: its up, and its click where its element still has focus and is not disabled, a double
// click the second of two.
static void release_press(ui_object *u) {
    ui_focus *f = &u->focus;
    if (!f->press.entity.index) return;
    ui_hold hold = f->press;
    f->press.entity = (cog_entity){};
    uint32_t item = ui_find_item(u, hold.entity, hold.item);
    if (item != UINT32_MAX) f->press_at = centre_of(u, item);
    ui_tell(u, hold.entity, COG_UI_UP, COG_MOUSE_LEFT, f->press_at);
    if (item == UINT32_MAX || u->items[item].disabled || !scene_same_entity(hold.entity, f->entity)) return;
    ui_tell(u, hold.entity, COG_UI_CLICK, COG_MOUSE_LEFT, f->press_at);
    if (hold.clicks % 2 == 0) ui_tell(u, hold.entity, COG_UI_DOUBLE_CLICK, COG_MOUSE_LEFT, f->press_at);
    f->last_click = hold;
    f->clicked = true;
    ui_field_focus_clicked(u, item, cog_hooks.clock());
}

// ---- the actions

bool ui_focus_shown(const ui_object *u) {
    return u->focus.entity.index && (u->focus.shown || u->settings.always_show_focus);
}

// action pressed, or repeated where repeat says, now, while something has focus, unless a field edited takes it. While
// the focused look is hidden, the first direction, next, previous or press only shows it, but on the field edited,
// whose caret shows where focus is.
static void act(ui_object *u, cog_ui_action action, bool repeat, double now) {
    ui_focus *f = &u->focus;
    if (ui_field_act(u, action, repeat)) return;
    if (!f->entity.index || action > COG_UI_ACTION_PRESS || (action == COG_UI_ACTION_PRESS && repeat)) return;
    bool shown = ui_focus_shown(u);
    f->shown = true;
    if (!shown && !ui_field_edits(u, f->entity)) return;
    if (action == COG_UI_ACTION_PRESS) {
        press_focused(u, now);
        return;
    }
    uint32_t from = ui_find_item(u, f->entity, f->item);
    uint32_t to = from == UINT32_MAX ? UINT32_MAX : navigated(u, from, action);
    if (to != UINT32_MAX) move_to(u, to);
}

void ui_focus_begin(ui_object *u) {
    ui_focus *f = &u->focus;
    tell_moved(u);
    f->taken = f->entity.index;
    if (!f->entity.index) let_go(f);
    if (!f->press.entity.index) return;
    uint32_t item = ui_find_item(u, f->press.entity, f->press.item);
    if (item == UINT32_MAX || !in_sight(u, item) || u->items[item].disabled) {
        cancel_press(u);
        return;
    }
    f->press.item = item;
    f->press_at = centre_of(u, item);
}

bool ui_binds_key(const cog_ui_binding *binding, uint16_t key) {
    for (uint32_t k = 0; k < 4; k++)
        if (binding->keys[k] == key) return true;
    return false;
}

void ui_focus_key(ui_object *u, const cog_input_event *event, double now) {
    if (event->key == COG_KEY_UNKNOWN) return;
    const cog_ui_binding *actions = u->focus.bindings.actions;
    for (uint32_t a = 0; a < COG_UI_ACTION_COUNT; a++) {
        if (!ui_binds_key(&actions[a], event->key)) continue;
        cog_ui_action action = a;
        // Shift held turns next into previous.
        if (action == COG_UI_ACTION_NEXT && event->modifiers & COG_MODIFIER_SHIFT) action = COG_UI_ACTION_PREVIOUS;
        switch (event->kind) {
        case COG_INPUT_KEY_PRESS:
        case COG_INPUT_KEY_REPEAT:
            act(u, action, event->kind == COG_INPUT_KEY_REPEAT, now);
            break;
        case COG_INPUT_KEY_RELEASE:
            if (action == COG_UI_ACTION_PRESS) release_press(u);
            break;
        case COG_INPUT_KEY_CANCEL:
            if (action == COG_UI_ACTION_PRESS && u->focus.press.entity.index) cancel_press(u);
            break;
        default:
            break;
        }
    }
}

// Whether a stick of stick's axes, x and y, is pushed past threshold the way of action, a direction.
static bool pushed(float x, float y, cog_ui_action action, float threshold) {
    switch (action) {
    case COG_UI_ACTION_UP: return y < -threshold;
    case COG_UI_ACTION_DOWN: return y > threshold;
    case COG_UI_ACTION_LEFT: return x < -threshold;
    case COG_UI_ACTION_RIGHT: return x > threshold;
    default: return false;
    }
}

// Whether the bound gamepads hold action, by a button or the move stick, and whether a button of it was pressed since
// the last update.
static void read_gamepads(const ui_object *u, cog_ui_action action, bool *down, bool *pressed) {
    const cog_ui_bindings *bindings = &u->focus.bindings;
    float threshold = u->settings.stick_threshold ? u->settings.stick_threshold : default_stick_threshold;
    *down = *pressed = false;
    for (uint32_t slot = 0; slot < COG_GAMEPAD_COUNT; slot++) {
        if (bindings->gamepad != COG_UI_ANY_GAMEPAD && bindings->gamepad != slot) continue;
        if (!cog_is_gamepad_connected(slot)) continue;
        for (uint32_t button = 0; button < COG_GAMEPAD_BUTTON_COUNT; button++) {
            if (!(bindings->actions[action].buttons & 1u << button)) continue;
            *down |= cog_is_gamepad_button_down(slot, button);
            *pressed |= cog_is_gamepad_button_pressed(slot, button);
        }
        if (bindings->move_stick == COG_UI_STICK_NONE) continue;
        bool left = bindings->move_stick == COG_UI_STICK_LEFT;
        float x = cog_gamepad_get_axis(slot, left ? COG_GAMEPAD_LEFT_X : COG_GAMEPAD_RIGHT_X);
        float y = cog_gamepad_get_axis(slot, left ? COG_GAMEPAD_LEFT_Y : COG_GAMEPAD_RIGHT_Y);
        *down |= pushed(x, y, action, threshold);
    }
}

void ui_focus_end(ui_object *u, double now) {
    ui_focus *f = &u->focus;
    float delay = u->settings.focus_repeat_delay ? u->settings.focus_repeat_delay : default_delay;
    float interval = u->settings.focus_repeat_interval ? u->settings.focus_repeat_interval : default_interval;
    for (uint32_t a = 0; a < COG_UI_ACTION_COUNT; a++) {
        ui_action_hold *hold = &f->actions[a];
        bool down, pressed;
        read_gamepads(u, a, &down, &pressed);
        if (hold->held && !down) {
            hold->held = false;
            if (a == COG_UI_ACTION_PRESS && hold->live) release_press(u);
        } else if (!hold->held && (down || pressed)) {
            // Pressed, and released already where it is not down: a tap between two updates.
            *hold = (ui_action_hold){.held = down, .live = f->entity.index || u->editing.entity.index,
                                     .due = now + delay};
            if (hold->live) act(u, a, false, now);
            if (!down && a == COG_UI_ACTION_PRESS && hold->live) release_press(u);
        } else if (hold->held && hold->live && a != COG_UI_ACTION_PRESS && a != COG_UI_ACTION_DISMISS &&
                   now >= hold->due - repeat_tolerance) {
            // Once an update at most: what a long update missed is not made up for.
            act(u, a, true, now);
            hold->due += interval;
            if (now >= hold->due - repeat_tolerance) hold->due = now + interval;
        }
    }
    f->taken |= f->entity.index != 0;
}

void ui_focus_clicked(ui_object *u, uint32_t item) {
    if ((u->focus.entity.index || u->items[item].field) && navigable(u, item) &&
        !scene_same_entity(u->focus.entity, u->items[item].entity))
        move_to(u, item);
}

void ui_focus_move(ui_object *u, uint32_t i) {
    move_to(u, i);
}

void ui_focus_place(ui_object *u, uint32_t i) {
    place(u, i);
}

bool ui_focus_can_keep(const ui_object *u, uint32_t i) {
    return in_sight(u, i);
}

void ui_focus_settle(ui_object *u) {
    ui_focus *f = &u->focus;
    if (!f->entity.index) return;
    uint32_t item = ui_find_item(u, f->entity, f->item);
    if (item != UINT32_MAX && in_sight(u, item)) {
        place(u, item);
        return;
    }
    place(u, f->placed ? nearest(u, f->rect, false, COG_UI_ACTION_UP, UINT32_MAX) : UINT32_MAX);
}

// ---- the calls

void cog_ui_focus(cog_ui id, cog_entity entity) {
    ui_object *u = ui_usable(id, __func__);
    if (!u) return;
    if (!entity.index) {
        place(u, UINT32_MAX);
        return;
    }
    const cog_ui_element *element = cog_entity_read(u->world, entity, cog_ui_element_component());
    if (!element ||
        !(element->flags & COG_UI_FOCUSABLE || cog_entity_read(u->world, entity, cog_ui_field_component()))) {
        cog_fail_at_call(__func__, "entity %u is no element with COG_UI_FOCUSABLE, or field", entity.index);
        return;
    }
    // Placed where the last layout has it in sight; otherwise the next cog_ui_update places it, or clears it.
    uint32_t item = ui_find_item(u, entity, UINT32_MAX);
    if (item != UINT32_MAX && in_sight(u, item)) {
        place(u, item);
        return;
    }
    u->focus.entity = entity;
    u->focus.item = UINT32_MAX;
    u->focus.placed = false;
}

cog_entity cog_ui_get_focus(cog_ui id) {
    ui_object *u = ui_usable(id, __func__);
    return u ? u->focus.entity : (cog_entity){};
}

bool cog_ui_is_navigation_taken(cog_ui id) {
    ui_object *u = ui_usable(id, __func__);
    return u && u->focus.taken;
}

bool cog_ui_is_focus_shown(cog_ui id) {
    ui_object *u = ui_usable(id, __func__);
    return u && ui_focus_shown(u);
}

cog_ui_bindings cog_ui_get_bindings(cog_ui id) {
    ui_object *u = ui_usable(id, __func__);
    return u ? u->focus.bindings : (cog_ui_bindings){};
}

void cog_ui_set_bindings(cog_ui id, const cog_ui_bindings *bindings) {
    ui_object *u = ui_usable(id, __func__);
    if (!u) return;
    if (!bindings) {
        cog_fail_at_call(__func__, "bindings is NULL");
        return;
    }
    for (uint32_t a = 0; a < COG_UI_ACTION_COUNT; a++) {
        const cog_ui_binding *binding = &bindings->actions[a];
        for (uint32_t k = 0; k < 4; k++) {
            if (binding->keys[k] < COG_KEY_COUNT) continue;
            cog_fail_at_call(__func__, "action %u binds key %u, past cog_key's", a, binding->keys[k]);
            return;
        }
        if (binding->buttons >> COG_GAMEPAD_BUTTON_COUNT) {
            cog_fail_at_call(__func__, "action %u binds buttons 0x%x, past cog_gamepad_button's", a, binding->buttons);
            return;
        }
    }
    if (bindings->move_stick > COG_UI_STICK_RIGHT || bindings->scroll_stick > COG_UI_STICK_RIGHT) {
        cog_fail_at_call(__func__, "a stick of %u: each is COG_UI_STICK_NONE, _LEFT or _RIGHT",
                         bindings->move_stick > COG_UI_STICK_RIGHT ? bindings->move_stick : bindings->scroll_stick);
        return;
    }
    if (bindings->gamepad != COG_UI_ANY_GAMEPAD && bindings->gamepad >= COG_GAMEPAD_COUNT) {
        cog_fail_at_call(__func__, "gamepad %u: a slot, or COG_UI_ANY_GAMEPAD", bindings->gamepad);
        return;
    }
    u->focus.bindings = *bindings;
}
