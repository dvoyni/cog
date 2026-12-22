// Gamepads on Windows: XInput's four pads, from xinput1_4.dll loaded at run time, handed to the shared slots through
// platform.h's backend interface, read on the main thread at each frame's first step (architecture.md, Input and
// Platform code; platform.h). The pads XInput does not take are dinput.c's, which this file drives beside its own,
// from the same window and device changes.
//
// XInput's layout is the standard one, so a pad maps directly: A, B, X and Y to south, east, west and north, the
// sticks from -32768..32767 to -1..1 with Y turned over, since XInput's +Y is up, and the triggers from 0..255 to 0..1,
// raw. The Guide button comes only from XInputGetStateEx, ordinal 100, as SDL reads it. A pad is named from its
// subtype, as GLFW names it.
//
// Polling an empty index is slow, so the empty ones are polled only as the gamepads start and after a device was
// plugged in or out, heard as WM_DEVICECHANGE on a hidden top-level window of the gamepads' own: a message-only window
// hears no broadcasts, and a game window may never open.
//
// Rumble is XInputSetState's, the left motor the low-frequency one and the right the high. XInput has no duration, so
// both are set back to 0 once it has passed in the engine's time, and as the pad is disconnected.

#include "core/api.h"
#include "platform/builtin/platform.h"
#include "platform/builtin/windows/win32.h"
#include "cog.h"

#include <xinput.h>

// The Guide button's bit, which only XInputGetStateEx sets.
constexpr uint16_t xinput_gamepad_guide = 0x0400;

// XInputGetStateEx's state: XINPUT_STATE with the reserved word that follows the gamepad's fields.
typedef struct xinput_state_ex {
    DWORD packet_number;
    XINPUT_GAMEPAD gamepad;
    DWORD reserved;
} xinput_state_ex;

// XInputGetCapabilitiesEx's capabilities, as SDL has them, since Microsoft documents neither.
typedef struct xinput_capabilities_ex {
    XINPUT_CAPABILITIES capabilities;
    WORD vendor, product, version, unknown;
    DWORD steam_slot; // for Steam Input's virtual pad
} xinput_capabilities_ex;

static struct {
    HMODULE module; // xinput1_4.dll, while started; NULL where it is missing
    DWORD(WINAPI *get_state)(DWORD index, xinput_state_ex *state); // XInputGetStateEx, else XInputGetState
    DWORD(WINAPI *get_capabilities)(DWORD index, DWORD flags, XINPUT_CAPABILITIES *capabilities);
    DWORD(WINAPI *get_capabilities_ex)(DWORD one, DWORD index, DWORD flags, xinput_capabilities_ex *capabilities);
    DWORD(WINAPI *set_state)(DWORD index, XINPUT_VIBRATION *vibration);
} xinput_dll;

static bool get_state_from_dll(uint32_t index, cog_xinput_gamepad *gamepad) {
    xinput_state_ex state = {};
    if (!xinput_dll.get_state || xinput_dll.get_state(index, &state) != ERROR_SUCCESS) return false;
    *gamepad = (cog_xinput_gamepad){
        .buttons = state.gamepad.wButtons,
        .left_trigger = state.gamepad.bLeftTrigger,
        .right_trigger = state.gamepad.bRightTrigger,
        .left_thumb_x = state.gamepad.sThumbLX,
        .left_thumb_y = state.gamepad.sThumbLY,
        .right_thumb_x = state.gamepad.sThumbRX,
        .right_thumb_y = state.gamepad.sThumbRY,
    };
    return true;
}

static bool get_capabilities_from_dll(uint32_t index, uint8_t *subtype, uint16_t *flags) {
    XINPUT_CAPABILITIES capabilities = {};
    if (!xinput_dll.get_capabilities || xinput_dll.get_capabilities(index, 0, &capabilities) != ERROR_SUCCESS)
        return false;
    *subtype = capabilities.SubType;
    *flags = capabilities.Flags;
    return true;
}

static bool get_identity_from_dll(uint32_t index, uint16_t *vendor, uint16_t *product, int32_t *steam_slot) {
    xinput_capabilities_ex capabilities = {};
    if (!xinput_dll.get_capabilities_ex || xinput_dll.get_capabilities_ex(1, index, 0, &capabilities) != ERROR_SUCCESS)
        return false;
    *vendor = capabilities.vendor;
    *product = capabilities.product;
    *steam_slot = (int32_t)capabilities.steam_slot;
    return true;
}

static void set_state_in_dll(uint32_t index, uint16_t left_motor, uint16_t right_motor) {
    XINPUT_VIBRATION vibration = {left_motor, right_motor};
    if (xinput_dll.set_state) xinput_dll.set_state(index, &vibration);
}

cog_xinput_calls cog_windows_xinput = {get_state_from_dll, get_capabilities_from_dll, get_identity_from_dll,
                                       set_state_in_dll};

// Loads xinput1_4.dll from the system's folder; where it is missing, no pad is found.
static void load_xinput_dll(void) {
    xinput_dll.module = LoadLibraryExW(L"xinput1_4.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!xinput_dll.module) return;
    FARPROC get_state = GetProcAddress(xinput_dll.module, MAKEINTRESOURCEA(100));
    if (!get_state) get_state = GetProcAddress(xinput_dll.module, "XInputGetState");
    xinput_dll.get_state = (DWORD(WINAPI *)(DWORD, xinput_state_ex *))(void *)get_state;
    FARPROC get_capabilities = GetProcAddress(xinput_dll.module, "XInputGetCapabilities");
    xinput_dll.get_capabilities = (DWORD(WINAPI *)(DWORD, DWORD, XINPUT_CAPABILITIES *))(void *)get_capabilities;
    FARPROC get_capabilities_ex = GetProcAddress(xinput_dll.module, MAKEINTRESOURCEA(108));
    xinput_dll.get_capabilities_ex =
        (DWORD(WINAPI *)(DWORD, DWORD, DWORD, xinput_capabilities_ex *))(void *)get_capabilities_ex;
    FARPROC set_state = GetProcAddress(xinput_dll.module, "XInputSetState");
    xinput_dll.set_state = (DWORD(WINAPI *)(DWORD, XINPUT_VIBRATION *))(void *)set_state;
}

static void free_xinput_dll(void) {
    if (xinput_dll.module) FreeLibrary(xinput_dll.module);
    xinput_dll = (typeof(xinput_dll)){};
}

// What XInput has at one of its indices.
typedef struct xinput_pad {
    bool present;                // a pad is at the index
    uint32_t slot;               // its slot, COG_GAMEPAD_COUNT while left out
    const char *name;            // from its subtype
    cog_xinput_gamepad state;    // as read last
    cog_xinput_gamepad recorded; // as handed to its slot last
    bool rumbling;               // its motors set to more than 0, until rumble_ends
    double rumble_ends;          // by platform_loop_time
} xinput_pad;

static struct {
    HWND window; // the hidden window, while started
    bool devices_changed;
    double families_checked_at; // when the pads' families were last read, in the engine's time
    xinput_pad pads[XUSER_MAX_COUNT];
} gamepads;

static const wchar_t window_class_name[] = L"cog gamepads";

static LRESULT CALLBACK window_procedure(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_DEVICECHANGE:
        gamepads.devices_changed = true;
        break;
    case WM_CLOSE:
        // The window stays until the gamepads stop, as closing every window of the program would ask.
        return 0;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

// Hands the procedure what the window was sent, and answers what was posted to it; WM_QUIT, the thread's, is left to
// whoever takes the thread's messages.
static void take_messages(void) {
    for (MSG message; PeekMessageW(&message, gamepads.window, 0, 0, PM_REMOVE);) {
        if (message.message == WM_QUIT) {
            PostQuitMessage((int)message.wParam);
            return;
        }
        DispatchMessageW(&message);
    }
}

// GLFW's name for a pad of subtype, with flags.
static const char *describe(uint8_t subtype, uint16_t flags) {
    switch (subtype) {
    case XINPUT_DEVSUBTYPE_WHEEL: return "XInput Wheel";
    case XINPUT_DEVSUBTYPE_ARCADE_STICK: return "XInput Arcade Stick";
    case XINPUT_DEVSUBTYPE_FLIGHT_STICK: return "XInput Flight Stick";
    case XINPUT_DEVSUBTYPE_DANCE_PAD: return "XInput Dance Pad";
    case XINPUT_DEVSUBTYPE_GUITAR: return "XInput Guitar";
    case XINPUT_DEVSUBTYPE_DRUM_KIT: return "XInput Drum Kit";
    case XINPUT_DEVSUBTYPE_GAMEPAD:
        return flags & XINPUT_CAPS_WIRELESS ? "Wireless Xbox Controller" : "Xbox Controller";
    }
    return "Unknown XInput Device";
}

// The pad's family: Xbox's, which XInput is for, where nothing tells another.
static cog_gamepad_family find_family(const xinput_pad *pad) {
    uint16_t vendor = 0, product = 0;
    int32_t steam_slot = -1;
    cog_windows_xinput.get_identity((uint32_t)(pad - gamepads.pads), &vendor, &product, &steam_slot);
    cog_gamepad_family family = cog_gamepad_find_family_through_steam(vendor, product, pad->name, steam_slot);
    return family == COG_GAMEPAD_FAMILY_UNKNOWN ? COG_GAMEPAD_FAMILY_XBOX : family;
}

// Reads the pads' families again, every few seconds, since Steam can put another pad behind its virtual one.
static void check_families(void) {
    if (!cog_steam_gamepads_take_check(&gamepads.families_checked_at)) return;
    for (uint32_t index = 0; index < XUSER_MAX_COUNT; index++) {
        const xinput_pad *pad = &gamepads.pads[index];
        if (pad->present && pad->slot < COG_GAMEPAD_COUNT) cog_input_gamepad_set_family(pad->slot, find_family(pad));
    }
}

// Polls the empty indices, noting each pad found there, left out until a slot takes it.
static void find_pads(void) {
    for (uint32_t index = 0; index < XUSER_MAX_COUNT; index++) {
        xinput_pad *pad = &gamepads.pads[index];
        if (pad->present || !cog_windows_xinput.get_state(index, &pad->state)) continue;
        uint8_t subtype = 0;
        uint16_t flags = 0;
        if (!cog_windows_xinput.get_capabilities(index, &subtype, &flags)) subtype = flags = 0;
        pad->name = describe(subtype, flags);
        pad->present = true;
        pad->slot = COG_GAMEPAD_COUNT;
    }
}

// Each standard button's bit in XInput's.
static const uint16_t button_bits[COG_GAMEPAD_BUTTON_COUNT] = {
    [COG_GAMEPAD_SOUTH] = XINPUT_GAMEPAD_A,
    [COG_GAMEPAD_EAST] = XINPUT_GAMEPAD_B,
    [COG_GAMEPAD_WEST] = XINPUT_GAMEPAD_X,
    [COG_GAMEPAD_NORTH] = XINPUT_GAMEPAD_Y,
    [COG_GAMEPAD_LEFT_SHOULDER] = XINPUT_GAMEPAD_LEFT_SHOULDER,
    [COG_GAMEPAD_RIGHT_SHOULDER] = XINPUT_GAMEPAD_RIGHT_SHOULDER,
    [COG_GAMEPAD_BACK] = XINPUT_GAMEPAD_BACK,
    [COG_GAMEPAD_START] = XINPUT_GAMEPAD_START,
    [COG_GAMEPAD_GUIDE] = xinput_gamepad_guide,
    [COG_GAMEPAD_LEFT_STICK] = XINPUT_GAMEPAD_LEFT_THUMB,
    [COG_GAMEPAD_RIGHT_STICK] = XINPUT_GAMEPAD_RIGHT_THUMB,
    [COG_GAMEPAD_DPAD_UP] = XINPUT_GAMEPAD_DPAD_UP,
    [COG_GAMEPAD_DPAD_DOWN] = XINPUT_GAMEPAD_DPAD_DOWN,
    [COG_GAMEPAD_DPAD_LEFT] = XINPUT_GAMEPAD_DPAD_LEFT,
    [COG_GAMEPAD_DPAD_RIGHT] = XINPUT_GAMEPAD_DPAD_RIGHT,
};

// A stick's value, -32768..32767, as -1..1, both ends reached and rest at 0.
static float scale_stick(int16_t value) {
    return value < 0 ? value / 32768.0f : value / 32767.0f;
}

// The standard layout's axes of state.
static void read_axes(const cog_xinput_gamepad *state, float axes[COG_GAMEPAD_AXIS_COUNT]) {
    axes[COG_GAMEPAD_LEFT_X] = scale_stick(state->left_thumb_x);
    axes[COG_GAMEPAD_LEFT_Y] = -scale_stick(state->left_thumb_y);
    axes[COG_GAMEPAD_RIGHT_X] = scale_stick(state->right_thumb_x);
    axes[COG_GAMEPAD_RIGHT_Y] = -scale_stick(state->right_thumb_y);
    axes[COG_GAMEPAD_LEFT_TRIGGER] = state->left_trigger / 255.0f;
    axes[COG_GAMEPAD_RIGHT_TRIGGER] = state->right_trigger / 255.0f;
}

// Hands the pad's slot what changed since it last was.
static void record_changes(xinput_pad *pad) {
    uint16_t changed = pad->state.buttons ^ pad->recorded.buttons;
    for (uint32_t i = 0; i < COG_GAMEPAD_BUTTON_COUNT; i++)
        if (changed & button_bits[i]) cog_input_gamepad_button(pad->slot, i, pad->state.buttons & button_bits[i]);
    float axes[COG_GAMEPAD_AXIS_COUNT], recorded_axes[COG_GAMEPAD_AXIS_COUNT];
    read_axes(&pad->state, axes);
    read_axes(&pad->recorded, recorded_axes);
    for (uint32_t i = 0; i < COG_GAMEPAD_AXIS_COUNT; i++)
        if (axes[i] != recorded_axes[i]) cog_input_gamepad_axis(pad->slot, i, axes[i]);
    pad->recorded = pad->state;
}

static void set_motors(xinput_pad *pad, uint16_t left, uint16_t right) {
    cog_windows_xinput.set_state((uint32_t)(pad - gamepads.pads), left, right);
    pad->rumbling = left || right;
}

// The slot's backend rumble: XInput's motors, for seconds of the engine's time.
static void rumble(void *device, float low, float high, float seconds) {
    xinput_pad *pad = device;
    if (seconds <= 0) low = high = 0;
    set_motors(pad, (uint16_t)(low * 65535), (uint16_t)(high * 65535));
    pad->rumble_ends = platform_loop_time() + seconds;
}

// Frees the pad's slot, if it has one, its motors stopped; the pad is gone.
static void disconnect(xinput_pad *pad) {
    if (pad->rumbling) set_motors(pad, 0, 0);
    if (pad->slot < COG_GAMEPAD_COUNT) cog_input_gamepad_disconnect(pad->slot);
    *pad = (xinput_pad){};
}

void cog_windows_read_gamepads(void) {
    if (!gamepads.window) return;
    take_messages();
    if (gamepads.devices_changed) {
        gamepads.devices_changed = false;
        find_pads();
        cog_windows_dinput_find();
    }
    // The pads read, those gone disconnected first, so a pad left out takes the slot one frees in the same frame.
    for (uint32_t index = 0; index < XUSER_MAX_COUNT; index++) {
        xinput_pad *pad = &gamepads.pads[index];
        if (!pad->present) continue;
        if (!cog_windows_xinput.get_state(index, &pad->state))
            disconnect(pad);
        else if (pad->slot < COG_GAMEPAD_COUNT)
            record_changes(pad);
    }
    cog_windows_dinput_read();
    for (uint32_t index = 0; index < XUSER_MAX_COUNT; index++) {
        xinput_pad *pad = &gamepads.pads[index];
        if (!pad->present || pad->slot < COG_GAMEPAD_COUNT) continue;
        if (!cog_input_has_free_gamepad_slot()) break;
        pad->slot = cog_input_gamepad_connect(pad->name, find_family(pad), rumble, pad);
        pad->recorded = (cog_xinput_gamepad){};
        record_changes(pad);
    }
    cog_windows_dinput_connect_left_out();
    check_families();
    double now = platform_loop_time();
    for (uint32_t index = 0; index < XUSER_MAX_COUNT; index++) {
        xinput_pad *pad = &gamepads.pads[index];
        if (pad->rumbling && now >= pad->rumble_ends) set_motors(pad, 0, 0);
    }
}

void cog_windows_gamepads_start(void) {
    if (gamepads.window) return;
    load_xinput_dll();
    cog_windows_dinput_start();
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW window_class = {
        .cbSize = sizeof window_class,
        .lpfnWndProc = window_procedure,
        .hInstance = instance,
        .lpszClassName = window_class_name,
    };
    RegisterClassExW(&window_class);
    // Top-level and never shown: Windows broadcasts WM_DEVICECHANGE to such windows, not to message-only ones.
    gamepads.window = CreateWindowExW(0, window_class_name, L"", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr, instance,
                                      nullptr);
    if (!gamepads.window) {
        core_api->fail_later("gamepads: their hidden window could not be made, error %lu, so no pad connects",
                       GetLastError());
        UnregisterClassW(window_class_name, instance);
        free_xinput_dll();
        cog_windows_dinput_stop();
        return;
    }
    gamepads.devices_changed = true;
    cog_windows_read_gamepads();
}

void cog_windows_gamepads_stop(void) {
    if (!gamepads.window) return;
    for (uint32_t index = 0; index < XUSER_MAX_COUNT; index++)
        if (gamepads.pads[index].present) disconnect(&gamepads.pads[index]);
    cog_windows_dinput_stop();
    DestroyWindow(gamepads.window);
    UnregisterClassW(window_class_name, GetModuleHandleW(nullptr));
    gamepads.window = nullptr;
    free_xinput_dll();
    gamepads.families_checked_at = 0;
}

void *cog_windows_gamepad_window(void) {
    return gamepads.window;
}
