// Gamepads: four slots, connect events, the standard layout's buttons and axes in the snapshot, names and rumble, fed
// by platform.h's backend interface as each system's backend feeds it, and by cog/test.h's injections (api.md, Input,
// Tests; architecture.md, Input). No pad is connected to the machines the tests run on: a fake backend stands in.
// Each test runs in a child, since the input state and cog_test_run are the process's.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

// Slots, through the backend interface, read from a snapshot taken by hand.

TEST_CHILD(connects_through_the_backend) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_UINT(0, cog_input_gamepad_connect("Pad A", COG_GAMEPAD_FAMILY_UNKNOWN, nullptr, nullptr));
    CHECK_EQ_UINT(1, cog_input_gamepad_connect("Pad B", COG_GAMEPAD_FAMILY_SWITCH, nullptr, nullptr));
    CHECK_EQ_UINT(2, cog_input_gamepad_connect("Pad C", COG_GAMEPAD_FAMILY_UNKNOWN, nullptr, nullptr));
    cog_input_snapshot();
    CHECK(platform_api->is_gamepad_connected(1));
    CHECK(!platform_api->is_gamepad_connected(3));
    CHECK_EQ_STR("Pad B", platform_api->gamepad_get_name(1));
    CHECK_EQ_INT(COG_GAMEPAD_FAMILY_SWITCH, platform_api->gamepad_get_family(1));
    CHECK_EQ_INT(COG_GAMEPAD_FAMILY_UNKNOWN, platform_api->gamepad_get_family(3));

    // A family that changes while the pad stays connected is read from the next snapshot.
    CHECK(cog_input_gamepad_set_family(1, COG_GAMEPAD_FAMILY_STEAM));
    CHECK_EQ_INT(COG_GAMEPAD_FAMILY_SWITCH, platform_api->gamepad_get_family(1));
    cog_input_snapshot();
    CHECK_EQ_INT(COG_GAMEPAD_FAMILY_STEAM, platform_api->gamepad_get_family(1));

    cog_input_gamepad_disconnect(1);
    cog_input_snapshot();
    CHECK(!platform_api->is_gamepad_connected(1));
    CHECK_EQ_STR("", platform_api->gamepad_get_name(1));
    CHECK_EQ_INT(COG_GAMEPAD_FAMILY_UNKNOWN, platform_api->gamepad_get_family(1));
    CHECK(!cog_input_gamepad_set_family(1, COG_GAMEPAD_FAMILY_STEAM));

    CHECK_EQ_UINT(1, cog_input_gamepad_connect("Pad D", COG_GAMEPAD_FAMILY_UNKNOWN, nullptr, nullptr));
    CHECK_EQ_UINT(3, cog_input_gamepad_connect(nullptr, COG_GAMEPAD_FAMILY_UNKNOWN, nullptr, nullptr));
    CHECK_EQ_UINT(COG_GAMEPAD_COUNT, cog_input_gamepad_connect("Pad F", COG_GAMEPAD_FAMILY_UNKNOWN, nullptr, nullptr));
    cog_input_snapshot();
    CHECK_EQ_STR("Pad A", platform_api->gamepad_get_name(0));
    CHECK_EQ_STR("Pad D", platform_api->gamepad_get_name(1));
    CHECK_EQ_STR("Pad C", platform_api->gamepad_get_name(2));
    CHECK_EQ_STR("", platform_api->gamepad_get_name(3));
    CHECK(platform_api->is_gamepad_connected(3));
}

TEST(pads_connected_take_slots_0_1_and_2_and_after_slot_1s_disconnects_the_next_takes_slot_1) {
    struct test_child child;
    SPAWN(connects_through_the_backend, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

// A name longer than a slot holds is cut to 127 bytes, before a character it would split.

TEST_CHILD(cuts_a_long_name) {
    cog_plugin_register_builtins();
    test_get_apis();
    char name[200];
    memset(name, 'a', 126);
    strcpy(name + 126, "é and more"); // é is 2 bytes, at 126 and 127: the 128th byte would split it
    cog_input_gamepad_connect(name, COG_GAMEPAD_FAMILY_UNKNOWN, nullptr, nullptr);
    memset(name, 'b', 127);
    strcpy(name + 127, "é");
    cog_input_gamepad_connect(name, COG_GAMEPAD_FAMILY_UNKNOWN, nullptr, nullptr);
    cog_input_snapshot();
    CHECK_EQ_UINT(126, strlen(platform_api->gamepad_get_name(0)));
    CHECK_EQ_UINT(127, strlen(platform_api->gamepad_get_name(1)));
}

TEST(a_name_longer_than_127_bytes_is_cut_at_a_characters_boundary) {
    struct test_child child;
    SPAWN(cuts_a_long_name, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

// Slots, buttons and axes out of their range, in a child, whose main thread starts with no last error.

TEST_CHILD(reads_out_of_range) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK(!platform_api->is_gamepad_connected(COG_GAMEPAD_COUNT));
    CHECK_EQ_STR("platform_api->is_gamepad_connected: slot 4 is not a gamepad slot, 0 to 3", core_api->get_last_error());
    CHECK_EQ_STR("", platform_api->gamepad_get_name(UINT32_MAX));
    CHECK_EQ_INT(COG_GAMEPAD_FAMILY_UNKNOWN, platform_api->gamepad_get_family(4));
    CHECK(!platform_api->is_gamepad_button_down(4, COG_GAMEPAD_SOUTH));
    CHECK(!platform_api->is_gamepad_button_pressed(0, COG_GAMEPAD_BUTTON_COUNT));
    CHECK(!platform_api->is_gamepad_button_released(5, COG_GAMEPAD_SOUTH));
    CHECK_EQ_FLOAT(0, platform_api->gamepad_get_axis(4, COG_GAMEPAD_LEFT_X), 0);
    CHECK_EQ_FLOAT(0, platform_api->gamepad_get_axis(0, (cog_gamepad_axis)-1), 0);
    platform_api->gamepad_rumble(4, 1, 1, 1);
    CHECK_EQ_STR("platform_api->gamepad_rumble: slot 4 is not a gamepad slot, 0 to 3", core_api->get_last_error());
}

TEST(a_slot_of_4_or_more_and_a_button_or_axis_out_of_range_read_false_or_0_and_set_the_last_error) {
    static_assert(COG_GAMEPAD_COUNT == 4 && COG_GAMEPAD_BUTTON_COUNT == 15, "the messages below name the counts");
    struct test_child child;
    SPAWN(reads_out_of_range, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: platform_api->is_gamepad_connected: slot 4 is not a gamepad slot, 0 to 3\n"
                 "ERROR: platform_api->gamepad_get_name: slot 4294967295 is not a gamepad slot, 0 to 3\n"
                 "ERROR: platform_api->gamepad_get_family: slot 4 is not a gamepad slot, 0 to 3\n"
                 "ERROR: platform_api->is_gamepad_button_down: slot 4 is not a gamepad slot, 0 to 3\n"
                 "ERROR: platform_api->is_gamepad_button_pressed: button 15 is not a cog_gamepad_button\n"
                 "ERROR: platform_api->is_gamepad_button_released: slot 5 is not a gamepad slot, 0 to 3\n"
                 "ERROR: platform_api->gamepad_get_axis: slot 4 is not a gamepad slot, 0 to 3\n"
                 "ERROR: platform_api->gamepad_get_axis: axis -1 is not a cog_gamepad_axis\n"
                 "ERROR: platform_api->gamepad_rumble: slot 4 is not a gamepad slot, 0 to 3\n",
                 child.output);
}

TEST(a_gamepad_injection_with_no_loop_running_fails) {
    EXPECT_ERROR("platform_api->test_gamepad_connect: valid only on the main thread while the loop runs");
    platform_api->test_gamepad_connect(0, COG_GAMEPAD_FAMILY_UNKNOWN);
}

// A fake surface, so these tests make no GPU device.
static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

// Runs body offscreen on the fake surface, each update calling update, checking body returned 0.
#define RUN_OFFSCREEN(update, body)                                                                                    \
    do {                                                                                                               \
        cog_hooks.acquire = acquire_fake;                                                                              \
        cog_hooks.present = present_nothing;                                                                           \
        platform_api->on_update((update), nullptr);                                                                    \
        CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, (body), nullptr));                         \
    } while (0)

// What the updates saw, as one line each: the events delivered, then slot 0's and 1's state.
constexpr uint32_t most_updates = 8;
static char seen[most_updates][160];
static uint32_t updates_seen;

static void append(const char *text) {
    if (updates_seen >= most_updates) return;
    char *line = seen[updates_seen];
    size_t length = strlen(line);
    snprintf(line + length, sizeof seen[0] - length, "%s%s", length ? " " : "", text);
}

static void hear_connection(void *, uint32_t slot, bool connected) {
    char text[32];
    snprintf(text, sizeof text, "%s %u;", connected ? "connect" : "disconnect", slot);
    append(text);
}

// Slot's state: "-" without a pad, else its south button's flags and its left stick's X.
static void read_slot(uint32_t slot) {
    char text[64] = "-";
    if (platform_api->is_gamepad_connected(slot))
        snprintf(text, sizeof text, "[%s%s%s %g]", platform_api->is_gamepad_button_down(slot, COG_GAMEPAD_SOUTH) ? "d" : "",
                 platform_api->is_gamepad_button_pressed(slot, COG_GAMEPAD_SOUTH) ? "p" : "",
                 platform_api->is_gamepad_button_released(slot, COG_GAMEPAD_SOUTH) ? "r" : "",
                 (double)platform_api->gamepad_get_axis(slot, COG_GAMEPAD_LEFT_X));
    append(text);
}

static void read_in_update(void *) {
    read_slot(0);
    read_slot(1);
    updates_seen++;
}

// Connections and disconnections, from the backend and injected, delivered at the next update, in order.

static int body_connecting(void *) {
    platform_api->on_gamepad_connect(hear_connection, nullptr);
    platform_api->test_step();
    cog_input_gamepad_connect("Pad", COG_GAMEPAD_FAMILY_UNKNOWN, nullptr, nullptr);
    platform_api->test_gamepad_connect(1, COG_GAMEPAD_FAMILY_UNKNOWN);
    platform_api->test_step();
    platform_api->test_gamepad_disconnect(1);
    cog_input_gamepad_disconnect(0);
    platform_api->test_gamepad_connect(0, COG_GAMEPAD_FAMILY_UNKNOWN);
    platform_api->test_step();
    platform_api->test_step();
    return 0;
}

TEST_CHILD(connects_and_disconnects) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_in_update, body_connecting);
    CHECK_EQ_UINT(4, updates_seen);
    CHECK_EQ_STR("- -", seen[0]);
    CHECK_EQ_STR("connect 0; connect 1; [ 0] [ 0]", seen[1]);
    CHECK_EQ_STR("disconnect 1; disconnect 0; connect 0; [ 0] -", seen[2]);
    CHECK_EQ_STR("[ 0] -", seen[3]);
}

TEST(each_connection_and_disconnection_is_delivered_at_the_next_update_in_order_with_the_slot_and_the_flag) {
    struct test_child child;
    SPAWN(connects_and_disconnects, &child);
    check_child(&child);
}

// A tap within one step, a held button and an axis, on an injected pad named "".

static int body_tapping(void *) {
    platform_api->test_gamepad_connect(0, COG_GAMEPAD_FAMILY_UNKNOWN);
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_SOUTH);
    platform_api->test_gamepad_button_up(0, COG_GAMEPAD_SOUTH);
    platform_api->test_gamepad_axis(0, COG_GAMEPAD_LEFT_X, 0.015625f);
    platform_api->test_step();
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_SOUTH);
    platform_api->test_gamepad_axis(0, COG_GAMEPAD_LEFT_X, -1);
    platform_api->test_step();
    platform_api->test_step();
    snprintf(seen[updates_seen], sizeof seen[0], "\"%s\"", platform_api->gamepad_get_name(0));
    return 0;
}

TEST_CHILD(taps_and_holds) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_in_update, body_tapping);
    CHECK_EQ_UINT(3, updates_seen);
    CHECK_EQ_STR("[pr 0.015625] -", seen[0]);
    CHECK_EQ_STR("[dp -1] -", seen[1]);
    CHECK_EQ_STR("[d -1] -", seen[2]);
    CHECK_EQ_STR("\"\"", seen[3]);
}

TEST(an_injected_button_down_and_up_within_one_step_reads_pressed_and_released_but_not_down_and_an_axis_reads_its_value) {
    struct test_child child;
    SPAWN(taps_and_holds, &child);
    check_child(&child);
}

// A focus loss while a pad's south button is held releases it.

static int body_losing_focus(void *) {
    platform_api->test_gamepad_connect(0, COG_GAMEPAD_FAMILY_UNKNOWN);
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_SOUTH);
    platform_api->test_step();
    platform_api->test_window_focus(false);
    platform_api->test_step();
    platform_api->test_step();
    return 0;
}

TEST_CHILD(gamepad_loses_focus_while_holding) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_in_update, body_losing_focus);
    CHECK_EQ_UINT(3, updates_seen);
    CHECK_EQ_STR("[dp 0] -", seen[0]);
    CHECK_EQ_STR("[r 0] -", seen[1]);
    CHECK_EQ_STR("[ 0] -", seen[2]);
}

TEST(a_focus_loss_reads_every_held_gamepad_button_released) {
    struct test_child child;
    SPAWN(gamepad_loses_focus_while_holding, &child);
    check_child(&child);
}

// A disconnection while a button is held reads it released, then the slot empty.

static int body_unplugging(void *) {
    platform_api->test_gamepad_connect(1, COG_GAMEPAD_FAMILY_UNKNOWN);
    platform_api->test_gamepad_button_down(1, COG_GAMEPAD_SOUTH);
    platform_api->test_gamepad_axis(1, COG_GAMEPAD_LEFT_X, 0.5f);
    platform_api->test_step();
    platform_api->test_gamepad_disconnect(1);
    platform_api->test_step();
    return 0;
}

static void read_released_in_update(void *) {
    if (updates_seen < most_updates)
        snprintf(seen[updates_seen], sizeof seen[0], "%d %d %g", platform_api->is_gamepad_connected(1),
                 platform_api->is_gamepad_button_released(1, COG_GAMEPAD_SOUTH),
                 (double)platform_api->gamepad_get_axis(1, COG_GAMEPAD_LEFT_X));
    updates_seen++;
}

TEST_CHILD(unplugs_while_holding) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_released_in_update, body_unplugging);
    CHECK_EQ_UINT(2, updates_seen);
    CHECK_EQ_STR("1 0 0.5", seen[0]);
    CHECK_EQ_STR("0 1 0", seen[1]);
}

TEST(a_pad_disconnected_while_a_button_is_held_reads_it_released_and_its_axes_0) {
    struct test_child child;
    SPAWN(unplugs_while_holding, &child);
    check_child(&child);
}

// Injections the slot's state refuses.

// The last error after each injection.
static void note_last_error(void) {
    if (updates_seen < most_updates) snprintf(seen[updates_seen++], sizeof seen[0], "%s", core_api->get_last_error());
}

// A real pad's slot is left to its backend. Slot 2 has an injected one.
static void inject_beside_a_real_pad(void) {
    uint32_t real_slot = cog_input_gamepad_connect("Real", COG_GAMEPAD_FAMILY_UNKNOWN, nullptr, nullptr);
    CHECK_EQ_UINT(0, real_slot);
    cog_input_gamepad_button(real_slot, COG_GAMEPAD_SOUTH, true);
    platform_api->test_gamepad_disconnect(real_slot);
    platform_api->test_gamepad_button_down(real_slot, COG_GAMEPAD_EAST);
    platform_api->test_gamepad_button_up(real_slot, COG_GAMEPAD_SOUTH);
    platform_api->test_gamepad_axis(real_slot, COG_GAMEPAD_LEFT_X, 1);
    CHECK_EQ_UINT(1, platform_api->test_gamepad_connect_free_slot(COG_GAMEPAD_FAMILY_UNKNOWN));
    CHECK_EQ_UINT(3, platform_api->test_gamepad_connect_free_slot(COG_GAMEPAD_FAMILY_UNKNOWN));
    CHECK_EQ_UINT(COG_GAMEPAD_COUNT, platform_api->test_gamepad_connect_free_slot(COG_GAMEPAD_FAMILY_UNKNOWN));
    platform_api->test_step();
    CHECK_EQ_STR("Real", platform_api->gamepad_get_name(real_slot));
    CHECK(platform_api->is_gamepad_button_down(real_slot, COG_GAMEPAD_SOUTH));
    CHECK(!platform_api->is_gamepad_button_pressed(real_slot, COG_GAMEPAD_EAST));
    CHECK_EQ_FLOAT(0, platform_api->gamepad_get_axis(real_slot, COG_GAMEPAD_LEFT_X), 0);

    // An injected one in a slot a real one had is no longer the backend's.
    cog_input_gamepad_disconnect(real_slot);
    CHECK_EQ_UINT(real_slot, platform_api->test_gamepad_connect_free_slot(COG_GAMEPAD_FAMILY_UNKNOWN));
    platform_api->test_gamepad_disconnect(real_slot);
}

static int body_refused(void *) {
    platform_api->test_gamepad_connect(2, COG_GAMEPAD_FAMILY_UNKNOWN);
    platform_api->test_gamepad_connect(2, COG_GAMEPAD_FAMILY_UNKNOWN);
    note_last_error();
    platform_api->test_gamepad_button_down(3, COG_GAMEPAD_SOUTH);
    note_last_error();
    platform_api->test_gamepad_axis(2, COG_GAMEPAD_AXIS_COUNT, 1);
    note_last_error();
    platform_api->test_gamepad_disconnect(4);
    note_last_error();
    platform_api->test_gamepad_connect(3, COG_GAMEPAD_FAMILY_COUNT);
    note_last_error();
    inject_beside_a_real_pad();
    return 0;
}

static void nothing(void *) {}

TEST_CHILD(injects_into_wrong_slots) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(nothing, body_refused);
    CHECK_EQ_STR("platform_api->test_gamepad_connect: slot 2 has a gamepad already", seen[0]);
    CHECK_EQ_STR("platform_api->test_gamepad_button_down: slot 3 has no injected gamepad", seen[1]);
    CHECK_EQ_STR("platform_api->test_gamepad_axis: axis 6 is not a cog_gamepad_axis", seen[2]);
    CHECK_EQ_STR("platform_api->test_gamepad_disconnect: slot 4 is not a gamepad slot, 0 to 3", seen[3]);
    CHECK_EQ_STR("platform_api->test_gamepad_connect: family 5 is not a cog_gamepad_family", seen[4]);
}

TEST(an_injection_into_a_slot_with_a_pad_already_into_one_without_or_into_a_real_pad_s_fails) {
    static_assert(COG_GAMEPAD_AXIS_COUNT == 6, "the message below names the count");
    struct test_child child;
    SPAWN(injects_into_wrong_slots, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: platform_api->test_gamepad_connect: slot 2 has a gamepad already\n"
                 "ERROR: platform_api->test_gamepad_button_down: slot 3 has no injected gamepad\n"
                 "ERROR: platform_api->test_gamepad_axis: axis 6 is not a cog_gamepad_axis\n"
                 "ERROR: platform_api->test_gamepad_disconnect: slot 4 is not a gamepad slot, 0 to 3\n"
                 "ERROR: platform_api->test_gamepad_connect: family 5 is not a cog_gamepad_family\n"
                 "ERROR: platform_api->test_gamepad_disconnect: slot 0 has no injected gamepad\n"
                 "ERROR: platform_api->test_gamepad_button_down: slot 0 has no injected gamepad\n"
                 "ERROR: platform_api->test_gamepad_button_up: slot 0 has no injected gamepad\n"
                 "ERROR: platform_api->test_gamepad_axis: slot 0 has no injected gamepad\n",
                 after_version(&child));
}

// Rumble, through a fake backend's motors.

typedef struct rumbled {
    uint32_t device;
    float low, high, seconds;
    bool on_main_thread;
} rumbled;

constexpr uint32_t most_rumbles = 8;
static rumbled rumbles[most_rumbles];
static uint32_t rumble_count;
static uint32_t devices[COG_GAMEPAD_COUNT] = {10, 11, 12, 13};

// Set on the main thread alone, where the child's body runs.
static thread_local bool on_the_main_thread;

static void fake_rumble(void *device, float low, float high, float seconds) {
    if (rumble_count < most_rumbles)
        rumbles[rumble_count] = (rumbled){*(uint32_t *)device, low, high, seconds, on_the_main_thread};
    rumble_count++;
}

static void rumble_in_update(void *) {
    if (updates_seen++) return;
    platform_api->gamepad_rumble(0, -1, 2, 0.5f);
    platform_api->gamepad_rumble(1, 0.25f, 0.75f, -1); // a pad without motors
    platform_api->gamepad_rumble(2, 1, 1, 1);          // no pad
    platform_api->gamepad_rumble(3, 0.5f, 0.5f, -2);
}

static int body_rumbling(void *) {
    cog_input_gamepad_connect("Motors", COG_GAMEPAD_FAMILY_UNKNOWN, fake_rumble, &devices[0]);
    cog_input_gamepad_connect("No motors", COG_GAMEPAD_FAMILY_UNKNOWN, nullptr, nullptr);
    cog_input_gamepad_connect("Unplugged", COG_GAMEPAD_FAMILY_UNKNOWN, fake_rumble, &devices[2]);
    cog_input_gamepad_connect("Motors too", COG_GAMEPAD_FAMILY_UNKNOWN, fake_rumble, &devices[3]);
    cog_input_gamepad_disconnect(2);
    platform_api->test_step();
    platform_api->test_step();
    platform_api->test_step();
    return 0;
}

TEST_CHILD(rumbles) {
    cog_plugin_register_builtins();
    test_get_apis();
    on_the_main_thread = true;
    RUN_OFFSCREEN(rumble_in_update, body_rumbling);
    CHECK_EQ_UINT(2, rumble_count);
    CHECK_EQ_UINT(10, rumbles[0].device);
    CHECK_EQ_FLOAT(0, rumbles[0].low, 0);
    CHECK_EQ_FLOAT(1, rumbles[0].high, 0);
    CHECK_EQ_FLOAT(0.5f, rumbles[0].seconds, 0);
    CHECK(rumbles[0].on_main_thread);
    CHECK_EQ_UINT(13, rumbles[1].device);
    CHECK_EQ_FLOAT(0.5f, rumbles[1].low, 0);
    CHECK_EQ_FLOAT(0, rumbles[1].seconds, 0);
    CHECK(rumbles[1].on_main_thread);
}

TEST(a_rumble_reaches_the_pads_backend_on_the_main_thread_clamped_and_a_slot_without_a_pad_or_motors_ignores_it) {
    struct test_child child;
    SPAWN(rumbles, &child);
    check_child(&child);
}
