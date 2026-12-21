// Linux's keyboard, shared by X11 and Wayland (keyboard.h): the labels of the keys read by their evdev codes
// (posix/evdev_keys.c) from an xkbcommon keymap, and typed text through xkbcommon's Compose, as SDL's and GLFW's
// Wayland code types it; xkbcommon dlopen'd once, as the first keymap is read, so a game links no xkbcommon library
// (architecture.md, Input and Platform code).

#include "platform/builtin/linux/keyboard.h"
#include "platform/builtin/platform.h"
#include "core/api.h"

#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>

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
        cog_key key = cog_linux_key_of_evdev_code(code);
        if (key == COG_KEY_UNKNOWN) continue;
        xkb_keycode_t keycode = code + cog_linux_xkb_keycode_offset;
        xkb_layout_index_t layout = cog_xkbcommon.xkb_state_key_get_layout(state, keycode);
        if (layout != XKB_LAYOUT_INVALID) read_label(keymap, keycode, layout, labels[key]);
    }
    cog_input_labels(labels);
}

void cog_linux_use_us_labels(const char *why_not) {
    static bool logged;
    if (!logged) core_api->log(COG_LOG_WARN, "keyboard: keys show their US labels, since %s", why_not);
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
        core_api->log(COG_LOG_WARN,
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
