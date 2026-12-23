// Platform through its api alone, on each implementation in turn, builtin's offscreen and headless's, to check that
// they agree on what a test injects and what it reads back: the steps' updates and time, the window's state and events,
// the keyboard, text, mouse, fingers and gamepads, suspending and resuming, closing and quitting, a missing file, the
// machine's info, the errors of what is refused, the loop paused, stepped and resumed, the plugins' lifetimes, under
// cog_run too, and whether a test asked for no audio (api.md, platform; architecture.md, Headless platform, A plugin's
// lifetime, Main loop and Testing).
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

static uint64_t between_updates_calls; // the calls of between_updates

static void count_between_updates(void *, uint64_t updates_run) {
    CHECK_EQ_UINT(updates, updates_run);
    between_updates_calls++;
}

// Runs check as the body on the platform register_platform registers, each step an update long.
static void run_on(void (*register_platform)(void), void (*check)(void)) {
    cog_core_builtin_register();
    register_platform();
    test_get_apis();
    cog_plugin_register_lifetime(&(cog_plugin_lifetime){.between_updates = count_between_updates}, nullptr);
    checks = check;
    platform_api->on_update(count_update, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {640, 480}, .offscreen = true}, body_checking, nullptr));
}

// The children of a check, on_builtin_<check> and on_headless_<check>.
#define ON_BOTH(check)                                                                                                 \
    TEST_CHILD(on_builtin_##check) {                                                                                   \
        run_on(cog_platform_builtin_register, check);                                                                  \
    }                                                                                                                  \
    TEST_CHILD(on_headless_##check) {                                                                                  \
        run_on(cog_platform_headless_register, check);                                                                 \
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
    CHECK_EQ_FLOAT(300, text_input_api->get_keyboard_area().y, 0);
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

// ---- the loop paused, stepped and resumed

static uint32_t tabs_pressed;

static void count_update_and_tabs(void *) {
    updates++;
    if (platform_api->is_key_pressed(COG_KEY_TAB)) tabs_pressed++;
}

// Steps count times, each running updates_each updates, moving the loop's time by time_each and leaving left.
#define CHECK_STEPS(count, updates_each, time_each, left)                                                              \
    for (int i = 0; i < (count); i++) {                                                                                \
        uint64_t updates_before = updates;                                                                             \
        double time = platform_api->loop_time(), clock = platform_api->clock();                                        \
        step();                                                                                                        \
        CHECK_EQ_UINT(updates_before + (updates_each), updates);                                                       \
        CHECK_EQ_FLOAT(time + (time_each), platform_api->loop_time(), 1e-9);                                           \
        CHECK_EQ_FLOAT(clock + 1.0 / 60, platform_api->clock(), 1e-9);                                                 \
        CHECK_EQ_UINT(left, platform_api->loop_get_steps_left());                                                      \
    }

static void check_pause(void) {
    constexpr double one = 1.0 / 60;
    hear_events();
    platform_api->on_update(count_update_and_tabs, nullptr);
    CHECK_STEPS(2, 1, one, 0);
    CHECK(!platform_api->is_loop_paused());

    platform_api->loop_pause();
    platform_api->loop_pause(); // logs nothing
    CHECK(platform_api->is_loop_paused());
    // The window's events come, and the input waits.
    platform_api->test_window_focus(false);
    platform_api->test_window_close();
    platform_api->test_key_down(COG_KEY_TAB);
    platform_api->test_key_up(COG_KEY_TAB);
    CHECK_STEPS(3, 0, 0, 0);
    CHECK_EQ_STR("bc", take_told());

    // A pause while a step runs leaves it be, and a second step adds to it.
    platform_api->loop_step(1);
    platform_api->loop_pause();
    platform_api->loop_step(1);
    CHECK_EQ_UINT(2, platform_api->loop_get_steps_left());
    CHECK_STEPS(1, 1, one, 1);
    CHECK_EQ_UINT(1, tabs_pressed);
    CHECK_STEPS(1, 1, one, 0);
    CHECK(platform_api->is_loop_paused());
    CHECK_STEPS(2, 0, 0, 0);

    // Resumed, nothing is owed, nor is what was left of the step.
    platform_api->loop_step(UINT32_MAX);
    platform_api->loop_step(5);
    CHECK_EQ_UINT(UINT32_MAX, platform_api->loop_get_steps_left());
    platform_api->loop_resume();
    platform_api->loop_resume(); // logs nothing
    CHECK(!platform_api->is_loop_paused());
    CHECK_STEPS(2, 1, one, 0);

    // A step pauses a loop that runs, and is one update a frame whatever the rate, of that rate's length.
    platform_api->set_update_rate(120, 0);
    step();
    CHECK_STEPS(1, 2, one, 0);
    platform_api->loop_step(2);
    CHECK_STEPS(1, 1, one / 2, 1);
    CHECK_STEPS(1, 1, one / 2, 0);
    CHECK_STEPS(1, 0, 0, 0);
    platform_api->loop_resume();
    CHECK_STEPS(2, 2, one, 0);
    CHECK_EQ_UINT(1, tabs_pressed);
    // The plugins' between_updates came in every step, paused or not, told of the updates run alone.
    CHECK_EQ_UINT(platform_api->loop_frames(), between_updates_calls);
}

ON_BOTH(check_pause)

TEST(builtin_and_headless_agree_on_a_paused_loop_which_runs_a_step_s_updates_alone_one_a_frame_and_owes_none_after) {
    struct test_child child;
    CHECK_BOTH(check_pause, &child);
    static const char pause[] = "INFO: the loop is paused\n", resume[] = "INFO: the loop is resumed\n";
    char expected[256];
    snprintf(expected, sizeof expected, "%s%s%s%s", pause, resume, pause, resume);
    CHECK_EQ_STR(expected, after_version(&child));
}

static void check_pause_across_a_suspend(void) {
    hear_events();
    CHECK_STEPS(1, 1, 1.0 / 60, 0);
    platform_api->loop_step(2);
    CHECK_STEPS(1, 1, 1.0 / 60, 1);
    // The last update runs no callback, and leaves the step's.
    platform_api->test_app_suspend();
    CHECK_STEPS(1, 0, 0, 1);
    CHECK_EQ_STR("s", take_told());
    CHECK_STEPS(2, 0, 0, 1);
    CHECK_EQ_UINT(2, between_updates_calls); // the frames before it; the next is told that the suspend ran no update
    platform_api->test_app_resume();
    CHECK(platform_api->is_loop_paused());
    CHECK_STEPS(1, 1, 1.0 / 60, 0);
    CHECK_EQ_STR("w", take_told());
    CHECK_STEPS(1, 0, 0, 0);
    // Resumed while suspended, the loop runs once the app is back.
    platform_api->test_app_suspend();
    CHECK_STEPS(1, 0, 0, 0);
    platform_api->loop_resume();
    CHECK_STEPS(2, 0, 0, 0);
    platform_api->test_app_resume();
    CHECK_STEPS(2, 1, 1.0 / 60, 0);
    // With no update callback a step is over at once, one under way too.
    CHECK(platform_api->has_update_callback());
    platform_api->loop_step(3);
    platform_api->on_update(nullptr, nullptr);
    CHECK(!platform_api->has_update_callback());
    CHECK_EQ_UINT(0, platform_api->loop_get_steps_left());
    platform_api->loop_step(3);
    CHECK_STEPS(1, 0, 0, 0);
    platform_api->on_update(count_update, nullptr);
    CHECK_STEPS(1, 0, 0, 0);
}

ON_BOTH(check_pause_across_a_suspend)

TEST(builtin_and_headless_agree_that_a_pause_outlasts_a_suspend_and_that_a_step_with_no_callback_is_over) {
    struct test_child child;
    CHECK_BOTH(check_pause_across_a_suspend, &child);
}

// ---- closing and quitting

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

// ---- the plugins' lifetimes

static char heard[1024];

// What was heard since the last call, which it gives until the next.
static const char *take_heard(void) {
    static char taken[sizeof heard];
    memcpy(taken, heard, sizeof heard);
    memset(heard, 0, sizeof heard);
    return taken;
}

static void hear(const char *what, const char *plugin) {
    CHECK_EQ_UINT(0, core_api->job_get_thread_index()); // the main thread's
    size_t length = strlen(heard);
    snprintf(heard + length, sizeof heard - length, "%s%s ", what, plugin);
}

static void hear_init(void *plugin) {
    hear("init", plugin);
}

static uint64_t frames_heard;

static void hear_frame(void *plugin) {
    hear("frame", plugin);
    frames_heard++;
}

static void hear_between_updates(void *plugin, uint64_t updates_run) {
    char plugin_and_updates[32];
    snprintf(plugin_and_updates, sizeof plugin_and_updates, "%s:%u", (const char *)plugin, (unsigned)updates_run);
    hear("between", plugin_and_updates);
}

static void hear_suspend(void *plugin) {
    hear("suspend", plugin);
}

static void hear_resume(void *plugin) {
    hear("resume", plugin);
}

static void hear_shutdown(void *plugin) {
    hear("shutdown", plugin);
}

static void hear_queued_work(void *) {
    hear("queued", "");
}

static void register_two_lifetimes(void) {
    static const cog_plugin_lifetime hearing_lifetime = {
        hear_init, hear_frame, hear_between_updates, hear_suspend, hear_resume, hear_shutdown,
    };
    cog_plugin_register_lifetime(&hearing_lifetime, "1");
    cog_plugin_register_lifetime(&hearing_lifetime, "2");
}

static void check_lifetimes(void) {
    CHECK_EQ_STR("init1 init2 ", take_heard());
    platform_api->loop_queue(hear_queued_work, nullptr, 0);
    step();
    CHECK_EQ_STR("queued frame1 frame2 between1:1 between2:1 ", take_heard());
    platform_api->test_window_minimize(true);
    for (int i = 0; i < 2; i++) step();
    CHECK_EQ_STR("frame1 frame2 between1:2 between2:2 frame1 frame2 between1:3 between2:3 ", take_heard());
    platform_api->test_app_suspend();
    CHECK_EQ_STR("", take_heard());
    step();
    CHECK_EQ_STR("frame1 frame2 suspend2 suspend1 ", take_heard());
    for (int i = 0; i < 2; i++) step();
    CHECK_EQ_STR("", take_heard());
    platform_api->test_app_resume();
    CHECK_EQ_STR("resume1 resume2 ", take_heard());
    step();
    // The suspend's last update was the fourth.
    CHECK_EQ_STR("frame1 frame2 between1:5 between2:5 ", take_heard());
}

static void run_with_lifetimes_on(void (*register_platform)(void)) {
    register_two_lifetimes();
    run_on(register_platform, check_lifetimes);
    CHECK_EQ_STR("shutdown2 shutdown1 ", take_heard());
}

TEST_CHILD(on_builtin_check_lifetimes) {
    run_with_lifetimes_on(cog_platform_builtin_register);
}

TEST_CHILD(on_headless_check_lifetimes) {
    run_with_lifetimes_on(cog_platform_headless_register);
}

TEST(on_builtin_and_headless_cog_test_run_runs_the_lifetimes_a_frame_and_a_between_updates_a_step_but_not_while_suspended) {
    struct test_child child;
    CHECK_BOTH(check_lifetimes, &child);
}

// The first frame's update takes what was heard before it, and the second's quits.
static char heard_by_first_update[sizeof heard];

static void update_quitting_on_the_second(void *) {
    if (++updates == 1) memcpy(heard_by_first_update, heard, sizeof heard);
    if (updates == 2) platform_api->quit();
}

static void quit_with_lifetimes_on(void (*register_platform)(void)) {
    cog_core_builtin_register();
    register_platform();
    test_get_apis();
    register_two_lifetimes();
    platform_api->on_update(update_quitting_on_the_second, nullptr);
    cog_run();
    CHECK_EQ_STR("init1 init2 frame1 frame2 between1:0 between2:0 ", heard_by_first_update);
    CHECK_EQ_UINT(2 * platform_api->loop_frames(), frames_heard);
    CHECK(!platform_api->is_test_without_audio());
    static const char last[] = "shutdown2 shutdown1 ";
    CHECK(strlen(heard) > strlen(last));
    CHECK_EQ_STR(last, heard + strlen(heard) - strlen(last));
}

TEST_CHILD(on_builtin_quit_with_lifetimes) {
    quit_with_lifetimes_on(cog_platform_builtin_register);
}

TEST_CHILD(on_headless_quit_with_lifetimes) {
    quit_with_lifetimes_on(cog_platform_headless_register);
}

TEST(on_builtin_and_headless_cog_run_runs_init_before_the_first_frame_frame_at_each_and_shutdown_last) {
    SKIP_QUITTING_ON_IOS();
    struct test_child child;
    CHECK_BOTH(quit_with_lifetimes, &child);
}

// ---- whether the test asked for no audio device

static bool without_audio_at_init;

static void read_without_audio(void *) {
    without_audio_at_init = platform_api->is_test_without_audio();
}

static int body_empty(void *) {
    return 0;
}

static void run_asking_for_no_audio_on(void (*register_platform)(void), bool no_audio) {
    cog_core_builtin_register();
    register_platform();
    test_get_apis();
    cog_plugin_register_lifetime(&(cog_plugin_lifetime){.init = read_without_audio}, nullptr);
    CHECK(!platform_api->is_test_without_audio());
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = no_audio}, body_empty, nullptr));
    CHECK_EQ_INT(no_audio, without_audio_at_init);
}

TEST_CHILD(on_builtin_ask_for_no_audio) {
    run_asking_for_no_audio_on(cog_platform_builtin_register, true);
}

TEST_CHILD(on_headless_ask_for_no_audio) {
    run_asking_for_no_audio_on(cog_platform_headless_register, true);
}

TEST_CHILD(on_builtin_ask_for_audio) {
    run_asking_for_no_audio_on(cog_platform_builtin_register, false);
}

TEST_CHILD(on_headless_ask_for_audio) {
    run_asking_for_no_audio_on(cog_platform_headless_register, false);
}

TEST(on_builtin_and_headless_a_plugin_s_init_reads_whether_the_test_asked_for_no_audio) {
    struct test_child child;
    CHECK_BOTH(ask_for_no_audio, &child);
    CHECK_BOTH(ask_for_audio, &child);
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
    platform_api->test_gamepad_connect(1, COG_GAMEPAD_FAMILY_PLAYSTATION);
    platform_api->test_gamepad_button_down(1, COG_GAMEPAD_SOUTH);
    platform_api->test_gamepad_axis(1, COG_GAMEPAD_LEFT_X, -0.5f);
    step();
    CHECK(platform_api->is_key_pressed(COG_KEY_A) && platform_api->is_key_repeated(COG_KEY_A));
    CHECK_EQ_STR("A", text_input_api->get_text_input());
    CHECK_EQ_STR("né", text_input_api->get_text_composition().text);
    CHECK(platform_api->is_mouse_button_pressed(COG_MOUSE_RIGHT) && platform_api->is_mouse_button_down(COG_MOUSE_LEFT));
    CHECK_EQ_FLOAT(41, platform_api->get_mouse_position().y, 0);
    CHECK(platform_api->is_gamepad_button_pressed(1, COG_GAMEPAD_SOUTH));
    CHECK_EQ_FLOAT(-0.5, platform_api->gamepad_get_axis(1, COG_GAMEPAD_LEFT_X), 0);
    CHECK_EQ_STR("", platform_api->gamepad_get_name(1));
    CHECK_EQ_INT(COG_GAMEPAD_FAMILY_PLAYSTATION, platform_api->gamepad_get_family(1));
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
    cog_file file = fs_api->read("no such file");
    while (fs_api->poll(file) == COG_FILE_PENDING) step();
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, fs_api->poll(file));
    fs_api->close(file);

    cog_platform_info info = platform_api->get_platform_info();
    CHECK_EQ_STR("", info.gpu_vendor);
    CHECK_EQ_STR("", info.gpu_name);
    printf("%d %s %s %s %s %s %u %llu %s\n", info.platform, info.os_name, info.os_version, info.device_vendor,
           info.device_name, info.cpu_name, info.cpu_cores, (unsigned long long)info.ram_total, locale_api->get_language());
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
    text_input_api->set_text_input((cog_text_input)99);
    platform_api->set_update_rate(-1, 0);
    browser_api->open_url(nullptr, 0);
    browser_api->open_url("", 0);
    browser_api->open_url("C:\\Windows", 0);
    platform_api->vibrate(2, 1);
    platform_api->vibrate(1, INFINITY);
    fs_api->read("../up");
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
    CHECK(strstr(child.output, "ERROR: browser_api->open_url: url \"C:\\Windows\" has no scheme, such as https:\n"));
    CHECK(strstr(child.output, "ERROR: platform_api->vibrate: strength is 2, not from 0 to 1\n"));
}
