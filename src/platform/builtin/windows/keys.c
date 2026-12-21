// Windows' keyboard: the window's key messages read as cog_keys into the input snapshot, and each key's label in the
// window's layout (architecture.md, Input and Platform code).
//
// A key is read by its scancode and extended flag, its place, through SDL's table, never by its virtual key, which
// follows the layout. A message with no scancode, as some injected input has, takes its virtual key's in the layout, as
// SDL does, and the on-screen keyboard's break bit is ignored. A key going down that an IME takes comes as
// VK_PROCESSKEY, and is withheld, so the Enter that commits a composition is never read; its release, the key never
// having gone down, releases nothing. A character SendInput sends as Unicode comes as VK_PACKET, no key, its scancode
// bits the character's, and is dropped; its WM_CHAR types it. SDL's corrections are kept, as the Go engine's host kept
// them: the left Ctrl Windows sends with AltGr's right Alt is dropped, Print Screen's release, which Windows sends
// alone, is pressed first, and a Shift whose release Windows lost while both were held goes up once the thread's
// keyboard state has it up. A down of a key read down already is the system's repeat, never a press: the message's
// previous state is its virtual key's, which the left and right Shift, Ctrl and Alt share, so a right Shift going down
// while the left is held is marked as down before. Downs the window has not read yet Windows combines into one message,
// counting them: the first a press, unless the key is down already, and the rest its repeats.
//
// A key's label is what the layout types on it with no modifier, ToUnicodeEx's with the flag that leaves the keyboard
// state as it is (Windows 10 1607 and later), so a dead key never leaks into the next typed character; a dead key's
// label is its own character. Labels are upper-cased as on a keycap, read as the window's hooks are set and again at
// each WM_INPUTLANGCHANGE.

#include "core/api.h"
#include "platform/builtin/platform.h"
#include "platform/builtin/windows/win32.h"
#include "cog.h"

// The scancodes a key message's lParam carries, below the break bit.
constexpr uint32_t scancode_count = 0x80;

// ToUnicodeEx's flag leaving the keyboard state as it is.
constexpr UINT keep_keyboard_state = 4;

// The cog_key of each scancode, as SDL's Windows table places them, an extended one's at its scancode plus 0x80;
// COG_KEY_UNKNOWN for a scancode it places nowhere, or that cog_key has no name for. Pause comes unextended as Num
// Lock's scancode, and Ctrl+Pause extended as 0x46; Print Screen with Alt comes as 0x54.
static const cog_key keys_of_scancodes[2 * scancode_count] = {
    [0x01] = COG_KEY_ESCAPE, [0x02] = COG_KEY_1, [0x03] = COG_KEY_2, [0x04] = COG_KEY_3, [0x05] = COG_KEY_4,
    [0x06] = COG_KEY_5, [0x07] = COG_KEY_6, [0x08] = COG_KEY_7, [0x09] = COG_KEY_8, [0x0A] = COG_KEY_9,
    [0x0B] = COG_KEY_0, [0x0C] = COG_KEY_MINUS, [0x0D] = COG_KEY_EQUAL, [0x0E] = COG_KEY_BACKSPACE,
    [0x0F] = COG_KEY_TAB, [0x10] = COG_KEY_Q, [0x11] = COG_KEY_W, [0x12] = COG_KEY_E, [0x13] = COG_KEY_R,
    [0x14] = COG_KEY_T, [0x15] = COG_KEY_Y, [0x16] = COG_KEY_U, [0x17] = COG_KEY_I, [0x18] = COG_KEY_O,
    [0x19] = COG_KEY_P, [0x1A] = COG_KEY_LEFT_BRACKET, [0x1B] = COG_KEY_RIGHT_BRACKET, [0x1C] = COG_KEY_ENTER,
    [0x1D] = COG_KEY_LEFT_CTRL, [0x1E] = COG_KEY_A, [0x1F] = COG_KEY_S, [0x20] = COG_KEY_D, [0x21] = COG_KEY_F,
    [0x22] = COG_KEY_G, [0x23] = COG_KEY_H, [0x24] = COG_KEY_J, [0x25] = COG_KEY_K, [0x26] = COG_KEY_L,
    [0x27] = COG_KEY_SEMICOLON, [0x28] = COG_KEY_APOSTROPHE, [0x29] = COG_KEY_GRAVE, [0x2A] = COG_KEY_LEFT_SHIFT,
    [0x2B] = COG_KEY_BACKSLASH, [0x2C] = COG_KEY_Z, [0x2D] = COG_KEY_X, [0x2E] = COG_KEY_C, [0x2F] = COG_KEY_V,
    [0x30] = COG_KEY_B, [0x31] = COG_KEY_N, [0x32] = COG_KEY_M, [0x33] = COG_KEY_COMMA, [0x34] = COG_KEY_PERIOD,
    [0x35] = COG_KEY_SLASH, [0x36] = COG_KEY_RIGHT_SHIFT, [0x37] = COG_KEY_KP_MULTIPLY, [0x38] = COG_KEY_LEFT_ALT,
    [0x39] = COG_KEY_SPACE, [0x3A] = COG_KEY_CAPS_LOCK, [0x3B] = COG_KEY_F1, [0x3C] = COG_KEY_F2,
    [0x3D] = COG_KEY_F3, [0x3E] = COG_KEY_F4, [0x3F] = COG_KEY_F5, [0x40] = COG_KEY_F6, [0x41] = COG_KEY_F7,
    [0x42] = COG_KEY_F8, [0x43] = COG_KEY_F9, [0x44] = COG_KEY_F10, [0x45] = COG_KEY_PAUSE,
    [0x46] = COG_KEY_SCROLL_LOCK, [0x47] = COG_KEY_KP_7, [0x48] = COG_KEY_KP_8, [0x49] = COG_KEY_KP_9,
    [0x4A] = COG_KEY_KP_SUBTRACT, [0x4B] = COG_KEY_KP_4, [0x4C] = COG_KEY_KP_5, [0x4D] = COG_KEY_KP_6,
    [0x4E] = COG_KEY_KP_ADD, [0x4F] = COG_KEY_KP_1, [0x50] = COG_KEY_KP_2, [0x51] = COG_KEY_KP_3,
    [0x52] = COG_KEY_KP_0, [0x53] = COG_KEY_KP_DECIMAL, [0x54] = COG_KEY_PRINT_SCREEN,
    [0x56] = COG_KEY_INTL_BACKSLASH, [0x57] = COG_KEY_F11, [0x58] = COG_KEY_F12,
    [0x80 | 0x1C] = COG_KEY_KP_ENTER, [0x80 | 0x1D] = COG_KEY_RIGHT_CTRL, [0x80 | 0x35] = COG_KEY_KP_DIVIDE,
    [0x80 | 0x37] = COG_KEY_PRINT_SCREEN, [0x80 | 0x38] = COG_KEY_RIGHT_ALT, [0x80 | 0x45] = COG_KEY_NUM_LOCK,
    [0x80 | 0x46] = COG_KEY_PAUSE, [0x80 | 0x47] = COG_KEY_HOME, [0x80 | 0x48] = COG_KEY_UP,
    [0x80 | 0x49] = COG_KEY_PAGE_UP, [0x80 | 0x4B] = COG_KEY_LEFT, [0x80 | 0x4D] = COG_KEY_RIGHT,
    [0x80 | 0x4F] = COG_KEY_END, [0x80 | 0x50] = COG_KEY_DOWN, [0x80 | 0x51] = COG_KEY_PAGE_DOWN,
    [0x80 | 0x52] = COG_KEY_INSERT, [0x80 | 0x53] = COG_KEY_DELETE, [0x80 | 0x5B] = COG_KEY_LEFT_SUPER,
    [0x80 | 0x5C] = COG_KEY_RIGHT_SUPER, [0x80 | 0x5D] = COG_KEY_MENU,
};

cog_key cog_windows_key_of_scancode(uint32_t scancode, bool extended) {
    return scancode < scancode_count ? keys_of_scancodes[scancode | (extended ? scancode_count : 0)]
                                     : COG_KEY_UNKNOWN;
}

// What the window procedure keeps of the keyboard between messages: the keys it read down, and whether the left Ctrl
// down is AltGr's.
static struct {
    bool held[COG_KEY_COUNT];
    bool left_ctrl_is_altgrs;
} keyboard;

static void record_key(cog_key key, bool down) {
    keyboard.held[key] = down;
    cog_input_key(key, down);
}

static bool goes_down(const cog_windows_key_message *key) {
    return key->message == WM_KEYDOWN || key->message == WM_SYSKEYDOWN;
}

static cog_key key_of(const cog_windows_key_message *key) {
    uint32_t scancode = (uint32_t)(key->lparam >> 16) & (scancode_count - 1);
    bool extended = key->lparam & (KF_EXTENDED << 16);
    if (!scancode) {
        UINT made = MapVirtualKeyW((UINT)key->wparam, MAPVK_VK_TO_VSC_EX);
        if (made == 0xE11D) made = 0xE046; // Pause, sent as E1 1D 45
        scancode = made & 0xFF;
        extended = made >> 8;
    }
    return cog_windows_key_of_scancode(scancode, extended);
}

void cog_windows_read_key(const cog_windows_key_message *key, const cog_windows_key_message *next) {
    if (key->wparam == VK_PACKET || key->wparam == VK_PROCESSKEY) return;
    cog_key named_key = key_of(key);
    if (named_key == COG_KEY_UNKNOWN) return;
    bool down = goes_down(key);
    if (named_key == COG_KEY_LEFT_CTRL) {
        if (keyboard.left_ctrl_is_altgrs) {
            keyboard.left_ctrl_is_altgrs = down;
            return;
        }
        if (down && next && goes_down(next) && next->time == key->time && key_of(next) == COG_KEY_RIGHT_ALT) {
            keyboard.left_ctrl_is_altgrs = true;
            return;
        }
    }
    if (!down) {
        if (named_key == COG_KEY_PRINT_SCREEN && !keyboard.held[named_key]) record_key(named_key, true);
        record_key(named_key, false);
    } else {
        bool already_down = keyboard.held[named_key];
        if (!already_down) record_key(named_key, true);
        if (already_down || (key->lparam & 0xFFFF) > 1) cog_input_key_repeat(named_key); // the count of downs combined
    }
}

void cog_windows_receive_key(UINT message, WPARAM wparam, LPARAM lparam) {
    cog_windows_key_message key = {message, wparam, lparam, GetMessageTime()}, next;
    // The message after a left Ctrl going down, for AltGr's right Alt.
    MSG peeked;
    bool left_ctrl_down = goes_down(&key) && key_of(&key) == COG_KEY_LEFT_CTRL;
    bool has_next = left_ctrl_down && PeekMessageW(&peeked, nullptr, 0, 0, PM_NOREMOVE);
    if (has_next) next = (cog_windows_key_message){peeked.message, peeked.wParam, peeked.lParam, (int32_t)peeked.time};
    cog_windows_read_key(&key, has_next ? &next : nullptr);
}

void cog_windows_release_lost_keys(void) {
    static const struct {
        cog_key key;
        int virtual_key;
    } shifts[] = {{COG_KEY_LEFT_SHIFT, VK_LSHIFT}, {COG_KEY_RIGHT_SHIFT, VK_RSHIFT}};
    for (size_t i = 0; i < sizeof shifts / sizeof *shifts; i++)
        if (keyboard.held[shifts[i].key] && !(GetKeyState(shifts[i].virtual_key) & 0x8000))
            record_key(shifts[i].key, false);
}

void cog_windows_forget_keys(void) {
    keyboard = (typeof(keyboard)){};
}

// Labels.

void cog_windows_read_layout_labels(void *layout, cog_key_label *labels) {
    static const BYTE no_key_down[256];
    for (uint32_t scancode = 0; scancode < scancode_count; scancode++) {
        cog_key key = keys_of_scancodes[scancode];
        UINT virtual_key = MapVirtualKeyExW(scancode, MAPVK_VSC_TO_VK_EX, layout);
        if (key == COG_KEY_UNKNOWN || !virtual_key) continue;
        wchar_t typed[8];
        int count = ToUnicodeEx(virtual_key, scancode, no_key_down, typed, sizeof typed / sizeof *typed,
                                keep_keyboard_state, layout);
        if (count < 0) count = 1; // a dead key: its own character
        if (!count) continue;
        CharUpperBuffW(typed, (DWORD)count);
        int length = WideCharToMultiByte(CP_UTF8, 0, typed, count, labels[key], sizeof(cog_key_label) - 1, nullptr,
                                         nullptr);
        labels[key][length] = 0;
    }
}

void cog_windows_read_labels(void) {
    cog_key_label labels[COG_KEY_COUNT] = {};
    cog_windows_read_layout_labels(GetKeyboardLayout(0), labels);
    cog_input_labels(labels);
}
