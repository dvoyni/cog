// The input snapshot, shared by every system: the main thread records keys, mouse buttons, the mouse, typed text and
// touches and gamepads as each system's translation and gamepad backend see them, and each update takes the snapshot it
// reads as it starts, which the getters read from any thread, unchanged until the next update starts (api.md, Input;
// architecture.md, Input; base.h).
//
// Down is a key's or button's state when the snapshot was taken; pressed, released and repeated, the mouse's delta and
// wheel, and the text add up since the snapshot before, so a tap between two updates reads pressed and released but
// not down. The layout's labels are recorded whole and read from the snapshot too, so a label stays as it is until the
// next update. Both states are under one lock: the main thread holds it only to record one piece of input.
//
// A finger is recorded from its down until the snapshot after its up, so the snapshot lists it once lifted, and is
// known by the system's id only while down: a down with that id afterwards is a new finger, with an id of cog's own.
// The first finger, one that goes down while no other is down, drives the mouse until it lifts, unless that is off.
//
// Beside the snapshot, the pointer's presses, releases, moves and cancels, the keys' presses, repeats and releases,
// typed text and the wheel's turns are recorded in the order they happen, each with the modifiers the recorded keys hold, and each snapshot
// takes those recorded since the last as the update's ordered events. A finger driving the mouse is listed once, as
// the mouse's and the finger's at once. A focus loss, a cancelled touch and touch driving the mouse turned off end a
// hold with a cancel instead of a release. Typed text is kept beside the events, each piece terminated, and pointed to
// as the snapshot takes them, since the buffer moves as it grows; so is each change of the composition.
//
// The composition is state, not a sum: recorded whole as the system changes it, and copied into the snapshot, where it
// stays until the next snapshot copies it again.
//
// A gamepad's slot holds its pad's state, and beside the recorded state its backend's rumble, which only the main
// thread reads, at the next frame after platform_api->gamepad_rumble queues it there.

#include "platform/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <string.h>

// A key's or button's flags.
enum { DOWN = 1, PRESSED = 2, RELEASED = 4, REPEATED = 8 };

// A gamepad's name, with its terminator, at most.
constexpr size_t gamepad_name_size = 128;

typedef struct gamepad_state {
    bool connected;
    uint8_t buttons[COG_GAMEPAD_BUTTON_COUNT];
    float axes[COG_GAMEPAD_AXIS_COUNT];
    char name[gamepad_name_size]; // "" without a pad
    cog_gamepad_family family;    // unknown without a pad
} gamepad_state;

// A connected pad's backend.
typedef struct gamepad_backend {
    cog_gamepad_rumble_fn rumble; // NULL for a pad without motors
    void *device;
    bool is_injected; // no system's, but a test's or an agent's
} gamepad_backend;

// The ordered events, and their typed text in their order, each piece terminated; both from core_api->alloc.
typedef struct event_list {
    cog_input_event *events;
    uint32_t count, capacity;
    char *text;
    size_t text_length, text_capacity;
} event_list;

typedef struct input_state {
    uint8_t keys[COG_KEY_COUNT];
    uint8_t buttons[COG_MOUSE_BUTTON_COUNT];
    cog_vec2 position, delta, wheel;
    char *text; // UTF-8, terminated, from core_api->alloc; NULL while none has been typed
    size_t length, capacity;
    gamepad_state gamepads[COG_GAMEPAD_COUNT];
    cog_key_label labels[COG_KEY_COUNT]; // the layout's; "" for the US name
} input_state;

// An IME's composition: its text and its caret or selected range in it, in bytes.
typedef struct composition {
    char *text; // UTF-8, terminated, from core_api->alloc; NULL while there has been none
    size_t capacity;
    uint32_t length, selection_start, selection_end;
} composition;

// A finger since its down, until the snapshot after its up.
typedef struct finger {
    uint64_t system_id; // the system's or the test's, the finger's only while it is down
    bool down;
    cog_touch touch; // as the snapshot lists it, pressed and released since the last snapshot
} finger;

static struct {
    cog_mutex lock;
    input_state recorded; // since the last snapshot
    input_state snapshot; // the running update's
    finger *fingers;      // recorded, in the order they went down; from core_api->alloc
    uint32_t finger_count, finger_capacity;
    cog_touch *touches;   // the snapshot's, as many as fingers fit; from core_api->alloc
    uint32_t touch_count, touch_capacity;
    uint64_t last_touch_id;
    uint64_t mouse_finger;   // the touch id of the finger driving the mouse, 0 for none
    bool touch_leaves_mouse; // platform_api->set_touch_drives_mouse(false)
    gamepad_backend backends[COG_GAMEPAD_COUNT]; // the recorded pads'
    event_list recorded_events; // since the last snapshot
    event_list events;          // the running update's
    composition recorded_composition; // as the system last gave it
    composition composition;          // the snapshot's
} input;

bool cog_key_ok(const char *call, cog_key key) {
    if ((unsigned)key < COG_KEY_COUNT) return true;
    core_api->fail_at_call(call, "key %d is not a cog_key", (int)key);
    return false;
}

bool cog_mouse_button_ok(const char *call, cog_mouse_button button) {
    if ((unsigned)button < COG_MOUSE_BUTTON_COUNT) return true;
    core_api->fail_at_call(call, "button %d is not a cog_mouse_button", (int)button);
    return false;
}

bool cog_gamepad_slot_ok(const char *call, uint32_t slot) {
    if (slot < COG_GAMEPAD_COUNT) return true;
    core_api->fail_at_call(call, "slot %u is not a gamepad slot, 0 to %d", slot, COG_GAMEPAD_COUNT - 1);
    return false;
}

bool cog_gamepad_button_ok(const char *call, cog_gamepad_button button) {
    if ((unsigned)button < COG_GAMEPAD_BUTTON_COUNT) return true;
    core_api->fail_at_call(call, "button %d is not a cog_gamepad_button", (int)button);
    return false;
}

bool cog_gamepad_axis_ok(const char *call, cog_gamepad_axis axis) {
    if ((unsigned)axis < COG_GAMEPAD_AXIS_COUNT) return true;
    core_api->fail_at_call(call, "axis %d is not a cog_gamepad_axis", (int)axis);
    return false;
}

// A key's or button's flags as they change: a down while down is the system's repeat, an up while up nothing. Whether
// it went down or up.
static bool press(uint8_t *flags, bool down) {
    bool was_down = *flags & DOWN;
    if (down)
        *flags |= was_down ? REPEATED : DOWN | PRESSED;
    else if (was_down)
        *flags = (uint8_t)((*flags & ~DOWN) | RELEASED);
    return was_down != down;
}

// The COG_MODIFIER_* bits the recorded keys hold, either side's key down, under the lock.
static uint8_t modifiers_in_force(void) {
    static const struct {
        cog_key left, right;
        uint8_t modifier;
    } modifiers[] = {
        {COG_KEY_LEFT_SHIFT, COG_KEY_RIGHT_SHIFT, COG_MODIFIER_SHIFT},
        {COG_KEY_LEFT_CTRL, COG_KEY_RIGHT_CTRL, COG_MODIFIER_CTRL},
        {COG_KEY_LEFT_ALT, COG_KEY_RIGHT_ALT, COG_MODIFIER_ALT},
        {COG_KEY_LEFT_SUPER, COG_KEY_RIGHT_SUPER, COG_MODIFIER_SUPER},
    };
    const uint8_t *keys = input.recorded.keys;
    uint8_t held = 0;
    for (size_t i = 0; i < sizeof modifiers / sizeof *modifiers; i++)
        if ((keys[modifiers[i].left] | keys[modifiers[i].right]) & DOWN) held |= modifiers[i].modifier;
    return held;
}

// Records an ordered event, with the modifiers in force, under the lock.
static void record(cog_input_event event) {
    event_list *list = &input.recorded_events;
    if (list->count == list->capacity) {
        list->capacity = list->capacity ? list->capacity * 2 : 16;
        list->events = core_api->realloc(list->events, list->capacity * sizeof *list->events);
    }
    event.modifiers = modifiers_in_force();
    list->events[list->count++] = event;
}

// Records a key's event, under the lock.
static void record_key(cog_input_event_kind kind, cog_key key) {
    record((cog_input_event){.kind = kind, .key = (uint16_t)key});
}

// Records one of the mouse's own events, at its position, under the lock.
static void record_mouse(cog_input_event_kind kind, cog_mouse_button button) {
    record((cog_input_event){.kind = kind, .button = button, .mouse = true, .position = input.recorded.position});
}

// A mouse button goes down or up, or is cancelled, recording its event where it changed, under the lock.
static void press_mouse_button(cog_mouse_button button, bool down, bool cancelled) {
    if (!press(&input.recorded.buttons[button], down)) return;
    record_mouse(down ? COG_INPUT_POINTER_PRESS : cancelled ? COG_INPUT_POINTER_CANCEL : COG_INPUT_POINTER_RELEASE,
                 button);
}

void cog_input_key(cog_key key, bool down) {
    if (key == COG_KEY_UNKNOWN) return;
    core_api->mutex_lock(&input.lock);
    if (press(&input.recorded.keys[key], down))
        record_key(down ? COG_INPUT_KEY_PRESS : COG_INPUT_KEY_RELEASE, key);
    else if (down)
        record_key(COG_INPUT_KEY_REPEAT, key);
    core_api->mutex_unlock(&input.lock);
}

void cog_input_key_repeat(cog_key key) {
    if (key == COG_KEY_UNKNOWN) return;
    core_api->mutex_lock(&input.lock);
    input.recorded.keys[key] |= REPEATED;
    record_key(COG_INPUT_KEY_REPEAT, key);
    core_api->mutex_unlock(&input.lock);
}

void cog_input_mouse_button(cog_mouse_button button, bool down) {
    core_api->mutex_lock(&input.lock);
    press_mouse_button(button, down, false);
    core_api->mutex_unlock(&input.lock);
}

// Whether two positions differ.
static bool moved(cog_vec2 from, cog_vec2 to) {
    return from.x != to.x || from.y != to.y;
}

// The finger driving the mouse moves it, its event the finger's, under the lock.
static void move_mouse(cog_vec2 position) {
    input.recorded.delta = cog_vec2_add(input.recorded.delta, cog_vec2_sub(position, input.recorded.position));
    input.recorded.position = position;
}

// The mouse's own move to position by delta, listed where the position changed, under the lock.
static void move_mouse_by(cog_vec2 position, cog_vec2 delta) {
    bool listed = moved(input.recorded.position, position);
    input.recorded.position = position;
    input.recorded.delta = cog_vec2_add(input.recorded.delta, delta);
    if (listed) record_mouse(COG_INPUT_POINTER_MOVE, COG_MOUSE_LEFT);
}

void cog_input_mouse_move(cog_vec2 position) {
    core_api->mutex_lock(&input.lock);
    move_mouse_by(position, cog_vec2_sub(position, input.recorded.position));
    core_api->mutex_unlock(&input.lock);
}

void cog_input_mouse_motion(cog_vec2 position, cog_vec2 delta) {
    core_api->mutex_lock(&input.lock);
    move_mouse_by(position, delta);
    core_api->mutex_unlock(&input.lock);
}

void cog_input_mouse_delta(cog_vec2 delta) {
    core_api->mutex_lock(&input.lock);
    input.recorded.delta = cog_vec2_add(input.recorded.delta, delta);
    core_api->mutex_unlock(&input.lock);
}

void cog_input_mouse_wheel(cog_vec2 notches, bool precise) {
    core_api->mutex_lock(&input.lock);
    input.recorded.wheel = cog_vec2_add(input.recorded.wheel, notches);
    record((cog_input_event){.kind = COG_INPUT_WHEEL,
                             .mouse = true,
                             .position = input.recorded.position,
                             .notches = notches,
                             .precise = precise});
    core_api->mutex_unlock(&input.lock);
}

bool cog_input_wheel_turned_a_fraction(cog_vec2 notches) {
    return notches.x != truncf(notches.x) || notches.y != truncf(notches.y);
}

// The bytes of the control character utf8 starts with, C0, DEL or C1, or 0 where it starts with none.
static size_t control_at(const char *utf8) {
    unsigned char lead = (unsigned char)utf8[0];
    if (lead < 0x20 || lead == 0x7F) return 1;
    return lead == 0xC2 && (unsigned char)utf8[1] >= 0x80 && (unsigned char)utf8[1] <= 0x9F ? 2 : 0;
}

// Grows a text buffer from core_api->alloc to hold needed bytes at least, under the lock.
static void make_room(char **text, size_t *capacity, size_t needed) {
    if (needed <= *capacity) return;
    *capacity = *capacity * 2 > needed ? *capacity * 2 : needed;
    *text = core_api->realloc(*text, *capacity);
}

// Records an event whose text is size bytes at text, a terminator among them, kept beside the events, under the lock.
static void record_with_text(cog_input_event event, const char *text, size_t size) {
    event_list *list = &input.recorded_events;
    make_room(&list->text, &list->text_capacity, list->text_length + size);
    memcpy(list->text + list->text_length, text, size);
    list->text_length += size;
    record(event);
}

void cog_input_text(const char *utf8) {
    size_t size = strlen(utf8);
    if (!size) return;
    core_api->mutex_lock(&input.lock);
    input_state *at = &input.recorded;
    size_t start = at->length;
    make_room(&at->text, &at->capacity, at->length + size + 1);
    for (const char *end = utf8 + size; utf8 < end;) {
        size_t control = control_at(utf8);
        if (control)
            utf8 += control;
        else
            at->text[at->length++] = *utf8++;
    }
    at->text[at->length] = 0;
    // The piece typed, its terminator with it, is the text event's too.
    size_t typed = at->length - start + 1;
    if (typed > 1) record_with_text((cog_input_event){.kind = COG_INPUT_TEXT}, at->text + start, typed);
    core_api->mutex_unlock(&input.lock);
}

// Offset moved back to the start of the UTF-8 character it falls in, within text of length bytes.
static uint32_t character_start(const char *text, uint32_t length, uint32_t offset) {
    if (offset > length) offset = length;
    while (offset && offset < length && ((unsigned char)text[offset] & 0xC0) == 0x80) offset--;
    return offset;
}

// Copies a composition's text and its selection into to, growing its buffer, under the lock.
static void copy_composition(composition *to, const char *text, uint32_t length, uint32_t start, uint32_t end) {
    make_room(&to->text, &to->capacity, length + 1);
    memcpy(to->text, text, length);
    to->text[length] = 0;
    to->length = length;
    to->selection_start = start;
    to->selection_end = end;
}

void cog_input_composition(const char *utf8, uint32_t start, uint32_t end) {
    uint32_t length = (uint32_t)strlen(utf8);
    end = character_start(utf8, length, end);
    start = character_start(utf8, length, start < end ? start : end);
    core_api->mutex_lock(&input.lock);
    composition *at = &input.recorded_composition;
    bool same = at->length == length && (!length || !memcmp(at->text, utf8, length)) && at->selection_start == start &&
                at->selection_end == end;
    if (!same) {
        copy_composition(at, utf8, length, start, end);
        cog_input_event event = {.kind = COG_INPUT_COMPOSITION, .selection_start = start, .selection_end = end};
        record_with_text(event, utf8, length + 1);
    }
    core_api->mutex_unlock(&input.lock);
}

// The finger down with the system's id, or NULL. Under the lock, as is everything below that touches fingers.
static finger *finger_down(uint64_t system_id) {
    for (uint32_t i = 0; i < input.finger_count; i++)
        if (input.fingers[i].down && input.fingers[i].system_id == system_id) return &input.fingers[i];
    return nullptr;
}

// Records a finger's event, the mouse's too where it drives the mouse.
static void record_finger(cog_input_event_kind kind, const finger *f) {
    record((cog_input_event){.kind = kind,
                             .button = COG_MOUSE_LEFT,
                             .mouse = f->touch.id == input.mouse_finger,
                             .touch = f->touch.id,
                             .position = f->touch.position});
}

static void place(finger *f, cog_vec2 position) {
    if (!moved(f->touch.position, position)) return;
    f->touch.position = position;
    if (f->touch.id == input.mouse_finger) move_mouse(position);
    record_finger(COG_INPUT_POINTER_MOVE, f);
}

// The finger lifts, or is cancelled, and the left button it held, where it drives the mouse, goes up.
static void lift(finger *f, bool cancelled) {
    f->down = false;
    f->touch.released = true;
    record_finger(cancelled ? COG_INPUT_POINTER_CANCEL : COG_INPUT_POINTER_RELEASE, f);
    if (f->touch.id != input.mouse_finger) return;
    input.mouse_finger = 0;
    press(&input.recorded.buttons[COG_MOUSE_LEFT], false);
}

void cog_input_touch_down(uint64_t id, cog_vec2 position) {
    core_api->mutex_lock(&input.lock);
    finger *f = finger_down(id);
    if (!f) {
        bool first = true;
        for (uint32_t i = 0; i < input.finger_count; i++) first &= !input.fingers[i].down;
        if (input.finger_count == input.finger_capacity) {
            input.finger_capacity = input.finger_capacity ? input.finger_capacity * 2 : 4;
            input.fingers = core_api->realloc(input.fingers, input.finger_capacity * sizeof *input.fingers);
        }
        f = &input.fingers[input.finger_count++];
        *f = (finger){.system_id = id,
                      .down = true,
                      .touch = {.id = ++input.last_touch_id, .position = position, .pressed = true}};
        if (first && !input.touch_leaves_mouse) {
            input.mouse_finger = f->touch.id;
            move_mouse(position);
            press(&input.recorded.buttons[COG_MOUSE_LEFT], true);
        }
        record_finger(COG_INPUT_POINTER_PRESS, f);
    } else {
        place(f, position);
    }
    core_api->mutex_unlock(&input.lock);
}

void cog_input_touch_move(uint64_t id, cog_vec2 position) {
    core_api->mutex_lock(&input.lock);
    finger *f = finger_down(id);
    if (f) place(f, position);
    core_api->mutex_unlock(&input.lock);
}

static void touch_up(uint64_t id, bool cancelled) {
    core_api->mutex_lock(&input.lock);
    finger *f = finger_down(id);
    if (f) lift(f, cancelled);
    core_api->mutex_unlock(&input.lock);
}

void cog_input_touch_up(uint64_t id) {
    touch_up(id, false);
}

void cog_input_touch_cancel(uint64_t id) {
    touch_up(id, true);
}

void platform_set_touch_drives_mouse(bool enabled) {
    core_api->mutex_lock(&input.lock);
    input.touch_leaves_mouse = !enabled;
    // The finger driving the mouse lets go of it, the left button it held cancelled, and goes on as a finger alone.
    if (!enabled && input.mouse_finger) {
        input.mouse_finger = 0;
        press_mouse_button(COG_MOUSE_LEFT, false, true);
    }
    core_api->mutex_unlock(&input.lock);
}

// Every button of a gamepad's goes up.
static void release_gamepad(gamepad_state *pad) {
    for (uint32_t i = 0; i < COG_GAMEPAD_BUTTON_COUNT; i++) press(&pad->buttons[i], false);
}

void cog_input_release_all(void) {
    core_api->mutex_lock(&input.lock);
    for (uint32_t i = 0; i < input.finger_count; i++)
        if (input.fingers[i].down) lift(&input.fingers[i], true);
    for (uint32_t i = 0; i < COG_KEY_COUNT; i++)
        if (press(&input.recorded.keys[i], false)) record_key(COG_INPUT_KEY_CANCEL, i);
    for (uint32_t i = 0; i < COG_MOUSE_BUTTON_COUNT; i++) press_mouse_button(i, false, true);
    for (uint32_t i = 0; i < COG_GAMEPAD_COUNT; i++) release_gamepad(&input.recorded.gamepads[i]);
    core_api->mutex_unlock(&input.lock);
}

// Copies name, NULL reading as "", into a pad's, cut at a character's boundary to fit.
static void copy_name(char to[gamepad_name_size], const char *name) {
    if (!name) name = "";
    const char *end = memchr(name, 0, gamepad_name_size);
    size_t length = end ? (size_t)(end - name) : gamepad_name_size;
    if (length == gamepad_name_size)
        for (length--; length && (name[length] & 0xC0) == 0x80; length--) {}
    memcpy(to, name, length);
    to[length] = 0;
}

static void record_connection(uint32_t slot, bool connected) {
    cog_event_record((cog_event){COG_EVENT_GAMEPAD, .gamepad = {slot, connected}});
}

// Connects a pad into slot, which has none, under the lock.
static void fill_slot(uint32_t slot, const char *name, cog_gamepad_family family, gamepad_backend backend) {
    gamepad_state *pad = &input.recorded.gamepads[slot];
    pad->connected = true;
    copy_name(pad->name, name);
    pad->family = family;
    input.backends[slot] = backend;
}

bool cog_input_has_free_gamepad_slot(void) {
    core_api->mutex_lock(&input.lock);
    uint32_t slot = 0;
    while (slot < COG_GAMEPAD_COUNT && input.recorded.gamepads[slot].connected) slot++;
    core_api->mutex_unlock(&input.lock);
    return slot < COG_GAMEPAD_COUNT;
}

bool cog_input_gamepad_inject(uint32_t slot, cog_gamepad_family family) {
    core_api->mutex_lock(&input.lock);
    bool free_slot = !input.recorded.gamepads[slot].connected;
    if (free_slot) fill_slot(slot, "", family, (gamepad_backend){.is_injected = true});
    core_api->mutex_unlock(&input.lock);
    if (free_slot) record_connection(slot, true);
    return free_slot;
}

bool cog_input_is_gamepad_injected(uint32_t slot) {
    core_api->mutex_lock(&input.lock);
    bool is_injected = input.backends[slot].is_injected;
    core_api->mutex_unlock(&input.lock);
    return is_injected;
}

uint32_t cog_input_gamepad_connect(const char *name, cog_gamepad_family family, cog_gamepad_rumble_fn rumble,
                                   void *device) {
    core_api->mutex_lock(&input.lock);
    uint32_t slot = 0;
    while (slot < COG_GAMEPAD_COUNT && input.recorded.gamepads[slot].connected) slot++;
    if (slot < COG_GAMEPAD_COUNT) fill_slot(slot, name, family, (gamepad_backend){rumble, device});
    core_api->mutex_unlock(&input.lock);
    if (slot < COG_GAMEPAD_COUNT) record_connection(slot, true);
    return slot;
}

void cog_input_gamepad_disconnect(uint32_t slot) {
    core_api->mutex_lock(&input.lock);
    gamepad_state *pad = &input.recorded.gamepads[slot];
    bool connected = pad->connected;
    if (connected) {
        release_gamepad(pad);
        memset(pad->axes, 0, sizeof pad->axes);
        pad->connected = false;
        pad->name[0] = 0;
        pad->family = COG_GAMEPAD_FAMILY_UNKNOWN;
        input.backends[slot] = (gamepad_backend){};
    }
    core_api->mutex_unlock(&input.lock);
    if (connected) record_connection(slot, false);
}

bool cog_input_gamepad_set_family(uint32_t slot, cog_gamepad_family family) {
    core_api->mutex_lock(&input.lock);
    gamepad_state *pad = &input.recorded.gamepads[slot];
    bool connected = pad->connected;
    if (connected) pad->family = family;
    core_api->mutex_unlock(&input.lock);
    return connected;
}

void cog_input_gamepad_button(uint32_t slot, cog_gamepad_button button, bool down) {
    core_api->mutex_lock(&input.lock);
    gamepad_state *pad = &input.recorded.gamepads[slot];
    if (pad->connected) press(&pad->buttons[button], down);
    core_api->mutex_unlock(&input.lock);
}

void cog_input_gamepad_axis(uint32_t slot, cog_gamepad_axis axis, float value) {
    core_api->mutex_lock(&input.lock);
    gamepad_state *pad = &input.recorded.gamepads[slot];
    if (pad->connected) pad->axes[axis] = value;
    core_api->mutex_unlock(&input.lock);
}

// The keys a layout labels: the letters, digits, Space and punctuation.
static bool labelled(cog_key key) {
    return (key >= COG_KEY_A && key <= COG_KEY_9) || key == COG_KEY_SPACE ||
           (key >= COG_KEY_GRAVE && key <= COG_KEY_SLASH);
}

// Whether a label shows something: not empty, and starting with no space or control, ASCII's, C1's or the no-break
// space.
static bool shows(const char *label) {
    unsigned char first = (unsigned char)label[0], second = (unsigned char)label[1];
    return first > ' ' && first != 0x7F && !(first == 0xC2 && second <= 0xA0);
}

void cog_input_labels(const cog_key_label *labels) {
    core_api->mutex_lock(&input.lock);
    for (uint32_t key = 0; key < COG_KEY_COUNT; key++) {
        char *kept = input.recorded.labels[key];
        if (labelled(key) && shows(labels[key])) {
            memcpy(kept, labels[key], sizeof(cog_key_label));
            kept[sizeof(cog_key_label) - 1] = 0;
        } else {
            kept[0] = 0;
        }
    }
    core_api->mutex_unlock(&input.lock);
}

void cog_input_snapshot(void) {
    core_api->mutex_lock(&input.lock);
    char *spare = input.snapshot.text;
    size_t spare_capacity = input.snapshot.capacity;
    input.snapshot = input.recorded;
    input_state *next = &input.recorded;
    for (uint32_t i = 0; i < COG_KEY_COUNT; i++) next->keys[i] &= DOWN;
    for (uint32_t i = 0; i < COG_MOUSE_BUTTON_COUNT; i++) next->buttons[i] &= DOWN;
    for (uint32_t i = 0; i < COG_GAMEPAD_COUNT; i++)
        for (uint32_t j = 0; j < COG_GAMEPAD_BUTTON_COUNT; j++) next->gamepads[i].buttons[j] &= DOWN;
    next->delta = next->wheel = (cog_vec2){};
    next->text = spare;
    next->capacity = spare_capacity;
    next->length = 0;

    if (input.touch_capacity < input.finger_capacity) {
        input.touch_capacity = input.finger_capacity;
        input.touches = core_api->realloc(input.touches, input.touch_capacity * sizeof *input.touches);
    }
    uint32_t kept = 0;
    for (uint32_t i = 0; i < input.finger_count; i++) {
        finger *f = &input.fingers[i];
        input.touches[i] = f->touch;
        if (!f->down) continue;
        f->touch.pressed = false;
        input.fingers[kept++] = *f;
    }
    input.touch_count = input.finger_count;
    input.finger_count = kept;

    event_list spare_events = input.events;
    input.events = input.recorded_events;
    input.recorded_events = (event_list){.events = spare_events.events,
                                         .capacity = spare_events.capacity,
                                         .text = spare_events.text,
                                         .text_capacity = spare_events.text_capacity};
    composition *recorded = &input.recorded_composition;
    copy_composition(&input.composition, recorded->text ? recorded->text : "", recorded->length,
                     recorded->selection_start, recorded->selection_end);
    const char *typed = input.events.text;
    for (uint32_t i = 0; i < input.events.count; i++) {
        uint8_t kind = input.events.events[i].kind;
        if (kind != COG_INPUT_TEXT && kind != COG_INPUT_COMPOSITION) continue;
        input.events.events[i].text = typed;
        typed += strlen(typed) + 1;
    }
    core_api->mutex_unlock(&input.lock);
}

// One key's or button's flags in the snapshot, read under the lock.
static uint8_t snapshot_flags(const uint8_t *flags) {
    core_api->mutex_lock(&input.lock);
    uint8_t value = *flags;
    core_api->mutex_unlock(&input.lock);
    return value;
}

// A key's or button's flags in the snapshot, 0 for one out of range, which fails call.
static uint8_t key_flags(const char *call, cog_key key) {
    return cog_key_ok(call, key) ? snapshot_flags(&input.snapshot.keys[key]) : 0;
}

static uint8_t button_flags(const char *call, cog_mouse_button button) {
    return cog_mouse_button_ok(call, button) ? snapshot_flags(&input.snapshot.buttons[button]) : 0;
}

bool platform_is_key_down(cog_key key) {
    return key_flags("platform_api->is_key_down", key) & DOWN;
}

bool platform_is_key_pressed(cog_key key) {
    return key_flags("platform_api->is_key_pressed", key) & PRESSED;
}

bool platform_is_key_released(cog_key key) {
    return key_flags("platform_api->is_key_released", key) & RELEASED;
}

bool platform_is_key_repeated(cog_key key) {
    return key_flags("platform_api->is_key_repeated", key) & REPEATED;
}

bool platform_is_mouse_button_down(cog_mouse_button button) {
    return button_flags("platform_api->is_mouse_button_down", button) & DOWN;
}

bool platform_is_mouse_button_pressed(cog_mouse_button button) {
    return button_flags("platform_api->is_mouse_button_pressed", button) & PRESSED;
}

bool platform_is_mouse_button_released(cog_mouse_button button) {
    return button_flags("platform_api->is_mouse_button_released", button) & RELEASED;
}

// One of the snapshot's vectors, read under the lock.
static cog_vec2 snapshot_vec2(const cog_vec2 *field) {
    core_api->mutex_lock(&input.lock);
    cog_vec2 value = *field;
    core_api->mutex_unlock(&input.lock);
    return value;
}

cog_vec2 platform_get_mouse_position(void) {
    return snapshot_vec2(&input.snapshot.position);
}

cog_vec2 platform_get_mouse_delta(void) {
    return snapshot_vec2(&input.snapshot.delta);
}

cog_vec2 platform_get_mouse_wheel(void) {
    return snapshot_vec2(&input.snapshot.wheel);
}

const char *platform_get_text_input(void) {
    core_api->mutex_lock(&input.lock);
    const char *text = input.snapshot.length ? input.snapshot.text : "";
    core_api->mutex_unlock(&input.lock);
    return text;
}

cog_text_composition platform_get_text_composition(void) {
    core_api->mutex_lock(&input.lock);
    composition *at = &input.composition;
    cog_text_composition taken = {at->length ? at->text : "", at->selection_start, at->selection_end};
    core_api->mutex_unlock(&input.lock);
    return taken;
}

const cog_touch *platform_get_touches(uint32_t *count) {
    if (!count) {
        core_api->fail_at_call("platform_api->get_touches", "count is NULL");
        return nullptr;
    }
    core_api->mutex_lock(&input.lock);
    *count = input.touch_count;
    const cog_touch *touches = input.touch_count ? input.touches : nullptr;
    core_api->mutex_unlock(&input.lock);
    return touches;
}

const cog_input_event *platform_get_input_events(uint32_t *count) {
    if (!count) {
        core_api->fail_at_call("platform_api->get_input_events", "count is NULL");
        return nullptr;
    }
    core_api->mutex_lock(&input.lock);
    *count = input.events.count;
    const cog_input_event *events = input.events.count ? input.events.events : nullptr;
    core_api->mutex_unlock(&input.lock);
    return events;
}

// A gamepad button's flags in the snapshot, 0 for a slot or button out of range, which fails call.
static uint8_t gamepad_button_flags(const char *call, uint32_t slot, cog_gamepad_button button) {
    if (!cog_gamepad_slot_ok(call, slot) || !cog_gamepad_button_ok(call, button)) return 0;
    return snapshot_flags(&input.snapshot.gamepads[slot].buttons[button]);
}

bool platform_is_gamepad_connected(uint32_t slot) {
    if (!cog_gamepad_slot_ok("platform_api->is_gamepad_connected", slot)) return false;
    core_api->mutex_lock(&input.lock);
    bool connected = input.snapshot.gamepads[slot].connected;
    core_api->mutex_unlock(&input.lock);
    return connected;
}

const char *platform_gamepad_get_name(uint32_t slot) {
    return cog_gamepad_slot_ok("platform_api->gamepad_get_name", slot) ? input.snapshot.gamepads[slot].name : "";
}

cog_gamepad_family platform_gamepad_get_family(uint32_t slot) {
    if (!cog_gamepad_slot_ok("platform_api->gamepad_get_family", slot)) return COG_GAMEPAD_FAMILY_UNKNOWN;
    core_api->mutex_lock(&input.lock);
    cog_gamepad_family family = input.snapshot.gamepads[slot].family;
    core_api->mutex_unlock(&input.lock);
    return family;
}

bool platform_is_gamepad_button_down(uint32_t slot, cog_gamepad_button button) {
    return gamepad_button_flags("platform_api->is_gamepad_button_down", slot, button) & DOWN;
}

bool platform_is_gamepad_button_pressed(uint32_t slot, cog_gamepad_button button) {
    return gamepad_button_flags("platform_api->is_gamepad_button_pressed", slot, button) & PRESSED;
}

bool platform_is_gamepad_button_released(uint32_t slot, cog_gamepad_button button) {
    return gamepad_button_flags("platform_api->is_gamepad_button_released", slot, button) & RELEASED;
}

float platform_gamepad_get_axis(uint32_t slot, cog_gamepad_axis axis) {
    if (!cog_gamepad_slot_ok("platform_api->gamepad_get_axis", slot) ||
        !cog_gamepad_axis_ok("platform_api->gamepad_get_axis", axis))
        return 0;
    core_api->mutex_lock(&input.lock);
    float value = input.snapshot.gamepads[slot].axes[axis];
    core_api->mutex_unlock(&input.lock);
    return value;
}

// A rumble queued to the main thread, its arguments in range.
typedef struct rumble {
    uint32_t slot;
    float low, high, seconds;
} rumble;

// The main thread's: hands the rumble to the pad now in its slot, if it has motors.
static void rumble_now(void *data) {
    const rumble *asked = data;
    core_api->mutex_lock(&input.lock);
    gamepad_backend backend = input.backends[asked->slot];
    core_api->mutex_unlock(&input.lock);
    if (backend.rumble) backend.rumble(backend.device, asked->low, asked->high, asked->seconds);
}

// value in 0..1, NaN reading as 0.
static float clamp_strength(float value) {
    return value > 0 ? (value < 1 ? value : 1) : 0;
}

void platform_gamepad_rumble(uint32_t slot, float low, float high, float seconds) {
    if (!cog_gamepad_slot_ok("platform_api->gamepad_rumble", slot)) return;
    rumble asked = {slot, clamp_strength(low), clamp_strength(high), seconds > 0 ? seconds : 0};
    platform_loop_queue(rumble_now, &asked, sizeof asked);
}

// Each key's name on the US layout, as on its cap, which every system gives for the keys that type nothing and where
// the layout is unknown.
static const char *const us_labels[COG_KEY_COUNT] = {
    [COG_KEY_UNKNOWN] = "",
    [COG_KEY_A] = "A", [COG_KEY_B] = "B", [COG_KEY_C] = "C", [COG_KEY_D] = "D", [COG_KEY_E] = "E", [COG_KEY_F] = "F",
    [COG_KEY_G] = "G", [COG_KEY_H] = "H", [COG_KEY_I] = "I", [COG_KEY_J] = "J", [COG_KEY_K] = "K", [COG_KEY_L] = "L",
    [COG_KEY_M] = "M", [COG_KEY_N] = "N", [COG_KEY_O] = "O", [COG_KEY_P] = "P", [COG_KEY_Q] = "Q", [COG_KEY_R] = "R",
    [COG_KEY_S] = "S", [COG_KEY_T] = "T", [COG_KEY_U] = "U", [COG_KEY_V] = "V", [COG_KEY_W] = "W", [COG_KEY_X] = "X",
    [COG_KEY_Y] = "Y", [COG_KEY_Z] = "Z",
    [COG_KEY_0] = "0", [COG_KEY_1] = "1", [COG_KEY_2] = "2", [COG_KEY_3] = "3", [COG_KEY_4] = "4", [COG_KEY_5] = "5",
    [COG_KEY_6] = "6", [COG_KEY_7] = "7", [COG_KEY_8] = "8", [COG_KEY_9] = "9",
    [COG_KEY_F1] = "F1", [COG_KEY_F2] = "F2", [COG_KEY_F3] = "F3", [COG_KEY_F4] = "F4", [COG_KEY_F5] = "F5",
    [COG_KEY_F6] = "F6", [COG_KEY_F7] = "F7", [COG_KEY_F8] = "F8", [COG_KEY_F9] = "F9", [COG_KEY_F10] = "F10",
    [COG_KEY_F11] = "F11", [COG_KEY_F12] = "F12",
    [COG_KEY_ESCAPE] = "Escape", [COG_KEY_ENTER] = "Enter", [COG_KEY_TAB] = "Tab", [COG_KEY_BACKSPACE] = "Backspace",
    [COG_KEY_SPACE] = "Space",
    [COG_KEY_INSERT] = "Insert", [COG_KEY_DELETE] = "Delete", [COG_KEY_HOME] = "Home", [COG_KEY_END] = "End",
    [COG_KEY_PAGE_UP] = "Page Up", [COG_KEY_PAGE_DOWN] = "Page Down",
    [COG_KEY_LEFT] = "Left", [COG_KEY_RIGHT] = "Right", [COG_KEY_UP] = "Up", [COG_KEY_DOWN] = "Down",
    [COG_KEY_GRAVE] = "`", [COG_KEY_MINUS] = "-", [COG_KEY_EQUAL] = "=", [COG_KEY_LEFT_BRACKET] = "[",
    [COG_KEY_RIGHT_BRACKET] = "]", [COG_KEY_BACKSLASH] = "\\", [COG_KEY_INTL_BACKSLASH] = "\\",
    [COG_KEY_SEMICOLON] = ";", [COG_KEY_APOSTROPHE] = "'", [COG_KEY_COMMA] = ",", [COG_KEY_PERIOD] = ".",
    [COG_KEY_SLASH] = "/",
    [COG_KEY_LEFT_SHIFT] = "Left Shift", [COG_KEY_RIGHT_SHIFT] = "Right Shift", [COG_KEY_LEFT_CTRL] = "Left Ctrl",
    [COG_KEY_RIGHT_CTRL] = "Right Ctrl", [COG_KEY_LEFT_ALT] = "Left Alt", [COG_KEY_RIGHT_ALT] = "Right Alt",
    [COG_KEY_LEFT_SUPER] = "Left Super", [COG_KEY_RIGHT_SUPER] = "Right Super", [COG_KEY_MENU] = "Menu",
    [COG_KEY_CAPS_LOCK] = "Caps Lock", [COG_KEY_NUM_LOCK] = "Num Lock", [COG_KEY_SCROLL_LOCK] = "Scroll Lock",
    [COG_KEY_PRINT_SCREEN] = "Print Screen", [COG_KEY_PAUSE] = "Pause",
    [COG_KEY_KP_0] = "Keypad 0", [COG_KEY_KP_1] = "Keypad 1", [COG_KEY_KP_2] = "Keypad 2", [COG_KEY_KP_3] = "Keypad 3",
    [COG_KEY_KP_4] = "Keypad 4", [COG_KEY_KP_5] = "Keypad 5", [COG_KEY_KP_6] = "Keypad 6", [COG_KEY_KP_7] = "Keypad 7",
    [COG_KEY_KP_8] = "Keypad 8", [COG_KEY_KP_9] = "Keypad 9",
    [COG_KEY_KP_DECIMAL] = "Keypad .", [COG_KEY_KP_DIVIDE] = "Keypad /", [COG_KEY_KP_MULTIPLY] = "Keypad *",
    [COG_KEY_KP_SUBTRACT] = "Keypad -", [COG_KEY_KP_ADD] = "Keypad +", [COG_KEY_KP_ENTER] = "Keypad Enter",
};

const char *platform_key_get_label(cog_key key) {
    if (!cog_key_ok("platform_api->key_get_label", key)) return "";
    core_api->mutex_lock(&input.lock);
    const char *label = input.snapshot.labels[key][0] ? input.snapshot.labels[key] : us_labels[key];
    core_api->mutex_unlock(&input.lock);
    return label;
}
