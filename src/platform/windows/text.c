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
//
// Each kind turned on sets the window's input scope, which the touch keyboard and the IME follow, through msctf.dll's
// SetInputScope, loaded as text input first turns on, so a game links no Text Services library; where it is missing
// the scope stays the default.

#include "core/core.h"
#include "platform/platform.h"
#include "platform/windows/win32.h"

#include <imm.h>
#include <inputscope.h>

static struct {
    bool on;
    wchar_t high_surrogate; // the first half of a character outside the BMP, waiting for its second; 0 for none
} text_input;

// The window's input scope set to the kind's: a password's keeps the touch keyboard from suggesting or learning it.
static void set_input_scope(HWND hwnd, cog_text_input kind) {
    static bool looked_up;
    static HRESULT(WINAPI * set_scope)(HWND, InputScope);
    if (!looked_up) {
        looked_up = true;
        HMODULE module = LoadLibraryExW(L"msctf.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (module) set_scope = (HRESULT(WINAPI *)(HWND, InputScope))(void *)GetProcAddress(module, "SetInputScope");
    }
    static const InputScope scopes[] = {
        [COG_TEXT_INPUT_TEXT] = IS_DEFAULT,
        [COG_TEXT_INPUT_NUMBER] = IS_DIGITS,
        [COG_TEXT_INPUT_DECIMAL] = IS_NUMBER,
        [COG_TEXT_INPUT_EMAIL] = IS_EMAIL_SMTPEMAILADDRESS,
        [COG_TEXT_INPUT_URL] = IS_URL,
        [COG_TEXT_INPUT_PASSWORD] = IS_PASSWORD,
    };
    if (set_scope) set_scope(hwnd, scopes[kind]);
}

void cog_windows_set_text_input(cog_text_input kind) {
    HWND hwnd = cog_windows_window();
    bool on = kind != COG_TEXT_INPUT_OFF;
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
    if (on) set_input_scope(hwnd, kind);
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
