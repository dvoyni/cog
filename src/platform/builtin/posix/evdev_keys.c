// The keys of Linux's evdev codes by their place, which X11's and Wayland's keys read and Android's scan codes are
// (platform.h's Evdev keys; architecture.md, Input), as the Go engine's host and SDL place them.

#include "platform/builtin/platform.h"
#include "cog.h"

#include <linux/input-event-codes.h>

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
