// Platform through its api alone, on each implementation in turn, builtin's offscreen and headless's, to check that
// they agree on what a test injects and what it reads back: the steps' updates and time, the window's state and events,
// the keyboard, text, mouse, fingers and gamepads, suspending and resuming, closing and quitting, a missing file, the
// machine's info, and the errors of what is refused (api.md, platform; architecture.md, Headless platform and Testing).
// Each runs in a child, composed without gfx, so that it opens no window of the system's and makes no GPU device.

#include "cog.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// ---- running a check on both

static void (*checks)(void);

static int body_checking(void *) {
    checks();
    return 0;
}

static void count_update(void *) {
    updates++;
}

// Runs check as the body on the platform constructor makes, each step an update long.
static void run_on(cog_plugin_constructor constructor, void (*check)(void)) {
    cog_plugin_register(COG_CORE_API, cog_core_builtin_plugin);
    cog_plugin_register(COG_PLATFORM_API, constructor);
    test_get_apis();
    checks = check;
    platform_api->on_update(count_update, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {640, 480}, .offscreen = true}, body_checking, nullptr));
}

// The children of a check, on_builtin_<check> and on_headless_<check>.
#define ON_BOTH(check)                                                                                                 \
    TEST_CHILD(on_builtin_##check) {                                                                                   \
        run_on(cog_platform_builtin_plugin, check);                                                                    \
    }                                                                                                                  \
    TEST_CHILD(on_headless_##check) {                                                                                  \
        run_on(cog_platform_headless_plugin, check);                                                                   \
    }

// Both children of check pass, and write the same after the version's line, which is left in headless.
#define CHECK_BOTH(check, headless)                                                                                    \
    do {                                                                                                               \
        struct test_child builtin;                                                                                     \
        SPAWN(on_builtin_##check, &builtin);                                                                           \
        CHECK_EQ_INT(0, builtin.exit_code);                                                                            \
        SPAWN(on_headless_##check, headless);                                                                          \
        CHECK_EQ_INT(0, (headless)->exit_code);                                                                        \
        CHECK_EQ_STR(after_version(&builtin), after_version(headless));                                                \
    } while (0)

static void step(void) {
    CHECK(platform_api->test_step());
}

// ---- the window's state and events, and the loop's

// What the callbacks told since it was last read, a letter an event.
static char told[32];

static void tell(char event) {
    size_t length = strlen(told);
    if (length + 1 < sizeof told) told[length] = event;
}

static void tell_resize(void *, cog_size size) {
    tell(size.w == 800 && size.h == 600 ? 'r' : '?');
}

static void tell_focus(void *, bool focused) {
    tell(focused ? 'f' : 'b');
}

static void tell_gamepad(void *, uint32_t slot, bool connected) {
    tell((char)((connected ? '0' : '5') + slot));
}

static void tell_letter(void *letter) {
    tell(*(const char *)letter);
}

static void hear_events(void) {
    platform_api->on_window_close(tell_letter, "c");
    platform_api->on_window_resize(tell_resize, nullptr);
    platform_api->on_window_focus(tell_focus, nullptr);
    platform_api->on_gamepad_connect(tell_gamepad, nullptr);
    platform_api->on_app_suspend(tell_letter, "s");
    platform_api->on_app_resume(tell_letter, "w");
    platform_api->on_app_low_memory(tell_letter, "m");
}

// What the callbacks told since the last call, which it gives until the next.
static const char *take_told(void) {
    static char taken[sizeof told];
    memcpy(taken, told, sizeof told);
    memset(told, 0, sizeof told);
    return taken;
}

static void check_window_and_loop(void) {
    hear_events();
    step();
    CHECK_EQ_STR("", take_told());
    CHECK_EQ_UINT(1, updates);
    CHECK_EQ_INT(640, platform_api->get_window_size().w);
    CHECK_EQ_INT(480, platform_api->get_window_size().h);
    CHECK_EQ_FLOAT(480, platform_api->get_window_safe_area().h, 0);
    CHECK_EQ_FLOAT(1, platform_api->get_window_scale(), 0);
    CHECK(platform_api->has_window_focus());

    platform_api->test_window_resize((cog_size){800, 600});
    platform_api->test_window_focus(false);
    platform_api->test_window_scale(1.5f);
    platform_api->test_window_minimize(true);
    platform_api->test_window_keyboard_area((cog_rect){0, 300, 800, 300});
    platform_api->test_window_close();
    CHECK_EQ_INT(640, platform_api->get_window_size().w);
    step();
    CHECK_EQ_STR("rbc", take_told());
    CHECK_EQ_INT(800, platform_api->get_window_size().w);
    CHECK_EQ_FLOAT(600, platform_api->get_window_safe_area().h, 0);
    CHECK_EQ_FLOAT(300, platform_api->get_window_keyboard_area().y, 0);
    CHECK_EQ_FLOAT(1.5, platform_api->get_window_scale(), 0);
    CHECK(!platform_api->has_window_focus());
    CHECK(platform_api->is_window_minimized());

    // Suspended, no update runs and no time passes; low memory waits for the resume.
    platform_api->test_app_suspend();
    step();
    CHECK_EQ_STR("s", take_told());
    uint64_t updates_before = updates;
    double time = platform_api->loop_time();
    platform_api->test_app_low_memory();
    for (int i = 0; i < 3; i++) step();
    CHECK_EQ_UINT(updates_before, updates);
    CHECK_EQ_FLOAT(time, platform_api->loop_time(), 0);
    platform_api->test_app_resume();
    step();
    CHECK_EQ_STR("wm", take_told());
    CHECK_EQ_FLOAT(time + 1.0 / 60, platform_api->loop_time(), 1e-9);

    // Two updates a step at twice the rate, each step 1/60 s.
    platform_api->set_update_rate(120, 0);
    step();
    updates_before = updates;
    double clock = platform_api->clock();
    for (int i = 0; i < 10; i++) step();
    CHECK_EQ_UINT(updates_before + 20, updates);
    CHECK_EQ_FLOAT(clock + 10.0 / 60, platform_api->clock(), 1e-9);
}

ON_BOTH(check_window_and_loop)

TEST(builtin_and_headless_agree_on_the_window_s_injected_state_its_events_suspending_and_the_steps_time) {
    struct test_child child;
    CHECK_BOTH(check_window_and_loop, &child);
}

static void check_close(void) {
    step();
    platform_api->test_window_close();
#if TARGET_OS_IOS
    for (int i = 0; i < 2; i++) step(); // an app never quits itself
#else
    CHECK(!platform_api->test_step());
    CHECK(!platform_api->test_step());
    CHECK_EQ_UINT(1, updates);
#endif
}

ON_BOTH(check_close)

TEST(builtin_and_headless_both_quit_as_the_window_closes_with_no_callback) {
    struct test_child child;
    CHECK_BOTH(check_close, &child);
}

// ---- input

// The events of the last update, each its kind with what tells it from another.
static void print_input_events(void) {
    uint32_t count;
    const cog_input_event *events = platform_api->get_input_events(&count);
    for (const cog_input_event *event = events; event < events + count; event++)
        printf("event %d button %d mouse %d touch %d at %g %g modifiers %d key %d text %s notches %g %g precise %d\n",
               event->kind, event->button, event->mouse, (int)event->touch, (double)event->position.x,
               (double)event->position.y, event->modifiers, event->key, event->text ? event->text : "-",
               (double)event->notches.x, (double)event->notches.y, event->precise);
}

static void check_input(void) {
    platform_api->test_key_down(COG_KEY_LEFT_SHIFT);
    platform_api->test_key_down(COG_KEY_A);
    platform_api->test_text("A");
    platform_api->test_key_down(COG_KEY_A);
    platform_api->test_composition("né", 1, 3);
    platform_api->test_mouse_move((cog_vec2){10, 20});
    platform_api->test_mouse_button_down(COG_MOUSE_RIGHT);
    platform_api->test_mouse_wheel((cog_vec2){0, 0.5f});
    platform_api->test_touch_down(7, (cog_vec2){30, 40});
    platform_api->test_touch_move(7, (cog_vec2){31, 41});
    platform_api->test_gamepad_connect(1);
    platform_api->test_gamepad_button_down(1, COG_GAMEPAD_SOUTH);
    platform_api->test_gamepad_axis(1, COG_GAMEPAD_LEFT_X, -0.5f);
    step();
    CHECK(platform_api->is_key_pressed(COG_KEY_A) && platform_api->is_key_repeated(COG_KEY_A));
    CHECK_EQ_STR("A", platform_api->get_text_input());
    CHECK_EQ_STR("né", platform_api->get_text_composition().text);
    CHECK(platform_api->is_mouse_button_pressed(COG_MOUSE_RIGHT) && platform_api->is_mouse_button_down(COG_MOUSE_LEFT));
    CHECK_EQ_FLOAT(41, platform_api->get_mouse_position().y, 0);
    CHECK(platform_api->is_gamepad_button_pressed(1, COG_GAMEPAD_SOUTH));
    CHECK_EQ_FLOAT(-0.5, platform_api->gamepad_get_axis(1, COG_GAMEPAD_LEFT_X), 0);
    CHECK_EQ_STR("", platform_api->gamepad_get_name(1));
    print_input_events();

    // A focus loss lets everything held go.
    platform_api->test_window_focus(false);
    step();
    CHECK(platform_api->is_key_released(COG_KEY_A) && platform_api->is_mouse_button_released(COG_MOUSE_RIGHT));
    CHECK(platform_api->is_gamepad_button_released(1, COG_GAMEPAD_SOUTH));
    print_input_events();
    platform_api->test_gamepad_disconnect(1);
    step();
    CHECK(!platform_api->is_gamepad_connected(1));
    for (cog_key key = COG_KEY_UNKNOWN + 1; key < COG_KEY_COUNT; key++) printf("%s ", platform_api->key_get_label(key));
    printf("\n");
}

ON_BOTH(check_input)

TEST(builtin_and_headless_read_the_same_injected_input_and_the_us_names_of_the_keys) {
    struct test_child child;
    CHECK_BOTH(check_input, &child);
}

// ---- files, the machine and what is refused

static void check_files_and_machine(void) {
    cog_file file = platform_api->file_read("no such file");
    while (platform_api->file_poll(file) == COG_FILE_PENDING) step();
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, platform_api->file_poll(file));
    platform_api->file_close(file);

    cog_platform_info info = platform_api->get_platform_info();
    CHECK_EQ_STR("", info.gpu_vendor);
    CHECK_EQ_STR("", info.gpu_name);
    printf("%d %s %s %s %s %s %u %llu %s\n", info.platform, info.os_name, info.os_version, info.device_vendor,
           info.device_name, info.cpu_name, info.cpu_cores, (unsigned long long)info.ram_total, info.locale);
}

ON_BOTH(check_files_and_machine)

TEST(builtin_and_headless_agree_on_a_missing_file_and_on_the_machine) {
    struct test_child child;
    CHECK_BOTH(check_files_and_machine, &child);
}

static void check_refusals(void) {
    platform_api->set_window_title(nullptr);
    platform_api->set_window_size((cog_size){0, 1});
    platform_api->set_window_min_size((cog_size){1, -1});
    platform_api->set_window_orientation((cog_orientation)9);
    platform_api->set_cursor((cog_cursor)99);
    platform_api->set_text_input((cog_text_input)99);
    platform_api->set_update_rate(-1, 0);
    platform_api->open_url(nullptr);
    platform_api->open_url("");
    platform_api->open_url("C:\\Windows");
    platform_api->vibrate(2, 1);
    platform_api->vibrate(1, INFINITY);
    platform_api->file_read("../up");
    platform_api->test_key_down(COG_KEY_COUNT);
    platform_api->test_window_scale(0);
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_SOUTH);
    step();
    CHECK_EQ_INT(COG_CURSOR_ARROW, platform_api->get_cursor());
    CHECK_EQ_INT(640, platform_api->get_window_size().w);
}

ON_BOTH(check_refusals)

TEST(builtin_and_headless_refuse_the_same_arguments_with_the_same_errors) {
    struct test_child child;
    CHECK_BOTH(check_refusals, &child);
    CHECK(strstr(child.output, "ERROR: platform_api->open_url: url \"C:\\Windows\" has no scheme, such as https:\n"));
    CHECK(strstr(child.output, "ERROR: platform_api->vibrate: strength is 2, not from 0 to 1\n"));
}
