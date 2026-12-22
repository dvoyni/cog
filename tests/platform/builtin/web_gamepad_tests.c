// Gamepads on the web through the Gamepad API: fake pads put in place of navigator.getGamepads(), whose connection
// events the body's scripts dispatch, since browsers cannot be sent gamepad input, read in offscreen runs on a fake
// surface (api.md, Input; architecture.md, Input and Testing). Each test runs its body in a child, since the input
// state and cog_test_run are the page's.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#if defined(__wasm__)

// The fake pads: navigator.getGamepads() gives cogPads, four places; cogDispatch(type, pad) dispatches a gamepad event
// of pad; cogPlug(index, id, mapping, canRumble) puts a pad with 17 buttons and 4 axes at index, with a
// vibrationActuator recording its effects in cogRumbles where it can rumble, and dispatches its gamepadconnected;
// cogUnplug(index) takes it away and dispatches its gamepaddisconnected; and cogPress(index, button, pressed) presses
// or releases one of its buttons. The gamepad events the browser sends for a real pad attached to the machine stop
// before cog hears them, so a test reads no real pad.
static const char fake_pads_script[] =
    "window.cogPads = [null, null, null, null];"
    "window.cogRumbles = [];"
    "Object.defineProperty(navigator, 'getGamepads', {value: () => cogPads.slice(), configurable: true});"
    "const fakeEvents = new WeakSet();"
    "for (const type of ['gamepadconnected', 'gamepaddisconnected'])"
    "  addEventListener(type, (event) => fakeEvents.has(event) || event.stopImmediatePropagation(), true);"
    "window.cogDispatch = (type, gamepad) => {"
    "  const event = Object.assign(new Event(type), {gamepad});"
    "  fakeEvents.add(event);"
    "  dispatchEvent(event);"
    "};"
    "window.cogPlug = (index, id, mapping, canRumble) => {"
    "  const pad = {index, id, mapping, connected: true, timestamp: 0, axes: [0, 0, 0, 0],"
    "    buttons: Array.from({length: 17}, () => ({pressed: false, touched: false, value: 0})),"
    "    vibrationActuator: canRumble ? {playEffect: (type, params) => {"
    "      cogRumbles.push({index, type, ...params});"
    "      return Promise.resolve('complete');"
    "    }} : null};"
    "  cogPads[index] = pad;"
    "  cogDispatch('gamepadconnected', pad);"
    "};"
    "window.cogUnplug = (index) => {"
    "  const pad = cogPads[index];"
    "  cogPads[index] = null;"
    "  pad.connected = false;"
    "  cogDispatch('gamepaddisconnected', pad);"
    "};"
    "window.cogPress = (index, button, pressed) => {"
    "  Object.assign(cogPads[index].buttons[button], {pressed, touched: pressed, value: pressed ? 1 : 0});"
    "};";

// Runs the script formatted, giving what it returns.
static int run_script_formatted(const char *format, ...) __attribute__((format(printf, 1, 2)));

static int run_script_formatted(const char *format, ...) {
    static char text[1024];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(text, sizeof text, format, arguments);
    va_end(arguments);
    return test_web_run_script(text);
}

static void plug(int index, const char *id, const char *mapping, bool can_rumble) {
    run_script_formatted("cogPlug(%d, '%s', '%s', %s);", index, id, mapping, can_rumble ? "true" : "false");
}

static void unplug(int index) {
    run_script_formatted("cogUnplug(%d);", index);
}

static void press(int index, int button, bool pressed) {
    run_script_formatted("cogPress(%d, %d, %s);", index, button, pressed ? "true" : "false");
}

// The connections heard, in order, each as "connect <slot>; " or "disconnect <slot>; ", and the updates run.
static char heard[256];
static uint32_t update_count;

static void hear_connection(void *, uint32_t slot, bool connected) {
    size_t length = strlen(heard);
    snprintf(heard + length, sizeof heard - length, "%s %u; ", connected ? "connect" : "disconnect", slot);
}

static void count_update(void *) {
    update_count++;
}

static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

// Runs body offscreen on the fake surface at frame_time seconds a step, 0 for the default, the fake pads in place
// and the gamepads started before it, checking it returned 0.
static void run_offscreen(int (*body)(void *), float frame_time) {
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    platform_api->on_update(count_update, nullptr);
    platform_api->on_gamepad_connect(hear_connection, nullptr);
    test_web_run_script(fake_pads_script);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .frame_time = frame_time}, body, nullptr));
}

static const char standard_mapping[] = "standard";

// A standard pad connected: it takes slot 0, named by its id, and its connection is heard once.

static bool connected_read[2];
static char name_read[128];
static cog_gamepad_family family_read;

static int body_connecting(void *) {
    cog_web_gamepads_start();
    plug(0, "Pad A (STANDARD GAMEPAD Vendor: 054c Product: 0ce6)", standard_mapping, true);
    platform_api->test_step();
    connected_read[0] = platform_api->is_gamepad_connected(0);
    connected_read[1] = platform_api->is_gamepad_connected(1);
    snprintf(name_read, sizeof name_read, "%s", platform_api->gamepad_get_name(0));
    family_read = platform_api->gamepad_get_family(0);
    platform_api->test_step();
    return 0;
}

TEST_CHILD(web_gamepad_connects) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_connecting, 0);
    CHECK(connected_read[0]);
    CHECK(!connected_read[1]);
    CHECK_EQ_STR("Pad A (STANDARD GAMEPAD Vendor: 054c Product: 0ce6)", name_read);
    CHECK_EQ_INT(COG_GAMEPAD_FAMILY_PLAYSTATION, family_read);
    CHECK_EQ_STR("connect 0; ", heard);
}

TEST(on_the_web_a_standard_pad_connected_takes_slot_0_named_and_its_family_told_by_its_id_and_is_heard_once) {
    struct test_child child;
    SPAWN(web_gamepad_connects, &child);
    check_child(&child);
}

// A pad the page shows already as the gamepads start: connected at the first step, its connected event coming later
// changing nothing.

static int body_finding_a_shown_pad(void *) {
    plug(2, "Pad B", standard_mapping, false);
    cog_web_gamepads_start();
    platform_api->test_step();
    connected_read[0] = platform_api->is_gamepad_connected(0);
    test_web_run_script("cogDispatch('gamepadconnected', cogPads[2]);");
    platform_api->test_step();
    return 0;
}

TEST_CHILD(web_gamepad_finds_a_shown_pad) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_finding_a_shown_pad, 0);
    CHECK(connected_read[0]);
    CHECK_EQ_STR("connect 0; ", heard);
}

TEST(on_the_web_a_pad_the_page_shows_as_the_gamepads_start_connects_once) {
    struct test_child child;
    SPAWN(web_gamepad_finds_a_shown_pad, &child);
    check_child(&child);
}

// The standard mapping's buttons, each pressed then released alone, and the cog_gamepad_button each reads as, down
// then released: 6 and 7 are the triggers, axes.

static const struct {
    int standard_button;
    cog_gamepad_button button;
} standard_buttons[] = {
    {0, COG_GAMEPAD_SOUTH},          {1, COG_GAMEPAD_EAST},           {2, COG_GAMEPAD_WEST},
    {3, COG_GAMEPAD_NORTH},          {4, COG_GAMEPAD_LEFT_SHOULDER},  {5, COG_GAMEPAD_RIGHT_SHOULDER},
    {8, COG_GAMEPAD_BACK},           {9, COG_GAMEPAD_START},          {10, COG_GAMEPAD_LEFT_STICK},
    {11, COG_GAMEPAD_RIGHT_STICK},   {12, COG_GAMEPAD_DPAD_UP},       {13, COG_GAMEPAD_DPAD_DOWN},
    {14, COG_GAMEPAD_DPAD_LEFT},     {15, COG_GAMEPAD_DPAD_RIGHT},    {16, COG_GAMEPAD_GUIDE},
};
constexpr uint32_t standard_button_count = sizeof standard_buttons / sizeof standard_buttons[0];

// The one button of slot 0's that test finds, -1 for none or several.
static int find_one_button(bool (*test)(uint32_t slot, cog_gamepad_button button)) {
    int found = -1;
    for (int button = 0; button < COG_GAMEPAD_BUTTON_COUNT; button++) {
        if (!test(0, (cog_gamepad_button)button)) continue;
        if (found >= 0) return -1;
        found = button;
    }
    return found;
}

static int buttons_down[standard_button_count], buttons_released[standard_button_count];

static int body_pressing(void *) {
    cog_web_gamepads_start();
    plug(1, "Pad", standard_mapping, false);
    platform_api->test_step();
    for (uint32_t i = 0; i < standard_button_count; i++) {
        press(1, standard_buttons[i].standard_button, true);
        platform_api->test_step();
        buttons_down[i] = find_one_button(platform_api->is_gamepad_button_down);
        press(1, standard_buttons[i].standard_button, false);
        platform_api->test_step();
        buttons_released[i] = find_one_button(platform_api->is_gamepad_button_released);
    }
    return 0;
}

TEST_CHILD(web_gamepad_maps_the_standard_buttons) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_pressing, 0);
    static_assert(COG_GAMEPAD_BUTTON_COUNT == standard_button_count, "every cog_gamepad_button is pressed once");
    for (uint32_t i = 0; i < standard_button_count; i++) {
        CHECK_EQ_INT((int)standard_buttons[i].button, buttons_down[i]);
        CHECK_EQ_INT((int)standard_buttons[i].button, buttons_released[i]);
    }
}

TEST(on_the_web_each_standard_button_presses_its_cog_gamepad_button) {
    struct test_child child;
    SPAWN(web_gamepad_maps_the_standard_buttons, &child);
    check_child(&child);
}

// A press between two updates, two steps an update: down at one step and up at the next, then read pressed and
// released but not down.

static bool update_ran_between;
static char south_flags_read[8];

static int body_pressing_between_updates(void *) {
    cog_web_gamepads_start();
    plug(0, "Pad", standard_mapping, false);
    uint32_t before;
    do {
        before = update_count;
        platform_api->test_step();
    } while (update_count == before);
    press(0, 0, true);
    platform_api->test_step();
    update_ran_between = update_count != before + 1;
    press(0, 0, false);
    platform_api->test_step();
    snprintf(south_flags_read, sizeof south_flags_read, "%s%s%s",
             platform_api->is_gamepad_button_pressed(0, COG_GAMEPAD_SOUTH) ? "p" : "",
             platform_api->is_gamepad_button_down(0, COG_GAMEPAD_SOUTH) ? "d" : "",
             platform_api->is_gamepad_button_released(0, COG_GAMEPAD_SOUTH) ? "r" : "");
    return 0;
}

TEST_CHILD(web_gamepad_keeps_a_press_between_updates) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_pressing_between_updates, 1.0f / 120);
    CHECK(!update_ran_between);
    CHECK_EQ_STR("pr", south_flags_read);
}

TEST(on_the_web_a_press_between_two_updates_reads_pressed_and_released) {
    struct test_child child;
    SPAWN(web_gamepad_keeps_a_press_between_updates, &child);
    check_child(&child);
}

// The sticks and the triggers, buttons 6 and 7's values, raw: no dead zone.

static float axes_read[2][COG_GAMEPAD_AXIS_COUNT];

static void read_axes(float read[COG_GAMEPAD_AXIS_COUNT]) {
    for (int axis = 0; axis < COG_GAMEPAD_AXIS_COUNT; axis++)
        read[axis] = platform_api->gamepad_get_axis(0, (cog_gamepad_axis)axis);
}

static int body_reading_axes(void *) {
    cog_web_gamepads_start();
    plug(0, "Pad", standard_mapping, false);
    run_script_formatted("const pad = cogPads[0];"
           "pad.axes = [0.001, -0.5, 1, -1];"
           "pad.buttons[6].value = 0.01;"
           "Object.assign(pad.buttons[7], {pressed: true, value: 0.75});");
    platform_api->test_step();
    read_axes(axes_read[0]);
    run_script_formatted("const pad = cogPads[0];"
           "pad.axes = [0, 0, 0, 0];"
           "pad.buttons[6].value = 0;"
           "Object.assign(pad.buttons[7], {pressed: false, value: 0});");
    platform_api->test_step();
    read_axes(axes_read[1]);
    return 0;
}

TEST_CHILD(web_gamepad_reads_the_axes_raw) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_reading_axes, 0);
    const float expected[2][COG_GAMEPAD_AXIS_COUNT] = {{0.001f, -0.5f, 1, -1, 0.01f, 0.75f}, {0, 0, 0, 0, 0, 0}};
    for (int at = 0; at < 2; at++)
        for (int axis = 0; axis < COG_GAMEPAD_AXIS_COUNT; axis++)
            CHECK_EQ_FLOAT(expected[at][axis], axes_read[at][axis], 0);
}

TEST(on_the_web_sticks_and_triggers_reach_the_axes_raw) {
    struct test_child child;
    SPAWN(web_gamepad_reads_the_axes_raw, &child);
    check_child(&child);
}

// A pad the browser does not map, read in its raw order: its button i as cog_gamepad_button i, its axis i as
// cog_gamepad_axis i.

static int raw_buttons_down[COG_GAMEPAD_BUTTON_COUNT];

static int body_reading_raw(void *) {
    cog_web_gamepads_start();
    plug(0, "Unmapped", "", false);
    run_script_formatted("cogPads[0].axes = [0.125, 0.25, 0.375, 0.5, 0.625, 0.75];");
    for (int button = 0; button < COG_GAMEPAD_BUTTON_COUNT; button++) {
        press(0, button, true);
        platform_api->test_step();
        raw_buttons_down[button] = find_one_button(platform_api->is_gamepad_button_down);
        press(0, button, false);
    }
    read_axes(axes_read[0]);
    return 0;
}

TEST_CHILD(web_gamepad_reads_an_unmapped_pad_raw) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_reading_raw, 0);
    for (int button = 0; button < COG_GAMEPAD_BUTTON_COUNT; button++) CHECK_EQ_INT(button, raw_buttons_down[button]);
    for (int axis = 0; axis < COG_GAMEPAD_AXIS_COUNT; axis++)
        CHECK_EQ_FLOAT(0.125f * (float)(axis + 1), axes_read[0][axis], 0);
}

TEST(on_the_web_a_pad_the_browser_does_not_map_is_read_in_its_raw_order) {
    struct test_child child;
    SPAWN(web_gamepad_reads_an_unmapped_pad_raw, &child);
    check_child(&child);
}

// Slots: a second pad takes slot 1; after the first disconnects, a third takes slot 0.

static int body_taking_slots(void *) {
    cog_web_gamepads_start();
    plug(0, "Pad A", standard_mapping, false);
    platform_api->test_step();
    plug(1, "Pad B", standard_mapping, false);
    platform_api->test_step();
    unplug(0);
    platform_api->test_step();
    connected_read[0] = platform_api->is_gamepad_connected(0);
    plug(2, "Pad C", standard_mapping, false);
    platform_api->test_step();
    snprintf(name_read, sizeof name_read, "%s", platform_api->gamepad_get_name(0));
    return 0;
}

TEST_CHILD(web_gamepad_takes_the_lowest_free_slot) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_taking_slots, 0);
    CHECK(!connected_read[0]);
    CHECK_EQ_STR("Pad C", name_read);
    CHECK_EQ_STR("connect 0; connect 1; disconnect 0; connect 0; ", heard);
}

TEST(on_the_web_a_second_pad_takes_slot_1_and_after_the_first_goes_a_third_takes_slot_0) {
    struct test_child child;
    SPAWN(web_gamepad_takes_the_lowest_free_slot, &child);
    check_child(&child);
}

// Rumble: dual-rumble on the pad's actuator, the low strength as its strong magnitude and the high as its weak, for
// the duration in milliseconds; nothing on a pad without an actuator.

static int rumble_reads[6];

static int body_rumbling(void *) {
    cog_web_gamepads_start();
    plug(0, "Pad A", standard_mapping, true);
    plug(1, "Pad B", standard_mapping, false);
    platform_api->test_step();
    platform_api->gamepad_rumble(0, 1, 0.5f, 0.2f);
    platform_api->gamepad_rumble(1, 1, 1, 1);
    platform_api->test_step();
    rumble_reads[0] = run_script_formatted("return cogRumbles.length;");
    rumble_reads[1] = run_script_formatted("return cogRumbles[0]?.index;");
    rumble_reads[2] = run_script_formatted("return cogRumbles[0]?.type === 'dual-rumble';");
    rumble_reads[3] = run_script_formatted("return cogRumbles[0]?.strongMagnitude * 1000;");
    rumble_reads[4] = run_script_formatted("return cogRumbles[0]?.weakMagnitude * 1000;");
    rumble_reads[5] = run_script_formatted("return cogRumbles[0]?.duration;");
    return 0;
}

TEST_CHILD(web_gamepad_rumbles) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_rumbling, 0);
    CHECK_EQ_INT(1, rumble_reads[0]);
    CHECK_EQ_INT(0, rumble_reads[1]);
    CHECK(rumble_reads[2]);
    CHECK_EQ_INT(1000, rumble_reads[3]);
    CHECK_EQ_INT(500, rumble_reads[4]);
    CHECK_EQ_INT(200, rumble_reads[5]);
}

TEST(on_the_web_a_rumble_plays_dual_rumble_on_the_pads_actuator_and_nothing_without_one) {
    struct test_child child;
    SPAWN(web_gamepad_rumbles, &child);
    check_child(&child);
}

// A slot of 4: disconnected, and rumbling it plays nothing and sets the last error.

static int body_reading_slot_4(void *) {
    cog_web_gamepads_start();
    plug(0, "Pad", standard_mapping, true);
    platform_api->test_step();
    connected_read[0] = platform_api->is_gamepad_connected(4);
    platform_api->gamepad_rumble(4, 1, 1, 1);
    snprintf(name_read, sizeof name_read, "%s", core_api->get_last_error());
    platform_api->test_step();
    rumble_reads[0] = run_script_formatted("return cogRumbles.length;");
    return 0;
}

TEST_CHILD(web_gamepad_reads_slot_4) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_reading_slot_4, 0);
    CHECK(!connected_read[0]);
    CHECK_EQ_STR("platform_api->gamepad_rumble: slot 4 is not a gamepad slot, 0 to 3", name_read);
    CHECK_EQ_INT(0, rumble_reads[0]);
}

TEST(on_the_web_a_slot_of_4_reads_disconnected_and_rumbling_it_does_nothing_and_sets_the_last_error) {
    struct test_child child;
    SPAWN(web_gamepad_reads_slot_4, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: platform_api->is_gamepad_connected: slot 4 is not a gamepad slot, 0 to 3\n"
                 "ERROR: platform_api->gamepad_rumble: slot 4 is not a gamepad slot, 0 to 3\n",
                 after_version(&child));
}

#endif
