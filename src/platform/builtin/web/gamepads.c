// Gamepads on the web: the Gamepad API's pads, handed to the shared slots through platform.h's backend interface
// (architecture.md, Input; platform.h). cog.js hears the page's gamepadconnected and gamepaddisconnected events, which
// connect and disconnect the pads at the next frame's step 1, then reads every connected pad from
// navigator.getGamepads(), each frame. Browsers show a pad only once it has been used on the page.
//
// A pad with the browser's standard mapping is read in the standard layout: buttons 0 to 3 as south, east, west and
// north, then the shoulders, back, start, the stick clicks, the d-pad and the guide; axes 0 to 3 as the sticks, +Y
// down as in cog, and the values of buttons 6 and 7 as the triggers, raw. A pad the browser does not map is read in
// its raw order: its button i as cog_gamepad_button i, its axis i as cog_gamepad_axis i. A pad is named by its id.
//
// Rumble plays a dual-rumble effect on the pad's vibrationActuator, the low-frequency strength as its strong magnitude
// and the high-frequency one as its weak, for the duration in milliseconds. A pad without an actuator has no motors.

#include "core/api.h"
#include "platform/builtin/platform.h"
#include "cog.h"

#include <string.h>

#define COG_JS(name) [[clang::import_module("cog"), clang::import_name(name)]]

// cog.js's: starts watching the page's gamepad events, the pads the page shows already heard as connected, or stops,
// forgetting what was heard.
COG_JS("watch_gamepads") void cog_web_watch_gamepads(bool watching);

// What take_gamepad_change gives.
typedef enum gamepad_change : int32_t {
    GAMEPAD_UNCHANGED,    // nothing heard since
    GAMEPAD_CONNECTED,    // index, name and can_rumble written
    GAMEPAD_DISCONNECTED, // index written
} gamepad_change;

// cog.js's: takes the oldest connection or disconnection heard, writing the pad's index in navigator.getGamepads(),
// and for a connection its id, UTF-8, cut to whole characters within name_size bytes and terminated, and whether it
// has a vibrationActuator.
COG_JS("take_gamepad_change")
gamepad_change cog_web_take_gamepad_change(int32_t *index, char *name, size_t name_size, bool *can_rumble);

// cog.js's: reads the pad at index into the standard layout's COG_GAMEPAD_BUTTON_COUNT buttons and
// COG_GAMEPAD_AXIS_COUNT axes, as this file's header says; false, writing nothing, while it has none.
COG_JS("read_gamepad") bool cog_web_read_gamepad(int32_t index, bool *buttons, float *axes);
static_assert(COG_GAMEPAD_BUTTON_COUNT == 15 && COG_GAMEPAD_AXIS_COUNT == 6, "cog.js's read_gamepad writes so many");

// cog.js's: plays dual-rumble on the pad at index, if it has an actuator.
COG_JS("rumble_gamepad") void cog_web_rumble_gamepad(int32_t index, float strong, float weak, float seconds);

// The pads heard connected at once, at most: those past it are left out.
constexpr uint32_t max_heard_pad_count = 16;

// A gamepad name's size with its terminator, as the shared slots keep it.
constexpr size_t gamepad_name_size = 128;

// A pad heard connected and not yet disconnected, in a place of its own until then, which its slot's backend points at.
typedef struct web_pad {
    bool holds_pad; // the place holds a pad
    int32_t index; // in navigator.getGamepads()
    uint32_t slot; // COG_GAMEPAD_COUNT while left out
    bool can_rumble;
    char name[gamepad_name_size];
    bool buttons[COG_GAMEPAD_BUTTON_COUNT]; // as handed to the slot last
    float axes[COG_GAMEPAD_AXIS_COUNT];
} web_pad;

static struct {
    bool started;
    web_pad pads[max_heard_pad_count];
} gamepads;

static void rumble_pad(void *device, float low, float high, float seconds) {
    const web_pad *pad = device;
    cog_web_rumble_gamepad(pad->index, low, high, seconds);
}

// Gives pad the lowest free slot, if one is free.
static void connect_pad(web_pad *pad) {
    pad->slot = cog_input_gamepad_connect(pad->name, cog_gamepad_find_family_of_web_id(pad->name),
                                          pad->can_rumble ? rumble_pad : nullptr, pad);
}

static void disconnect_pad(web_pad *pad) {
    if (pad->holds_pad && pad->slot < COG_GAMEPAD_COUNT) cog_input_gamepad_disconnect(pad->slot);
    *pad = (web_pad){};
}

// The place of the pad heard at index, NULL for none.
static web_pad *find_pad(int32_t index) {
    for (uint32_t i = 0; i < max_heard_pad_count; i++)
        if (gamepads.pads[i].holds_pad && gamepads.pads[i].index == index) return &gamepads.pads[i];
    return nullptr;
}

// A place without a pad, NULL with every place taken.
static web_pad *find_free_place(void) {
    for (uint32_t i = 0; i < max_heard_pad_count; i++)
        if (!gamepads.pads[i].holds_pad) return &gamepads.pads[i];
    return nullptr;
}

// Connects and disconnects the pads in the order they were heard.
static void take_changes(void) {
    while (true) {
        web_pad heard_pad = {.holds_pad = true, .slot = COG_GAMEPAD_COUNT};
        gamepad_change change =
            cog_web_take_gamepad_change(&heard_pad.index, heard_pad.name, sizeof heard_pad.name, &heard_pad.can_rumble);
        if (change == GAMEPAD_UNCHANGED) return;
        web_pad *known = find_pad(heard_pad.index);
        if (change == GAMEPAD_DISCONNECTED) {
            if (known) disconnect_pad(known);
            continue;
        }
        web_pad *place = known ? nullptr : find_free_place();
        if (!place) continue;
        *place = heard_pad;
        connect_pad(place);
    }
}

// Hands the slot what changed since the pad was read last.
static void read_pad(web_pad *pad) {
    bool buttons[COG_GAMEPAD_BUTTON_COUNT];
    float axes[COG_GAMEPAD_AXIS_COUNT];
    if (!cog_web_read_gamepad(pad->index, buttons, axes)) return;
    for (uint32_t i = 0; i < COG_GAMEPAD_BUTTON_COUNT; i++)
        if (buttons[i] != pad->buttons[i]) cog_input_gamepad_button(pad->slot, (cog_gamepad_button)i, buttons[i]);
    for (uint32_t i = 0; i < COG_GAMEPAD_AXIS_COUNT; i++)
        if (axes[i] != pad->axes[i]) cog_input_gamepad_axis(pad->slot, (cog_gamepad_axis)i, axes[i]);
    memcpy(pad->buttons, buttons, sizeof buttons);
    memcpy(pad->axes, axes, sizeof axes);
}

void cog_web_read_gamepads(void) {
    if (!gamepads.started) return;
    take_changes();
    for (uint32_t i = 0; i < max_heard_pad_count; i++) {
        web_pad *pad = &gamepads.pads[i];
        if (!pad->holds_pad) continue;
        if (pad->slot >= COG_GAMEPAD_COUNT) connect_pad(pad);
        if (pad->slot < COG_GAMEPAD_COUNT) read_pad(pad);
    }
}

void cog_web_gamepads_start(void) {
    if (gamepads.started) return;
    gamepads.started = true;
    cog_web_watch_gamepads(true);
}

void cog_web_gamepads_stop(void) {
    if (!gamepads.started) return;
    for (uint32_t i = 0; i < max_heard_pad_count; i++) disconnect_pad(&gamepads.pads[i]);
    gamepads.started = false;
    cog_web_watch_gamepads(false);
}
