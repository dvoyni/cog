// Gamepads on macOS and iOS through the GameController framework: controllers made with
// +[GCController controllerWithExtendedGamepad], whose elements the tests set, handed to the connect and disconnect
// paths, on iOS a pad gone while the app was in the background, and a real pad's name where one is connected
// (architecture.md, Input and Testing; platform.h). Each engine test runs its body in a child, since the input state
// and cog_test_run are the process's.
//
// No pad is connected to CI's runners or the owner's Mac: Xbox, PlayStation and Switch Pro pads are checked by hand
// through docs/checklist.md. The iOS Simulator lists a pad of its own, "Gamepad", which the framework finds only after
// it is first asked for its controllers, and tells of at a later turn of the main queue.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

#if defined(__APPLE__)

// A fake surface, so these tests make no GPU device.
static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

static void update_nothing(void *) {}

// Runs body offscreen on the fake surface, each update calling update, checking body returned 0.
#define RUN_OFFSCREEN(update, body)                                                                                    \
    do {                                                                                                               \
        cog_hooks.acquire = acquire_fake;                                                                              \
        cog_hooks.present = present_nothing;                                                                           \
        platform_api->on_update((update), nullptr);                                                                    \
        CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, (body), nullptr));                         \
    } while (0)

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

// The controller's slot from the connect path, and the name it reads as.
static void note_slot(uint32_t slot) {
    char text[160];
    snprintf(text, sizeof text, "slot %u \"%s\"", slot, platform_api->gamepad_get_name(slot));
    append(text);
}

// Connecting and disconnecting, beside an injected pad in slot 0.

static char vendor[128];

static int body_connecting(void *) {
    platform_api->on_gamepad_connect(hear_connection, nullptr);
    platform_api->test_gamepad_connect(0, COG_GAMEPAD_FAMILY_UNKNOWN);
    void *controller = cog_apple_make_gamepad();
    cog_apple_gamepad_vendor(controller, vendor, sizeof vendor);
    uint32_t slot = cog_apple_gamepad_connect(controller);
    if (cog_apple_gamepad_connect(controller) != COG_GAMEPAD_COUNT) append("connected twice");
    platform_api->test_step();
    note_slot(slot);
    cog_apple_gamepad_disconnect(controller);
    cog_apple_gamepad_disconnect(controller);
    platform_api->test_step();
    append(platform_api->is_gamepad_connected(1) ? "still connected" : "freed");
    cog_apple_free_gamepad(controller);
    return 0;
}

TEST_CHILD(connects_a_controller) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(update_nothing, body_connecting);
    char expected[256];
    snprintf(expected, sizeof expected, "connect 0; connect 1; slot 1 \"%s\" disconnect 1; freed", vendor);
    CHECK_EQ_STR(expected, seen);
}

TEST(a_controller_takes_the_lowest_free_slot_named_by_its_vendor_and_its_disconnection_frees_it_each_an_event) {
    struct test_child child;
    SPAWN(connects_a_controller, &child);
    check_child(&child);
}

// Each element of the profile, set and cleared, as the standard layout's button or axis.

typedef struct element_button {
    const char *element;
    float x, y; // the value set: a button's x, a direction pad's x and y
    cog_gamepad_button button;
} element_button;

static const element_button element_buttons[] = {
    {"buttonA", 1, 0, COG_GAMEPAD_SOUTH},
    {"buttonB", 1, 0, COG_GAMEPAD_EAST},
    {"buttonX", 1, 0, COG_GAMEPAD_WEST},
    {"buttonY", 1, 0, COG_GAMEPAD_NORTH},
    {"leftShoulder", 1, 0, COG_GAMEPAD_LEFT_SHOULDER},
    {"rightShoulder", 1, 0, COG_GAMEPAD_RIGHT_SHOULDER},
    {"leftThumbstickButton", 1, 0, COG_GAMEPAD_LEFT_STICK},
    {"rightThumbstickButton", 1, 0, COG_GAMEPAD_RIGHT_STICK},
    {"buttonOptions", 1, 0, COG_GAMEPAD_BACK},
    {"buttonMenu", 1, 0, COG_GAMEPAD_START},
    {"buttonHome", 1, 0, COG_GAMEPAD_GUIDE},
    {"dpad", 0, 1, COG_GAMEPAD_DPAD_UP},
    {"dpad", 0, -1, COG_GAMEPAD_DPAD_DOWN},
    {"dpad", -1, 0, COG_GAMEPAD_DPAD_LEFT},
    {"dpad", 1, 0, COG_GAMEPAD_DPAD_RIGHT},
};
constexpr uint32_t element_button_count = sizeof element_buttons / sizeof element_buttons[0];

// The one button of slot 0 for which held reads true, or -1 for none or more than one.
static int one_button(bool (*held)(uint32_t, cog_gamepad_button)) {
    int found = -1;
    for (int button = 0; button < COG_GAMEPAD_BUTTON_COUNT; button++) {
        if (!held(0, (cog_gamepad_button)button)) continue;
        if (found >= 0) return -1;
        found = button;
    }
    return found;
}

// The button each element read down, then released.
static int downs[element_button_count], releases[element_button_count];

// The axes each stick and trigger read.
static float axes[3][COG_GAMEPAD_AXIS_COUNT];

static void read_axes(float read[COG_GAMEPAD_AXIS_COUNT]) {
    for (int axis = 0; axis < COG_GAMEPAD_AXIS_COUNT; axis++) read[axis] = platform_api->gamepad_get_axis(0, (cog_gamepad_axis)axis);
}

static int body_setting_elements(void *) {
    void *controller = cog_apple_make_gamepad();
    cog_apple_gamepad_connect(controller);
    for (uint32_t i = 0; i < element_button_count; i++) {
        const element_button *set = &element_buttons[i];
        cog_apple_set_gamepad_element(controller, set->element, set->x, set->y);
        platform_api->test_step();
        downs[i] = one_button(platform_api->is_gamepad_button_down);
        cog_apple_set_gamepad_element(controller, set->element, 0, 0);
        platform_api->test_step();
        releases[i] = one_button(platform_api->is_gamepad_button_released);
    }
    cog_apple_set_gamepad_element(controller, "leftThumbstick", 0.25f, 0.5f);
    cog_apple_set_gamepad_element(controller, "leftTrigger", 0.5f, 0);
    platform_api->test_step();
    read_axes(axes[0]);
    cog_apple_set_gamepad_element(controller, "leftThumbstick", 0, 0);
    cog_apple_set_gamepad_element(controller, "leftTrigger", 0, 0);
    cog_apple_set_gamepad_element(controller, "rightThumbstick", -0.75f, -1);
    cog_apple_set_gamepad_element(controller, "rightTrigger", 1, 0);
    platform_api->test_step();
    read_axes(axes[1]);
    cog_apple_gamepad_disconnect(controller);
    platform_api->test_step();
    read_axes(axes[2]);
    cog_apple_free_gamepad(controller);
    return 0;
}

TEST_CHILD(sets_each_element) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(update_nothing, body_setting_elements);
    for (uint32_t i = 0; i < element_button_count; i++) {
        CHECK_EQ_INT((int)element_buttons[i].button, downs[i]);
        CHECK_EQ_INT((int)element_buttons[i].button, releases[i]);
    }
    const float expected[3][COG_GAMEPAD_AXIS_COUNT] = {
        {0.25f, -0.5f, 0, 0, 0.5f, 0},
        {0, 0, -0.75f, 1, 0, 1},
        {0, 0, 0, 0, 0, 0},
    };
    for (int step = 0; step < 3; step++)
        for (int axis = 0; axis < COG_GAMEPAD_AXIS_COUNT; axis++) CHECK_EQ_FLOAT(expected[step][axis], axes[step][axis], 0);
}

TEST(each_element_of_the_profile_reads_as_its_standard_button_or_axis_with_the_sticks_y_flipped) {
    struct test_child child;
    SPAWN(sets_each_element, &child);
    check_child(&child);
}

// A press shorter than a frame: set and cleared between two steps.

static char tap[16];

static int body_tapping(void *) {
    void *controller = cog_apple_make_gamepad();
    cog_apple_gamepad_connect(controller);
    platform_api->test_step();
    cog_apple_set_gamepad_element(controller, "buttonB", 1, 0);
    cog_apple_set_gamepad_element(controller, "buttonB", 0, 0);
    platform_api->test_step();
    snprintf(tap, sizeof tap, "%s%s%s", platform_api->is_gamepad_button_down(0, COG_GAMEPAD_EAST) ? "d" : "",
             platform_api->is_gamepad_button_pressed(0, COG_GAMEPAD_EAST) ? "p" : "",
             platform_api->is_gamepad_button_released(0, COG_GAMEPAD_EAST) ? "r" : "");
    cog_apple_gamepad_disconnect(controller);
    cog_apple_free_gamepad(controller);
    return 0;
}

TEST_CHILD(taps_a_button) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(update_nothing, body_tapping);
    CHECK_EQ_STR("pr", tap);
}

TEST(a_button_set_and_cleared_between_two_steps_reads_pressed_and_released) {
    struct test_child child;
    SPAWN(taps_a_button, &child);
    check_child(&child);
}

// Rumble on a controller without haptics: nothing happens and nothing is logged.

static void rumble_in_update(void *) {
    platform_api->gamepad_rumble(0, 1, 1, 1);
}

static int body_rumbling(void *) {
    void *controller = cog_apple_make_gamepad();
    cog_apple_gamepad_connect(controller);
    platform_api->test_step();
    platform_api->test_step();
    cog_apple_gamepad_disconnect(controller);
    cog_apple_free_gamepad(controller);
    return 0;
}

TEST_CHILD(rumbles_without_haptics) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(rumble_in_update, body_rumbling);
}

TEST(a_rumble_on_a_controller_without_haptics_does_nothing_and_logs_nothing) {
    struct test_child child;
    SPAWN(rumbles_without_haptics, &child);
    check_child(&child);
}

#if TARGET_OS_IOS

// A pad gone while the app was in the background, which iOS does not tell then: a made controller, which the framework
// does not list, as it lists no pad gone, connected once the gamepads have started, then the app suspended and its
// scene back. The framework tells of the Simulator's own pad, and of any connected to the Mac, at some later turn of
// the main queue, and a pad it tells of takes the lowest free slot: so made controllers first fill every free slot,
// the last, in the highest, being the one gone, and the others leave before the trip. Its slot's events alone are
// heard.

static void *made[COG_GAMEPAD_COUNT];
static uint32_t made_count, away_slot;

static void hear_away_connection(void *, uint32_t slot, bool connected) {
    if (slot == away_slot) hear_connection(nullptr, slot, connected);
}

static void hear_suspend(void *) {
    append("suspend;");
}

static void hear_resume(void *) {
    append("resume;");
}

static int body_returning(void *) {
    platform_api->on_gamepad_connect(hear_away_connection, nullptr);
    platform_api->on_app_suspend(hear_suspend, nullptr);
    platform_api->on_app_resume(hear_resume, nullptr);
    cog_apple_gamepads_start();
    while (true) {
        void *controller = cog_apple_make_gamepad();
        uint32_t slot = cog_apple_gamepad_connect(controller);
        if (slot == COG_GAMEPAD_COUNT) {
            cog_apple_free_gamepad(controller);
            break;
        }
        made[made_count++] = controller;
        away_slot = slot;
    }
    for (uint32_t i = 0; i + 1 < made_count; i++) cog_apple_gamepad_disconnect(made[i]);
    platform_api->test_step();
    append("|");
    platform_api->test_app_suspend();
    platform_api->test_step();
    append("|");
    // The scene back, the loop still suspended: the disconnection waits for the resume.
    cog_apple_post_scene_return();
    platform_api->test_step();
    append("|");
    platform_api->test_app_resume();
    platform_api->test_step();
    append(platform_api->is_gamepad_connected(away_slot) ? "still connected" : "freed");
    cog_apple_gamepads_stop();
    for (uint32_t i = 0; i < made_count; i++) cog_apple_free_gamepad(made[i]);
    return 0;
}

TEST_CHILD(returns_from_the_background) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(update_nothing, body_returning);
    char expected[128];
    snprintf(expected, sizeof expected, "connect %u; | suspend; | | resume; disconnect %u; freed", away_slot, away_slot);
    CHECK_EQ_STR(expected, seen);
}

TEST(on_ios_a_pad_gone_while_in_the_background_reads_disconnected_with_its_event_at_the_first_update_after_resume) {
    struct test_child child;
    SPAWN(returns_from_the_background, &child);
    check_child(&child);
}

#endif

// A real pad's name: the vendor name of the first controller present, which takes slot 0 as cog_run's start would.

static char real_name[128], real_vendor[128];

static int body_reading_a_real_pad(void *) {
    void *present = cog_apple_present_gamepad();
    if (present) cog_apple_gamepad_vendor(present, real_vendor, sizeof real_vendor);
    cog_apple_gamepads_start();
    platform_api->test_step();
    snprintf(real_name, sizeof real_name, "%s", platform_api->gamepad_get_name(0));
    cog_apple_gamepads_stop();
    return 0;
}

TEST_CHILD(reads_a_real_pad) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(update_nothing, body_reading_a_real_pad);
    CHECK_EQ_STR(real_vendor, real_name);
}

TEST(a_real_pad_reads_its_vendor_name) {
    if (!cog_apple_present_gamepad())
        SKIP("no gamepad is connected, as on CI: Xbox, PlayStation and Switch Pro pads are checked by hand through "
             "docs/checklist.md");
    struct test_child child;
    SPAWN(reads_a_real_pad, &child);
    check_child(&child);
}

#endif
