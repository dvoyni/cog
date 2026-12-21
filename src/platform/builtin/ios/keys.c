// iOS's keys and typed text, as the window's view and its text view hand UIKit's presses and the keyboard's edits, into
// the shared input (platform.h's iOS's keys; architecture.md, Input). C, with no UIKit, so its tests reach it through
// the private header.
//
// A UIKey's keyCode is a HID usage of the keyboard page, which places its key, as SDL's scancodes, those same usages,
// do; a usage cog names no key for is not reported. ISO keyboards' key left of Return comes as Non-US #, which reads as
// Backslash, the key US keyboards have there, as SDL advises. UIKit repeats no key, so none reads repeated, though the
// text system types a held key's text again.
//
// iOS tells no hardware layout, so a key's label is what UIKit says it types with no modifier, as it goes down, in the
// form macOS's labels take; each key keeps its US name until it has gone down so.
//
// The text field's edits: its text, while it has no marked text, is diffed against what C was last told, as
// Android's field is, each code point deleted a Backspace and the text inserted typed, a newline reading as Enter;
// its marked text is the composition. The text system types a hardware key's text into the field after the key is
// read, so a newline while Return or the keypad's Enter is down, or a deletion while Backspace is, comes from that
// key, already read, and reads as nothing more; so do the text system's repeats of the held key.

#include "platform/builtin/platform.h"
#include "core/api.h"

#include <string.h>

// The cog_key of each usage, by its place; COG_KEY_UNKNOWN for a usage cog names no key for.
static const cog_key keys_of_usages[cog_ios_usage_count] = {
    [0x04] = COG_KEY_A, [0x05] = COG_KEY_B, [0x06] = COG_KEY_C, [0x07] = COG_KEY_D, [0x08] = COG_KEY_E,
    [0x09] = COG_KEY_F, [0x0A] = COG_KEY_G, [0x0B] = COG_KEY_H, [0x0C] = COG_KEY_I, [0x0D] = COG_KEY_J,
    [0x0E] = COG_KEY_K, [0x0F] = COG_KEY_L, [0x10] = COG_KEY_M, [0x11] = COG_KEY_N, [0x12] = COG_KEY_O,
    [0x13] = COG_KEY_P, [0x14] = COG_KEY_Q, [0x15] = COG_KEY_R, [0x16] = COG_KEY_S, [0x17] = COG_KEY_T,
    [0x18] = COG_KEY_U, [0x19] = COG_KEY_V, [0x1A] = COG_KEY_W, [0x1B] = COG_KEY_X, [0x1C] = COG_KEY_Y,
    [0x1D] = COG_KEY_Z,
    [0x1E] = COG_KEY_1, [0x1F] = COG_KEY_2, [0x20] = COG_KEY_3, [0x21] = COG_KEY_4, [0x22] = COG_KEY_5,
    [0x23] = COG_KEY_6, [0x24] = COG_KEY_7, [0x25] = COG_KEY_8, [0x26] = COG_KEY_9, [0x27] = COG_KEY_0,
    [0x28] = COG_KEY_ENTER, [0x29] = COG_KEY_ESCAPE, [0x2A] = COG_KEY_BACKSPACE, [0x2B] = COG_KEY_TAB,
    [0x2C] = COG_KEY_SPACE,
    [0x2D] = COG_KEY_MINUS, [0x2E] = COG_KEY_EQUAL, [0x2F] = COG_KEY_LEFT_BRACKET, [0x30] = COG_KEY_RIGHT_BRACKET,
    [0x31] = COG_KEY_BACKSLASH, [0x32] = COG_KEY_BACKSLASH, [0x33] = COG_KEY_SEMICOLON, [0x34] = COG_KEY_APOSTROPHE,
    [0x35] = COG_KEY_GRAVE, [0x36] = COG_KEY_COMMA, [0x37] = COG_KEY_PERIOD, [0x38] = COG_KEY_SLASH,
    [0x39] = COG_KEY_CAPS_LOCK,
    [0x3A] = COG_KEY_F1, [0x3B] = COG_KEY_F2, [0x3C] = COG_KEY_F3, [0x3D] = COG_KEY_F4, [0x3E] = COG_KEY_F5,
    [0x3F] = COG_KEY_F6, [0x40] = COG_KEY_F7, [0x41] = COG_KEY_F8, [0x42] = COG_KEY_F9, [0x43] = COG_KEY_F10,
    [0x44] = COG_KEY_F11, [0x45] = COG_KEY_F12,
    [0x46] = COG_KEY_PRINT_SCREEN, [0x47] = COG_KEY_SCROLL_LOCK, [0x48] = COG_KEY_PAUSE,
    [0x49] = COG_KEY_INSERT, [0x4A] = COG_KEY_HOME, [0x4B] = COG_KEY_PAGE_UP, [0x4C] = COG_KEY_DELETE,
    [0x4D] = COG_KEY_END, [0x4E] = COG_KEY_PAGE_DOWN,
    [0x4F] = COG_KEY_RIGHT, [0x50] = COG_KEY_LEFT, [0x51] = COG_KEY_DOWN, [0x52] = COG_KEY_UP,
    [0x53] = COG_KEY_NUM_LOCK, [0x54] = COG_KEY_KP_DIVIDE, [0x55] = COG_KEY_KP_MULTIPLY, [0x56] = COG_KEY_KP_SUBTRACT,
    [0x57] = COG_KEY_KP_ADD, [0x58] = COG_KEY_KP_ENTER,
    [0x59] = COG_KEY_KP_1, [0x5A] = COG_KEY_KP_2, [0x5B] = COG_KEY_KP_3, [0x5C] = COG_KEY_KP_4, [0x5D] = COG_KEY_KP_5,
    [0x5E] = COG_KEY_KP_6, [0x5F] = COG_KEY_KP_7, [0x60] = COG_KEY_KP_8, [0x61] = COG_KEY_KP_9, [0x62] = COG_KEY_KP_0,
    [0x63] = COG_KEY_KP_DECIMAL,
    [0x64] = COG_KEY_INTL_BACKSLASH, [0x65] = COG_KEY_MENU,
    [0xE0] = COG_KEY_LEFT_CTRL, [0xE1] = COG_KEY_LEFT_SHIFT, [0xE2] = COG_KEY_LEFT_ALT, [0xE3] = COG_KEY_LEFT_SUPER,
    [0xE4] = COG_KEY_RIGHT_CTRL, [0xE5] = COG_KEY_RIGHT_SHIFT, [0xE6] = COG_KEY_RIGHT_ALT,
    [0xE7] = COG_KEY_RIGHT_SUPER,
};

cog_key cog_ios_key_of_usage(uint32_t usage) {
    return usage < cog_ios_usage_count ? keys_of_usages[usage] : COG_KEY_UNKNOWN;
}

// The keys down, as UIKit's presses have them.
static bool down_now[COG_KEY_COUNT];

// What each key typed with no modifier as it last went down so; "" for the keys that have not.
static cog_key_label labels[COG_KEY_COUNT];

void cog_ios_read_press(uint32_t usage, bool down, const char *unmodified) {
    cog_key key = cog_ios_key_of_usage(usage);
    if (key == COG_KEY_UNKNOWN) return;
    down_now[key] = down;
    cog_input_key(key, down);
    if (!unmodified) return;
    cog_key_label label;
    cog_apple_label_key(unmodified, label);
    if (strcmp(label, labels[key]) == 0) return;
    memcpy(labels[key], label, sizeof label);
    cog_input_labels(labels);
}

// A key an edit stands for, pressed and released.
static void tap(cog_key key) {
    cog_input_key(key, true);
    cog_input_key(key, false);
}

void cog_ios_insert_text(const char *utf8) {
    // Its newlines, control characters, are dropped.
    cog_input_text(utf8);
    if (strchr(utf8, '\n') && !down_now[COG_KEY_ENTER] && !down_now[COG_KEY_KP_ENTER]) tap(COG_KEY_ENTER);
}

void cog_ios_delete_backward(void) {
    if (!down_now[COG_KEY_BACKSPACE]) tap(COG_KEY_BACKSPACE);
}

// The field's text as C was last told it, from core_api->alloc, of told_length bytes and terminated where any is held.
static char *told;
static size_t told_length, told_capacity;

void cog_ios_field_emptied(void) {
    told_length = 0;
}

// The byte offset into utf8 of units UTF-16 units, at the start of the character they end inside, as inside a pair.
static uint32_t utf8_offset(const char *utf8, uint32_t units) {
    uint32_t offset = 0;
    while (utf8[offset]) {
        unsigned char lead = (unsigned char)utf8[offset];
        uint32_t bytes = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
        uint32_t character_units = bytes == 4 ? 2 : 1;
        if (units < character_units) break;
        units -= character_units;
        offset += bytes;
    }
    return offset;
}

void cog_ios_field_edited(const char *text, const char *marked, uint32_t selection_start, uint32_t selection_end) {
    if (marked && marked[0]) {
        cog_input_composition(marked, utf8_offset(marked, selection_start), utf8_offset(marked, selection_end));
        return;
    }
    cog_input_composition("", 0, 0);
    size_t length = strlen(text), common = 0;
    while (common < told_length && common < length && told[common] == text[common]) common++;
    // A character differing in a later byte differs whole.
    while (common && ((unsigned char)text[common] & 0xC0) == 0x80) common--;
    if (!down_now[COG_KEY_BACKSPACE])
        for (size_t at = common; at < told_length; at++)
            if (((unsigned char)told[at] & 0xC0) != 0x80) tap(COG_KEY_BACKSPACE);
    cog_ios_insert_text(text + common);
    if (length + 1 > told_capacity) {
        told_capacity = length + 1;
        told = core_api->realloc(told, told_capacity);
    }
    memcpy(told, text, length + 1);
    told_length = length;
}

cog_ios_text_traits cog_ios_text_traits_of(cog_text_input kind) {
    // UIKeyboardType's values.
    enum { keyboard_default = 0, keyboard_url = 3, keyboard_number_pad = 4, keyboard_email = 7, keyboard_decimal = 8 };
    static const uint32_t keyboard_types[] = {
        [COG_TEXT_INPUT_NUMBER] = keyboard_number_pad, [COG_TEXT_INPUT_DECIMAL] = keyboard_decimal,
        [COG_TEXT_INPUT_EMAIL] = keyboard_email,       [COG_TEXT_INPUT_URL] = keyboard_url,
        [COG_TEXT_INPUT_PASSWORD] = keyboard_default,
    };
    return (cog_ios_text_traits){keyboard_types[kind], kind == COG_TEXT_INPUT_PASSWORD};
}
