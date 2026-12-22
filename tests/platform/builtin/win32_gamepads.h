// What Windows' gamepad tests share: stand-ins for XInput and DirectInput that find nothing, so a test of one backend
// reads only the pads of its own stand-in, never the machine's real ones; and the skip of a test of a real backend on a
// machine with a game controller attached, since what it checks is a machine with none, as CI's runner.

#pragma once

#include "platform/builtin/platform.h"
#include "test.h"

#include <string.h>

// A stand-in XInput without pads.
static inline bool get_no_xinput_state(uint32_t, cog_xinput_gamepad *) {
    return false;
}

static inline bool get_no_xinput_capabilities(uint32_t, uint8_t *, uint16_t *) {
    return false;
}

static inline bool get_no_xinput_identity(uint32_t, uint16_t *, uint16_t *, int32_t *) {
    return false;
}

static inline void set_no_xinput_state(uint32_t, uint16_t, uint16_t) {}

static inline void use_xinput_without_pads(void) {
    cog_windows_xinput = (cog_xinput_calls){get_no_xinput_state, get_no_xinput_capabilities, get_no_xinput_identity,
                                            set_no_xinput_state};
}

// A stand-in DirectInput without devices.
static inline void enumerate_no_dinput_devices(void (*)(const cog_dinput_device *, void *), void *) {}

static inline void list_no_raw_inputs(void (*)(uint16_t, uint16_t, const char *, void *), void *) {}

static inline void *open_no_dinput_device(const uint8_t[16], cog_dinput_object *, uint32_t *) {
    return nullptr;
}

static inline cog_dinput_read_result read_no_dinput_device(void *, cog_dinput_state *) {
    return COG_DINPUT_FAILED;
}

static inline void acquire_no_dinput_device(void *) {}

static inline void close_no_dinput_device(void *) {}

static inline void use_dinput_without_devices(void) {
    cog_windows_dinput = (cog_dinput_calls){enumerate_no_dinput_devices, list_no_raw_inputs,
                                            open_no_dinput_device,       read_no_dinput_device,
                                            acquire_no_dinput_device,    close_no_dinput_device};
}

// Where a test of a real backend finds a game controller attached, its child prints this, then what it found on the
// same line, and checks nothing; SPAWN_WITHOUT_GAME_CONTROLLERS then skips the test, naming what was found.
static const char game_controller_attached[] = "a game controller is attached";

#define SPAWN_WITHOUT_GAME_CONTROLLERS(name, child)                                                                    \
    do {                                                                                                               \
        SPAWN(name, child);                                                                                            \
        const char *attached_ = strstr((child)->output, game_controller_attached);                                     \
        if ((child)->exit_code == 0 && attached_)                                                                      \
            SKIP("%.*s, and the test is for a machine with none, as CI's runner", (int)strcspn(attached_, "\r\n"),     \
                 attached_);                                                                                           \
    } while (0)
