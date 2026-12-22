// Headless platform's virtual window under cog_test_run (architecture.md, Headless platform): made at the desc's size
// or raised to the minimum set before, with no resize; its setters taking effect at the next step with their events;
// the display following it; a cursor lock held while it has focus; what only a system answers recorded or ignored; its
// frames rendered into builtin and headless gfx's offscreen target at its size, on the device made again after a loss,
// and nothing rendered without gfx. Each runs in a child composing headless platform in the builtin's place.

#include "cog.h"
#include "gfx_calls.h"
#include "run.h"
#include "test.h"

#include <string.h>

// ---- running a child

static void (*checks)(void);

static int body_checking(void *) {
    checks();
    return 0;
}

// What the window's events told, each update's callbacks before it.
static cog_size resized_to;
static int resizes, focus_losses, focus_gains;

static void note_resize(void *, cog_size size) {
    resized_to = size;
    resizes++;
}

static void note_focus(void *, bool focused) {
    if (focused)
        focus_gains++;
    else
        focus_losses++;
}

static void count_update(void *) {
    updates++;
}

static void compose_core_and_headless_platform(void) {
    cog_plugin_register(COG_CORE_API, cog_core_builtin_plugin);
    cog_plugin_register(COG_PLATFORM_API, cog_platform_headless_plugin);
}

// Runs check as the body by desc on what the child composed, hearing the window's events.
static void run_checking(const cog_test_desc *desc, void (*check)(void)) {
    checks = check;
    platform_api->on_update(count_update, nullptr);
    platform_api->on_window_resize(note_resize, nullptr);
    platform_api->on_window_focus(note_focus, nullptr);
    CHECK_EQ_INT(0, cog_test_run(desc, body_checking, nullptr));
}

// Composes headless platform with neither gfx nor audio, and runs check on it.
static void run_on_headless(const cog_test_desc *desc, void (*check)(void)) {
    compose_core_and_headless_platform();
    test_get_apis();
    run_checking(desc, check);
}

static void step(void) {
    CHECK(platform_api->test_step());
}

static void check_window_size(int32_t w, int32_t h) {
    cog_size size = platform_api->get_window_size(), display = platform_api->get_display_size();
    cog_rect safe_area = platform_api->get_window_safe_area();
    CHECK_EQ_INT(w, size.w);
    CHECK_EQ_INT(h, size.h);
    CHECK_EQ_INT(w, display.w);
    CHECK_EQ_INT(h, display.h);
    CHECK(safe_area.x == 0 && safe_area.y == 0 && safe_area.w == (float)w && safe_area.h == (float)h);
}

// ---- as it is made

static void check_defaults(void) {
    CHECK(!platform_api->is_window_created());
    step();
    CHECK(platform_api->is_window_created());
    check_window_size(1280, 720);
    CHECK_EQ_FLOAT(60, platform_api->get_display_refresh_rate(), 0);
    CHECK_EQ_FLOAT(1, platform_api->get_window_scale(), 0);
    CHECK(platform_api->has_window_focus());
    CHECK(!platform_api->is_window_minimized());
    CHECK(!platform_api->is_window_fullscreen());
    CHECK_EQ_FLOAT(0, platform_api->get_window_keyboard_area().h, 0);
    step();
    CHECK_EQ_INT(0, resizes + focus_gains + focus_losses);
    CHECK_EQ_UINT(2, updates);
}

TEST_CHILD(makes_the_window_at_the_default_size) {
    run_on_headless(&(cog_test_desc){}, check_defaults);
}

TEST(the_virtual_window_is_made_at_1280_by_720_focused_at_scale_1_on_a_display_of_its_size_at_60_hz) {
    struct test_child child;
    SPAWN(makes_the_window_at_the_default_size, &child);
    check_child(&child);
}

static void check_the_minimum_size(void) {
    step();
    check_window_size(640, 480);
    CHECK_EQ_INT(0, resizes);
}

static void run_with_a_minimum_size(bool offscreen) {
    compose_core_and_headless_platform();
    test_get_apis();
    platform_api->set_window_min_size((cog_size){640, 100});
    run_checking(&(cog_test_desc){.size = {320, 480}, .offscreen = offscreen}, check_the_minimum_size);
}

TEST_CHILD(makes_the_window_at_the_minimum_size) {
    run_with_a_minimum_size(false);
}

TEST_CHILD(makes_the_window_at_the_minimum_size_offscreen) {
    run_with_a_minimum_size(true);
}

TEST(the_virtual_window_is_made_at_the_desc_s_size_raised_to_the_minimum_with_no_resize_offscreen_or_not) {
    struct test_child child;
    SPAWN(makes_the_window_at_the_minimum_size, &child);
    check_child(&child);
    SPAWN(makes_the_window_at_the_minimum_size_offscreen, &child);
    check_child(&child);
}

// ---- its setters

static void check_resize(int count, int32_t w, int32_t h) {
    CHECK_EQ_INT(count, resizes);
    CHECK_EQ_INT(w, resized_to.w);
    CHECK_EQ_INT(h, resized_to.h);
    check_window_size(w, h);
}

static void check_setters(void) {
    step();
    platform_api->set_window_size((cog_size){800, 600});
    check_window_size(320, 240);
    step();
    check_resize(1, 800, 600);
    // Only what grows the window resizes it.
    platform_api->set_window_min_size((cog_size){400, 700});
    step();
    check_resize(2, 800, 700);
    platform_api->set_window_size((cog_size){300, 300});
    step();
    check_resize(3, 400, 700);
    platform_api->set_window_size((cog_size){300, 300});
    step();
    CHECK_EQ_INT(3, resizes);

    // A size set in fullscreen waits for its end.
    platform_api->set_window_fullscreen(true);
    CHECK(!platform_api->is_window_fullscreen());
    step();
    CHECK(platform_api->is_window_fullscreen());
    platform_api->set_window_size((cog_size){900, 900});
    step();
    CHECK_EQ_INT(3, resizes);
    platform_api->set_window_fullscreen(false);
    step();
    CHECK(!platform_api->is_window_fullscreen());
    check_resize(4, 900, 900);

    // A minimum set in fullscreen waits too.
    platform_api->set_window_fullscreen(true);
    platform_api->set_window_min_size((cog_size){950, 700});
    step();
    CHECK_EQ_INT(4, resizes);
    platform_api->set_window_fullscreen(false);
    step();
    check_resize(5, 950, 900);

    // What a test injects, below the minimum too, stays through setters of anything else.
    platform_api->test_window_resize((cog_size){320, 200});
    platform_api->test_window_scale(2);
    platform_api->test_window_safe_area((cog_rect){10, 20, 300, 160});
    step();
    platform_api->set_cursor(COG_CURSOR_HAND);
    platform_api->set_window_title("a title");
    platform_api->set_window_resizable(false);
    platform_api->set_window_orientation(COG_ORIENTATION_PORTRAIT);
    step();
    CHECK_EQ_INT(6, resizes);
    CHECK_EQ_INT(320, platform_api->get_window_size().w);
    CHECK_EQ_INT(320, platform_api->get_display_size().w);
    CHECK_EQ_FLOAT(2, platform_api->get_window_scale(), 0);
    CHECK_EQ_FLOAT(20, platform_api->get_window_safe_area().y, 0);
}

TEST_CHILD(sets_the_window) {
    run_on_headless(&(cog_test_desc){.size = {320, 240}}, check_setters);
}

TEST(the_virtual_window_takes_its_size_minimum_size_and_fullscreen_at_the_next_step_with_a_resize_for_each_new_size) {
    struct test_child child;
    SPAWN(sets_the_window, &child);
    check_child(&child);
}

// ---- the cursor's lock

static void check_lock(void) {
    platform_api->set_cursor_locked(true);
    CHECK(!platform_api->is_cursor_locked());
    for (int i = 0; i < 3; i++) {
        step();
        CHECK(platform_api->is_cursor_locked());
    }
    platform_api->set_cursor_locked(false);
    step();
    CHECK(!platform_api->is_cursor_locked());

    // A focus loss lets it go for good; one asked without focus waits for it.
    platform_api->set_cursor_locked(true);
    step();
    platform_api->test_window_focus(false);
    step();
    CHECK(!platform_api->is_cursor_locked());
    CHECK_EQ_INT(1, focus_losses);
    platform_api->test_window_focus(true);
    step();
    CHECK(!platform_api->is_cursor_locked());
    CHECK_EQ_INT(1, focus_gains);
    platform_api->test_window_focus(false);
    platform_api->set_cursor_locked(true);
    step();
    CHECK(!platform_api->is_cursor_locked());
    platform_api->test_window_focus(true);
    step();
    CHECK(platform_api->is_cursor_locked());
}

TEST_CHILD(locks_the_cursor) {
    run_on_headless(&(cog_test_desc){}, check_lock);
}

TEST(a_cursor_lock_reads_locked_from_the_next_step_until_the_game_or_an_injected_focus_loss_lets_it_go) {
    struct test_child child;
    SPAWN(locks_the_cursor, &child);
    check_child(&child);
}

// ---- requests to the system

static void check_requests(void) {
    platform_api->set_cursor(COG_CURSOR_HAND);
    CHECK_EQ_INT(COG_CURSOR_HAND, platform_api->get_cursor());
    platform_api->set_cursor_visible(false);
    platform_api->set_text_input(COG_TEXT_INPUT_EMAIL);
    platform_api->set_text_input_area((cog_rect){1, 2, 3, 4}, 1);
    // A scheme no program answers, were it asked.
    platform_api->open_url("cog-test:nothing");
    platform_api->vibrate(1, 1);
    platform_api->set_keep_awake(false);
    platform_api->set_keep_awake(true);
    platform_api->test_gamepad_connect(2);
    platform_api->gamepad_rumble(2, 1, 1, 1);
    step();
    CHECK(platform_api->is_gamepad_connected(2));
    CHECK_EQ_STR("", platform_api->gamepad_get_name(2));
    CHECK_EQ_STR("Q", platform_api->key_get_label(COG_KEY_Q));
    CHECK_EQ_STR("", platform_api->get_text_input());
    step();
    CHECK_EQ_INT(0, resizes + focus_gains + focus_losses);
}

TEST_CHILD(asks_the_system) {
    run_on_headless(&(cog_test_desc){}, check_requests);
}

TEST(requests_to_the_system_are_recorded_or_do_nothing_with_no_error) {
    struct test_child child;
    SPAWN(asks_the_system, &child);
    check_child(&child);
}

// ---- rendering

static uint64_t renders;
static cog_size rendered_size;

static void render_clearing(void *, cog_gfx_texture target) {
    renders++;
    rendered_size = gfx_api->texture_get_size(target);
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target}});
    gfx_api->pass_end();
}

static void check_rendered(uint64_t count, int32_t w, int32_t h) {
    CHECK_EQ_UINT(count, renders);
    CHECK_EQ_INT(w, rendered_size.w);
    CHECK_EQ_INT(h, rendered_size.h);
}

static void check_frames(void) {
    CHECK(gfx_api->has_device());
    for (uint64_t i = 1; i <= 3; i++) {
        step();
        check_rendered(i, 64, 32);
    }
    platform_api->set_window_size((cog_size){48, 96});
    step();
    check_rendered(4, 48, 96);
    platform_api->test_window_minimize(true);
    step();
    CHECK_EQ_UINT(4, renders);
    platform_api->test_window_minimize(false);

    // A loss reaches gfx, whose frames render again once it has its device back, some frames later on the web.
    platform_api->test_lose_device();
    CHECK_EQ_INT(1, TEST_GFX_CALLS(lose_device));
    while (renders < 6) step();
    check_rendered(6, 48, 96);
    CHECK_EQ_INT(1, TEST_GFX_CALLS(open_offscreen));
}

// The gfx constructor makes beneath the counting wrapper, whatever desc says of offscreen.
static void run_rendering(cog_plugin_constructor constructor, bool offscreen) {
    compose_core_and_headless_platform();
    cog_plugin_register(COG_GFX_API, constructor);
    cog_plugin_register(COG_GFX_API, test_gfx_calls_gfx);
    test_get_apis();
    platform_api->on_render(render_clearing, nullptr);
    run_checking(&(cog_test_desc){.size = {64, 32}, .offscreen = offscreen}, check_frames);
}

TEST_CHILD(renders_with_builtin_gfx) {
    run_rendering(cog_gfx_builtin_plugin, false);
}

TEST_CHILD(renders_with_builtin_gfx_asked_offscreen) {
    run_rendering(cog_gfx_builtin_plugin, true);
}

TEST_CHILD(renders_with_headless_gfx) {
    run_rendering(cog_gfx_headless_plugin, false);
}

TEST(each_step_renders_into_builtin_gfx_s_offscreen_target_at_the_virtual_window_s_size_through_a_device_loss) {
    struct test_child child;
    SPAWN(renders_with_builtin_gfx, &child);
    CHECK_EQ_INT(0, child.exit_code);
    SPAWN(renders_with_builtin_gfx_asked_offscreen, &child);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST(each_step_renders_into_headless_gfx_s_offscreen_target_at_the_virtual_window_s_size_through_a_device_loss) {
    struct test_child child;
    SPAWN(renders_with_headless_gfx, &child);
    CHECK_EQ_INT(0, child.exit_code);
}

static void count_render(void *, cog_gfx_texture) {
    renders++;
}

static void check_nothing_renders(void) {
    for (int i = 0; i < 3; i++) step();
    platform_api->test_lose_device();
    step();
    CHECK(platform_api->is_window_created());
    CHECK_EQ_UINT(0, renders);
}

TEST_CHILD(renders_without_gfx) {
    compose_core_and_headless_platform();
    test_get_apis();
    platform_api->on_render(count_render, nullptr);
    run_checking(&(cog_test_desc){}, check_nothing_renders);
}

TEST(without_gfx_the_virtual_window_is_made_and_nothing_renders) {
    struct test_child child;
    SPAWN(renders_without_gfx, &child);
    check_child(&child);
}
