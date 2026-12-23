// Android's gamepads, read through the platform's private header as the input queue's pad events give them, from a
// stand-in device list in place of InputDevice's and stand-in vibrators in place of the pads' (api.md, Input;
// architecture.md, Input). No pad is paired with the phones the tests run on, so a real pad's connection, name,
// buttons, sticks, triggers and rumble are checked by hand on a device. The input state is the process's, so each
// reading test runs in a child.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#if defined(__ANDROID__)

#include <android/input.h>
#include <android/keycodes.h>
#include <stdio.h>
#include <string.h>

TEST(each_android_gamepad_key_code_gives_its_standard_button) {
    static const struct {
        int32_t key_code;
        cog_gamepad_button button;
    } buttons[] = {
        {AKEYCODE_BUTTON_A, COG_GAMEPAD_SOUTH},
        {AKEYCODE_BUTTON_B, COG_GAMEPAD_EAST},
        {AKEYCODE_BUTTON_X, COG_GAMEPAD_WEST},
        {AKEYCODE_BUTTON_Y, COG_GAMEPAD_NORTH},
        {AKEYCODE_BUTTON_L1, COG_GAMEPAD_LEFT_SHOULDER},
        {AKEYCODE_BUTTON_R1, COG_GAMEPAD_RIGHT_SHOULDER},
        {AKEYCODE_BUTTON_THUMBL, COG_GAMEPAD_LEFT_STICK},
        {AKEYCODE_BUTTON_THUMBR, COG_GAMEPAD_RIGHT_STICK},
        {AKEYCODE_BUTTON_SELECT, COG_GAMEPAD_BACK},
        {AKEYCODE_BUTTON_START, COG_GAMEPAD_START},
        {AKEYCODE_BUTTON_MODE, COG_GAMEPAD_GUIDE},
        {AKEYCODE_DPAD_UP, COG_GAMEPAD_DPAD_UP},
        {AKEYCODE_DPAD_DOWN, COG_GAMEPAD_DPAD_DOWN},
        {AKEYCODE_DPAD_LEFT, COG_GAMEPAD_DPAD_LEFT},
        {AKEYCODE_DPAD_RIGHT, COG_GAMEPAD_DPAD_RIGHT},
        // As SDL reads them.
        {AKEYCODE_BACK, COG_GAMEPAD_BACK},
        {AKEYCODE_MENU, COG_GAMEPAD_START},
        {AKEYCODE_DPAD_CENTER, COG_GAMEPAD_SOUTH},
    };
    for (size_t i = 0; i < sizeof buttons / sizeof *buttons; i++)
        CHECK_EQ_INT(buttons[i].button, cog_android_gamepad_button_of_key_code(buttons[i].key_code));
    CHECK_EQ_INT(COG_GAMEPAD_BUTTON_COUNT, cog_android_gamepad_button_of_key_code(AKEYCODE_BUTTON_L2));
    CHECK_EQ_INT(COG_GAMEPAD_BUTTON_COUNT, cog_android_gamepad_button_of_key_code(AKEYCODE_BUTTON_C));
    CHECK_EQ_INT(COG_GAMEPAD_BUTTON_COUNT, cog_android_gamepad_button_of_key_code(AKEYCODE_VOLUME_UP));
    CHECK_EQ_INT(COG_GAMEPAD_BUTTON_COUNT, cog_android_gamepad_button_of_key_code(AKEYCODE_A));
    CHECK_EQ_INT(COG_GAMEPAD_BUTTON_COUNT, cog_android_gamepad_button_of_key_code(-1));
}

TEST(a_device_whose_sources_include_the_gamepads_or_the_joysticks_is_a_pad_and_a_keyboard_or_touchscreen_is_none) {
    CHECK(cog_android_is_gamepad_source(AINPUT_SOURCE_GAMEPAD | AINPUT_SOURCE_KEYBOARD));
    CHECK(cog_android_is_gamepad_source(AINPUT_SOURCE_JOYSTICK));
    CHECK(cog_android_is_gamepad_source(AINPUT_SOURCE_GAMEPAD | AINPUT_SOURCE_DPAD | AINPUT_SOURCE_JOYSTICK));
    CHECK(!cog_android_is_gamepad_source(AINPUT_SOURCE_KEYBOARD));
    CHECK(!cog_android_is_gamepad_source(AINPUT_SOURCE_KEYBOARD | AINPUT_SOURCE_DPAD));
    CHECK(!cog_android_is_gamepad_source(AINPUT_SOURCE_KEYBOARD | AINPUT_SOURCE_TOUCHSCREEN));
    CHECK(!cog_android_is_gamepad_source(AINPUT_SOURCE_MOUSE));
    CHECK(!cog_android_is_gamepad_source(AINPUT_SOURCE_TOUCHPAD));
}

TEST(slot_4_is_never_connected_on_android) {
    EXPECT_ERROR("platform_api->is_gamepad_connected: slot 4 is not a gamepad slot, 0 to 3");
    CHECK(!platform_api->is_gamepad_connected(4));
}

// ---- The stand-in devices

constexpr uint32_t most_devices = 8;

static struct {
    uint32_t count;
    int32_t ids[most_devices];
    cog_android_input_device devices[most_devices];
    uint32_t lists, descriptions; // how often each was asked
} present;

static void plug(int32_t id, int32_t sources, const char *name, uint32_t vibrator_count) {
    present.ids[present.count] = id;
    present.devices[present.count] = (cog_android_input_device){.sources = sources, .vibrator_count = vibrator_count};
    snprintf(present.devices[present.count].name, sizeof present.devices[0].name, "%s", name);
    present.count++;
}

static void unplug(int32_t id) {
    for (uint32_t i = 0; i < present.count; i++)
        if (present.ids[i] == id) {
            present.count--;
            memmove(&present.ids[i], &present.ids[i + 1], (present.count - i) * sizeof present.ids[0]);
            memmove(&present.devices[i], &present.devices[i + 1], (present.count - i) * sizeof present.devices[0]);
            return;
        }
}

static uint32_t list_stand_ins(int32_t *ids, uint32_t capacity) {
    present.lists++;
    for (uint32_t i = 0; i < present.count && i < capacity; i++) ids[i] = present.ids[i];
    return present.count;
}

static bool describe_stand_in(int32_t id, cog_android_input_device *device) {
    present.descriptions++;
    for (uint32_t i = 0; i < present.count; i++)
        if (present.ids[i] == id) {
            *device = present.devices[i];
            return true;
        }
    return false;
}

constexpr int32_t pad_sources = AINPUT_SOURCE_GAMEPAD | AINPUT_SOURCE_DPAD | AINPUT_SOURCE_JOYSTICK |
                                AINPUT_SOURCE_KEYBOARD;

static void use_stand_ins(void) {
    cog_android_list_input_devices = list_stand_ins;
    cog_android_describe_input_device = describe_stand_in;
}

// The connections heard since the last call, as "connect <slot>; " or "disconnect <slot>; ".
static char heard[256];

static void hear_connection(void *, uint32_t slot, bool connected) {
    size_t length = strlen(heard);
    snprintf(heard + length, sizeof heard - length, "%s %u; ", connected ? "connect" : "disconnect", slot);
}

// Polls the stand-ins, then delivers what the next update would hear, into heard.
static const char *poll_and_hear(void) {
    heard[0] = 0;
    cog_android_poll_gamepads();
    cog_events_take();
    cog_events_deliver();
    cog_input_snapshot();
    return heard;
}

TEST_CHILD(android_gamepads_connect) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_stand_ins();
    platform_api->on_gamepad_connect(hear_connection, nullptr);
    plug(-1, AINPUT_SOURCE_KEYBOARD | AINPUT_SOURCE_DPAD, "Virtual", 0);
    plug(6, AINPUT_SOURCE_KEYBOARD | AINPUT_SOURCE_TOUCHSCREEN, "NVTCapacitiveTouchScreen", 0);
    plug(7, AINPUT_SOURCE_KEYBOARD, "gf-keys", 0);
    plug(10, pad_sources, "Xbox Wireless Controller", 2);

    // Before cog_run starts them, nothing is listed.
    CHECK_EQ_STR("", poll_and_hear());
    CHECK_EQ_UINT(0, present.lists);

    cog_android_gamepads_start();
    CHECK_EQ_STR("connect 0; ", poll_and_hear());
    CHECK_EQ_STR("Xbox Wireless Controller", platform_api->gamepad_get_name(0));
    CHECK(!platform_api->is_gamepad_connected(1));
    // A list as it was describes nothing again.
    uint32_t descriptions = present.descriptions;
    CHECK_EQ_STR("", poll_and_hear());
    CHECK_EQ_UINT(descriptions, present.descriptions);

    // A joystick alone is a pad too, and takes the next slot.
    plug(11, AINPUT_SOURCE_JOYSTICK, "Joystick", 0);
    present.devices[present.count - 1].vendor = 0x054c;
    CHECK_EQ_STR("connect 1; ", poll_and_hear());
    CHECK_EQ_STR("Joystick", platform_api->gamepad_get_name(1));
    // The first's family is told by its name, the second's by its vendor.
    CHECK_EQ_INT(COG_GAMEPAD_FAMILY_XBOX, platform_api->gamepad_get_family(0));
    CHECK_EQ_INT(COG_GAMEPAD_FAMILY_PLAYSTATION, platform_api->gamepad_get_family(1));

    // The first gone frees slot 0, which the next new pad takes.
    unplug(10);
    CHECK_EQ_STR("disconnect 0; ", poll_and_hear());
    CHECK_EQ_STR("", platform_api->gamepad_get_name(0));
    plug(12, pad_sources, "Pad C", 0);
    CHECK_EQ_STR("connect 0; ", poll_and_hear());
    CHECK_EQ_STR("Pad C", platform_api->gamepad_get_name(0));

    // A fifth pad is left out until a slot frees.
    plug(13, pad_sources, "Pad D", 0);
    plug(14, pad_sources, "Pad E", 0);
    plug(15, pad_sources, "Pad F", 0);
    CHECK_EQ_STR("connect 2; connect 3; ", poll_and_hear());
    unplug(11);
    CHECK_EQ_STR("disconnect 1; connect 1; ", poll_and_hear());
    CHECK_EQ_STR("Pad F", platform_api->gamepad_get_name(1));

    // Stopping disconnects every pad, and polling lists nothing more.
    cog_android_gamepads_stop();
    CHECK_EQ_STR("disconnect 0; disconnect 1; disconnect 2; disconnect 3; ", poll_and_hear());
    uint32_t lists = present.lists;
    CHECK_EQ_STR("", poll_and_hear());
    CHECK_EQ_UINT(lists, present.lists);
}

TEST(a_new_android_pad_takes_the_lowest_free_slot_and_one_gone_frees_it_while_keyboards_and_touchscreens_take_none) {
    struct test_child child;
    SPAWN(android_gamepads_connect, &child);
    check_child(&child);
}

// ---- Buttons and axes

static bool read_pad_key(int32_t device_id, int32_t action, int32_t key_code, int32_t repeat_count) {
    return cog_android_read_gamepad_key(&(cog_android_key_event){
        .action = action, .key_code = key_code, .repeat_count = repeat_count, .device_id = device_id});
}

// The flags of slot's button as the next update reads them, as words.
static const char *button_flags(uint32_t slot, cog_gamepad_button button) {
    static char flags[64];
    snprintf(flags, sizeof flags, "%s%s%s", platform_api->is_gamepad_button_down(slot, button) ? "down " : "",
             platform_api->is_gamepad_button_pressed(slot, button) ? "pressed " : "",
             platform_api->is_gamepad_button_released(slot, button) ? "released " : "");
    return flags;
}

TEST_CHILD(android_gamepad_keys) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_stand_ins();
    plug(10, pad_sources, "Pad A", 0);
    plug(11, pad_sources, "Pad B", 0);
    cog_android_gamepads_start();
    poll_and_hear();

    // A press and a hold on pad B, slot 1: its repeats are no presses.
    CHECK(read_pad_key(11, AKEY_EVENT_ACTION_DOWN, AKEYCODE_BUTTON_A, 0));
    CHECK(read_pad_key(11, AKEY_EVENT_ACTION_UP, AKEYCODE_BUTTON_A, 0));
    CHECK(read_pad_key(11, AKEY_EVENT_ACTION_DOWN, AKEYCODE_BUTTON_B, 0));
    cog_input_snapshot();
    CHECK_EQ_STR("pressed released ", button_flags(1, COG_GAMEPAD_SOUTH));
    CHECK_EQ_STR("down pressed ", button_flags(1, COG_GAMEPAD_EAST));
    CHECK_EQ_STR("", button_flags(0, COG_GAMEPAD_EAST));
    CHECK(read_pad_key(11, AKEY_EVENT_ACTION_DOWN, AKEYCODE_BUTTON_B, 1));
    cog_input_snapshot();
    CHECK_EQ_STR("down ", button_flags(1, COG_GAMEPAD_EAST));
    CHECK(read_pad_key(11, AKEY_EVENT_ACTION_UP, AKEYCODE_BUTTON_B, 0));
    // A pad's Back is its back button, handled, so the activity never sees it.
    CHECK(read_pad_key(10, AKEY_EVENT_ACTION_DOWN, AKEYCODE_BACK, 0));
    cog_input_snapshot();
    CHECK_EQ_STR("released ", button_flags(1, COG_GAMEPAD_EAST));
    CHECK_EQ_STR("down pressed ", button_flags(0, COG_GAMEPAD_BACK));
    CHECK(read_pad_key(10, AKEY_EVENT_ACTION_UP, AKEYCODE_BACK, 0));

    // A gamepad button of no standard one is handled and dropped; other keys are left to the keys.
    CHECK(read_pad_key(10, AKEY_EVENT_ACTION_DOWN, AKEYCODE_BUTTON_L2, 0));
    CHECK(read_pad_key(10, AKEY_EVENT_ACTION_DOWN, AKEYCODE_BUTTON_16, 0));
    CHECK(!read_pad_key(10, AKEY_EVENT_ACTION_DOWN, AKEYCODE_VOLUME_UP, 0));
    // A pad's button from a device in no slot, as adb's input gamepad keyevent sends, is handled and read nowhere.
    CHECK(read_pad_key(-1, AKEY_EVENT_ACTION_DOWN, AKEYCODE_BUTTON_X, 0));
    // A key event of several at once is not read.
    CHECK(!read_pad_key(10, AKEY_EVENT_ACTION_MULTIPLE, AKEYCODE_BUTTON_X, 0));
    cog_input_snapshot();
    for (uint32_t slot = 0; slot < 2; slot++)
        for (int button = 0; button < COG_GAMEPAD_BUTTON_COUNT; button++)
            CHECK_EQ_STR(slot == 0 && button == COG_GAMEPAD_BACK ? "released " : "",
                         button_flags(slot, (cog_gamepad_button)button));
}

TEST(an_android_pads_keys_go_down_and_up_on_its_slot_its_repeats_no_presses) {
    struct test_child child;
    SPAWN(android_gamepad_keys, &child);
    check_child(&child);
}

// Every axis of slot, as "lx ly rx ry lt rt".
static const char *axes(uint32_t slot) {
    static char text[128];
    text[0] = 0;
    for (int axis = 0; axis < COG_GAMEPAD_AXIS_COUNT; axis++)
        snprintf(text + strlen(text), sizeof text - strlen(text), "%s%g", axis ? " " : "",
                 (double)platform_api->gamepad_get_axis(slot, (cog_gamepad_axis)axis));
    return text;
}

// The d-pad of slot, as the buttons down and the presses and releases since the last snapshot.
static const char *dpad(uint32_t slot) {
    static char text[128];
    static const char *const names[] = {"up", "down", "left", "right"};
    text[0] = 0;
    for (int i = 0; i < 4; i++) {
        cog_gamepad_button button = (cog_gamepad_button)(COG_GAMEPAD_DPAD_UP + i);
        const char *flags = button_flags(slot, button);
        if (*flags) snprintf(text + strlen(text), sizeof text - strlen(text), "%s %s", names[i], flags);
    }
    return text;
}

TEST_CHILD(android_gamepad_motions) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_stand_ins();
    plug(10, pad_sources, "Pad", 0);
    cog_android_gamepads_start();
    poll_and_hear();

    // The sticks as Android gives them, +Y down; each trigger from either of its pair, the greater.
    cog_android_read_gamepad_motion(&(cog_android_gamepad_motion){
        .device_id = 10, .x = -1, .y = 0.5f, .z = 0.25f, .rz = -0.75f, .left_trigger = 0.5f, .gas = 1});
    cog_input_snapshot();
    CHECK_EQ_STR("-1 0.5 0.25 -0.75 0.5 1", axes(0));
    cog_android_read_gamepad_motion(
        &(cog_android_gamepad_motion){.device_id = 10, .left_trigger = 0.25f, .brake = 0.75f, .right_trigger = 0.5f});
    cog_input_snapshot();
    CHECK_EQ_STR("0 0 0 0 0.75 0.5", axes(0));

    // A hat drives the d-pad: up and left, then down alone, then centred.
    cog_android_read_gamepad_motion(&(cog_android_gamepad_motion){.device_id = 10, .hat_x = -1, .hat_y = -1});
    cog_input_snapshot();
    CHECK_EQ_STR("up down pressed left down pressed ", dpad(0));
    cog_android_read_gamepad_motion(&(cog_android_gamepad_motion){.device_id = 10, .hat_y = 1});
    cog_input_snapshot();
    CHECK_EQ_STR("up released down down pressed left released ", dpad(0));
    cog_android_read_gamepad_motion(&(cog_android_gamepad_motion){.device_id = 10, .hat_y = 1});
    cog_input_snapshot();
    CHECK_EQ_STR("down down ", dpad(0));
    cog_android_read_gamepad_motion(&(cog_android_gamepad_motion){.device_id = 10});
    cog_input_snapshot();
    CHECK_EQ_STR("down released ", dpad(0));

    // A motion of a device in no slot moves nothing.
    cog_android_read_gamepad_motion(&(cog_android_gamepad_motion){.device_id = 0, .x = 1, .hat_x = 1});
    cog_input_snapshot();
    CHECK_EQ_STR("0 0 0 0 0 0", axes(0));
    CHECK_EQ_STR("", dpad(0));
}

TEST(an_android_pads_motions_give_its_sticks_y_down_its_triggers_from_either_pair_and_its_hat_the_dpad) {
    struct test_child child;
    SPAWN(android_gamepad_motions, &child);
    check_child(&child);
}

// ---- Rumble

typedef struct vibration {
    int32_t id;
    uint32_t index;
    int64_t milliseconds;
    int32_t amplitude;
} vibration;

constexpr uint32_t most_vibrations = 16;
static vibration vibrations[most_vibrations];
static uint32_t vibration_count;

static void vibrate_stand_in(int32_t id, uint32_t index, int64_t milliseconds, int32_t amplitude) {
    if (vibration_count < most_vibrations) vibrations[vibration_count] = (vibration){id, index, milliseconds, amplitude};
    vibration_count++;
}

// The vibrations played since the last call, as "<id>.<index> <milliseconds>ms <amplitude>; ", a cancel's
// "<id>.<index> stop; ".
static const char *played(void) {
    static char text[512];
    text[0] = 0;
    for (uint32_t i = 0; i < vibration_count && i < most_vibrations; i++) {
        const vibration *v = &vibrations[i];
        size_t length = strlen(text);
        if (v->milliseconds)
            snprintf(text + length, sizeof text - length, "%d.%u %lldms %d; ", v->id, v->index,
                     (long long)v->milliseconds, v->amplitude);
        else
            snprintf(text + length, sizeof text - length, "%d.%u stop; ", v->id, v->index);
    }
    vibration_count = 0;
    return text;
}

// A fake surface, so these tests make no GPU device.
static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

// What the steps' rumbles played, one line each.
static char rumbled[3][256];

static int body_rumbling(void *) {
    use_stand_ins();
    cog_android_vibrate_input_device = vibrate_stand_in;
    plug(10, pad_sources, "Two motors", 2);
    plug(11, pad_sources, "One vibrator", 1);
    plug(12, pad_sources, "No vibrator", 0);
    cog_android_gamepads_start();
    cog_android_poll_gamepads();

    // Both motors from API 31, low on the first and high on the second, for the duration.
    platform_api->gamepad_rumble(0, 1, 0.5f, 0.25f);
    // The stronger on a single vibrator, as before API 31; nothing without one.
    platform_api->gamepad_rumble(1, 0.25f, 0.5f, 2);
    platform_api->gamepad_rumble(2, 1, 1, 1);
    platform_api->test_step();
    snprintf(rumbled[0], sizeof rumbled[0], "%s", played());

    // A motor at 0 stops; so does a rumble of no duration.
    platform_api->gamepad_rumble(0, 0, 1, 1);
    platform_api->gamepad_rumble(1, 1, 1, 0);
    platform_api->test_step();
    snprintf(rumbled[1], sizeof rumbled[1], "%s", played());

    // A strength too weak for an amplitude of 1 stops too.
    platform_api->gamepad_rumble(1, 0.001f, 0, 1);
    platform_api->test_step();
    snprintf(rumbled[2], sizeof rumbled[2], "%s", played());
    cog_android_gamepads_stop();
    return 0;
}

TEST_CHILD(android_gamepad_rumbles) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_rumbling, nullptr));
    CHECK_EQ_STR("10.0 250ms 255; 10.1 250ms 128; 11.0 2000ms 128; ", rumbled[0]);
    CHECK_EQ_STR("10.0 stop; 10.1 1000ms 255; 11.0 stop; ", rumbled[1]);
    CHECK_EQ_STR("11.0 stop; ", rumbled[2]);
}

TEST(an_android_pad_rumbles_both_motors_from_api_31_the_stronger_on_one_vibrator_before_and_nothing_without_one) {
    struct test_child child;
    SPAWN(android_gamepad_rumbles, &child);
    check_child(&child);
}

#endif
