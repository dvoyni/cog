// Windows' text input: the text the window's WM_CHAR messages carry while the game asks for it, the IME's composition
// and commits through IMM32, and the window's IME context only then (api.md, Input; architecture.md, Input and
// Platform code).
//
// WM_CHAR carries alike what TranslateMessage makes of plain keys, of a dead key and the key after it, and of AltGr's
// characters. A character outside the Basic Multilingual Plane comes as its two surrogates, one message each, joined
// here; a surrogate without its other half is dropped. The shared input code drops control characters, Enter,
// Backspace, Tab, Escape and Ctrl with a letter among them, since those are read as keys. WM_SYSCHAR and WM_DEADCHAR
// type nothing, and text arriving while text input is off is dropped.
//
// While text input is on, the window has the thread's default IME context; off, the default, it has none, as the Go
// engine's host had it while no field was edited, so no IME takes a game's keys. The window procedure hands this file
// the IME's composition messages, which it keeps from DefWindowProcW, so IMM32 draws no composition window and never
// turns a commit into WM_IME_CHAR and WM_CHAR, which would type it twice. Each WM_IME_COMPOSITION's result is typed
// first, then its composition given, whole: its range the clause being converted, the characters its attributes mark
// as a target, else its caret, from UTF-16 units into UTF-8 bytes; one without a composition ends it, as
// WM_IME_ENDCOMPOSITION does. The context is read through cog_windows_imm, which a test may replace. Turning text input
// off has the IME complete its composition, which it commits through WM_IME_COMPOSITION as it is told, before the
// context goes. The candidate area is kept, and sent to the context's candidate window as it changes while on and as
// text input turns on, the caret its point and the line the area the candidates do not cover.
//
// Each kind turned on sets the window's input scope, which the touch keyboard and the IME follow, through msctf.dll's
// SetInputScope, loaded as text input first turns on, so a game links no Text Services library; where it is missing
// the scope stays the default. The kind it already has changes nothing, so an IME composes on.

#include "platform/builtin/platform.h"
#include "platform/builtin/windows/win32.h"
#include "core/api.h"

#include <imm.h>
#include <inputscope.h>
#include <math.h>

static struct {
    cog_text_input kind;    // COG_TEXT_INPUT_OFF while it is off
    wchar_t high_surrogate; // the first half of a character outside the BMP, waiting for its second; 0 for none
    bool area_set;          // the candidate area has been set
    cog_rect area;          // the field's line, in window pixels
    float caret_x;          // the caret, in from the line's left
} text_input;

// IMM32's own calls on the window's context; with none, nothing is read and nothing done.

static int32_t read_context(void *hwnd, uint32_t index, void *buffer, uint32_t size) {
    HIMC context = ImmGetContext(hwnd);
    if (!context) return IMM_ERROR_GENERAL;
    LONG read = ImmGetCompositionStringW(context, index, buffer, size);
    ImmReleaseContext(hwnd, context);
    return read;
}

static void complete_in_context(void *hwnd) {
    HIMC context = ImmGetContext(hwnd);
    if (!context) return;
    ImmNotifyIME(context, NI_COMPOSITIONSTR, CPS_COMPLETE, 0);
    ImmReleaseContext(hwnd, context);
}

static void place_in_context(void *hwnd, const void *form) {
    HIMC context = ImmGetContext(hwnd);
    if (!context) return;
    ImmSetCandidateWindow(context, (CANDIDATEFORM *)form);
    ImmReleaseContext(hwnd, context);
}

cog_imm_calls cog_windows_imm = {read_context, complete_in_context, place_in_context};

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

// The candidate window at the area kept, the caret its point and the line the area it leaves uncovered.
static void place_candidates(void) {
    cog_rect area = text_input.area;
    CANDIDATEFORM form = {
        .dwStyle = CFS_EXCLUDE,
        .ptCurrentPos = {lroundf(area.x + text_input.caret_x), lroundf(area.y)},
        .rcArea = {lroundf(area.x), lroundf(area.y), lroundf(area.x + area.w), lroundf(area.y + area.h)},
    };
    cog_windows_imm.place_candidates(cog_windows_window(), &form);
}

void cog_windows_set_text_input(cog_text_input kind) {
    HWND hwnd = cog_windows_window();
    bool on = kind != COG_TEXT_INPUT_OFF, was_on = text_input.kind != COG_TEXT_INPUT_OFF;
    if (on && kind == text_input.kind) return;
    if (was_on && !on) cog_windows_imm.complete(hwnd);
    text_input.kind = kind;
    text_input.high_surrogate = 0;
    ImmAssociateContextEx(hwnd, nullptr, on ? IACE_DEFAULT : 0);
    if (!on) {
        cog_input_composition("", 0, 0);
        return;
    }
    set_input_scope(hwnd, kind);
    if (!was_on && text_input.area_set) place_candidates();
}

void cog_windows_set_text_input_area(cog_rect area, float caret_x) {
    text_input.area_set = true;
    text_input.area = area;
    text_input.caret_x = caret_x;
    if (text_input.kind != COG_TEXT_INPUT_OFF) place_candidates();
}

void cog_windows_receive_char(WPARAM wparam) {
    wchar_t units[2] = {text_input.high_surrogate, (wchar_t)wparam};
    text_input.high_surrogate = 0;
    if (text_input.kind == COG_TEXT_INPUT_OFF) return;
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

// The composition.

// What index names in the window's context, from core_api->alloc, its size in bytes in size; NULL with size 0 for nothing.
static void *read_composition(HWND hwnd, DWORD index, uint32_t *size) {
    int32_t needed = cog_windows_imm.read(hwnd, index, nullptr, 0);
    *size = 0;
    if (needed <= 0) return nullptr;
    void *read = core_api->alloc((size_t)needed);
    int32_t got = cog_windows_imm.read(hwnd, index, read, (uint32_t)needed);
    if (got <= 0) {
        core_api->free(read);
        return nullptr;
    }
    *size = (uint32_t)got;
    return read;
}

// The UTF-8 bytes the first units of text, length units long, take: clamped to it, and moved off the second half of
// a surrogate pair.
static uint32_t utf8_offset(const wchar_t *text, int length, int32_t units) {
    if (units < 0) units = 0;
    if (units > length) units = length;
    if (units && units < length && IS_HIGH_SURROGATE(text[units - 1]) && IS_LOW_SURROGATE(text[units])) units--;
    return units ? (uint32_t)WideCharToMultiByte(CP_UTF8, 0, text, units, nullptr, 0, nullptr, nullptr) : 0;
}

// UTF-16 text of length units as UTF-8, terminated, from core_api->alloc.
static char *utf8_of(const wchar_t *text, int length) {
    int size = length ? WideCharToMultiByte(CP_UTF8, 0, text, length, nullptr, 0, nullptr, nullptr) : 0;
    char *utf8 = core_api->alloc((size_t)size + 1);
    if (size) WideCharToMultiByte(CP_UTF8, 0, text, length, utf8, size, nullptr, nullptr);
    utf8[size] = 0;
    return utf8;
}

// The range of the clause being converted, the characters attributes marks as a target, in UTF-16 units; false where
// none is.
static bool target_clause(const BYTE *attributes, uint32_t count, int32_t *start, int32_t *end) {
    uint32_t first = 0;
    while (first < count && attributes[first] != ATTR_TARGET_CONVERTED && attributes[first] != ATTR_TARGET_NOTCONVERTED)
        first++;
    uint32_t last = first;
    while (last < count && (attributes[last] == ATTR_TARGET_CONVERTED || attributes[last] == ATTR_TARGET_NOTCONVERTED))
        last++;
    *start = (int32_t)first;
    *end = (int32_t)last;
    return last > first;
}

void cog_windows_receive_composition(HWND hwnd, LPARAM flags) {
    uint32_t size;
    if (flags & GCS_RESULTSTR) {
        wchar_t *result = read_composition(hwnd, GCS_RESULTSTR, &size);
        char *typed = utf8_of(result, (int)(size / sizeof(wchar_t)));
        cog_input_text(typed);
        core_api->free(typed);
        core_api->free(result);
    }
    wchar_t *composed = flags & GCS_COMPSTR ? read_composition(hwnd, GCS_COMPSTR, &size) : nullptr;
    if (!composed) {
        cog_input_composition("", 0, 0);
        return;
    }
    int length = (int)(size / sizeof(wchar_t));
    uint32_t attribute_count;
    BYTE *attributes = read_composition(hwnd, GCS_COMPATTR, &attribute_count);
    int32_t start, end;
    if (!target_clause(attributes, attribute_count, &start, &end))
        start = end = cog_windows_imm.read(hwnd, GCS_CURSORPOS, nullptr, 0);
    char *text = utf8_of(composed, length);
    cog_input_composition(text, utf8_offset(composed, length, start), utf8_offset(composed, length, end));
    core_api->free(text);
    core_api->free(attributes);
    core_api->free(composed);
}
