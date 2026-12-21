// Linux's Wayland keyboard: the seat's wl_keyboard, its keys read by their place, their labels from the compositor's
// keymap, each key repeated by cog, and typed text through IBus, then text-input-v3, then the locale's Compose
// (architecture.md, Input and Platform code; wayland.h).
//
// The compositor's keymap, a file it hands over, is compiled by xkbcommon into the state keys are typed in, with the
// modifiers and group each modifiers event tells, and the labels are read from it through keyboard.c, again at each
// new keymap and each change of group. Without xkbcommon, or a keymap of XKB's, keys show their US labels, which is
// logged once, and no text is typed. A key's code is its evdev code, read through keyboard.c's table, which X11's keys
// share; a code with no cog_key is dropped. The keyboard's leave releases every key still down.
//
// Wayland leaves repeating to clients, and the seat is bound below wl_keyboard 10, so the compositor sends none: a key
// the keymap marks as repeating, pressed, repeats at repeat_info's delay and rate in the loop's time, each repeat a
// down of the key held and typing its text again, until it goes up, another repeating key goes down, the keymap or the
// rate changes or the keyboard leaves; a key that does not repeat, such as Shift, leaves the repeat going.
// The repeats due are given as each frame's events have been read.
//
// While text input is on, each key going down and up, and each repeat, goes to IBus (ibus.c), which reads it once it
// answers; where IBus does not hold it, the key is read at once and, going down, typed through keyboard.c's Compose
// state. IBus places its candidates at the candidate area's caret, in the window's pixels. Where IBus counts as gone,
// the seat's text-input-v3 is enabled while the keyboard is in the window and the text input has entered it; at the
// done that applies them, the text its input method commits is typed and its preedit given as the composition, and
// nothing is deleted around the cursor, since cog tells the input method no text around it. The candidate area's caret
// goes to set_cursor_rectangle, in surface-local units, after each enable, which resets it, and as it changes. Keys
// its input method passes over still come as keys, typed through Compose. Turning text input off types the preedit out
// and disables text-input-v3, as any disable does, lets IBus go and drops a Compose sequence in progress, as the
// keyboard's leave drops it.

// mmap's MAP_PRIVATE, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "platform/builtin/linux/ibus.h"
#include "platform/builtin/linux/keyboard.h"
#include "platform/builtin/linux/wayland.h"
#include "platform/builtin/platform.h"
#include "core/api.h"

#include <math.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

struct zwp_text_input_v3 *cog_wayland_text_input;

cog_wayland_text_input_calls cog_wayland_text_input_requests = {
    .enable = zwp_text_input_v3_enable,
    .disable = zwp_text_input_v3_disable,
    .set_content_type = zwp_text_input_v3_set_content_type,
    .set_cursor_rectangle = zwp_text_input_v3_set_cursor_rectangle,
    .commit = zwp_text_input_v3_commit,
};

static struct {
    struct wl_keyboard *proxy; // the seat's, NULL while it has none
    struct xkb_state *state;   // the compositor's keymap's, with the modifiers in force; NULL without one
    xkb_layout_index_t group;  // the group in force, as the modifiers event told it last
    bool focused;              // the keyboard is in the window
    cog_text_input kind;       // text input's, COG_TEXT_INPUT_OFF while it is off
    bool text_input_entered;   // text-input-v3 has entered the window
    cog_text_input text_input_kind; // the kind text-input-v3 is enabled with, COG_TEXT_INPUT_OFF while disabled
    char *committed;           // what text-input-v3 committed since its last done, from core_api->alloc; NULL for nothing
    char *preedit;             // the preedit since its last done, from core_api->alloc; NULL for none
    uint32_t preedit_start, preedit_end; // its caret or range, in bytes
    char *composition;         // the preedit as the last done applied it, from core_api->alloc; NULL for none
    bool area_set;             // the candidate area is known
    cog_rect area;             // the candidate area, in window pixels, and its caret in from its left
    float caret_x;
    struct {
        int32_t rate;           // repeats a second; 0 for none
        double delay;           // seconds before the first
        uint32_t code;          // the evdev code of the key repeating, while repeating
        bool repeating;
        double first_at;        // the first repeat's time, by cog_hooks.clock
        uint64_t given_count;   // the repeats given since
    } repeat;
} keyboard;

// Reads the key of evdev code going down, a repeat included, or up: through IBus where it holds the key, else at once
// and, while text input is on, typed through Compose going down after it, so the ordered events list its text after
// its press.
static void read_key(uint32_t code, bool down) {
    xkb_keycode_t keycode = code + cog_linux_xkb_keycode_offset;
    if (keyboard.state && cog_ibus_hold_key(keyboard.state, keycode, down)) return;
    bool typing = keyboard.kind != COG_TEXT_INPUT_OFF && keyboard.state;
    cog_input_key(cog_linux_key_of_evdev_code(code), down);
    if (typing && down) cog_linux_type_key(keyboard.state, keycode);
}

// The candidate area's caret, a pixel wide, sent to text-input-v3 in surface-local units, the window's pixels over its
// scale, where it is known: its commit is the caller's.
static void send_cursor_rectangle(void) {
    if (!keyboard.area_set) return;
    float scale = cog_wayland_scale();
    if (scale <= 0) scale = 1;
    float x = (keyboard.area.x + keyboard.caret_x) / scale, y = keyboard.area.y / scale;
    cog_wayland_text_input_requests.set_cursor_rectangle(cog_wayland_text_input, (int32_t)floorf(x),
                                                         (int32_t)floorf(y), 1,
                                                         (int32_t)ceilf(keyboard.area.h / scale));
}

// The preedit the last done applied typed out, as text-input-v3 is disabled, and the composition ended.
static void type_out_preedit(void) {
    if (!keyboard.composition) return;
    cog_input_text(keyboard.composition);
    cog_input_composition("", 0, 0);
    core_api->free(keyboard.composition);
    keyboard.composition = nullptr;
}

// Enables text-input-v3 where IBus counts as gone, text input is on, the keyboard is in the window and the text input
// has entered it; disables it otherwise. Enabled, it is given the kind's content type, again after each enable, which
// resets it, and as the kind changes: a password's text hidden and sensitive, so that the input method neither shows
// nor learns it.
static void follow_text_input(void) {
    bool enable = cog_wayland_text_input && keyboard.kind != COG_TEXT_INPUT_OFF && keyboard.focused &&
                  keyboard.text_input_entered && cog_ibus_is_gone();
    cog_text_input kind = enable ? keyboard.kind : COG_TEXT_INPUT_OFF;
    if (kind == keyboard.text_input_kind) return;
    bool was_enabled = keyboard.text_input_kind != COG_TEXT_INPUT_OFF;
    keyboard.text_input_kind = kind;
    if (!enable) {
        type_out_preedit();
        cog_wayland_text_input_requests.disable(cog_wayland_text_input);
    } else {
        static const uint32_t purposes[] = {
            [COG_TEXT_INPUT_TEXT] = ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_NORMAL,
            [COG_TEXT_INPUT_NUMBER] = ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_DIGITS,
            [COG_TEXT_INPUT_DECIMAL] = ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_NUMBER,
            [COG_TEXT_INPUT_EMAIL] = ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_EMAIL,
            [COG_TEXT_INPUT_URL] = ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_URL,
            [COG_TEXT_INPUT_PASSWORD] = ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_PASSWORD,
        };
        uint32_t hint = kind == COG_TEXT_INPUT_PASSWORD
                            ? ZWP_TEXT_INPUT_V3_CONTENT_HINT_HIDDEN_TEXT | ZWP_TEXT_INPUT_V3_CONTENT_HINT_SENSITIVE_DATA
                            : ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE;
        if (!was_enabled) cog_wayland_text_input_requests.enable(cog_wayland_text_input);
        cog_wayland_text_input_requests.set_content_type(cog_wayland_text_input, hint, purposes[kind]);
        if (!was_enabled) send_cursor_rectangle();
    }
    cog_wayland_text_input_requests.commit(cog_wayland_text_input);
}

static void stop_repeat(void) {
    keyboard.repeat.repeating = false;
}

// ---- What the keyboard tells

void cog_wayland_hear_keymap(uint32_t format, int32_t fd, uint32_t size) {
    const char *why_not = nullptr;
    struct xkb_state *state = nullptr;
    if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1)
        why_not = "the Wayland compositor sent no XKB keymap";
    else
        why_not = cog_xkbcommon_load();
    if (!why_not) {
        // A private mapping, as wl_keyboard 7 requires; the keymap's text ends in a NUL, counted in size.
        char *text = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (text == MAP_FAILED) {
            why_not = "the Wayland compositor's keymap could not be read";
        } else {
            struct xkb_keymap *keymap = cog_xkbcommon.xkb_keymap_new_from_string(
                cog_xkbcommon_context(), text, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
            munmap(text, size);
            if (keymap) {
                state = cog_xkbcommon.xkb_state_new(keymap);
                // The state holds the keymap.
                cog_xkbcommon.xkb_keymap_unref(keymap);
            }
            if (!state) why_not = "xkbcommon could not compile the Wayland compositor's keymap";
        }
    }
    close(fd);
    if (keyboard.state) cog_xkbcommon.xkb_state_unref(keyboard.state);
    keyboard.state = state;
    keyboard.group = 0;
    stop_repeat();
    if (state)
        cog_linux_read_labels(state);
    else
        cog_linux_use_us_labels(why_not);
}

void cog_wayland_hear_keyboard_enter(void) {
    keyboard.focused = true;
    cog_ibus_set_focus(true);
    follow_text_input();
}

void cog_wayland_hear_keyboard_leave(void) {
    keyboard.focused = false;
    stop_repeat();
    for (int key = COG_KEY_UNKNOWN + 1; key < COG_KEY_COUNT; key++) cog_input_key((cog_key)key, false);
    cog_ibus_set_focus(false);
    cog_linux_drop_composition();
    follow_text_input();
}

// Whether the key of evdev code repeats while held: the keymap marks it so, as it marks no modifier, and the rate is
// not 0.
static bool repeats(uint32_t code) {
    return keyboard.state && keyboard.repeat.rate > 0 &&
           cog_xkbcommon.xkb_keymap_key_repeats(cog_xkbcommon.xkb_state_get_keymap(keyboard.state),
                                                code + cog_linux_xkb_keycode_offset);
}

void cog_wayland_hear_key(uint32_t code, uint32_t state) {
    bool down = state == WL_KEYBOARD_KEY_STATE_PRESSED;
    // A key that repeats takes the repeat over, and one that does not, such as Shift, leaves it, as SDL and GTK do.
    if (down && repeats(code))
        keyboard.repeat = (typeof(keyboard.repeat)){.rate = keyboard.repeat.rate,
                                                    .delay = keyboard.repeat.delay,
                                                    .code = code,
                                                    .repeating = true,
                                                    .first_at = cog_hooks.clock() + keyboard.repeat.delay};
    else if (!down && code == keyboard.repeat.code)
        stop_repeat();
    read_key(code, down);
}

void cog_wayland_hear_modifiers(uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group) {
    if (!keyboard.state) return;
    cog_xkbcommon.xkb_state_update_mask(keyboard.state, depressed, latched, locked, 0, 0, group);
    if (group == keyboard.group) return;
    keyboard.group = group;
    cog_linux_read_labels(keyboard.state);
}

void cog_wayland_hear_repeat_info(int32_t rate, int32_t delay) {
    keyboard.repeat.rate = rate > 0 ? rate : 0;
    keyboard.repeat.delay = (delay > 0 ? delay : 0) / 1000.0;
    stop_repeat();
}

void cog_wayland_repeat_keys(void) {
    if (!keyboard.repeat.repeating) return;
    double since_first = cog_hooks.clock() - keyboard.repeat.first_at;
    if (since_first < 0) return;
    // Counted from the first, so that no rounding builds up over a long hold.
    uint64_t due = (uint64_t)floor(since_first * keyboard.repeat.rate) + 1;
    for (; keyboard.repeat.given_count < due; keyboard.repeat.given_count++) read_key(keyboard.repeat.code, true);
}

// ---- What text-input-v3 tells

void cog_wayland_hear_text_input_enter(void) {
    keyboard.text_input_entered = true;
    follow_text_input();
}

void cog_wayland_hear_text_input_leave(void) {
    // The compositor ignores the text input's requests until it enters again, and it enters disabled.
    keyboard.text_input_entered = false;
    keyboard.text_input_kind = COG_TEXT_INPUT_OFF;
    type_out_preedit();
}

void cog_wayland_hear_preedit_string(const char *text, int32_t begin, int32_t end) {
    core_api->free(keyboard.preedit);
    keyboard.preedit = nullptr;
    if (!text || !*text) return;
    size_t size = strlen(text) + 1;
    keyboard.preedit = core_api->alloc(size);
    memcpy(keyboard.preedit, text, size);
    // No caret, both -1, puts it at the end; the shared input code clamps the rest.
    keyboard.preedit_start = begin < 0 ? UINT32_MAX : (uint32_t)begin;
    keyboard.preedit_end = end < 0 ? UINT32_MAX : (uint32_t)end;
}

void cog_wayland_hear_commit_string(const char *text) {
    core_api->free(keyboard.committed);
    keyboard.committed = nullptr;
    if (!text) return;
    size_t size = strlen(text) + 1;
    keyboard.committed = core_api->alloc(size);
    memcpy(keyboard.committed, text, size);
}

void cog_wayland_hear_text_input_done(void) {
    if (keyboard.text_input_kind != COG_TEXT_INPUT_OFF) {
        if (keyboard.committed) cog_input_text(keyboard.committed);
        cog_input_composition(keyboard.preedit ? keyboard.preedit : "", keyboard.preedit_start, keyboard.preedit_end);
        core_api->free(keyboard.composition);
        keyboard.composition = keyboard.preedit;
        keyboard.preedit = nullptr;
    }
    core_api->free(keyboard.committed);
    core_api->free(keyboard.preedit);
    keyboard.committed = keyboard.preedit = nullptr;
}

// ---- The listeners, which hand the events on for the window's surface

static void hear_keymap(void *, struct wl_keyboard *, uint32_t format, int32_t fd, uint32_t size) {
    cog_wayland_hear_keymap(format, fd, size);
}

static void hear_enter(void *, struct wl_keyboard *, uint32_t, struct wl_surface *surface, struct wl_array *) {
    if (surface && surface == cog_wayland_surface()) cog_wayland_hear_keyboard_enter();
}

static void hear_leave(void *, struct wl_keyboard *, uint32_t, struct wl_surface *) {
    if (keyboard.focused) cog_wayland_hear_keyboard_leave();
}

static void hear_key(void *, struct wl_keyboard *, uint32_t, uint32_t, uint32_t code, uint32_t state) {
    cog_wayland_hear_key(code, state);
}

static void hear_modifiers(void *, struct wl_keyboard *, uint32_t, uint32_t depressed, uint32_t latched,
                           uint32_t locked, uint32_t group) {
    cog_wayland_hear_modifiers(depressed, latched, locked, group);
}

static void hear_repeat_info(void *, struct wl_keyboard *, int32_t rate, int32_t delay) {
    cog_wayland_hear_repeat_info(rate, delay);
}

static const struct wl_keyboard_listener keyboard_listener = {
    .keymap = hear_keymap,
    .enter = hear_enter,
    .leave = hear_leave,
    .key = hear_key,
    .modifiers = hear_modifiers,
    .repeat_info = hear_repeat_info,
};

static void hear_text_input_enter(void *, struct zwp_text_input_v3 *, struct wl_surface *surface) {
    if (surface && surface == cog_wayland_surface()) cog_wayland_hear_text_input_enter();
}

static void hear_text_input_leave(void *, struct zwp_text_input_v3 *, struct wl_surface *) {
    cog_wayland_hear_text_input_leave();
}

static void hear_preedit_string(void *, struct zwp_text_input_v3 *, const char *text, int32_t begin, int32_t end) {
    cog_wayland_hear_preedit_string(text, begin, end);
}

static void hear_commit_string(void *, struct zwp_text_input_v3 *, const char *text) {
    cog_wayland_hear_commit_string(text);
}

static void hear_delete_surrounding_text(void *, struct zwp_text_input_v3 *, uint32_t, uint32_t) {}

static void hear_done(void *, struct zwp_text_input_v3 *, uint32_t) {
    cog_wayland_hear_text_input_done();
}

static const struct zwp_text_input_v3_listener text_input_listener = {
    .enter = hear_text_input_enter,
    .leave = hear_text_input_leave,
    .preedit_string = hear_preedit_string,
    .commit_string = hear_commit_string,
    .delete_surrounding_text = hear_delete_surrounding_text,
    .done = hear_done,
};

// ---- The window's

void cog_wayland_open_keyboard(void) {
    if (cog_wayland_seat && cog_wayland_text_input_manager && !cog_wayland_text_input) {
        cog_wayland_text_input = zwp_text_input_manager_v3_get_text_input(cog_wayland_text_input_manager,
                                                                          cog_wayland_seat);
        zwp_text_input_v3_add_listener(cog_wayland_text_input, &text_input_listener, nullptr);
    }
    cog_wayland_follow_keyboard_capability(cog_wayland_seat_capabilities() & WL_SEAT_CAPABILITY_KEYBOARD);
}

void cog_wayland_follow_keyboard_capability(bool has_keyboard) {
    if (has_keyboard && !keyboard.proxy) {
        keyboard.proxy = wl_seat_get_keyboard(cog_wayland_seat);
        wl_keyboard_add_listener(keyboard.proxy, &keyboard_listener, nullptr);
    } else if (!has_keyboard && keyboard.proxy) {
        if (keyboard.focused) cog_wayland_hear_keyboard_leave();
        if (wl_keyboard_get_version(keyboard.proxy) >= WL_KEYBOARD_RELEASE_SINCE_VERSION)
            wl_keyboard_release(keyboard.proxy);
        else
            wl_keyboard_destroy(keyboard.proxy);
        keyboard.proxy = nullptr;
    }
}

void cog_wayland_apply_text_input(const cog_window_changes *changes) {
    if (changes->text_input_area_set) {
        keyboard.area_set = true;
        keyboard.area = changes->text_input_area;
        keyboard.caret_x = changes->text_input_caret_x;
        // The caret, a pixel wide, in the window's pixels, as IBus's GTK client sends them on Wayland.
        cog_ibus_place_candidates((int32_t)lroundf(keyboard.area.x + keyboard.caret_x),
                                  (int32_t)lroundf(keyboard.area.y), 1, (int32_t)lroundf(keyboard.area.h), true);
        if (keyboard.text_input_kind != COG_TEXT_INPUT_OFF) {
            send_cursor_rectangle();
            cog_wayland_text_input_requests.commit(cog_wayland_text_input);
        }
    }
    if (!changes->text_input_set || changes->text_input == keyboard.kind) return;
    keyboard.kind = changes->text_input;
    if (keyboard.kind != COG_TEXT_INPUT_OFF) {
        cog_ibus_turn_on(keyboard.kind);
    } else {
        cog_ibus_turn_off();
        cog_linux_drop_composition();
    }
    follow_text_input();
}

void cog_wayland_read_ime(void) {
    cog_ibus_read();
    follow_text_input();
}
