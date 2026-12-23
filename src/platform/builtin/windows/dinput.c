// Gamepads on Windows through DirectInput 8: the pads XInput does not take, PlayStation and Switch Pro among them, from
// dinput8.dll loaded at run time, mapped through SDL_GameControllerDB and handed to the shared slots through
// platform.h's backend interface, on the main thread (architecture.md, Input; platform.h). The code follows GLFW's
// DirectInput joysticks, since the database's indices refer to the order GLFW and SDL number DirectInput's objects in.
//
// The game controllers attached are enumerated as the gamepads start and after each WM_DEVICECHANGE on gamepads.c's
// hidden window, which is also their cooperative level's, non-exclusive and in the background. A device XInput takes
// is skipped as GLFW skips it: a raw input device with the same vendor and product has "IG_" in its name. A device no
// line maps is not opened.
//
// A device's axes, each set to the range -32768..32767, are numbered by their place in DIJOYSTATE, then its sliders,
// its buttons and its POV hats in the order it gives them. Each frame reads it with Poll and GetDeviceState; after
// DIERR_INPUTLOST it is acquired again and read once more, and a device still failing disconnects alone, as one
// detached does. DirectInput drives no plain motors, so a pad has no rumble.

#include "platform/builtin/platform.h"
#include "platform/builtin/windows/win32.h"
#include "cog.h"
#include "core/api.h"

#include <stddef.h>
#include <string.h>

#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>

static_assert(sizeof(cog_dinput_state) == sizeof(DIJOYSTATE));
static_assert(offsetof(cog_dinput_state, axes) == offsetof(DIJOYSTATE, lX));
static_assert(offsetof(cog_dinput_state, axes) + 6 * sizeof(int32_t) == offsetof(DIJOYSTATE, rglSlider));
static_assert(offsetof(cog_dinput_state, povs) == offsetof(DIJOYSTATE, rgdwPOV));
static_assert(offsetof(cog_dinput_state, buttons) == offsetof(DIJOYSTATE, rgbButtons));

// ---- dinput8.dll

// DirectInput's GUIDs, kept here rather than taken from dxguid, so that cog defines none of the system's symbols.
static const GUID iid_direct_input_8w = {0xbf798031, 0x483a, 0x4da2, {0xaa, 0x99, 0x5d, 0x64, 0xed, 0x36, 0x97, 0x00}};
static const GUID guid_axes[6] = {
    {0xa36d02e0, 0xc9f3, 0x11cf, {0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}}, // GUID_XAxis
    {0xa36d02e1, 0xc9f3, 0x11cf, {0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}}, // GUID_YAxis
    {0xa36d02e2, 0xc9f3, 0x11cf, {0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}}, // GUID_ZAxis
    {0xa36d02f4, 0xc9f3, 0x11cf, {0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}}, // GUID_RxAxis
    {0xa36d02f5, 0xc9f3, 0x11cf, {0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}}, // GUID_RyAxis
    {0xa36d02e3, 0xc9f3, 0x11cf, {0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}}, // GUID_RzAxis
};
static const GUID guid_slider = {0xa36d02e4, 0xc9f3, 0x11cf, {0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}};
static const GUID guid_pov = {0xa36d02f2, 0xc9f3, 0x11cf, {0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}};

// DIJOYSTATE's data format, GLFW's in place of dinput8.lib's c_dfDIJoystick: its six axes, two sliders, four POV hats
// and 32 buttons, each optional.
constexpr DWORD optional_any_instance = DIDFT_OPTIONAL | DIDFT_ANYINSTANCE;
static DIOBJECTDATAFORMAT object_formats[6 + 2 + 4 + 32];
static DIDATAFORMAT data_format = {
    .dwSize = sizeof(DIDATAFORMAT),
    .dwObjSize = sizeof(DIOBJECTDATAFORMAT),
    .dwFlags = DIDFT_ABSAXIS,
    .dwDataSize = sizeof(DIJOYSTATE),
    .dwNumObjs = sizeof object_formats / sizeof object_formats[0],
    .rgodf = object_formats,
};

static void fill_data_format(void) {
    uint32_t at = 0;
    for (uint32_t i = 0; i < 6; i++)
        object_formats[at++] = (DIOBJECTDATAFORMAT){&guid_axes[i], (DWORD)(offsetof(DIJOYSTATE, lX) + i * sizeof(LONG)),
                                                    DIDFT_AXIS | optional_any_instance, DIDOI_ASPECTPOSITION};
    for (uint32_t i = 0; i < 2; i++)
        object_formats[at++] = (DIOBJECTDATAFORMAT){&guid_slider, (DWORD)DIJOFS_SLIDER(i),
                                                    DIDFT_AXIS | optional_any_instance, DIDOI_ASPECTPOSITION};
    for (uint32_t i = 0; i < 4; i++)
        object_formats[at++] =
            (DIOBJECTDATAFORMAT){&guid_pov, (DWORD)DIJOFS_POV(i), DIDFT_POV | optional_any_instance, 0};
    for (uint32_t i = 0; i < 32; i++)
        object_formats[at++] =
            (DIOBJECTDATAFORMAT){nullptr, (DWORD)DIJOFS_BUTTON(i), DIDFT_BUTTON | optional_any_instance, 0};
}

static struct {
    HMODULE module;      // dinput8.dll, while started; NULL where it is missing
    IDirectInput8W *api; // DirectInput8Create's, while started
} dinput_dll;

typedef struct device_enumeration {
    void (*found)(const cog_dinput_device *device, void *payload);
    void *payload;
} device_enumeration;

static BOOL CALLBACK enumerate_device(const DIDEVICEINSTANCEW *instance, void *context) {
    const device_enumeration *enumeration = context;
    cog_dinput_device device = {};
    memcpy(device.instance, &instance->guidInstance, sizeof device.instance);
    if (!memcmp(&instance->guidProduct.Data4[2], "PIDVID", 6)) {
        device.vendor = LOWORD(instance->guidProduct.Data1);
        device.product = HIWORD(instance->guidProduct.Data1);
    }
    if (!WideCharToMultiByte(CP_UTF8, 0, instance->tszProductName, -1, device.name, sizeof device.name, nullptr,
                             nullptr))
        device.name[0] = '\0';
    enumeration->found(&device, enumeration->payload);
    return DIENUM_CONTINUE;
}

static void enumerate_in_dll(void (*found)(const cog_dinput_device *device, void *payload), void *payload) {
    if (!dinput_dll.api) return;
    device_enumeration enumeration = {found, payload};
    IDirectInput8_EnumDevices(dinput_dll.api, DI8DEVCLASS_GAMECTRL, enumerate_device, &enumeration,
                              DIEDFL_ATTACHEDONLY);
}

static void list_raw_inputs_of_system(void (*found)(uint16_t vendor, uint16_t product, const char *name, void *payload),
                                      void *payload) {
    // The list may grow between asking its size and reading it, so it is asked again until it fits.
    RAWINPUTDEVICELIST *list = nullptr;
    UINT count = 0;
    for (;;) {
        if (GetRawInputDeviceList(nullptr, &count, sizeof *list) != 0 || !count) return;
        list = core_api->realloc(list, count * sizeof *list);
        UINT read = GetRawInputDeviceList(list, &count, sizeof *list);
        if (read != (UINT)-1) {
            count = read;
            break;
        }
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
            core_api->free(list);
            return;
        }
    }
    for (UINT i = 0; i < count; i++) {
        if (list[i].dwType != RIM_TYPEHID) continue;
        RID_DEVICE_INFO info = {.cbSize = sizeof info};
        UINT size = sizeof info;
        if (GetRawInputDeviceInfoA(list[i].hDevice, RIDI_DEVICEINFO, &info, &size) == (UINT)-1) continue;
        char name[256] = {};
        size = sizeof name;
        if (GetRawInputDeviceInfoA(list[i].hDevice, RIDI_DEVICENAME, name, &size) == (UINT)-1) continue;
        name[sizeof name - 1] = '\0';
        found((uint16_t)info.hid.dwVendorId, (uint16_t)info.hid.dwProductId, name, payload);
    }
    core_api->free(list);
}

typedef struct object_enumeration {
    IDirectInputDevice8W *device;
    cog_dinput_object *objects;
    uint32_t *count;
} object_enumeration;

// The axis guid names, false for none of DIJOYSTATE's.
static bool find_axis(const GUID *guid, cog_dinput_object *object) {
    if (IsEqualGUID(guid, &guid_slider)) {
        *object = COG_DINPUT_SLIDER;
        return true;
    }
    for (uint32_t i = 0; i < 6; i++) {
        if (!IsEqualGUID(guid, &guid_axes[i])) continue;
        *object = (cog_dinput_object)(COG_DINPUT_X_AXIS + i);
        return true;
    }
    return false;
}

// Keeps each axis whose range could be set, each button and each POV hat, as GLFW keeps them.
static BOOL CALLBACK enumerate_object(const DIDEVICEOBJECTINSTANCEW *instance, void *context) {
    const object_enumeration *enumeration = context;
    if (*enumeration->count == cog_dinput_object_capacity) return DIENUM_STOP;
    DWORD type = DIDFT_GETTYPE(instance->dwType);
    cog_dinput_object object;
    if (type & DIDFT_AXIS) {
        if (!find_axis(&instance->guidType, &object)) return DIENUM_CONTINUE;
        DIPROPRANGE range = {
            .diph = {sizeof range, sizeof range.diph, instance->dwType, DIPH_BYID},
            .lMin = -32768,
            .lMax = 32767,
        };
        if (FAILED(IDirectInputDevice8_SetProperty(enumeration->device, DIPROP_RANGE, &range.diph)))
            return DIENUM_CONTINUE;
    } else if (type & DIDFT_BUTTON) {
        object = COG_DINPUT_BUTTON;
    } else if (type & DIDFT_POV) {
        object = COG_DINPUT_POV;
    } else {
        return DIENUM_CONTINUE;
    }
    enumeration->objects[(*enumeration->count)++] = object;
    return DIENUM_CONTINUE;
}

static void *open_in_dll(const uint8_t instance[16], cog_dinput_object *objects, uint32_t *object_count) {
    *object_count = 0;
    if (!dinput_dll.api) return nullptr;
    GUID guid;
    memcpy(&guid, instance, sizeof guid);
    IDirectInputDevice8W *device;
    if (FAILED(IDirectInput8_CreateDevice(dinput_dll.api, &guid, &device, nullptr))) return nullptr;
    DIPROPDWORD axis_mode = {
        .diph = {sizeof axis_mode, sizeof axis_mode.diph, 0, DIPH_DEVICE},
        .dwData = DIPROPAXISMODE_ABS,
    };
    object_enumeration enumeration = {device, objects, object_count};
    if (FAILED(IDirectInputDevice8_SetCooperativeLevel(device, cog_windows_gamepad_window(),
                                                       DISCL_NONEXCLUSIVE | DISCL_BACKGROUND)) ||
        FAILED(IDirectInputDevice8_SetDataFormat(device, &data_format)) ||
        FAILED(IDirectInputDevice8_SetProperty(device, DIPROP_AXISMODE, &axis_mode.diph)) ||
        FAILED(IDirectInputDevice8_EnumObjects(device, enumerate_object, &enumeration,
                                               DIDFT_AXIS | DIDFT_BUTTON | DIDFT_POV))) {
        IDirectInputDevice8_Release(device);
        *object_count = 0;
        return nullptr;
    }
    // A device that does not acquire now is acquired again as it is read.
    IDirectInputDevice8_Acquire(device);
    return device;
}

static cog_dinput_read_result read_in_dll(void *device, cog_dinput_state *state) {
    IDirectInputDevice8_Poll((IDirectInputDevice8W *)device);
    HRESULT result = IDirectInputDevice8_GetDeviceState((IDirectInputDevice8W *)device, sizeof *state, state);
    if (result == DIERR_INPUTLOST || result == DIERR_NOTACQUIRED) return COG_DINPUT_LOST;
    return SUCCEEDED(result) ? COG_DINPUT_READ : COG_DINPUT_FAILED;
}

static void acquire_in_dll(void *device) {
    IDirectInputDevice8_Acquire((IDirectInputDevice8W *)device);
}

static void close_in_dll(void *device) {
    IDirectInputDevice8_Unacquire((IDirectInputDevice8W *)device);
    IDirectInputDevice8_Release((IDirectInputDevice8W *)device);
}

cog_dinput_calls cog_windows_dinput = {
    enumerate_in_dll, list_raw_inputs_of_system, open_in_dll, read_in_dll, acquire_in_dll, close_in_dll};

// Loads dinput8.dll from the system's folder and makes DirectInput; where the DLL is missing, no device is found.
static void load_dinput_dll(void) {
    dinput_dll.module = LoadLibraryExW(L"dinput8.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!dinput_dll.module) return;
    typedef HRESULT(WINAPI * create_fn)(HINSTANCE, DWORD, REFIID, void **, IUnknown *);
    create_fn create = (create_fn)(void *)GetProcAddress(dinput_dll.module, "DirectInput8Create");
    HRESULT result = create ? create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, &iid_direct_input_8w,
                                     (void **)&dinput_dll.api, nullptr)
                            : E_NOINTERFACE;
    if (FAILED(result)) {
        core_api->fail_later("gamepads: DirectInput could not be made, error 0x%08lx, so only XInput's pads connect",
                       (unsigned long)result);
        dinput_dll.api = nullptr;
    }
    fill_data_format();
}

static void free_dinput_dll(void) {
    if (dinput_dll.api) IDirectInput8_Release(dinput_dll.api);
    if (dinput_dll.module) FreeLibrary(dinput_dll.module);
    dinput_dll = (typeof(dinput_dll)){};
}

// ---- the pads

constexpr uint32_t pad_capacity = 16; // the devices kept open, connected or left out

// An open device: its inputs numbered as GLFW numbers them, and what its slot was handed last.
typedef struct dinput_pad {
    void *device;
    cog_dinput_device description; // as enumerated
    uint32_t slot;                 // COG_GAMEPAD_COUNT while left out
    cog_gamepad_mapping mapping;
    uint8_t state_axis_indices[8]; // each raw axis's index in cog_dinput_state's axes
    uint32_t axis_count, button_count, hat_count;
    cog_gamepad_layout_state handed;
} dinput_pad;

static dinput_pad *pads[pad_capacity]; // the open devices, in no order, NULL where none is

// Numbers objects as GLFW does: DIJOYSTATE's axes by their place, then the sliders, buttons and POV hats in their
// order, each kind cut to the places DIJOYSTATE has for it.
static void number_objects(dinput_pad *pad, const cog_dinput_object *objects, uint32_t object_count) {
    uint32_t slider_count = 0;
    for (uint32_t i = 0; i < object_count; i++) {
        cog_dinput_object object = objects[i];
        if (object <= COG_DINPUT_RZ_AXIS && pad->axis_count < 6) {
            // Inserted in place, so the axes stay in DIJOYSTATE's order.
            uint32_t at = pad->axis_count++;
            for (; at > 0 && pad->state_axis_indices[at - 1] > object; at--)
                pad->state_axis_indices[at] = pad->state_axis_indices[at - 1];
            pad->state_axis_indices[at] = object;
        } else if (object == COG_DINPUT_SLIDER && slider_count < 2) {
            slider_count++;
        } else if (object == COG_DINPUT_BUTTON && pad->button_count < 32) {
            pad->button_count++;
        } else if (object == COG_DINPUT_POV && pad->hat_count < 4) {
            pad->hat_count++;
        }
    }
    for (uint32_t i = 0; i < slider_count; i++) pad->state_axis_indices[pad->axis_count++] = (uint8_t)(6 + i);
}

// A raw input device sought among the system's: an XInput one with the vendor and product.
typedef struct xinput_search {
    uint16_t vendor, product;
    bool found;
} xinput_search;

static void note_xinput_raw_input(uint16_t vendor, uint16_t product, const char *name, void *payload) {
    xinput_search *search = payload;
    if (vendor == search->vendor && product == search->product && strstr(name, "IG_")) search->found = true;
}

// Whether XInput takes device, as GLFW tells: a raw input device with its vendor and product has "IG_" in its name.
static bool is_xinput_device(const cog_dinput_device *device) {
    if (!device->vendor && !device->product) return false;
    xinput_search search = {device->vendor, device->product, false};
    cog_windows_dinput.list_raw_inputs(note_xinput_raw_input, &search);
    return search.found;
}

static bool is_open(const cog_dinput_device *device) {
    for (uint32_t i = 0; i < pad_capacity; i++)
        if (pads[i] && !memcmp(pads[i]->description.instance, device->instance, sizeof device->instance)) return true;
    return false;
}

// Opens a device enumerated, unless it is open already, XInput takes it or no line maps it, as a pad left out.
static void open_device(const cog_dinput_device *device, void *) {
    uint32_t free_at = 0;
    while (free_at < pad_capacity && pads[free_at]) free_at++;
    if (free_at == pad_capacity || is_open(device) || is_xinput_device(device)) return;
    // SDL's GUID for a DirectInput device: on the USB bus, without a version.
    cog_gamepad_guid guid = cog_gamepad_make_guid(0x03, device->vendor, device->product, 0, device->name);
    cog_gamepad_mapping mapping;
    if (!cog_gamepad_find_mapping(guid, &mapping)) return;
    cog_dinput_object objects[cog_dinput_object_capacity];
    uint32_t object_count = 0;
    void *opened = cog_windows_dinput.open(device->instance, objects, &object_count);
    if (!opened) return;
    dinput_pad *pad = core_api->alloc_zero(sizeof *pad);
    pad->device = opened;
    pad->description = *device;
    pad->slot = COG_GAMEPAD_COUNT;
    pad->mapping = mapping;
    number_objects(pad, objects, object_count);
    pads[free_at] = pad;
}

// The pad's state, acquired again and read once more where its input was lost; false where it still fails.
static bool read_state(dinput_pad *pad, cog_dinput_state *state) {
    cog_dinput_read_result result = cog_windows_dinput.read(pad->device, state);
    if (result == COG_DINPUT_LOST) {
        cog_windows_dinput.acquire(pad->device);
        result = cog_windows_dinput.read(pad->device, state);
    }
    return result == COG_DINPUT_READ;
}

// A POV hat's angle as SDL's direction bits, as GLFW reads it: by the eighth of a turn it falls in, centred where its
// low word is past a turn.
static uint8_t read_hat(uint32_t angle) {
    static const uint8_t directions[9] = {1, 1 | 2, 2, 2 | 4, 4, 4 | 8, 8, 8 | 1, 0};
    uint32_t eighth = (angle & 0xFFFF) / 4500;
    return directions[eighth > 8 ? 8 : eighth];
}

// Hands the slot what changed in the standard layout since it was last handed.
static void hand_changes(dinput_pad *pad, const cog_dinput_state *state) {
    float axes[8];
    bool buttons[32];
    uint8_t hats[4];
    for (uint32_t i = 0; i < pad->axis_count; i++)
        axes[i] = (state->axes[pad->state_axis_indices[i]] + 0.5f) / 32767.5f;
    for (uint32_t i = 0; i < pad->button_count; i++) buttons[i] = state->buttons[i] & 0x80;
    for (uint32_t i = 0; i < pad->hat_count; i++) hats[i] = read_hat(state->povs[i]);
    cog_gamepad_raw_state raw = {axes, pad->axis_count, buttons, pad->button_count, hats, pad->hat_count};
    cog_gamepad_layout_state now = cog_gamepad_apply_mapping(&pad->mapping, &raw);
    for (uint32_t i = 0; i < COG_GAMEPAD_BUTTON_COUNT; i++)
        if (now.buttons[i] != pad->handed.buttons[i])
            cog_input_gamepad_button(pad->slot, (cog_gamepad_button)i, now.buttons[i]);
    for (uint32_t i = 0; i < COG_GAMEPAD_AXIS_COUNT; i++)
        if (now.axes[i] != pad->handed.axes[i]) cog_input_gamepad_axis(pad->slot, (cog_gamepad_axis)i, now.axes[i]);
    pad->handed = now;
}

// Closes the pad at index, freeing its slot if it has one.
static void close_pad(uint32_t index) {
    dinput_pad *pad = pads[index];
    pads[index] = nullptr;
    if (pad->slot < COG_GAMEPAD_COUNT) cog_input_gamepad_disconnect(pad->slot);
    cog_windows_dinput.close(pad->device);
    core_api->free(pad);
}

void cog_windows_dinput_start(void) {
    load_dinput_dll();
}

void cog_windows_dinput_find(void) {
    cog_windows_dinput.enumerate(open_device, nullptr);
}

void cog_windows_dinput_read(void) {
    for (uint32_t i = 0; i < pad_capacity; i++) {
        dinput_pad *pad = pads[i];
        if (!pad || pad->slot == COG_GAMEPAD_COUNT) continue;
        cog_dinput_state state;
        if (read_state(pad, &state))
            hand_changes(pad, &state);
        else
            close_pad(i);
    }
}

void cog_windows_dinput_connect_left_out(void) {
    for (uint32_t i = 0; i < pad_capacity; i++) {
        dinput_pad *pad = pads[i];
        if (!pad || pad->slot < COG_GAMEPAD_COUNT) continue;
        cog_dinput_state state;
        if (!read_state(pad, &state)) {
            close_pad(i);
            continue;
        }
        const cog_dinput_device *device = &pad->description;
        pad->slot = cog_input_gamepad_connect(
            device->name, cog_gamepad_find_family(device->vendor, device->product, device->name), nullptr, pad);
        if (pad->slot == COG_GAMEPAD_COUNT) continue;
        pad->handed = (cog_gamepad_layout_state){};
        hand_changes(pad, &state);
    }
}

void cog_windows_dinput_stop(void) {
    for (uint32_t i = 0; i < pad_capacity; i++)
        if (pads[i]) close_pad(i);
    free_dinput_dll();
}
