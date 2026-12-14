// What Linux's keyboard code shares between X11 and Wayland: each key's evdev code read as a cog_key, by its place,
// and xkbcommon, loaded at run time from libxkbcommon.so.0 into a table compiled against the vendored headers, which
// gives each key's label from a keymap and types text through the locale's Compose sequences (architecture.md, Input
// and Platform code). All of it is the main thread's.

#ifndef COG_PLATFORM_LINUX_KEYBOARD_H
#define COG_PLATFORM_LINUX_KEYBOARD_H

#include "cog.h"

#include <xkbcommon/xkbcommon-compose.h>
#include <xkbcommon/xkbcommon.h>

#include <stdint.h>

// The cog_key of the key of evdev code, as linux/input-event-codes.h numbers them: what Wayland's wl_keyboard.key
// carries, and an X11 keycode less 8. COG_KEY_UNKNOWN for a code cog names no key for.
cog_key cog_linux_key_of_evdev_code(uint32_t code);

// The codes cog_linux_key_of_evdev_code reads: every evdev code it names a key for is below this.
constexpr uint32_t cog_linux_evdev_code_count = 128;

// What XKB adds to a key's evdev code for its keycode, X11's keycode.
constexpr uint32_t cog_linux_xkb_keycode_offset = 8;

// The cog_key of the key of XKB keycode: COG_KEY_UNKNOWN for one cog names no key for.
cog_key cog_linux_key_of_xkb_keycode(uint32_t keycode);

// xkbcommon's functions cog calls, each loaded by its name: a ticket that calls another adds it here.
#define COG_XKBCOMMON_FUNCTIONS(X)                                                                                     \
    X(xkb_compose_state_feed)                                                                                          \
    X(xkb_compose_state_get_status)                                                                                    \
    X(xkb_compose_state_get_utf8)                                                                                      \
    X(xkb_compose_state_new)                                                                                           \
    X(xkb_compose_state_reset)                                                                                         \
    X(xkb_compose_table_new_from_locale)                                                                               \
    X(xkb_compose_table_unref)                                                                                         \
    X(xkb_context_new)                                                                                                 \
    X(xkb_keymap_key_get_syms_by_level)                                                                                \
    X(xkb_keymap_key_repeats)                                                                                          \
    X(xkb_keymap_new_from_string)                                                                                      \
    X(xkb_keymap_unref)                                                                                                \
    X(xkb_keysym_to_upper)                                                                                             \
    X(xkb_keysym_to_utf8)                                                                                              \
    X(xkb_state_get_keymap)                                                                                            \
    X(xkb_state_key_get_layout)                                                                                        \
    X(xkb_state_key_get_one_sym)                                                                                       \
    X(xkb_state_key_get_utf8)                                                                                          \
    X(xkb_state_new)                                                                                                   \
    X(xkb_state_serialize_mods)                                                                                        \
    X(xkb_state_unref)                                                                                                 \
    X(xkb_state_update_mask)

#define COG_XKBCOMMON_FIELD(name) typeof(name) *name;
typedef struct cog_xkbcommon_functions {
    COG_XKBCOMMON_FUNCTIONS(COG_XKBCOMMON_FIELD)
} cog_xkbcommon_functions;
#undef COG_XKBCOMMON_FIELD

// The table, filled by cog_xkbcommon_load.
extern cog_xkbcommon_functions cog_xkbcommon;

// The library cog_xkbcommon_load opens: libxkbcommon.so.0, unless a test names another.
extern const char *cog_xkbcommon_library;

// Loads xkbcommon into cog_xkbcommon, once: NULL, or why it could not, the same each time it is called again.
const char *cog_xkbcommon_load(void);

// The context keymaps are made in, made as xkbcommon first loads: NULL until then.
struct xkb_context *cog_xkbcommon_context(void);

// Records each key's label from state's keymap: the keysym of its first level in the layout state puts it in, as text,
// upper-cased as on a keycap.
void cog_linux_read_labels(struct xkb_state *state);

// Records the US labels, logging once in the process why the layout's cannot be read: why_not, such as a library that
// could not be loaded.
void cog_linux_use_us_labels(const char *why_not);

// Types the key of keycode, going down or repeating, as committed text: its keysym in state, which holds the modifiers
// and group in force, fed to a Compose state built from the locale's table as the first key is typed, the locale from
// LC_ALL, LC_CTYPE, then LANG, with the user's ~/.XCompose as xkbcommon reads it. A finished sequence commits its
// result, a key outside any sequence its own character, and a cancelled one nothing. Where the locale has no table,
// keys type their own characters, which is logged once.
void cog_linux_type_key(struct xkb_state *state, xkb_keycode_t keycode);

// Drops the Compose sequence in progress, so that it commits nothing: as text input turns off or the focus goes.
void cog_linux_drop_composition(void);

#endif // COG_PLATFORM_LINUX_KEYBOARD_H
