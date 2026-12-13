// The input snapshot, shared by every system: the main thread records keys, mouse buttons, the mouse and typed text as
// each system's translation sees them, and each update takes the snapshot it reads as it starts, which the getters read
// from any thread, unchanged until the next update starts (api.md, Input; architecture.md, Input; platform.h).
//
// Down is a key's or button's state when the snapshot was taken; pressed, released and repeated, the mouse's delta and
// wheel, and the text add up since the snapshot before, so a tap between two updates reads pressed and released but
// not down. The layout's labels are recorded whole and read from the snapshot too, so a label stays as it is until the
// next update. Both states are under one lock: the main thread holds it only to record one piece of input.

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
    cog_key_label labels[COG_KEY_COUNT]; // the layout's; "" for the US name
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

void cog_input_key_repeat(cog_key key) {
    if (key == COG_KEY_UNKNOWN) return;
    cog_mutex_lock(&input.lock);
    input.recorded.keys[key] |= REPEATED;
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
    cog_mutex_lock(&input.lock);
    for (uint32_t key = 0; key < COG_KEY_COUNT; key++) {
        char *kept = input.recorded.labels[key];
        if (labelled(key) && shows(labels[key])) {
            memcpy(kept, labels[key], sizeof(cog_key_label));
            kept[sizeof(cog_key_label) - 1] = 0;
        } else {
            kept[0] = 0;
        }
    }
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

const char *cog_key_get_label(cog_key key) {
    if (!cog_key_ok(__func__, key)) return "";
    cog_mutex_lock(&input.lock);
    const char *label = input.snapshot.labels[key][0] ? input.snapshot.labels[key] : us_labels[key];
    cog_mutex_unlock(&input.lock);
    return label;
}
