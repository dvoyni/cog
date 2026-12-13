// Linux's keyboard, shared by X11 and Wayland (keyboard.h): the evdev codes of the keys by their place, as the Go
// engine's host and SDL place them, their labels from an xkbcommon keymap, and typed text through xkbcommon's Compose,
// as SDL's and GLFW's Wayland code types it; xkbcommon dlopen'd once, as the first keymap is read, so a game links no
// xkbcommon library (architecture.md, Input and Platform code).

#include "platform/linux/keyboard.h"
#include "platform/platform.h"

#include <dlfcn.h>
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>

// The cog_key of each evdev code, COG_KEY_UNKNOWN for one cog names no key for. The key beside the right Super is
// KEY_COMPOSE, as SDL maps it.
static const cog_key keys_of_evdev_codes[cog_linux_evdev_code_count] = {
    [KEY_A] = COG_KEY_A, [KEY_B] = COG_KEY_B, [KEY_C] = COG_KEY_C, [KEY_D] = COG_KEY_D, [KEY_E] = COG_KEY_E,
    [KEY_F] = COG_KEY_F, [KEY_G] = COG_KEY_G, [KEY_H] = COG_KEY_H, [KEY_I] = COG_KEY_I, [KEY_J] = COG_KEY_J,
    [KEY_K] = COG_KEY_K, [KEY_L] = COG_KEY_L, [KEY_M] = COG_KEY_M, [KEY_N] = COG_KEY_N, [KEY_O] = COG_KEY_O,
    [KEY_P] = COG_KEY_P, [KEY_Q] = COG_KEY_Q, [KEY_R] = COG_KEY_R, [KEY_S] = COG_KEY_S, [KEY_T] = COG_KEY_T,
    [KEY_U] = COG_KEY_U, [KEY_V] = COG_KEY_V, [KEY_W] = COG_KEY_W, [KEY_X] = COG_KEY_X, [KEY_Y] = COG_KEY_Y,
    [KEY_Z] = COG_KEY_Z,
    [KEY_0] = COG_KEY_0, [KEY_1] = COG_KEY_1, [KEY_2] = COG_KEY_2, [KEY_3] = COG_KEY_3, [KEY_4] = COG_KEY_4,
    [KEY_5] = COG_KEY_5, [KEY_6] = COG_KEY_6, [KEY_7] = COG_KEY_7, [KEY_8] = COG_KEY_8, [KEY_9] = COG_KEY_9,
    [KEY_F1] = COG_KEY_F1, [KEY_F2] = COG_KEY_F2, [KEY_F3] = COG_KEY_F3, [KEY_F4] = COG_KEY_F4,
    [KEY_F5] = COG_KEY_F5, [KEY_F6] = COG_KEY_F6, [KEY_F7] = COG_KEY_F7, [KEY_F8] = COG_KEY_F8,
    [KEY_F9] = COG_KEY_F9, [KEY_F10] = COG_KEY_F10, [KEY_F11] = COG_KEY_F11, [KEY_F12] = COG_KEY_F12,
    [KEY_ESC] = COG_KEY_ESCAPE, [KEY_ENTER] = COG_KEY_ENTER, [KEY_TAB] = COG_KEY_TAB,
    [KEY_BACKSPACE] = COG_KEY_BACKSPACE, [KEY_SPACE] = COG_KEY_SPACE,
    [KEY_INSERT] = COG_KEY_INSERT, [KEY_DELETE] = COG_KEY_DELETE, [KEY_HOME] = COG_KEY_HOME, [KEY_END] = COG_KEY_END,
    [KEY_PAGEUP] = COG_KEY_PAGE_UP, [KEY_PAGEDOWN] = COG_KEY_PAGE_DOWN,
    [KEY_LEFT] = COG_KEY_LEFT, [KEY_RIGHT] = COG_KEY_RIGHT, [KEY_UP] = COG_KEY_UP, [KEY_DOWN] = COG_KEY_DOWN,
    [KEY_GRAVE] = COG_KEY_GRAVE, [KEY_MINUS] = COG_KEY_MINUS, [KEY_EQUAL] = COG_KEY_EQUAL,
    [KEY_LEFTBRACE] = COG_KEY_LEFT_BRACKET, [KEY_RIGHTBRACE] = COG_KEY_RIGHT_BRACKET,
    [KEY_BACKSLASH] = COG_KEY_BACKSLASH, [KEY_102ND] = COG_KEY_INTL_BACKSLASH,
    [KEY_SEMICOLON] = COG_KEY_SEMICOLON, [KEY_APOSTROPHE] = COG_KEY_APOSTROPHE, [KEY_COMMA] = COG_KEY_COMMA,
    [KEY_DOT] = COG_KEY_PERIOD, [KEY_SLASH] = COG_KEY_SLASH,
    [KEY_LEFTSHIFT] = COG_KEY_LEFT_SHIFT, [KEY_RIGHTSHIFT] = COG_KEY_RIGHT_SHIFT,
    [KEY_LEFTCTRL] = COG_KEY_LEFT_CTRL, [KEY_RIGHTCTRL] = COG_KEY_RIGHT_CTRL,
    [KEY_LEFTALT] = COG_KEY_LEFT_ALT, [KEY_RIGHTALT] = COG_KEY_RIGHT_ALT,
    [KEY_LEFTMETA] = COG_KEY_LEFT_SUPER, [KEY_RIGHTMETA] = COG_KEY_RIGHT_SUPER, [KEY_COMPOSE] = COG_KEY_MENU,
    [KEY_CAPSLOCK] = COG_KEY_CAPS_LOCK, [KEY_NUMLOCK] = COG_KEY_NUM_LOCK, [KEY_SCROLLLOCK] = COG_KEY_SCROLL_LOCK,
    [KEY_SYSRQ] = COG_KEY_PRINT_SCREEN, [KEY_PAUSE] = COG_KEY_PAUSE,
    [KEY_KP0] = COG_KEY_KP_0, [KEY_KP1] = COG_KEY_KP_1, [KEY_KP2] = COG_KEY_KP_2, [KEY_KP3] = COG_KEY_KP_3,
    [KEY_KP4] = COG_KEY_KP_4, [KEY_KP5] = COG_KEY_KP_5, [KEY_KP6] = COG_KEY_KP_6, [KEY_KP7] = COG_KEY_KP_7,
    [KEY_KP8] = COG_KEY_KP_8, [KEY_KP9] = COG_KEY_KP_9,
    [KEY_KPDOT] = COG_KEY_KP_DECIMAL, [KEY_KPSLASH] = COG_KEY_KP_DIVIDE, [KEY_KPASTERISK] = COG_KEY_KP_MULTIPLY,
    [KEY_KPMINUS] = COG_KEY_KP_SUBTRACT, [KEY_KPPLUS] = COG_KEY_KP_ADD, [KEY_KPENTER] = COG_KEY_KP_ENTER,
};

cog_key cog_linux_key_of_evdev_code(uint32_t code) {
    return code < cog_linux_evdev_code_count ? keys_of_evdev_codes[code] : COG_KEY_UNKNOWN;
}

cog_key cog_linux_key_of_xkb_keycode(uint32_t keycode) {
    // Unsigned, a keycode below the offset wraps past every code the table reads.
    return cog_linux_key_of_evdev_code(keycode - cog_linux_xkb_keycode_offset);
}

cog_xkbcommon_functions cog_xkbcommon;
const char *cog_xkbcommon_library = "libxkbcommon.so.0";

static struct xkb_context *context;

const char *cog_xkbcommon_load(void) {
    static bool tried;
    static char why_not[256];
    if (tried) return why_not[0] ? why_not : nullptr;
    tried = true;
    void *library = dlopen(cog_xkbcommon_library, RTLD_NOW | RTLD_LOCAL);
    if (!library) {
        snprintf(why_not, sizeof why_not, "%s could not be loaded: %s", cog_xkbcommon_library, dlerror());
        return why_not;
    }
#define COG_XKBCOMMON_LOAD(name)                                                                                       \
    cog_xkbcommon.name = (typeof(name) *)dlsym(library, #name);                                                        \
    if (!cog_xkbcommon.name) {                                                                                         \
        snprintf(why_not, sizeof why_not, "%s lacks %s", cog_xkbcommon_library, #name);                                \
        return why_not;                                                                                                \
    }
    COG_XKBCOMMON_FUNCTIONS(COG_XKBCOMMON_LOAD)
#undef COG_XKBCOMMON_LOAD
    context = cog_xkbcommon.xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (!context) snprintf(why_not, sizeof why_not, "xkbcommon made no context");
    return why_not[0] ? why_not : nullptr;
}

struct xkb_context *cog_xkbcommon_context(void) {
    return context;
}

// What the key of keycode types at the first level of layout, upper-cased, into label: "" for nothing, such as a dead
// key, which types no character of its own.
static void read_label(struct xkb_keymap *keymap, xkb_keycode_t keycode, xkb_layout_index_t layout,
                       cog_key_label label) {
    const xkb_keysym_t *keysyms;
    if (cog_xkbcommon.xkb_keymap_key_get_syms_by_level(keymap, keycode, layout, 0, &keysyms) < 1) return;
    xkb_keysym_t upper = cog_xkbcommon.xkb_keysym_to_upper(keysyms[0]);
    if (cog_xkbcommon.xkb_keysym_to_utf8(upper, label, sizeof(cog_key_label)) <= 0) label[0] = 0;
}

void cog_linux_read_labels(struct xkb_state *state) {
    struct xkb_keymap *keymap = cog_xkbcommon.xkb_state_get_keymap(state);
    cog_key_label labels[COG_KEY_COUNT] = {};
    for (uint32_t code = 0; code < cog_linux_evdev_code_count; code++) {
        cog_key key = keys_of_evdev_codes[code];
        if (key == COG_KEY_UNKNOWN) continue;
        xkb_keycode_t keycode = code + cog_linux_xkb_keycode_offset;
        xkb_layout_index_t layout = cog_xkbcommon.xkb_state_key_get_layout(state, keycode);
        if (layout != XKB_LAYOUT_INVALID) read_label(keymap, keycode, layout, labels[key]);
    }
    cog_input_labels(labels);
}

void cog_linux_use_us_labels(const char *why_not) {
    static bool logged;
    if (!logged) cog_log(COG_LOG_WARN, "keyboard: keys show their US labels, since %s", why_not);
    logged = true;
    cog_input_labels((const cog_key_label[COG_KEY_COUNT]){});
}

// The Compose state keys are typed through, built from the locale's table as the first key is typed: NULL where the
// locale has none, or before then.
static struct {
    bool table_asked;                // whether the locale's table was asked for
    struct xkb_compose_state *state; // NULL where the locale has no table
} compose;

// The locale whose Compose table keys are typed through: LC_ALL, LC_CTYPE, then LANG, the first set and not empty, as
// setlocale reads LC_CTYPE; else "C", which xkbcommon reads as en_US.UTF-8.
static const char *compose_locale(void) {
    static const char *const variables[] = {"LC_ALL", "LC_CTYPE", "LANG"};
    for (size_t i = 0; i < sizeof variables / sizeof *variables; i++) {
        const char *locale = getenv(variables[i]);
        if (locale && *locale) return locale;
    }
    return "C";
}

static struct xkb_compose_state *compose_state(void) {
    if (compose.table_asked) return compose.state;
    compose.table_asked = true;
    const char *locale = compose_locale();
    struct xkb_compose_table *table = cog_xkbcommon.xkb_compose_table_new_from_locale(
        cog_xkbcommon_context(), locale, XKB_COMPOSE_COMPILE_NO_FLAGS);
    if (!table) {
        cog_log(COG_LOG_WARN,
                "keyboard: keys type their own characters, since xkbcommon has no Compose table for \"%s\"", locale);
        return nullptr;
    }
    compose.state = cog_xkbcommon.xkb_compose_state_new(table, XKB_COMPOSE_STATE_NO_FLAGS);
    // The state holds the table.
    cog_xkbcommon.xkb_compose_table_unref(table);
    return compose.state;
}

void cog_linux_type_key(struct xkb_state *state, xkb_keycode_t keycode) {
    // Room for any Compose result the locales' tables hold; xkbcommon cuts a longer one, terminated.
    char text[64];
    struct xkb_compose_state *sequence_state = compose_state();
    xkb_keysym_t keysym = cog_xkbcommon.xkb_state_key_get_one_sym(state, keycode);
    // A modifier's keysym is ignored, leaving a sequence in progress as it was, and types nothing of its own.
    if (sequence_state && cog_xkbcommon.xkb_compose_state_feed(sequence_state, keysym) == XKB_COMPOSE_FEED_ACCEPTED)
        switch (cog_xkbcommon.xkb_compose_state_get_status(sequence_state)) {
        case XKB_COMPOSE_COMPOSING:
        case XKB_COMPOSE_CANCELLED: return;
        case XKB_COMPOSE_COMPOSED:
            // The next key fed starts a new sequence.
            cog_xkbcommon.xkb_compose_state_get_utf8(sequence_state, text, sizeof text);
            cog_input_text(text);
            return;
        case XKB_COMPOSE_NOTHING: break;
        }
    // With Ctrl, xkbcommon gives a letter's control character, which cog_input_text drops, as it drops Enter's.
    cog_xkbcommon.xkb_state_key_get_utf8(state, keycode, text, sizeof text);
    cog_input_text(text);
}

void cog_linux_drop_composition(void) {
    if (compose.state) cog_xkbcommon.xkb_compose_state_reset(compose.state);
}
