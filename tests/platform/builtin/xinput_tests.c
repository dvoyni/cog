// Gamepads on Windows through XInput: stand-in XInput calls put in place of xinput1_4.dll's, with DirectInput's
// stand-in finding no device, whose pads the tests plug in and out, press and rumble, read in offscreen runs that open
// no window; and the real XInput, which finds no pad on CI's runner (architecture.md, Input and Testing; platform.h).
// Each test runs its body in a child, since the input state and cog_test_run are the process's.
//
// No pad is connected to CI's runners, and the test of the real XInput skips on a machine with one: a real pad is
// checked by hand through docs/checklist.md.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

#if defined(_WIN32)

#define UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbt.h>
#include <xinput.h>

#include "platform/builtin/steam_info.h"
#include "win32_gamepads.h"

// The stand-in XInput's pads, by index, and the calls made to it.
static struct {
    bool present;
    cog_xinput_gamepad state;
    uint8_t subtype;
    uint16_t flags;
    bool has_identity; // XInputGetCapabilitiesEx tells the three below
    uint16_t vendor, product;
    int32_t steam_slot;
    uint16_t motors[2]; // as set last: left, right
} fake_pads[XUSER_MAX_COUNT];
static uint32_t empty_poll_count; // get_state's calls at an index with no pad

static bool fake_get_state(uint32_t index, cog_xinput_gamepad *gamepad) {
    if (!fake_pads[index].present) {
        empty_poll_count++;
        return false;
    }
    *gamepad = fake_pads[index].state;
    return true;
}

static bool fake_get_capabilities(uint32_t index, uint8_t *subtype, uint16_t *flags) {
    if (!fake_pads[index].present) return false;
    *subtype = fake_pads[index].subtype;
    *flags = fake_pads[index].flags;
    return true;
}

static bool fake_get_identity(uint32_t index, uint16_t *vendor, uint16_t *product, int32_t *steam_slot) {
    if (!fake_pads[index].present || !fake_pads[index].has_identity) return false;
    *vendor = fake_pads[index].vendor;
    *product = fake_pads[index].product;
    *steam_slot = fake_pads[index].steam_slot;
    return true;
}

static void fake_set_state(uint32_t index, uint16_t left_motor, uint16_t right_motor) {
    fake_pads[index].motors[0] = left_motor;
    fake_pads[index].motors[1] = right_motor;
}

static void use_fake_xinput(void) {
    cog_windows_xinput = (cog_xinput_calls){fake_get_state, fake_get_capabilities, fake_get_identity, fake_set_state};
    use_dinput_without_devices();
}

static void plug(uint32_t index, uint8_t subtype, uint16_t flags) {
    fake_pads[index] = (typeof(fake_pads[index])){.present = true, .subtype = subtype, .flags = flags};
}

// A device plugged in or out, as Windows tells every top-level window.
static void tell_device_change(void) {
    SendMessageW((HWND)cog_windows_gamepad_window(), WM_DEVICECHANGE, DBT_DEVNODES_CHANGED, 0);
}

// A fake surface, so these tests make no GPU device.
static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

// An update callback, without which no update takes the snapshot the body reads.
static void update_nothing(void *) {}

// What the body saw, the connections the updates heard included.
static char seen[1024];

static void append(const char *text) {
    size_t length = strlen(seen);
    snprintf(seen + length, sizeof seen - length, "%s%s", length ? " " : "", text);
}

static void hear_connection(void *, uint32_t slot, bool connected) {
    char text[32];
    snprintf(text, sizeof text, "%s %u;", connected ? "connect" : "disconnect", slot);
    append(text);
}

// The slot's name, or "-" without a pad.
static void note_slot(uint32_t slot) {
    char text[160];
    snprintf(text, sizeof text, "%u:%s", slot, platform_api->is_gamepad_connected(slot) ? platform_api->gamepad_get_name(slot) : "-");
    append(text);
}

// Runs body offscreen on the fake surface and the stand-in XInput, DirectInput finding no device, at frame_time seconds
// a step, 0 for the default, checking body returned 0 and opened no window.
static void run_offscreen(int (*body)(void *), float frame_time) {
    use_fake_xinput();
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    platform_api->on_update(update_nothing, nullptr);
    platform_api->on_gamepad_connect(hear_connection, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .frame_time = frame_time}, body, nullptr));
    CHECK(!cog_windows_window());
}

// Connecting: a pad at index 2 takes slot 0; one plugged in later is looked for only once a device change is heard.

static int body_connecting(void *) {
    plug(2, XINPUT_DEVSUBTYPE_GAMEPAD, 0);
    cog_windows_gamepads_start();
    platform_api->test_step();
    note_slot(0);
    plug(0, XINPUT_DEVSUBTYPE_GAMEPAD, XINPUT_CAPS_WIRELESS);
    uint32_t polls_before = empty_poll_count;
    platform_api->test_step();
    if (empty_poll_count != polls_before) append("polled an empty index unasked;");
    note_slot(1);
    tell_device_change();
    platform_api->test_step();
    note_slot(1);
    if (platform_api->is_window_created()) append("a window;");
    cog_windows_gamepads_stop();
    return 0;
}

TEST_CHILD(xinput_connects_pads) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_connecting, 0);
    CHECK_EQ_STR("connect 0; 0:Xbox Controller 1:- connect 1; 1:Wireless Xbox Controller", seen);
}

TEST(a_pad_at_xinput_index_2_takes_slot_0_and_one_plugged_in_after_a_device_change_takes_slot_1_without_a_window) {
    struct test_child child;
    SPAWN(xinput_connects_pads, &child);
    check_child(&child);
}

// Names from the subtype, as GLFW gives them.

static const struct {
    uint8_t subtype;
    uint16_t flags;
    const char *name;
} subtype_names[] = {
    {XINPUT_DEVSUBTYPE_GAMEPAD, 0, "Xbox Controller"},
    {XINPUT_DEVSUBTYPE_GAMEPAD, XINPUT_CAPS_WIRELESS, "Wireless Xbox Controller"},
    {XINPUT_DEVSUBTYPE_WHEEL, 0, "XInput Wheel"},
    {XINPUT_DEVSUBTYPE_ARCADE_STICK, 0, "XInput Arcade Stick"},
    {XINPUT_DEVSUBTYPE_FLIGHT_STICK, 0, "XInput Flight Stick"},
    {XINPUT_DEVSUBTYPE_DANCE_PAD, 0, "XInput Dance Pad"},
    {XINPUT_DEVSUBTYPE_GUITAR, 0, "XInput Guitar"},
    {XINPUT_DEVSUBTYPE_DRUM_KIT, 0, "XInput Drum Kit"},
    {XINPUT_DEVSUBTYPE_ARCADE_PAD, 0, "Unknown XInput Device"},
};
constexpr uint32_t subtype_name_count = sizeof subtype_names / sizeof subtype_names[0];
static char names_read[subtype_name_count][64];

static int body_naming(void *) {
    cog_windows_gamepads_start();
    for (uint32_t i = 0; i < subtype_name_count; i++) {
        plug(1, subtype_names[i].subtype, subtype_names[i].flags);
        tell_device_change();
        platform_api->test_step();
        snprintf(names_read[i], sizeof names_read[i], "%s", platform_api->gamepad_get_name(0));
        fake_pads[1].present = false;
        platform_api->test_step();
    }
    cog_windows_gamepads_stop();
    return 0;
}

TEST_CHILD(xinput_names_pads) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_naming, 0);
    for (uint32_t i = 0; i < subtype_name_count; i++) CHECK_EQ_STR(subtype_names[i].name, names_read[i]);
}

TEST(a_pad_is_named_from_its_xinput_subtype_as_glfw_names_it) {
    struct test_child child;
    SPAWN(xinput_names_pads, &child);
    check_child(&child);
}

// Families: by the vendor XInput tells, Xbox's where it tells none or one unknown; and of Steam's virtual pads the real
// pad's, followed while they stay connected as Steam puts another pad at an index.

static void plug_with_identity(uint32_t index, uint16_t vendor, uint16_t product, int32_t steam_slot) {
    plug(index, XINPUT_DEVSUBTYPE_GAMEPAD, 0);
    fake_pads[index].has_identity = true;
    fake_pads[index].vendor = vendor;
    fake_pads[index].product = product;
    fake_pads[index].steam_slot = steam_slot;
}

static void note_families(void) {
    static const char letters[COG_GAMEPAD_FAMILY_COUNT] = {'?', 'x', 'p', 's', 'v'};
    char text[COG_GAMEPAD_COUNT + 1] = "";
    for (uint32_t slot = 0; slot < COG_GAMEPAD_COUNT; slot++)
        text[slot] = letters[platform_api->gamepad_get_family(slot)];
    append(text);
}

static int body_telling_families(void *) {
    plug(0, XINPUT_DEVSUBTYPE_GAMEPAD, 0);
    plug_with_identity(1, 0x054c, 0x05c4, 0);
    plug_with_identity(2, 0x2dc8, 0x3106, 0);
    plug_with_identity(3, 0x045e, 0x028e, 0);
    cog_windows_gamepads_start();
    platform_api->test_step();
    note_families();
    cog_windows_gamepads_stop();
    return 0;
}

TEST_CHILD(xinput_tells_families) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_steam_info();
    set_steam_variable("SteamDeck", "1"); // which changes no real pad's
    run_offscreen(body_telling_families, 0);
    CHECK_EQ_STR("connect 0; connect 1; connect 2; connect 3; xpxx", seen);
}

TEST(an_xinput_pads_family_is_its_vendors_and_xboxs_where_xinput_tells_none_or_one_unknown) {
    struct test_child child;
    SPAWN(xinput_tells_families, &child);
    check_child(&child);
}

static int body_following_steam(void *) {
    write_steam_info("[slot 0]\nVID=0x054c\nPID=0x0ce6\n[slot 1]\nVID=0x057e\nPID=0x2009\n[slot 2]\nVID=0x2dc8\n");
    plug_with_identity(0, 0x28de, 0x11ff, 1);
    plug_with_identity(1, 0x28de, 0x11ff, 0);
    plug_with_identity(2, 0x28de, 0x11ff, 2);
    plug_with_identity(3, 0x28de, 0x11ff, 3);
    cog_windows_gamepads_start();
    platform_api->test_step();
    note_families();
    fake_pads[0].steam_slot = 0;
    for (int second = 0; second < 4; second++) platform_api->test_step();
    note_families();
    cog_windows_gamepads_stop();
    return 0;
}

TEST_CHILD(xinput_follows_steam) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_steam_info();
    set_steam_variable("SteamDeck", "1");
    run_offscreen(body_following_steam, 1);
    CHECK_EQ_STR("connect 0; connect 1; connect 2; connect 3; spxv ppxv", seen);
}

TEST(an_xinput_steam_virtual_pads_family_is_the_real_pads_and_follows_another_put_at_its_index) {
    struct test_child child;
    SPAWN(xinput_follows_steam, &child);
    check_child(&child);
}

// The standard layout: each of XInput's buttons alone, then the sticks and triggers at their ends.

static const struct {
    uint16_t bit;
    cog_gamepad_button button;
} button_bits[] = {
    {XINPUT_GAMEPAD_A, COG_GAMEPAD_SOUTH},
    {XINPUT_GAMEPAD_B, COG_GAMEPAD_EAST},
    {XINPUT_GAMEPAD_X, COG_GAMEPAD_WEST},
    {XINPUT_GAMEPAD_Y, COG_GAMEPAD_NORTH},
    {XINPUT_GAMEPAD_DPAD_UP, COG_GAMEPAD_DPAD_UP},
    {XINPUT_GAMEPAD_DPAD_DOWN, COG_GAMEPAD_DPAD_DOWN},
    {XINPUT_GAMEPAD_DPAD_LEFT, COG_GAMEPAD_DPAD_LEFT},
    {XINPUT_GAMEPAD_DPAD_RIGHT, COG_GAMEPAD_DPAD_RIGHT},
    {XINPUT_GAMEPAD_LEFT_SHOULDER, COG_GAMEPAD_LEFT_SHOULDER},
    {XINPUT_GAMEPAD_RIGHT_SHOULDER, COG_GAMEPAD_RIGHT_SHOULDER},
    {XINPUT_GAMEPAD_LEFT_THUMB, COG_GAMEPAD_LEFT_STICK},
    {XINPUT_GAMEPAD_RIGHT_THUMB, COG_GAMEPAD_RIGHT_STICK},
    {XINPUT_GAMEPAD_BACK, COG_GAMEPAD_BACK},
    {XINPUT_GAMEPAD_START, COG_GAMEPAD_START},
    {0x0400, COG_GAMEPAD_GUIDE}, // XInputGetStateEx's alone
};
constexpr uint32_t button_bit_count = sizeof button_bits / sizeof button_bits[0];

// The one button of slot 0 for which held reads true, or -1 for none or more than one.
static int find_one_button(bool (*held)(uint32_t, cog_gamepad_button)) {
    int found = -1;
    for (int button = 0; button < COG_GAMEPAD_BUTTON_COUNT; button++) {
        if (!held(0, (cog_gamepad_button)button)) continue;
        if (found >= 0) return -1;
        found = button;
    }
    return found;
}

static int buttons_down[button_bit_count], buttons_released[button_bit_count];
static float axes[3][COG_GAMEPAD_AXIS_COUNT];

static void read_axes(float read[COG_GAMEPAD_AXIS_COUNT]) {
    for (int axis = 0; axis < COG_GAMEPAD_AXIS_COUNT; axis++)
        read[axis] = platform_api->gamepad_get_axis(0, (cog_gamepad_axis)axis);
}

static int body_mapping(void *) {
    plug(3, XINPUT_DEVSUBTYPE_GAMEPAD, 0);
    cog_windows_gamepads_start();
    for (uint32_t i = 0; i < button_bit_count; i++) {
        fake_pads[3].state.buttons = button_bits[i].bit;
        platform_api->test_step();
        buttons_down[i] = find_one_button(platform_api->is_gamepad_button_down);
        fake_pads[3].state.buttons = 0;
        platform_api->test_step();
        buttons_released[i] = find_one_button(platform_api->is_gamepad_button_released);
    }
    fake_pads[3].state = (cog_xinput_gamepad){.left_thumb_x = 32767,
                                              .left_thumb_y = 32767,
                                              .right_thumb_x = -32768,
                                              .right_thumb_y = -32768,
                                              .left_trigger = 255};
    platform_api->test_step();
    read_axes(axes[0]);
    fake_pads[3].state = (cog_xinput_gamepad){.left_thumb_x = -16384, .right_thumb_y = 16384, .right_trigger = 51};
    platform_api->test_step();
    read_axes(axes[1]);
    fake_pads[3].state = (cog_xinput_gamepad){};
    platform_api->test_step();
    read_axes(axes[2]);
    cog_windows_gamepads_stop();
    return 0;
}

TEST_CHILD(xinput_maps_the_layout) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_mapping, 0);
    for (uint32_t i = 0; i < button_bit_count; i++) {
        CHECK_EQ_INT((int)button_bits[i].button, buttons_down[i]);
        CHECK_EQ_INT((int)button_bits[i].button, buttons_released[i]);
    }
    const float expected[3][COG_GAMEPAD_AXIS_COUNT] = {
        {1, -1, -1, 1, 1, 0},
        {-0.5f, 0, 0, -16384 / 32767.0f, 0, 0.2f},
        {0, 0, 0, 0, 0, 0},
    };
    for (int step = 0; step < 3; step++)
        for (int axis = 0; axis < COG_GAMEPAD_AXIS_COUNT; axis++)
            CHECK_EQ_FLOAT(expected[step][axis], axes[step][axis], 0);
}

TEST(xinputs_buttons_sticks_and_triggers_map_to_the_standard_layout_with_y_turned_over_and_the_guide_read) {
    struct test_child child;
    SPAWN(xinput_maps_the_layout, &child);
    check_child(&child);
}

// Rumble: both motors set, then set back to 0 once its duration has passed in steps, the loop paused or not, or as
// the pad goes.

static uint16_t motors_seen[4][2];

static void note_motors(uint32_t at, uint32_t index) {
    motors_seen[at][0] = fake_pads[index].motors[0];
    motors_seen[at][1] = fake_pads[index].motors[1];
}

static int body_rumbling(void *) {
    plug(1, XINPUT_DEVSUBTYPE_GAMEPAD, 0);
    plug(2, XINPUT_DEVSUBTYPE_GAMEPAD, 0);
    cog_windows_gamepads_start();
    platform_api->gamepad_rumble(0, 1, 0.5f, 0.25f);
    platform_api->gamepad_rumble(1, 0.25f, 1, 10);
    platform_api->test_step(); // the rumbles handed over: 0.25 s from here
    note_motors(0, 1);
    core_api->set_log_level(COG_LOG_WARN); // the pause's line
    platform_api->loop_pause(); // which holds no rumble
    platform_api->test_step(); // 0.125 s
    note_motors(1, 1);
    platform_api->test_step(); // 0.25 s
    note_motors(2, 1);
    cog_windows_gamepads_stop(); // the pad at index 2 goes with its rumble playing
    note_motors(3, 2);
    return 0;
}

TEST_CHILD(xinput_rumbles) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_rumbling, 0.125f);
    const uint16_t expected[4][2] = {{65535, 32767}, {65535, 32767}, {0, 0}, {0, 0}};
    for (int at = 0; at < 4; at++) {
        CHECK_EQ_UINT(expected[at][0], motors_seen[at][0]);
        CHECK_EQ_UINT(expected[at][1], motors_seen[at][1]);
    }
}

TEST(a_rumble_sets_xinputs_motors_and_sets_them_back_to_0_once_its_duration_of_steps_has_passed_or_the_pad_goes) {
    struct test_child child;
    SPAWN(xinput_rumbles, &child);
    check_child(&child);
}

// A pad that goes away: its disconnection releases its buttons, and its slot goes to a pad left out with all four
// taken.

static char south_flags_read[32];

static int body_unplugging(void *) {
    plug(2, XINPUT_DEVSUBTYPE_GAMEPAD, 0);
    fake_pads[2].state.buttons = XINPUT_GAMEPAD_A;
    cog_windows_gamepads_start();
    for (uint32_t slot = 1; slot < COG_GAMEPAD_COUNT; slot++)
        platform_api->test_gamepad_connect(slot, COG_GAMEPAD_FAMILY_UNKNOWN);
    platform_api->test_step();
    plug(3, XINPUT_DEVSUBTYPE_GAMEPAD, XINPUT_CAPS_WIRELESS);
    tell_device_change();
    platform_api->test_step();
    note_slot(0);
    fake_pads[2].present = false;
    platform_api->test_step();
    snprintf(south_flags_read, sizeof south_flags_read, "%s%s",
             platform_api->is_gamepad_button_down(0, COG_GAMEPAD_SOUTH) ? "d" : "",
             platform_api->is_gamepad_button_released(0, COG_GAMEPAD_SOUTH) ? "r" : "");
    note_slot(0);
    cog_windows_gamepads_stop();
    return 0;
}

TEST_CHILD(xinput_unplugs_a_pad) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_unplugging, 0);
    CHECK_EQ_STR("connect 0; connect 1; connect 2; connect 3; 0:Xbox Controller disconnect 0; connect 0; "
                 "0:Wireless Xbox Controller",
                 seen);
    CHECK_EQ_STR("r", south_flags_read);
}

TEST(a_pad_gone_is_disconnected_with_its_buttons_released_and_its_slot_goes_to_the_next_pad) {
    struct test_child child;
    SPAWN(xinput_unplugs_a_pad, &child);
    check_child(&child);
}

// The real XInput, with DirectInput's stand-in finding no device: no pad takes a slot where none is attached, as on CI,
// and nothing is logged. A machine with a pad XInput finds skips it.

static bool real_pad_found;
static uint32_t real_connected_slot_count;

static int body_reading_real_xinput(void *) {
    cog_windows_gamepads_start();
    platform_api->test_step();
    for (uint32_t index = 0; index < XUSER_MAX_COUNT; index++) {
        cog_xinput_gamepad state;
        if (!cog_windows_xinput.get_state(index, &state)) continue;
        printf("%s: XInput finds a pad at its index %u\n", game_controller_attached, index);
        real_pad_found = true;
        break;
    }
    for (uint32_t slot = 0; slot < COG_GAMEPAD_COUNT; slot++)
        if (platform_api->is_gamepad_connected(slot)) real_connected_slot_count++;
    cog_windows_gamepads_stop();
    return 0;
}

TEST_CHILD(xinput_reads_the_real_one) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_dinput_without_devices();
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    platform_api->on_update(update_nothing, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_reading_real_xinput, nullptr));
    if (!real_pad_found) CHECK_EQ_UINT(0, real_connected_slot_count);
}

TEST(the_real_xinput_connects_no_pad_where_none_is_attached_and_logs_nothing) {
    struct test_child child;
    SPAWN_WITHOUT_GAME_CONTROLLERS(xinput_reads_the_real_one, &child);
    check_child(&child);
}

#endif
