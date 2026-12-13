// The input snapshot, shared by every system: the main thread records keys, mouse buttons, the mouse and typed text as
// each system's translation sees them, and each update takes the snapshot it reads as it starts, which the getters read
// from any thread, unchanged until the next update starts (api.md, Input; architecture.md, Input; platform.h).
//
// Down is a key's or button's state when the snapshot was taken; pressed, released and repeated, the mouse's delta and
// wheel, and the text add up since the snapshot before, so a tap between two updates reads pressed and released but
// not down. Both states are under one lock: the main thread holds it only to record one piece of input.

#include "core/core.h"
#include "platform/platform.h"
#include "cog.h"

#include <string.h>

// A key's or button's flags.
enum { DOWN = 1, PRESSED = 2, RELEASED = 4, REPEATED = 8 };

typedef struct input_state {
    uint8_t keys[COG_KEY_COUNT];
    uint8_t buttons[COG_MOUSE_BUTTON_COUNT];
    cog_vec2 position, delta, wheel;
    char *text; // UTF-8, terminated, from cog_alloc; NULL while none has been typed
    size_t length, capacity;
} input_state;

static struct {
    cog_mutex lock;
    input_state recorded; // since the last snapshot
    input_state snapshot; // the running update's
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

void cog_input_mouse_move(cog_vec2 position) {
    cog_mutex_lock(&input.lock);
    input.recorded.delta = cog_vec2_add(input.recorded.delta, cog_vec2_sub(position, input.recorded.position));
    input.recorded.position = position;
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

void cog_input_release_all(void) {
    cog_mutex_lock(&input.lock);
    for (uint32_t i = 0; i < COG_KEY_COUNT; i++) press(&input.recorded.keys[i], false);
    for (uint32_t i = 0; i < COG_MOUSE_BUTTON_COUNT; i++) press(&input.recorded.buttons[i], false);
    cog_mutex_unlock(&input.lock);
}

void cog_input_snapshot(void) {
    cog_mutex_lock(&input.lock);
    char *spare = input.snapshot.text;
    size_t spare_capacity = input.snapshot.capacity;
    input.snapshot = input.recorded;
    input_state *next = &input.recorded;
    for (uint32_t i = 0; i < COG_KEY_COUNT; i++) next->keys[i] &= DOWN;
    for (uint32_t i = 0; i < COG_MOUSE_BUTTON_COUNT; i++) next->buttons[i] &= DOWN;
    next->delta = next->wheel = (cog_vec2){};
    next->text = spare;
    next->capacity = spare_capacity;
    next->length = 0;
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
