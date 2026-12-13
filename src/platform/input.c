// The input snapshot, shared by every system: the main thread records keys, mouse buttons, the mouse, typed text and
// touches and gamepads as each system's translation and gamepad backend see them, and each update takes the snapshot it
// reads as it starts, which the getters read from any thread, unchanged until the next update starts (api.md, Input;
// architecture.md, Input; platform.h).
//
// Down is a key's or button's state when the snapshot was taken; pressed, released and repeated, the mouse's delta and
// wheel, and the text add up since the snapshot before, so a tap between two updates reads pressed and released but
// not down. Both states are under one lock: the main thread holds it only to record one piece of input.
//
// A finger is recorded from its down until the snapshot after its up, so the snapshot lists it once lifted, and is
// known by the system's id only while down: a down with that id afterwards is a new finger, with an id of cog's own.
// The first finger, one that goes down while no other is down, drives the mouse until it lifts, unless that is off.
//
// A gamepad's slot holds its pad's state, and beside the recorded state its backend's rumble, which only the main
// thread reads, at the next frame after cog_gamepad_rumble queues it there.

#include "core/core.h"
#include "platform/platform.h"
#include "cog.h"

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
} gamepad_state;

// A connected pad's backend.
typedef struct gamepad_backend {
    cog_gamepad_rumble_fn rumble; // NULL for a pad without motors
    void *device;
} gamepad_backend;

typedef struct input_state {
    uint8_t keys[COG_KEY_COUNT];
    uint8_t buttons[COG_MOUSE_BUTTON_COUNT];
    cog_vec2 position, delta, wheel;
    char *text; // UTF-8, terminated, from cog_alloc; NULL while none has been typed
    size_t length, capacity;
    gamepad_state gamepads[COG_GAMEPAD_COUNT];
} input_state;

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
    finger *fingers;      // recorded, in the order they went down; from cog_alloc
    uint32_t finger_count, finger_capacity;
    cog_touch *touches;   // the snapshot's, as many as fingers fit; from cog_alloc
    uint32_t touch_count, touch_capacity;
    uint64_t last_touch_id;
    uint64_t mouse_finger;   // the touch id of the finger driving the mouse, 0 for none
    bool touch_leaves_mouse; // cog_set_touch_drives_mouse(false)
    gamepad_backend backends[COG_GAMEPAD_COUNT]; // the recorded pads'
} input;

bool cog_key_ok(const char *call, cog_key key) {
    if ((unsigned)key < COG_KEY_COUNT) return true;
    cog_fail_at_call(call, "key %d is not a cog_key", (int)key);
    return false;
}

bool cog_mouse_button_ok(const char *call, cog_mouse_button button) {
    if ((unsigned)button < COG_MOUSE_BUTTON_COUNT) return true;
    cog_fail_at_call(call, "button %d is not a cog_mouse_button", (int)button);
    return false;
}

bool cog_gamepad_slot_ok(const char *call, uint32_t slot) {
    if (slot < COG_GAMEPAD_COUNT) return true;
    cog_fail_at_call(call, "slot %u is not a gamepad slot, 0 to %d", slot, COG_GAMEPAD_COUNT - 1);
    return false;
}

bool cog_gamepad_button_ok(const char *call, cog_gamepad_button button) {
    if ((unsigned)button < COG_GAMEPAD_BUTTON_COUNT) return true;
    cog_fail_at_call(call, "button %d is not a cog_gamepad_button", (int)button);
    return false;
}

bool cog_gamepad_axis_ok(const char *call, cog_gamepad_axis axis) {
    if ((unsigned)axis < COG_GAMEPAD_AXIS_COUNT) return true;
    cog_fail_at_call(call, "axis %d is not a cog_gamepad_axis", (int)axis);
    return false;
}

// A key's or button's flags as they change: a down while down is the system's repeat, an up while up nothing.
static void press(uint8_t *flags, bool down) {
    if (down)
        *flags |= *flags & DOWN ? REPEATED : DOWN | PRESSED;
    else if (*flags & DOWN)
        *flags = (uint8_t)((*flags & ~DOWN) | RELEASED);
}

void cog_input_key(cog_key key, bool down) {
    if (key == COG_KEY_UNKNOWN) return;
    cog_mutex_lock(&input.lock);
    press(&input.recorded.keys[key], down);
    cog_mutex_unlock(&input.lock);
}

void cog_input_mouse_button(cog_mouse_button button, bool down) {
    cog_mutex_lock(&input.lock);
    press(&input.recorded.buttons[button], down);
    cog_mutex_unlock(&input.lock);
}

// Under the lock.
static void move_mouse(cog_vec2 position) {
    input.recorded.delta = cog_vec2_add(input.recorded.delta, cog_vec2_sub(position, input.recorded.position));
    input.recorded.position = position;
}

void cog_input_mouse_move(cog_vec2 position) {
    cog_mutex_lock(&input.lock);
    move_mouse(position);
    cog_mutex_unlock(&input.lock);
}

void cog_input_mouse_wheel(cog_vec2 notches) {
    cog_mutex_lock(&input.lock);
    input.recorded.wheel = cog_vec2_add(input.recorded.wheel, notches);
    cog_mutex_unlock(&input.lock);
}

void cog_input_text(const char *utf8) {
    size_t size = strlen(utf8);
    if (!size) return;
    cog_mutex_lock(&input.lock);
    input_state *at = &input.recorded;
    size_t needed = at->length + size + 1;
    if (needed > at->capacity) {
        at->capacity = at->capacity * 2 > needed ? at->capacity * 2 : needed;
        at->text = cog_realloc(at->text, at->capacity);
    }
    memcpy(at->text + at->length, utf8, size + 1);
    at->length += size;
    cog_mutex_unlock(&input.lock);
}

// The finger down with the system's id, or NULL. Under the lock, as is everything below that touches fingers.
static finger *finger_down(uint64_t system_id) {
    for (uint32_t i = 0; i < input.finger_count; i++)
        if (input.fingers[i].down && input.fingers[i].system_id == system_id) return &input.fingers[i];
    return nullptr;
}

// Lets the mouse go: the left button the finger driving it held goes up.
static void leave_mouse(void) {
    if (!input.mouse_finger) return;
    input.mouse_finger = 0;
    press(&input.recorded.buttons[COG_MOUSE_LEFT], false);
}

static void place(finger *f, cog_vec2 position) {
    f->touch.position = position;
    if (f->touch.id == input.mouse_finger) move_mouse(position);
}

static void lift(finger *f) {
    f->down = false;
    f->touch.released = true;
    if (f->touch.id == input.mouse_finger) leave_mouse();
}

void cog_input_touch_down(uint64_t id, cog_vec2 position) {
    cog_mutex_lock(&input.lock);
    finger *f = finger_down(id);
    if (!f) {
        bool first = true;
        for (uint32_t i = 0; i < input.finger_count; i++) first &= !input.fingers[i].down;
        if (input.finger_count == input.finger_capacity) {
            input.finger_capacity = input.finger_capacity ? input.finger_capacity * 2 : 4;
            input.fingers = cog_realloc(input.fingers, input.finger_capacity * sizeof *input.fingers);
        }
        f = &input.fingers[input.finger_count++];
        *f = (finger){.system_id = id, .down = true, .touch = {.id = ++input.last_touch_id, .pressed = true}};
        if (first && !input.touch_leaves_mouse) {
            input.mouse_finger = f->touch.id;
            press(&input.recorded.buttons[COG_MOUSE_LEFT], true);
        }
    }
    place(f, position);
    cog_mutex_unlock(&input.lock);
}

void cog_input_touch_move(uint64_t id, cog_vec2 position) {
    cog_mutex_lock(&input.lock);
    finger *f = finger_down(id);
    if (f) place(f, position);
    cog_mutex_unlock(&input.lock);
}

void cog_input_touch_up(uint64_t id) {
    cog_mutex_lock(&input.lock);
    finger *f = finger_down(id);
    if (f) lift(f);
    cog_mutex_unlock(&input.lock);
}

void cog_set_touch_drives_mouse(bool enabled) {
    cog_mutex_lock(&input.lock);
    input.touch_leaves_mouse = !enabled;
    if (!enabled) leave_mouse();
    cog_mutex_unlock(&input.lock);
}

// Every button of a gamepad's goes up.
static void release_gamepad(gamepad_state *pad) {
    for (uint32_t i = 0; i < COG_GAMEPAD_BUTTON_COUNT; i++) press(&pad->buttons[i], false);
}

void cog_input_release_all(void) {
    cog_mutex_lock(&input.lock);
    for (uint32_t i = 0; i < input.finger_count; i++)
        if (input.fingers[i].down) lift(&input.fingers[i]);
    for (uint32_t i = 0; i < COG_KEY_COUNT; i++) press(&input.recorded.keys[i], false);
    for (uint32_t i = 0; i < COG_MOUSE_BUTTON_COUNT; i++) press(&input.recorded.buttons[i], false);
    for (uint32_t i = 0; i < COG_GAMEPAD_COUNT; i++) release_gamepad(&input.recorded.gamepads[i]);
    cog_mutex_unlock(&input.lock);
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
static void fill_slot(uint32_t slot, const char *name, cog_gamepad_rumble_fn rumble, void *device) {
    gamepad_state *pad = &input.recorded.gamepads[slot];
    pad->connected = true;
    copy_name(pad->name, name);
    input.backends[slot] = (gamepad_backend){rumble, device};
}

bool cog_input_gamepad_connect_slot(uint32_t slot, const char *name, cog_gamepad_rumble_fn rumble, void *device) {
    cog_mutex_lock(&input.lock);
    bool free_slot = !input.recorded.gamepads[slot].connected;
    if (free_slot) fill_slot(slot, name, rumble, device);
    cog_mutex_unlock(&input.lock);
    if (free_slot) record_connection(slot, true);
    return free_slot;
}

uint32_t cog_input_gamepad_connect(const char *name, cog_gamepad_rumble_fn rumble, void *device) {
    cog_mutex_lock(&input.lock);
    uint32_t slot = 0;
    while (slot < COG_GAMEPAD_COUNT && input.recorded.gamepads[slot].connected) slot++;
    if (slot < COG_GAMEPAD_COUNT) fill_slot(slot, name, rumble, device);
    cog_mutex_unlock(&input.lock);
    if (slot < COG_GAMEPAD_COUNT) record_connection(slot, true);
    return slot;
}

bool cog_input_gamepad_disconnect(uint32_t slot) {
    cog_mutex_lock(&input.lock);
    gamepad_state *pad = &input.recorded.gamepads[slot];
    bool connected = pad->connected;
    if (connected) {
        release_gamepad(pad);
        memset(pad->axes, 0, sizeof pad->axes);
        pad->connected = false;
        pad->name[0] = 0;
        input.backends[slot] = (gamepad_backend){};
    }
    cog_mutex_unlock(&input.lock);
    if (connected) record_connection(slot, false);
    return connected;
}

bool cog_input_gamepad_button(uint32_t slot, cog_gamepad_button button, bool down) {
    cog_mutex_lock(&input.lock);
    gamepad_state *pad = &input.recorded.gamepads[slot];
    bool connected = pad->connected;
    if (connected) press(&pad->buttons[button], down);
    cog_mutex_unlock(&input.lock);
    return connected;
}

bool cog_input_gamepad_axis(uint32_t slot, cog_gamepad_axis axis, float value) {
    cog_mutex_lock(&input.lock);
    gamepad_state *pad = &input.recorded.gamepads[slot];
    bool connected = pad->connected;
    if (connected) pad->axes[axis] = value;
    cog_mutex_unlock(&input.lock);
    return connected;
}

void cog_input_snapshot(void) {
    cog_mutex_lock(&input.lock);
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
        input.touches = cog_realloc(input.touches, input.touch_capacity * sizeof *input.touches);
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
    cog_mutex_unlock(&input.lock);
}

// One key's or button's flags in the snapshot, read under the lock.
static uint8_t snapshot_flags(const uint8_t *flags) {
    cog_mutex_lock(&input.lock);
    uint8_t value = *flags;
    cog_mutex_unlock(&input.lock);
    return value;
}

// A key's or button's flags in the snapshot, 0 for one out of range, which fails call.
static uint8_t key_flags(const char *call, cog_key key) {
    return cog_key_ok(call, key) ? snapshot_flags(&input.snapshot.keys[key]) : 0;
}

static uint8_t button_flags(const char *call, cog_mouse_button button) {
    return cog_mouse_button_ok(call, button) ? snapshot_flags(&input.snapshot.buttons[button]) : 0;
}

bool cog_is_key_down(cog_key key) {
    return key_flags(__func__, key) & DOWN;
}

bool cog_is_key_pressed(cog_key key) {
    return key_flags(__func__, key) & PRESSED;
}

bool cog_is_key_released(cog_key key) {
    return key_flags(__func__, key) & RELEASED;
}

bool cog_is_key_repeated(cog_key key) {
    return key_flags(__func__, key) & REPEATED;
}

bool cog_is_mouse_button_down(cog_mouse_button button) {
    return button_flags(__func__, button) & DOWN;
}

bool cog_is_mouse_button_pressed(cog_mouse_button button) {
    return button_flags(__func__, button) & PRESSED;
}

bool cog_is_mouse_button_released(cog_mouse_button button) {
    return button_flags(__func__, button) & RELEASED;
}

// One of the snapshot's vectors, read under the lock.
static cog_vec2 snapshot_vec2(const cog_vec2 *field) {
    cog_mutex_lock(&input.lock);
    cog_vec2 value = *field;
    cog_mutex_unlock(&input.lock);
    return value;
}

cog_vec2 cog_get_mouse_position(void) {
    return snapshot_vec2(&input.snapshot.position);
}

cog_vec2 cog_get_mouse_delta(void) {
    return snapshot_vec2(&input.snapshot.delta);
}

cog_vec2 cog_get_mouse_wheel(void) {
    return snapshot_vec2(&input.snapshot.wheel);
}

const char *cog_get_text_input(void) {
    cog_mutex_lock(&input.lock);
    const char *text = input.snapshot.length ? input.snapshot.text : "";
    cog_mutex_unlock(&input.lock);
    return text;
}

const cog_touch *cog_get_touches(uint32_t *count) {
    if (!count) {
        cog_fail_at_call(__func__, "count is NULL");
        return nullptr;
    }
    cog_mutex_lock(&input.lock);
    *count = input.touch_count;
    const cog_touch *touches = input.touch_count ? input.touches : nullptr;
    cog_mutex_unlock(&input.lock);
    return touches;
}

// A gamepad button's flags in the snapshot, 0 for a slot or button out of range, which fails call.
static uint8_t gamepad_button_flags(const char *call, uint32_t slot, cog_gamepad_button button) {
    if (!cog_gamepad_slot_ok(call, slot) || !cog_gamepad_button_ok(call, button)) return 0;
    return snapshot_flags(&input.snapshot.gamepads[slot].buttons[button]);
}

bool cog_is_gamepad_connected(uint32_t slot) {
    if (!cog_gamepad_slot_ok(__func__, slot)) return false;
    cog_mutex_lock(&input.lock);
    bool connected = input.snapshot.gamepads[slot].connected;
    cog_mutex_unlock(&input.lock);
    return connected;
}

const char *cog_gamepad_get_name(uint32_t slot) {
    return cog_gamepad_slot_ok(__func__, slot) ? input.snapshot.gamepads[slot].name : "";
}

bool cog_is_gamepad_button_down(uint32_t slot, cog_gamepad_button button) {
    return gamepad_button_flags(__func__, slot, button) & DOWN;
}

bool cog_is_gamepad_button_pressed(uint32_t slot, cog_gamepad_button button) {
    return gamepad_button_flags(__func__, slot, button) & PRESSED;
}

bool cog_is_gamepad_button_released(uint32_t slot, cog_gamepad_button button) {
    return gamepad_button_flags(__func__, slot, button) & RELEASED;
}

float cog_gamepad_get_axis(uint32_t slot, cog_gamepad_axis axis) {
    if (!cog_gamepad_slot_ok(__func__, slot) || !cog_gamepad_axis_ok(__func__, axis)) return 0;
    cog_mutex_lock(&input.lock);
    float value = input.snapshot.gamepads[slot].axes[axis];
    cog_mutex_unlock(&input.lock);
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
    cog_mutex_lock(&input.lock);
    gamepad_backend backend = input.backends[asked->slot];
    cog_mutex_unlock(&input.lock);
    if (backend.rumble) backend.rumble(backend.device, asked->low, asked->high, asked->seconds);
}

// value in 0..1, NaN reading as 0.
static float clamp_strength(float value) {
    return value > 0 ? (value < 1 ? value : 1) : 0;
}

void cog_gamepad_rumble(uint32_t slot, float low, float high, float seconds) {
    if (!cog_gamepad_slot_ok(__func__, slot)) return;
    rumble asked = {slot, clamp_strength(low), clamp_strength(high), seconds > 0 ? seconds : 0};
    cog_loop_queue(rumble_now, &asked, sizeof asked);
}
