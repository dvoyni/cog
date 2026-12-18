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
// While text input is on, each key going down and up, and each repeat, goes to IBus (ibus.c), and where IBus does not
// hold it, a key going down is typed through keyboard.c's Compose state. Where IBus counts as gone, the seat's
// text-input-v3 is enabled while the keyboard is in the window and the text input has entered it, and the text its
// input method commits is typed at the done that applies it; its preedit is not drawn, and nothing is deleted around
// the cursor, since cog tells the input method no text around it. Keys its input method passes over still come as keys,
// typed through Compose. Turning text input off disables text-input-v3, lets IBus go and drops a Compose sequence in
// progress, as the keyboard's leave drops it.

// mmap's MAP_PRIVATE, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "platform/linux/ibus.h"
#include "platform/linux/keyboard.h"
#include "platform/linux/wayland.h"
#include "platform/platform.h"
#include "core/core.h"

#include <math.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

struct zwp_text_input_v3 *cog_wayland_text_input;

cog_wayland_text_input_calls cog_wayland_text_input_requests = {
    .enable = zwp_text_input_v3_enable,
    .disable = zwp_text_input_v3_disable,
    .set_content_type = zwp_text_input_v3_set_content_type,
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
    char *committed;           // what text-input-v3 committed since its last done, from cog_alloc; NULL for nothing
    struct {
        int32_t rate;           // repeats a second; 0 for none
        double delay;           // seconds before the first
        uint32_t code;          // the evdev code of the key repeating, while repeating
        bool repeating;
        double first_at;        // the first repeat's time, by cog_hooks.clock
        uint64_t given_count;   // the repeats given since
    } repeat;
} keyboard;

// Types the key of evdev code going down, a repeat included, or up, while text input is on: through IBus where it
// holds the key, else through Compose going down; called after the key is read, so the ordered events list its text
// after its press.
static void type_key(uint32_t code, bool down) {
    xkb_keycode_t keycode = code + cog_linux_xkb_keycode_offset;
    if (keyboard.kind != COG_TEXT_INPUT_OFF && keyboard.state && !cog_ibus_hold_key(keyboard.state, keycode, down) &&
        down)
        cog_linux_type_key(keyboard.state, keycode);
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
    cog_input_key(cog_linux_key_of_evdev_code(code), down);
    type_key(code, down);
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
    cog_key key = cog_linux_key_of_evdev_code(keyboard.repeat.code);
    for (; keyboard.repeat.given_count < due; keyboard.repeat.given_count++) {
        cog_input_key(key, true);
        type_key(keyboard.repeat.code, true);
    }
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
}

void cog_wayland_hear_commit_string(const char *text) {
    cog_free(keyboard.committed);
    keyboard.committed = nullptr;
    if (!text) return;
    size_t size = strlen(text) + 1;
    keyboard.committed = cog_alloc(size);
    memcpy(keyboard.committed, text, size);
}

void cog_wayland_hear_text_input_done(void) {
    if (keyboard.committed && keyboard.text_input_kind != COG_TEXT_INPUT_OFF) cog_input_text(keyboard.committed);
    cog_free(keyboard.committed);
    keyboard.committed = nullptr;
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

static void hear_preedit_string(void *, struct zwp_text_input_v3 *, const char *, int32_t, int32_t) {}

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
