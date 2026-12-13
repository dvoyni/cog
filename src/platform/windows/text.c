// Windows' text input: the text the window's WM_CHAR messages carry while the game asks for it, and the window's IME
// context only then (api.md, Input; architecture.md, Input and Platform code).
//
// WM_CHAR carries alike what TranslateMessage makes of plain keys, of a dead key and the key after it, and of AltGr's
// characters, and the IME's commits, which DefWindowProcW turns from the composition's result into WM_IME_CHAR and
// then WM_CHAR. A character outside the Basic Multilingual Plane comes as its two surrogates, one message each, joined
// here; a surrogate without its other half is dropped. The shared input code drops control characters, Enter,
// Backspace, Tab, Escape and Ctrl with a letter among them, since those are read as keys. WM_SYSCHAR and WM_DEADCHAR
// type nothing, and text arriving while text input is off is dropped.
//
// While text input is on, the window has the thread's default IME context, so the IME composes in its own composition
// window, the WM_IME_* messages left to DefWindowProcW; only committed text is read. Off, the default, the window has
// none, as the Go engine's host had it while no field was edited, so no IME takes a game's keys. Turning it off cancels
// a composition not yet committed. Keys stay keys either way: keys.c reads a key the IME takes by its scancode.

#include "core/core.h"
#include "platform/platform.h"
#include "platform/windows/win32.h"

#include <imm.h>

static struct {
    bool on;
    wchar_t high_surrogate; // the first half of a character outside the BMP, waiting for its second; 0 for none
} text_input;

void cog_windows_set_text_input(bool on) {
    HWND hwnd = cog_windows_window();
    if (text_input.on && !on) {
        HIMC context = ImmGetContext(hwnd);
        if (context) {
            ImmNotifyIME(context, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
            ImmReleaseContext(hwnd, context);
        }
    }
    text_input.on = on;
    text_input.high_surrogate = 0;
    ImmAssociateContextEx(hwnd, nullptr, on ? IACE_DEFAULT : 0);
}

void cog_windows_receive_char(WPARAM wparam) {
    wchar_t units[2] = {text_input.high_surrogate, (wchar_t)wparam};
    text_input.high_surrogate = 0;
    if (!text_input.on) return;
    if (IS_HIGH_SURROGATE(units[1])) {
        text_input.high_surrogate = units[1];
        return;
    }
    bool paired = units[0] && IS_LOW_SURROGATE(units[1]);
    if (!paired && IS_LOW_SURROGATE(units[1])) return;
    char utf8[8];
    int length = WideCharToMultiByte(CP_UTF8, 0, paired ? units : units + 1, paired ? 2 : 1, utf8, sizeof utf8 - 1,
                                     nullptr, nullptr);
    utf8[length] = 0;
    cog_input_text(utf8);
}
