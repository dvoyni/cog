// The web's keyboard and typed text (architecture.md, Input): the page's keydown and keyup events read as cog_keys into
// the input snapshot by their KeyboardEvent.code, the key's place, never by their key, which follows the layout; each
// key's label from the browser's keyboard layout map where it has one; and text and the composition from a hidden input
// element that cog.js focuses while text input is on, placed at the candidate area's caret. cog.js's keyboard part,
// keyboard.js, listens; this file holds the table of codes and hands what it hears to the shared input code.
//
// A keydown the browser marks as a repeat is the system's repeat, never a press, and a code with no cog_key is
// ignored. The codes are the UI Events KeyboardEvent code values, as SDL's and sokol_app's Emscripten backends map
// them, with Firefox's older names of the Super keys beside the current ones.

#include "core/core.h"
#include "platform/platform.h"
#include "cog.h"
#include "core/api.h"

#define COG_JS(name) [[clang::import_module("cog"), clang::import_name(name)]]

// A KeyboardEvent.code and the cog_key of its place.
typedef struct key_of_code {
    const char *code;
    cog_key key;
} key_of_code;

static const key_of_code keys_of_codes[] = {
    {"KeyA", COG_KEY_A}, {"KeyB", COG_KEY_B}, {"KeyC", COG_KEY_C}, {"KeyD", COG_KEY_D}, {"KeyE", COG_KEY_E},
    {"KeyF", COG_KEY_F}, {"KeyG", COG_KEY_G}, {"KeyH", COG_KEY_H}, {"KeyI", COG_KEY_I}, {"KeyJ", COG_KEY_J},
    {"KeyK", COG_KEY_K}, {"KeyL", COG_KEY_L}, {"KeyM", COG_KEY_M}, {"KeyN", COG_KEY_N}, {"KeyO", COG_KEY_O},
    {"KeyP", COG_KEY_P}, {"KeyQ", COG_KEY_Q}, {"KeyR", COG_KEY_R}, {"KeyS", COG_KEY_S}, {"KeyT", COG_KEY_T},
    {"KeyU", COG_KEY_U}, {"KeyV", COG_KEY_V}, {"KeyW", COG_KEY_W}, {"KeyX", COG_KEY_X}, {"KeyY", COG_KEY_Y},
    {"KeyZ", COG_KEY_Z},
    {"Digit0", COG_KEY_0}, {"Digit1", COG_KEY_1}, {"Digit2", COG_KEY_2}, {"Digit3", COG_KEY_3},
    {"Digit4", COG_KEY_4}, {"Digit5", COG_KEY_5}, {"Digit6", COG_KEY_6}, {"Digit7", COG_KEY_7},
    {"Digit8", COG_KEY_8}, {"Digit9", COG_KEY_9},
    {"F1", COG_KEY_F1}, {"F2", COG_KEY_F2}, {"F3", COG_KEY_F3}, {"F4", COG_KEY_F4}, {"F5", COG_KEY_F5},
    {"F6", COG_KEY_F6}, {"F7", COG_KEY_F7}, {"F8", COG_KEY_F8}, {"F9", COG_KEY_F9}, {"F10", COG_KEY_F10},
    {"F11", COG_KEY_F11}, {"F12", COG_KEY_F12},
    {"Escape", COG_KEY_ESCAPE}, {"Enter", COG_KEY_ENTER}, {"Tab", COG_KEY_TAB}, {"Backspace", COG_KEY_BACKSPACE},
    {"Space", COG_KEY_SPACE},
    {"Insert", COG_KEY_INSERT}, {"Delete", COG_KEY_DELETE}, {"Home", COG_KEY_HOME}, {"End", COG_KEY_END},
    {"PageUp", COG_KEY_PAGE_UP}, {"PageDown", COG_KEY_PAGE_DOWN},
    {"ArrowLeft", COG_KEY_LEFT}, {"ArrowRight", COG_KEY_RIGHT}, {"ArrowUp", COG_KEY_UP}, {"ArrowDown", COG_KEY_DOWN},
    {"Backquote", COG_KEY_GRAVE}, {"Minus", COG_KEY_MINUS}, {"Equal", COG_KEY_EQUAL},
    {"BracketLeft", COG_KEY_LEFT_BRACKET}, {"BracketRight", COG_KEY_RIGHT_BRACKET}, {"Backslash", COG_KEY_BACKSLASH},
    {"IntlBackslash", COG_KEY_INTL_BACKSLASH},
    {"Semicolon", COG_KEY_SEMICOLON}, {"Quote", COG_KEY_APOSTROPHE}, {"Comma", COG_KEY_COMMA},
    {"Period", COG_KEY_PERIOD}, {"Slash", COG_KEY_SLASH},
    {"ShiftLeft", COG_KEY_LEFT_SHIFT}, {"ShiftRight", COG_KEY_RIGHT_SHIFT}, {"ControlLeft", COG_KEY_LEFT_CTRL},
    {"ControlRight", COG_KEY_RIGHT_CTRL}, {"AltLeft", COG_KEY_LEFT_ALT}, {"AltRight", COG_KEY_RIGHT_ALT},
    {"MetaLeft", COG_KEY_LEFT_SUPER}, {"MetaRight", COG_KEY_RIGHT_SUPER}, {"OSLeft", COG_KEY_LEFT_SUPER},
    {"OSRight", COG_KEY_RIGHT_SUPER}, {"ContextMenu", COG_KEY_MENU},
    {"CapsLock", COG_KEY_CAPS_LOCK}, {"NumLock", COG_KEY_NUM_LOCK}, {"ScrollLock", COG_KEY_SCROLL_LOCK},
    {"PrintScreen", COG_KEY_PRINT_SCREEN}, {"Pause", COG_KEY_PAUSE},
    {"Numpad0", COG_KEY_KP_0}, {"Numpad1", COG_KEY_KP_1}, {"Numpad2", COG_KEY_KP_2}, {"Numpad3", COG_KEY_KP_3},
    {"Numpad4", COG_KEY_KP_4}, {"Numpad5", COG_KEY_KP_5}, {"Numpad6", COG_KEY_KP_6}, {"Numpad7", COG_KEY_KP_7},
    {"Numpad8", COG_KEY_KP_8}, {"Numpad9", COG_KEY_KP_9},
    {"NumpadDecimal", COG_KEY_KP_DECIMAL}, {"NumpadDivide", COG_KEY_KP_DIVIDE},
    {"NumpadMultiply", COG_KEY_KP_MULTIPLY}, {"NumpadSubtract", COG_KEY_KP_SUBTRACT}, {"NumpadAdd", COG_KEY_KP_ADD},
    {"NumpadEnter", COG_KEY_KP_ENTER},
};

// cog.js's: from now until the game stops, tells the game of the page's keys, by the codes of count entries, of the
// layout map's labels as it reads them, and of the hidden input's text while text input is on.
COG_JS("watch_keyboard") void cog_web_watch_keyboard_events(const key_of_code *entries, size_t count);

// cog.js's: what the layout map read last types on each key it names, upper-cased, into labels, COG_KEY_COUNT of
// them, leaving the others as they are.
COG_JS("read_key_labels") void cog_web_read_key_labels(cog_key_label *labels);

// cog.js's: copies the text the hidden input committed, or its composition, the length bytes cog_web_text_typed or
// cog_web_composition_changed was told, to destination.
COG_JS("copy_typed_text") void cog_web_copy_typed_text(char *destination);

void cog_web_watch_keyboard(void) {
    cog_web_watch_keyboard_events(keys_of_codes, sizeof keys_of_codes / sizeof *keys_of_codes);
}

// cog.js's, at each keydown and keyup of a code in the table: key went down, a repeat where the browser marks it so,
// or up.
[[clang::export_name("cog_web_key_changed")]] void cog_web_key_changed(cog_key key, bool down, bool repeat) {
    if (down && repeat)
        cog_input_key_repeat(key);
    else
        cog_input_key(key, down);
}

// cog.js's, once it has read the layout map, at the loop's start and later: the labels it gives, for the next update.
[[clang::export_name("cog_web_layout_read")]] void cog_web_layout_read(void) {
    cog_key_label labels[COG_KEY_COUNT] = {};
    cog_web_read_key_labels(labels);
    cog_input_labels(labels);
}

// cog.js's, as the hidden input commits text, length bytes of UTF-8, which cog_web_copy_typed_text copies.
[[clang::export_name("cog_web_text_typed")]] void cog_web_text_typed(size_t length) {
    char *text = core_api->alloc(length + 1);
    cog_web_copy_typed_text(text);
    text[length] = 0;
    cog_input_text(text);
    core_api->free(text);
}

// cog.js's, at each input event inside a composition and as one ends: the composition, length bytes of UTF-8, which
// cog_web_copy_typed_text copies, and its caret or range in bytes, clamped by the shared input code.
[[clang::export_name("cog_web_composition_changed")]] void cog_web_composition_changed(size_t length, uint32_t start,
                                                                                        uint32_t end) {
    char *text = core_api->alloc(length + 1);
    cog_web_copy_typed_text(text);
    text[length] = 0;
    cog_input_composition(text, start, end);
    core_api->free(text);
}
