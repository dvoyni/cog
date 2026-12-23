// Focus (api.md, ui; architecture.md, UI, Focus): one element of the object's has it; ui's bindings move it, by
// direction over the laid-out rectangles or in tree order, and press what has it, and the focused look shows while they
// were the last input used.
//
// Go's rules at 6986f91c (libs/ui/directeddistance.go, placedtrees.go and the plugin's navigation input), with entities
// in place of its IDs and one window: a direction goes to the nearest focusable element that way, those in line first,
// next and previous in the order the roots draw, wrapping. Keys come in the update's ordered events, repeating on the
// system's timing; gamepads' buttons and sticks are read once an update, repeating on ui's. What the game or a layout
// does to focus is told first at the next ui_api->input, as the difference between what the game was last told has
// focus and what has it.
//
// Focus keepers, dismissing, adjusting and scrolling by the bindings are Go's (libs/ui/focuskeeper.go,
// settledfocus.go, windowfocus.go and interface.go's navigate, dismiss, scrollAroundFocus and scrollByPage): the
// keepers are settled as each ui_api->update lays the tree out, and the game's ui_api->focus of an element outside the
// innermost says what has focus once the keepers it is outside go, as Go's requests did.

#include "core/api.h"
#include "ecs/api.h"
#include "platform/api.h"
#include "scene/api.h"
#include "ui/builtin/ui.h"
#include "cog.h"

#include <math.h>
#include <string.h>

// Go's defaults: a held gamepad action's repeat delay and interval in seconds, the stick's threshold, the double-click
// time in seconds, as the pointer's, and the units a second the scroll stick scrolls at its end.
static const float default_delay = 0.4f, default_interval = 0.1f, default_stick_threshold = 0.5f,
                   default_double_click_time = 0.5f, default_stick_scroll_speed = 800;

static const uint32_t adjustable_along[2] = {COG_UI_ADJUSTABLE_X, COG_UI_ADJUSTABLE_Y};

// How far apart, in window pixels, two edges that layout put at one place may lie, as arithmetic leaves them: Go's.
static const float even_edge_tolerance = 0.05f;

// How early a hold's repeat may come, in seconds, so a time a whole number of steps long is reached in the step it
// ends, however the float settings round.
static const double repeat_tolerance = 1e-6;

void ui_focus_init(ui_focus_state *f) {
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

// Whether the item at i is laid out where the window's pointer reaches it, through a camera drawing into the window
// that shows its root, a free root's included.
static bool shows(const ui_object *u, uint32_t i) {
    return !u->items[i].left_out && ui_root_rank(u, u->items[i].root, nullptr) != UINT32_MAX;
}

// Whether the item at i can keep focus: a focusable element that shows.
static bool in_sight(const ui_object *u, uint32_t i) {
    return u->items[i].flags & COG_UI_FOCUSABLE && shows(u, i);
}

// The item of the innermost focus keeper, UINT32_MAX for none: one laid out in sight since the last ui_api->update.
static uint32_t innermost(const ui_object *u) {
    const ui_focus_state *f = &u->focus;
    return f->keeper_count ? f->keepers[f->keeper_count - 1].item : UINT32_MAX;
}

// Whether the item at i lies inside the one at around, not itself; true of every item where around is UINT32_MAX.
static bool inside(const ui_object *u, uint32_t i, uint32_t around) {
    return around == UINT32_MAX || (i > around && i < around + u->items[around].length);
}

// Whether navigation can move onto the item at i: one in sight, not disabled, and inside the innermost keeper.
static bool navigable(const ui_object *u, uint32_t i) {
    return in_sight(u, i) && !u->items[i].disabled && inside(u, i, innermost(u));
}

// Whether the item at i, which has focus, shows as having it: in sight, or the innermost keeper itself, which has focus
// with nothing inside to have it.
static bool holds_focus(const ui_object *u, uint32_t i) {
    return in_sight(u, i) || (i != UINT32_MAX && i == innermost(u));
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
    ui_focus_state *f = &u->focus;
    if (cog_entity_equal(f->told, f->entity)) return;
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
static void let_go(ui_focus_state *f) {
    for (uint32_t a = 0; a < COG_UI_ACTION_COUNT; a++) f->actions[a].live = false;
}

// Gives focus to the item at i, laid out in sight, UINT32_MAX for nothing.
static void place(ui_object *u, uint32_t i) {
    ui_focus_state *f = &u->focus;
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
    if (i != UINT32_MAX) ui_scroll_into_view(u->handle, u->items[i].entity);
}

// The item navigation by action moves focus onto from the item at from: UINT32_MAX for none.
static uint32_t navigated(const ui_object *u, uint32_t from, cog_ui_action action) {
    if (action == COG_UI_ACTION_NEXT || action == COG_UI_ACTION_PREVIOUS)
        return following(u, from, action == COG_UI_ACTION_PREVIOUS);
    cog_entity entity = u->items[from].entity;
    const cog_ui_neighbours *named = ecs_api->entity_read(u->world, entity, ui_neighbours_component());
    if (named) {
        const cog_entity neighbours[] = {named->up, named->down, named->left, named->right};
        cog_entity neighbour = neighbours[action];
        // An element that names itself keeps focus, and one that cannot be moved onto names nothing.
        if (cog_entity_equal(neighbour, entity)) return UINT32_MAX;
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
    ui_focus_state *f = &u->focus;
    ui_tell(u, f->press.entity, COG_UI_CANCEL, COG_MOUSE_LEFT, f->press_at);
    f->press.entity = (cog_entity){};
}

// The press action, now: a left press of what has focus at its centre, unless it is disabled or out of sight. One held
// already is cancelled first, and one soon after a click by the action on the same element counts on from that click.
static void press_focused(ui_object *u, double now) {
    ui_focus_state *f = &u->focus;
    uint32_t item = ui_find_item(u, f->entity, f->item);
    if (item == UINT32_MAX || !holds_focus(u, item) || u->items[item].disabled) return;
    if (f->press.entity.index) cancel_press(u);
    // A press by the action comes between two of the pointer's, which then make no double click, as one of the
    // pointer's between two by the action does.
    bool clicked = f->clicked;
    f->clicked = false;
    u->pointer.clicked = false;
    float double_click_time = u->settings.double_click_time ? u->settings.double_click_time : default_double_click_time;
    f->press = (ui_hold){.entity = f->entity, .item = item, .button = COG_MOUSE_LEFT, .time = now, .clicks = 1};
    if (clicked && cog_entity_equal(f->last_click.entity, f->entity) &&
        (float)(now - f->last_click.time) <= double_click_time)
        f->press.clicks = f->last_click.clicks + 1;
    f->press_at = centre_of(u, item);
    ui_tell(u, f->entity, COG_UI_DOWN, COG_MOUSE_LEFT, f->press_at);
}

// The press action's release: its up, and its click where its element still has focus and is not disabled, a double
// click the second of two.
static void release_press(ui_object *u) {
    ui_focus_state *f = &u->focus;
    if (!f->press.entity.index) return;
    ui_hold hold = f->press;
    f->press.entity = (cog_entity){};
    uint32_t item = ui_find_item(u, hold.entity, hold.item);
    if (item != UINT32_MAX) f->press_at = centre_of(u, item);
    ui_tell(u, hold.entity, COG_UI_UP, COG_MOUSE_LEFT, f->press_at);
    if (item == UINT32_MAX || u->items[item].disabled || !cog_entity_equal(hold.entity, f->entity)) return;
    ui_tell(u, hold.entity, COG_UI_CLICK, COG_MOUSE_LEFT, f->press_at);
    if (hold.clicks % 2 == 0) ui_tell(u, hold.entity, COG_UI_DOUBLE_CLICK, COG_MOUSE_LEFT, f->press_at);
    f->last_click = hold;
    f->clicked = true;
    ui_field_focus_clicked(u, item, platform_api->loop_time());
}

// ---- the actions

bool ui_focus_shown(const ui_object *u) {
    return u->focus.entity.index && (u->focus.shown || u->settings.always_show_focus);
}

// ---- dismissing, adjusting and scrolling

// Tells the innermost keeper, unless there is none or it is disabled, of its dismissal, at the pointer.
static void dismiss(ui_object *u) {
    uint32_t keeper = innermost(u);
    if (keeper == UINT32_MAX || u->items[keeper].disabled) return;
    ui_tell(u, u->items[keeper].entity, COG_UI_DISMISS, 0, pointer_in(u, keeper, (ui_sight){}));
}

// The item of what has focus where it shows as having it, UINT32_MAX otherwise.
static uint32_t shown_focus(const ui_object *u) {
    uint32_t item = ui_find_item(u, u->focus.entity, u->focus.item);
    return item != UINT32_MAX && holds_focus(u, item) ? item : UINT32_MAX;
}

// The innermost scroll area around the item at i, itself included, that the player can scroll along axis: not
// disabled, with a range along it. UINT32_MAX for none.
static uint32_t movable_area(const ui_object *u, uint32_t i, uint8_t axis) {
    for (; i != UINT32_MAX; i = u->parents[i]) {
        const ui_item *item = &u->items[i];
        if (item->flags & UI_SCROLLS && !item->disabled && (axis ? item->range.y : item->range.x) > 0) return i;
    }
    return UINT32_MAX;
}

// Has the item at i, which has focus and is not disabled, scrolled a step along axis, backwards towards its start
// where backwards says, where it is a scroll area with somewhere to go that way and nothing inside navigation could
// move onto: whether it was.
static bool scroll_focused(ui_object *u, uint32_t i, uint8_t axis, bool backwards) {
    if (!(u->items[i].flags & UI_SCROLLS)) return false;
    for (uint32_t j = i + 1; j < i + u->items[i].length; j++)
        if (navigable(u, j)) return false;
    float step = ui_scroll_step(u);
    return ui_scroll_by(u, i, axis, backwards ? -step : step, true);
}

// Glides the area around what has focus by a page, its content box's length, along Y, or along X where none around
// scrolls along Y; backwards towards its start where backwards says.
static void page(ui_object *u, bool backwards) {
    uint32_t from = shown_focus(u);
    if (from == UINT32_MAX) return;
    for (uint8_t axis = 2; axis-- > 0;) {
        uint32_t area = movable_area(u, from, axis);
        if (area == UINT32_MAX) continue;
        cog_rect visible = u->items[area].box.content;
        float length = axis ? visible.h : visible.w;
        ui_scroll_by(u, area, axis, backwards ? -length : length, true);
        return;
    }
}

// Has the direction action adjust or scroll what has focus, at item, where it is adjustable or a scroll area along its
// axis: whether it did.
static bool adjust_or_scroll(ui_object *u, uint32_t item, cog_ui_action action) {
    if (!holds_focus(u, item) || u->items[item].disabled) return false;
    uint8_t axis = action == COG_UI_ACTION_UP || action == COG_UI_ACTION_DOWN;
    bool backwards = action == COG_UI_ACTION_UP || action == COG_UI_ACTION_LEFT;
    if (!(u->items[item].flags & adjustable_along[axis])) return scroll_focused(u, item, axis, backwards);
    cog_vec2 *moved = &ui_tell(u, u->items[item].entity, COG_UI_ADJUST, 0, pointer_in(u, item, (ui_sight){}))->moved;
    *(axis ? &moved->y : &moved->x) = backwards ? -1 : 1;
    return true;
}

// How far a stick at value along an axis, 1 its end, is pushed past threshold, as a share of the way from there to the
// end, negative the other way: 0 at the threshold and within it.
static float pushed_past(float value, float threshold) {
    if (value > threshold) return (value - threshold) / (1 - threshold);
    if (value < -threshold) return (value + threshold) / (1 - threshold);
    return 0;
}

// Has the scroll stick, pushed past the threshold on any bound gamepad, the one pushed furthest along each axis, move
// the area around what has focus at once by the time passed since the last ui_api->input, showing the focused look.
static void scroll_by_stick(ui_object *u) {
    ui_focus_state *f = &u->focus;
    const cog_ui_bindings *bindings = &f->bindings;
    if (!f->entity.index || bindings->scroll_stick == COG_UI_STICK_NONE) return;
    float threshold = u->settings.stick_threshold ? u->settings.stick_threshold : default_stick_threshold;
    bool left = bindings->scroll_stick == COG_UI_STICK_LEFT;
    float push[2] = {};
    for (uint32_t slot = 0; slot < COG_GAMEPAD_COUNT; slot++) {
        if (bindings->gamepad != COG_UI_ANY_GAMEPAD && bindings->gamepad != slot) continue;
        if (!platform_api->is_gamepad_connected(slot)) continue;
        const float values[2] = {platform_api->gamepad_get_axis(slot, left ? COG_GAMEPAD_LEFT_X : COG_GAMEPAD_RIGHT_X),
                                 platform_api->gamepad_get_axis(slot, left ? COG_GAMEPAD_LEFT_Y : COG_GAMEPAD_RIGHT_Y)};
        for (uint8_t axis = 0; axis < 2; axis++) {
            float value = pushed_past(values[axis], threshold);
            if (fabsf(value) > fabsf(push[axis])) push[axis] = value;
        }
    }
    if (!push[0] && !push[1]) return;
    f->shown = true;
    uint32_t from = shown_focus(u);
    if (from == UINT32_MAX) return;
    float speed = u->settings.stick_scroll_speed ? u->settings.stick_scroll_speed : default_stick_scroll_speed;
    for (uint8_t axis = 0; axis < 2; axis++) {
        uint32_t area = push[axis] ? movable_area(u, from, axis) : UINT32_MAX;
        if (area != UINT32_MAX) ui_scroll_by(u, area, axis, push[axis] * speed * f->passed, false);
    }
}

// action pressed, or repeated where repeat says, now, while something has focus, unless a field edited takes it. While
// the focused look is hidden, the first direction, next, previous or press only shows it and brings what has focus into
// view, but on the field edited, whose caret shows where focus is; dismissing and the pages act at once. Press and
// dismiss act on no repeat.
static void act(ui_object *u, cog_ui_action action, bool repeat, double now) {
    ui_focus_state *f = &u->focus;
    if (ui_field_act(u, action, repeat)) return;
    if (!f->entity.index || (repeat && (action == COG_UI_ACTION_PRESS || action == COG_UI_ACTION_DISMISS))) return;
    if (action == COG_UI_ACTION_DISMISS) {
        // With no keeper, cancel is the game's, and shows nothing.
        if (!f->keeper_count) return;
        f->shown = true;
        dismiss(u);
        return;
    }
    bool shown = ui_focus_shown(u);
    f->shown = true;
    if (action == COG_UI_ACTION_PAGE_UP || action == COG_UI_ACTION_PAGE_DOWN) {
        page(u, action == COG_UI_ACTION_PAGE_UP);
        return;
    }
    if (!shown && !ui_field_edits(u, f->entity)) {
        ui_scroll_into_view(u->handle, f->entity);
        return;
    }
    if (action == COG_UI_ACTION_PRESS) {
        press_focused(u, now);
        return;
    }
    uint32_t from = ui_find_item(u, f->entity, f->item);
    if (from == UINT32_MAX) return;
    if (action <= COG_UI_ACTION_RIGHT && adjust_or_scroll(u, from, action)) return;
    uint32_t to = navigated(u, from, action);
    if (to != UINT32_MAX) move_to(u, to);
}

void ui_focus_begin(ui_object *u, double now) {
    ui_focus_state *f = &u->focus;
    f->passed = u->timed ? (float)(now - u->time) : 0;
    tell_moved(u);
    for (; f->dismissals; f->dismissals--) dismiss(u);
    f->taken = f->entity.index;
    if (!f->entity.index) let_go(f);
    if (!f->press.entity.index) return;
    uint32_t item = ui_find_item(u, f->press.entity, f->press.item);
    if (item == UINT32_MAX || !holds_focus(u, item) || u->items[item].disabled) {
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

// Whether the bound gamepads hold action, by a button or the move stick, whether a button of it was pressed since the
// last update, and whether one was both released and pressed since, a press made anew.
static void read_gamepads(const ui_object *u, cog_ui_action action, bool *down, bool *pressed, bool *again) {
    const cog_ui_bindings *bindings = &u->focus.bindings;
    float threshold = u->settings.stick_threshold ? u->settings.stick_threshold : default_stick_threshold;
    *down = *pressed = *again = false;
    for (uint32_t slot = 0; slot < COG_GAMEPAD_COUNT; slot++) {
        if (bindings->gamepad != COG_UI_ANY_GAMEPAD && bindings->gamepad != slot) continue;
        if (!platform_api->is_gamepad_connected(slot)) continue;
        for (uint32_t button = 0; button < COG_GAMEPAD_BUTTON_COUNT; button++) {
            if (!(bindings->actions[action].buttons & 1u << button)) continue;
            *down |= platform_api->is_gamepad_button_down(slot, button);
            bool button_pressed = platform_api->is_gamepad_button_pressed(slot, button);
            *pressed |= button_pressed;
            *again |= button_pressed && platform_api->is_gamepad_button_released(slot, button);
        }
        if (bindings->move_stick == COG_UI_STICK_NONE) continue;
        bool left = bindings->move_stick == COG_UI_STICK_LEFT;
        float x = platform_api->gamepad_get_axis(slot, left ? COG_GAMEPAD_LEFT_X : COG_GAMEPAD_RIGHT_X);
        float y = platform_api->gamepad_get_axis(slot, left ? COG_GAMEPAD_LEFT_Y : COG_GAMEPAD_RIGHT_Y);
        *down |= pushed(x, y, action, threshold);
    }
}

void ui_focus_end(ui_object *u, double now) {
    ui_focus_state *f = &u->focus;
    float delay = u->settings.focus_repeat_delay ? u->settings.focus_repeat_delay : default_delay;
    float interval = u->settings.focus_repeat_interval ? u->settings.focus_repeat_interval : default_interval;
    for (uint32_t a = 0; a < COG_UI_ACTION_COUNT; a++) {
        ui_action_hold *hold = &f->actions[a];
        bool down, pressed, again;
        read_gamepads(u, a, &down, &pressed, &again);
        // A press made anew lets go of the hold first.
        if (hold->held && (!down || again)) {
            hold->held = false;
            if (a == COG_UI_ACTION_PRESS && hold->live) release_press(u);
        }
        if (!hold->held && (down || pressed)) {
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
    scroll_by_stick(u);
    f->taken |= f->entity.index != 0;
}

void ui_focus_clicked(ui_object *u, uint32_t item) {
    if ((u->focus.entity.index || u->items[item].field) && navigable(u, item) &&
        !cog_entity_equal(u->focus.entity, u->items[item].entity))
        move_to(u, item);
}

void ui_focus_move(ui_object *u, uint32_t i) {
    move_to(u, i);
}

void ui_focus_place(ui_object *u, uint32_t i) {
    place(u, i);
}

bool ui_focus_can_keep(const ui_object *u, uint32_t i) {
    return in_sight(u, i) && inside(u, i, innermost(u));
}

// ---- focus keepers

// The item at i as what has focus, or has it again once a keeper goes.
static ui_followed followed_at(const ui_object *u, uint32_t i) {
    return (ui_followed){.entity = u->items[i].entity, .item = i, .rect = window_rect(u, i), .placed = true};
}

// What has focus outside the keepers from the index'th on: what the first of them gives it back to, or where there is
// none, what has it.
static ui_followed outside_of(const ui_focus_state *f, uint32_t index) {
    if (index < f->keeper_count) return f->keepers[index].earlier;
    return (ui_followed){.entity = f->entity, .item = f->item, .rect = f->rect, .placed = f->placed};
}

// Has followed have focus outside the keepers from the index'th on, as outside_of reads it.
static void set_outside(ui_focus_state *f, uint32_t index, ui_followed followed) {
    if (index < f->keeper_count) {
        f->keepers[index].earlier = followed;
        return;
    }
    f->entity = followed.entity;
    f->item = followed.item;
    f->rect = followed.rect;
    f->placed = followed.placed;
}

// Whether the item at i keeps focus inside it: one with the flag that shows.
static bool keeps(const ui_object *u, uint32_t i) {
    return u->items[i].flags & COG_UI_KEEP_FOCUS_INSIDE && shows(u, i);
}

// The index among the keepers of entity's, the keepers' count for none.
static uint32_t keeper_of(const ui_focus_state *f, cog_entity entity) {
    uint32_t k = 0;
    while (k < f->keeper_count && !cog_entity_equal(f->keepers[k].entity, entity)) k++;
    return k;
}

// Brings the keepers in step with the flat array, just laid out: one that went gives focus back to what had it as it
// took it, or has the keeper inside it give that back, and one that appeared goes inside those it is in and outside
// those inside it, the later in the array inside of two, taking what had focus outside it, unless the game focused
// something inside it since the last layout, which keeps focus, as Go met the game's requests once the keepers settled:
// the keeper then gives back what had focus before the game asked. Whether one that appeared took focus.
static bool settle_keepers(ui_object *u) {
    ui_focus_state *f = &u->focus;
    for (uint32_t k = 0; k < f->keeper_count;) {
        ui_keeper *keeper = &f->keepers[k];
        uint32_t item = ui_find_item(u, keeper->entity, keeper->item);
        if (item != UINT32_MAX && keeps(u, item)) {
            keeper->item = item;
            k++;
            continue;
        }
        ui_followed earlier = keeper->earlier;
        f->keeper_count--;
        memmove(keeper, keeper + 1, (f->keeper_count - k) * sizeof *keeper);
        set_outside(f, k, earlier);
    }
    bool taken = false;
    for (uint32_t i = 0; i < u->count; i++) {
        if (!keeps(u, i) || keeper_of(f, u->items[i].entity) < f->keeper_count) continue;
        uint32_t at = 0;
        while (at < f->keeper_count && !inside(u, f->keepers[at].item, i)) at++;
        ui_followed earlier = outside_of(f, at);
        uint32_t focused = at == f->keeper_count ? ui_find_item(u, f->entity, f->item) : UINT32_MAX;
        if (f->asked && focused != UINT32_MAX && inside(u, focused, i)) {
            earlier = f->asked_from;
        } else {
            set_outside(f, at, followed_at(u, i));
            taken |= at == f->keeper_count;
        }
        f->keepers = ui_grow(f->keepers, &f->keeper_capacity, f->keeper_count + 1, sizeof *f->keepers);
        memmove(&f->keepers[at + 1], &f->keepers[at], (f->keeper_count - at) * sizeof *f->keepers);
        f->keepers[at] = (ui_keeper){.entity = u->items[i].entity, .item = i, .earlier = earlier};
        f->keeper_count++;
    }
    return taken;
}

// What inside the keeper at keeper has focus first: of what navigation can move onto, the first with
// COG_UI_FOCUS_FIRST, else the first of all, in the tree's order; the keeper itself where there is none.
static uint32_t first_inside(const ui_object *u, uint32_t keeper) {
    uint32_t first = keeper;
    for (uint32_t i = keeper + 1; i < keeper + u->items[keeper].length; i++) {
        if (!navigable(u, i)) continue;
        if (u->items[i].flags & COG_UI_FOCUS_FIRST) return i;
        if (first == keeper) first = i;
    }
    return first;
}

void ui_focus_settle(ui_object *u) {
    ui_focus_state *f = &u->focus;
    bool taken = settle_keepers(u);
    f->asked = false;
    if (!f->entity.index) return;
    uint32_t keeper = innermost(u);
    uint32_t item = ui_find_item(u, f->entity, f->item);
    if (item != UINT32_MAX && in_sight(u, item) && inside(u, item, keeper)) {
        place(u, item);
    } else {
        // A keeper that has focus passes it to the first inside, not the nearest.
        bool on_keeper = keeper != UINT32_MAX && cog_entity_equal(f->entity, u->items[keeper].entity);
        uint32_t to = f->placed && !on_keeper ? nearest(u, f->rect, false, COG_UI_ACTION_UP, UINT32_MAX) : UINT32_MAX;
        if (to == UINT32_MAX && keeper != UINT32_MAX) to = first_inside(u, keeper);
        place(u, to);
    }
    if (taken && f->entity.index) ui_scroll_into_view(u->handle, f->entity);
}

// Whether entity is keeper or inside it, by the world's nodes.
static bool kept_by(cog_world world, cog_entity entity, cog_entity keeper) {
    while (entity.index && !cog_entity_equal(entity, keeper)) {
        const cog_node *node = ecs_api->entity_read(world, entity, ui_scene.node);
        entity = node ? node->parent : (cog_entity){};
    }
    return entity.index != 0;
}

// ---- the calls

void ui_focus(cog_ui id, cog_entity entity) {
    ui_object *u = ui_usable(id, "ui_api->focus");
    if (!u) return;
    if (entity.index) {
        const cog_ui_element *element = ecs_api->entity_read(u->world, entity, ui_element_component());
        if (!element ||
            !(element->flags & COG_UI_FOCUSABLE || ecs_api->entity_read(u->world, entity, ui_field_component()))) {
            core_api->fail_at_call("ui_api->focus", "entity %u is no element with COG_UI_FOCUSABLE, or field", entity.index);
            return;
        }
    }
    // Placed where the last layout has it in sight; otherwise the next ui_api->update places it, or clears it.
    ui_focus_state *f = &u->focus;
    uint32_t item = entity.index ? ui_find_item(u, entity, UINT32_MAX) : UINT32_MAX;
    ui_followed followed = {.entity = entity, .item = UINT32_MAX};
    if (item != UINT32_MAX && in_sight(u, item)) followed = followed_at(u, item);
    // Outside a keeper it has focus once the keeper goes.
    uint32_t k = f->keeper_count;
    while (k > 0 && !(entity.index && kept_by(u->world, entity, f->keepers[k - 1].entity))) k--;
    if (!f->asked) {
        f->asked_from = outside_of(f, k);
        f->asked = true;
    }
    set_outside(f, k, followed);
    if (!f->entity.index) let_go(f);
}

cog_entity ui_get_focus(cog_ui id) {
    ui_object *u = ui_usable(id, "ui_api->get_focus");
    return u ? u->focus.entity : (cog_entity){};
}

bool ui_is_navigation_taken(cog_ui id) {
    ui_object *u = ui_usable(id, "ui_api->is_navigation_taken");
    return u && u->focus.taken;
}

bool ui_is_focus_shown(cog_ui id) {
    ui_object *u = ui_usable(id, "ui_api->is_focus_shown");
    return u && ui_focus_shown(u);
}

bool ui_dismiss(cog_ui id) {
    ui_object *u = ui_usable(id, "ui_api->dismiss");
    if (!u || !u->focus.keeper_count) return false;
    u->focus.dismissals++;
    return true;
}

cog_ui_bindings ui_get_bindings(cog_ui id) {
    ui_object *u = ui_usable(id, "ui_api->get_bindings");
    return u ? u->focus.bindings : (cog_ui_bindings){};
}

void ui_set_bindings(cog_ui id, const cog_ui_bindings *bindings) {
    ui_object *u = ui_usable(id, "ui_api->set_bindings");
    if (!u) return;
    if (!bindings) {
        core_api->fail_at_call("ui_api->set_bindings", "bindings is NULL");
        return;
    }
    for (uint32_t a = 0; a < COG_UI_ACTION_COUNT; a++) {
        const cog_ui_binding *binding = &bindings->actions[a];
        for (uint32_t k = 0; k < 4; k++) {
            if (binding->keys[k] < COG_KEY_COUNT) continue;
            core_api->fail_at_call("ui_api->set_bindings", "action %u binds key %u, past cog_key's", a, binding->keys[k]);
            return;
        }
        if (binding->buttons >> COG_GAMEPAD_BUTTON_COUNT) {
            core_api->fail_at_call("ui_api->set_bindings", "action %u binds buttons 0x%x, past cog_gamepad_button's", a, binding->buttons);
            return;
        }
    }
    if (bindings->move_stick > COG_UI_STICK_RIGHT || bindings->scroll_stick > COG_UI_STICK_RIGHT) {
        core_api->fail_at_call("ui_api->set_bindings", "a stick of %u: each is COG_UI_STICK_NONE, _LEFT or _RIGHT",
                         bindings->move_stick > COG_UI_STICK_RIGHT ? bindings->move_stick : bindings->scroll_stick);
        return;
    }
    if (bindings->gamepad != COG_UI_ANY_GAMEPAD && bindings->gamepad >= COG_GAMEPAD_COUNT) {
        core_api->fail_at_call("ui_api->set_bindings", "gamepad %u: a slot, or COG_UI_ANY_GAMEPAD", bindings->gamepad);
        return;
    }
    u->focus.bindings = *bindings;
}
