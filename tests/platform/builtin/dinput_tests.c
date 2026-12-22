// Gamepads on Windows through DirectInput: stand-in DirectInput calls put in place of dinput8.dll's, with XInput's
// stand-in finding no pad, whose devices the tests attach and detach, press and lose, read in offscreen runs that open
// no window; and the real DirectInput, which finds no pad on CI's runner (architecture.md, Input and Testing;
// platform.h). Each test runs its body in a child, since the input state and cog_test_run are the process's.
//
// No pad is connected to CI's runners, and the test of the real DirectInput skips on a machine with one: a PlayStation
// or Switch Pro pad is checked by hand through the Windows checklist.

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

#include "win32_gamepads.h"

// ---- the stand-in DirectInput

// A PS4 pad as DirectInput gives it, which the database's Windows line maps: Square, Cross, Circle and Triangle are its
// buttons 0 to 3, its triggers the Rx and Ry axes, its right stick Z and Rz. The objects come out of their numbering's
// order, which the backend sorts as GLFW does.
static const cog_dinput_object ps4_objects[] = {
    COG_DINPUT_POV,    COG_DINPUT_BUTTON,  COG_DINPUT_BUTTON,  COG_DINPUT_BUTTON,  COG_DINPUT_BUTTON, COG_DINPUT_BUTTON,
    COG_DINPUT_BUTTON, COG_DINPUT_BUTTON,  COG_DINPUT_BUTTON,  COG_DINPUT_BUTTON,  COG_DINPUT_BUTTON, COG_DINPUT_BUTTON,
    COG_DINPUT_BUTTON, COG_DINPUT_BUTTON,  COG_DINPUT_BUTTON,  COG_DINPUT_RZ_AXIS, COG_DINPUT_Y_AXIS, COG_DINPUT_X_AXIS,
    COG_DINPUT_Z_AXIS, COG_DINPUT_RY_AXIS, COG_DINPUT_RX_AXIS,
};
constexpr uint32_t ps4_object_count = sizeof ps4_objects / sizeof ps4_objects[0];
static const char ps4_name[] = "Wireless Controller";

constexpr uint32_t fake_device_count = 3;
constexpr uint32_t fake_raw_input_count = 3;

// The stand-in's devices, and the calls made to them.
static struct fake_device {
    bool attached; // enumerated; a detached one never acquires again
    bool acquired; // read while true; acquiring makes it true while attached
    cog_dinput_device device;
    const cog_dinput_object *objects;
    uint32_t object_count;
    cog_dinput_state state;
    uint32_t open_count, acquire_count, close_count;
} fake_devices[fake_device_count];

static struct {
    uint16_t vendor, product;
    const char *name;
} fake_raw_inputs[fake_raw_input_count];

static uint32_t enumeration_count; // enumerate's calls

static void fake_enumerate(void (*found)(const cog_dinput_device *, void *), void *payload) {
    enumeration_count++;
    for (uint32_t i = 0; i < fake_device_count; i++)
        if (fake_devices[i].attached) found(&fake_devices[i].device, payload);
}

static void fake_list_raw_inputs(void (*found)(uint16_t, uint16_t, const char *, void *), void *payload) {
    for (uint32_t i = 0; i < fake_raw_input_count; i++)
        if (fake_raw_inputs[i].name)
            found(fake_raw_inputs[i].vendor, fake_raw_inputs[i].product, fake_raw_inputs[i].name, payload);
}

static void *fake_open(const uint8_t instance[16], cog_dinput_object *objects, uint32_t *object_count) {
    struct fake_device *device = &fake_devices[instance[0]];
    if (!device->attached) return nullptr;
    device->open_count++;
    device->acquired = true;
    memcpy(objects, device->objects, device->object_count * sizeof objects[0]);
    *object_count = device->object_count;
    return device;
}

static cog_dinput_read_result fake_read(void *device, cog_dinput_state *state) {
    struct fake_device *fake = device;
    if (!fake->acquired) return COG_DINPUT_LOST;
    *state = fake->state;
    return COG_DINPUT_READ;
}

static void fake_acquire(void *device) {
    struct fake_device *fake = device;
    fake->acquire_count++;
    fake->acquired = fake->attached;
}

static void fake_close(void *device) {
    struct fake_device *fake = device;
    fake->close_count++;
    fake->acquired = false;
}

// The stand-in DirectInput, with XInput's stand-in finding no pad, so DirectInput's devices alone take slots.
static void use_fake_dinput(void) {
    use_xinput_without_pads();
    cog_windows_dinput =
        (cog_dinput_calls){fake_enumerate, fake_list_raw_inputs, fake_open, fake_read, fake_acquire, fake_close};
}

// Attaches the stand-in device at index with vendor, product, name and objects, at rest: its POV centred, its axes at
// 0, and the PS4's triggers released.
static void attach(uint32_t index, uint16_t vendor, uint16_t product, const char *name,
                   const cog_dinput_object *objects, uint32_t object_count) {
    struct fake_device *device = &fake_devices[index];
    *device = (struct fake_device){.attached = true, .objects = objects, .object_count = object_count};
    device->device.instance[0] = (uint8_t)index;
    device->device.instance[15] = 0xd1;
    device->device.vendor = vendor;
    device->device.product = product;
    snprintf(device->device.name, sizeof device->device.name, "%s", name);
    for (uint32_t i = 0; i < 4; i++) device->state.povs[i] = 0xFFFFFFFF;
    device->state.axes[3] = device->state.axes[4] = -32768;
}

static void attach_ps4(uint32_t index) {
    attach(index, 0x054c, 0x05c4, ps4_name, ps4_objects, ps4_object_count);
}

// A device plugged in or out, as Windows tells every top-level window.
static void tell_device_change(void) {
    SendMessageW((HWND)cog_windows_gamepad_window(), WM_DEVICECHANGE, DBT_DEVNODES_CHANGED, 0);
}

// ---- running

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

// The slot's buttons down, by their enum's order: "s", "e", "w", "n" for the face buttons, "u", "d", "l", "r" for the
// d-pad, "+" for any other.
static void note_buttons(uint32_t slot) {
    static const char letters[COG_GAMEPAD_BUTTON_COUNT] = {
        [COG_GAMEPAD_SOUTH] = 's',     [COG_GAMEPAD_EAST] = 'e',       [COG_GAMEPAD_WEST] = 'w',
        [COG_GAMEPAD_NORTH] = 'n',     [COG_GAMEPAD_DPAD_UP] = 'u',    [COG_GAMEPAD_DPAD_DOWN] = 'd',
        [COG_GAMEPAD_DPAD_LEFT] = 'l', [COG_GAMEPAD_DPAD_RIGHT] = 'r',
    };
    char text[COG_GAMEPAD_BUTTON_COUNT + 4] = "[";
    size_t length = 1;
    for (int button = 0; button < COG_GAMEPAD_BUTTON_COUNT; button++)
        if (platform_api->is_gamepad_button_down(slot, (cog_gamepad_button)button))
            text[length++] = letters[button] ? letters[button] : '+';
    text[length++] = ']';
    text[length] = '\0';
    append(text);
}

// Runs body offscreen on the fake surface and the stand-in DirectInput, checking body returned 0 and opened no window.
static void run_offscreen(int (*body)(void *)) {
    use_fake_dinput();
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    platform_api->on_update(update_nothing, nullptr);
    platform_api->on_gamepad_connect(hear_connection, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body, nullptr));
    CHECK(!cog_windows_window());
}

// Finding: a PS4 pad attached as the gamepads start finds its database line and takes slot 0, named by DirectInput;
// one attached later is looked for only once a device change is heard; stopping closes both.

static uint32_t unasked_enumeration_count;

static int body_finding(void *) {
    attach_ps4(0);
    cog_windows_gamepads_start();
    platform_api->test_step();
    note_slot(0);
    attach_ps4(1);
    uint32_t enumeration_count_before = enumeration_count;
    platform_api->test_step();
    unasked_enumeration_count = enumeration_count - enumeration_count_before;
    note_slot(1);
    tell_device_change();
    platform_api->test_step();
    note_slot(1);
    if (platform_api->gamepad_get_family(0) != COG_GAMEPAD_FAMILY_PLAYSTATION) append("not PlayStation's;");
    cog_windows_gamepads_stop();
    return 0;
}

TEST_CHILD(dinput_finds_pads) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_finding);
    CHECK_EQ_STR("connect 0; 0:Wireless Controller 1:- connect 1; 1:Wireless Controller", seen);
    CHECK_EQ_UINT(0, unasked_enumeration_count);
    for (uint32_t i = 0; i < 2; i++) {
        CHECK_EQ_UINT(1, fake_devices[i].open_count);
        CHECK_EQ_UINT(1, fake_devices[i].close_count);
    }
}

TEST(a_ps4_pad_through_directinput_takes_slot_0_named_by_directinput_of_playstations_family_and_one_attached_later_after_a_device_change) {
    struct test_child child;
    SPAWN(dinput_finds_pads, &child);
    check_child(&child);
}

// Face buttons: Cross, Circle, Square and Triangle, the PS4's buttons 1, 2, 0 and 3, read south, east, west and north.

static int body_pressing(void *) {
    attach_ps4(0);
    cog_windows_gamepads_start();
    static const uint32_t presses[] = {1, 2, 0, 3};
    for (uint32_t i = 0; i < 4; i++) {
        fake_devices[0].state.buttons[presses[i]] = 0x80;
        platform_api->test_step();
        note_buttons(0);
        fake_devices[0].state.buttons[presses[i]] = 0;
        platform_api->test_step();
    }
    note_buttons(0);
    cog_windows_gamepads_stop();
    return 0;
}

TEST_CHILD(dinput_maps_face_buttons) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_pressing);
    CHECK_EQ_STR("connect 0; [s] [e] [w] [n] []", seen);
}

TEST(a_ps4_pads_cross_circle_square_and_triangle_read_south_east_west_and_north) {
    struct test_child child;
    SPAWN(dinput_maps_face_buttons, &child);
    check_child(&child);
}

// The POV hat's angles give the d-pad, the axes the sticks with +Y down, and the trigger axes 0 to 1.

static float axes_read[3][COG_GAMEPAD_AXIS_COUNT];

static void read_axes(float read[COG_GAMEPAD_AXIS_COUNT]) {
    for (int axis = 0; axis < COG_GAMEPAD_AXIS_COUNT; axis++)
        read[axis] = platform_api->gamepad_get_axis(0, (cog_gamepad_axis)axis);
}

static int body_hat_and_axes(void *) {
    attach_ps4(0);
    cog_windows_gamepads_start();
    static const uint32_t angles[] = {0, 4500, 9000, 13500, 18000, 22500, 27000, 31500, 0xFFFFFFFF};
    for (uint32_t i = 0; i < sizeof angles / sizeof angles[0]; i++) {
        fake_devices[0].state.povs[0] = angles[i];
        platform_api->test_step();
        note_buttons(0);
    }
    read_axes(axes_read[0]);
    // X, Y, Z, Rx, Ry, Rz: the left stick right and up, the right stick down, the left trigger held.
    fake_devices[0].state = (cog_dinput_state){.axes = {32767, -32768, 0, 32767, -32768, 32767}};
    fake_devices[0].state.povs[0] = 0xFFFFFFFF;
    platform_api->test_step();
    read_axes(axes_read[1]);
    fake_devices[0].state.axes[0] = -32768;
    fake_devices[0].state.axes[1] = 32767;
    fake_devices[0].state.axes[2] = 32767;
    fake_devices[0].state.axes[3] = -32768;
    fake_devices[0].state.axes[4] = 32767;
    fake_devices[0].state.axes[5] = -32768;
    platform_api->test_step();
    read_axes(axes_read[2]);
    cog_windows_gamepads_stop();
    return 0;
}

TEST_CHILD(dinput_maps_hat_and_axes) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_hat_and_axes);
    CHECK_EQ_STR("connect 0; [u] [ur] [r] [dr] [d] [dl] [l] [ul] []", seen);
    // An axis's raw 0 reads half a step past the middle of -32768 to 32767, as GLFW scales it.
    const float rest = 0.5f / 32767.5f;
    const float expected[3][COG_GAMEPAD_AXIS_COUNT] = {
        {rest, rest, rest, rest, 0, 0},
        {1, -1, rest, 1, 1, 0},
        {-1, 1, 1, -1, 0, 1},
    };
    for (int at = 0; at < 3; at++)
        for (int axis = 0; axis < COG_GAMEPAD_AXIS_COUNT; axis++)
            CHECK_EQ_FLOAT(expected[at][axis], axes_read[at][axis], 1e-6f);
}

TEST(a_ps4_pads_pov_hat_gives_the_d_pad_its_axes_the_sticks_with_y_down_and_its_trigger_axes_0_to_1) {
    struct test_child child;
    SPAWN(dinput_maps_hat_and_axes, &child);
    check_child(&child);
}

// A device XInput takes, a raw input device with its vendor and product and "IG_" in its name, takes no slot, while a
// pad whose raw input name has none does.

static const cog_dinput_object xbox_objects[] = {
    COG_DINPUT_X_AXIS, COG_DINPUT_Y_AXIS, COG_DINPUT_Z_AXIS, COG_DINPUT_RX_AXIS, COG_DINPUT_RY_AXIS,
    COG_DINPUT_BUTTON, COG_DINPUT_BUTTON, COG_DINPUT_BUTTON, COG_DINPUT_BUTTON,  COG_DINPUT_POV,
};

static int body_skipping_xinput(void *) {
    attach(0, 0x045e, 0x028e, "Controller (XBOX 360 For Windows)", xbox_objects,
           sizeof xbox_objects / sizeof xbox_objects[0]);
    fake_raw_inputs[0].vendor = 0x045e;
    fake_raw_inputs[0].product = 0x028e;
    fake_raw_inputs[0].name =
        "\\\\?\\HID#VID_045E&PID_028E&IG_00#7&1a2b3c4d&0&0000#{4d1e55b2-f16f-11cf-88cb-001111000030}";
    attach_ps4(1);
    fake_raw_inputs[1].vendor = 0x054c;
    fake_raw_inputs[1].product = 0x05c4;
    fake_raw_inputs[1].name = "\\\\?\\HID#VID_054C&PID_05C4#7&2b3c4d5e&0&0000#{4d1e55b2-f16f-11cf-88cb-001111000030}";
    cog_windows_gamepads_start();
    platform_api->test_step();
    note_slot(0);
    note_slot(1);
    cog_windows_gamepads_stop();
    return 0;
}

TEST_CHILD(dinput_skips_xinput_pads) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_skipping_xinput);
    CHECK_EQ_STR("connect 0; 0:Wireless Controller 1:-", seen);
    CHECK_EQ_UINT(0, fake_devices[0].open_count);
}

TEST(a_directinput_device_with_ig_in_its_raw_input_name_takes_no_slot_so_an_xinput_pad_never_takes_two) {
    struct test_child child;
    SPAWN(dinput_skips_xinput_pads, &child);
    check_child(&child);
}

// A device no line maps takes no slot and is not opened.

static int body_unmapped(void *) {
    attach(0, 0x1234, 0x5678, "Mystery Stick", xbox_objects, sizeof xbox_objects / sizeof xbox_objects[0]);
    cog_windows_gamepads_start();
    platform_api->test_step();
    note_slot(0);
    cog_windows_gamepads_stop();
    return 0;
}

TEST_CHILD(dinput_leaves_unmapped_devices_out) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_unmapped);
    CHECK_EQ_STR("0:-", seen);
    CHECK_EQ_UINT(0, fake_devices[0].open_count);
}

TEST(a_directinput_device_no_database_line_maps_takes_no_slot) {
    struct test_child child;
    SPAWN(dinput_leaves_unmapped_devices_out, &child);
    check_child(&child);
}

// Lost input: a device failing with DIERR_INPUTLOST is acquired again and read; one that keeps failing, as a device
// detached does, disconnects alone, while the other pad goes on.

static uint32_t acquire_count_after_loss;

static int body_losing(void *) {
    attach_ps4(0);
    attach_ps4(1);
    cog_windows_gamepads_start();
    platform_api->test_step();
    fake_devices[0].acquired = false; // its input lost, with Cross pressed meanwhile
    fake_devices[0].state.buttons[1] = 0x80;
    platform_api->test_step();
    acquire_count_after_loss = fake_devices[0].acquire_count;
    note_buttons(0);
    fake_devices[0].attached = fake_devices[0].acquired = false; // detached
    fake_devices[1].state.buttons[2] = 0x80;
    platform_api->test_step();
    note_slot(0);
    note_buttons(1);
    fake_devices[1].state.buttons[2] = 0;
    fake_devices[1].state.buttons[3] = 0x80;
    platform_api->test_step();
    note_buttons(1);
    cog_windows_gamepads_stop();
    return 0;
}

TEST_CHILD(dinput_acquires_again_and_disconnects_failing_pads) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_losing);
    CHECK_EQ_STR("connect 0; connect 1; [s] disconnect 0; 0:- [e] [n]", seen);
    CHECK_EQ_UINT(1, acquire_count_after_loss);
    CHECK_EQ_UINT(1, fake_devices[0].close_count);
}

TEST(a_directinput_pad_whose_input_is_lost_is_acquired_again_and_one_that_keeps_failing_disconnects_alone) {
    struct test_child child;
    SPAWN(dinput_acquires_again_and_disconnects_failing_pads, &child);
    check_child(&child);
}

// A pad left out while all four slots are taken connects once one is freed.

static int body_left_out(void *) {
    for (uint32_t slot = 0; slot < COG_GAMEPAD_COUNT; slot++)
        platform_api->test_gamepad_connect(slot, COG_GAMEPAD_FAMILY_UNKNOWN);
    platform_api->test_step();
    attach_ps4(0);
    cog_windows_gamepads_start();
    platform_api->test_step();
    platform_api->test_gamepad_disconnect(2);
    platform_api->test_step();
    platform_api->test_step();
    note_slot(2);
    cog_windows_gamepads_stop();
    return 0;
}

TEST_CHILD(dinput_connects_a_pad_left_out) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_left_out);
    CHECK_EQ_STR("connect 0; connect 1; connect 2; connect 3; disconnect 2; connect 2; 2:Wireless Controller", seen);
}

TEST(a_directinput_pad_left_out_while_all_four_slots_are_taken_connects_once_one_is_freed) {
    struct test_child child;
    SPAWN(dinput_connects_a_pad_left_out, &child);
    check_child(&child);
}

// Rumble does nothing on a DirectInput pad, logging nothing.

static int body_rumbling(void *) {
    attach_ps4(0);
    cog_windows_gamepads_start();
    platform_api->test_step();
    platform_api->gamepad_rumble(0, 1, 1, 1);
    platform_api->test_step();
    platform_api->test_step();
    note_slot(0);
    cog_windows_gamepads_stop();
    return 0;
}

TEST_CHILD(dinput_ignores_rumble) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_rumbling);
    CHECK_EQ_STR("connect 0; 0:Wireless Controller", seen);
}

TEST(cog_gamepad_rumble_on_a_directinput_pads_slot_does_nothing) {
    struct test_child child;
    SPAWN(dinput_ignores_rumble, &child);
    check_child(&child);
}

// The real DirectInput, with XInput's stand-in finding no pad: no pad takes a slot where it finds no game controller,
// as on CI, and nothing is logged. A machine with a game controller attached skips it.

static bool real_device_found;
static uint32_t real_connected_slot_count;

static void note_real_device(const cog_dinput_device *device, void *) {
    if (real_device_found) return;
    printf("%s: DirectInput finds \"%s\"\n", game_controller_attached, device->name);
    real_device_found = true;
}

static int body_reading_real_dinput(void *) {
    cog_windows_gamepads_start();
    platform_api->test_step();
    cog_windows_dinput.enumerate(note_real_device, nullptr);
    for (uint32_t slot = 0; slot < COG_GAMEPAD_COUNT; slot++)
        if (platform_api->is_gamepad_connected(slot)) real_connected_slot_count++;
    cog_windows_gamepads_stop();
    return 0;
}

TEST_CHILD(dinput_reads_the_real_one) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_xinput_without_pads();
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    platform_api->on_update(update_nothing, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_reading_real_dinput, nullptr));
    if (!real_device_found) CHECK_EQ_UINT(0, real_connected_slot_count);
}

TEST(the_real_directinput_connects_no_pad_where_it_finds_no_game_controller_and_logs_nothing) {
    struct test_child child;
    SPAWN_WITHOUT_GAME_CONTROLLERS(dinput_reads_the_real_one, &child);
    check_child(&child);
}

#endif
