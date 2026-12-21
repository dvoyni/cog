// The safe area and the keyboard's area on Android through platform's private header: the insets CogActivity's
// listener tells and the window's size reported give the window less the deeper inset at each edge, and the strip the
// keyboard's inset covers at the bottom, and insets told for other sizes wait for one of theirs (architecture.md,
// Window). Each runs in a child, since the window's state and the insets told last a process. What the listener tells
// on a phone, and a turn's resize and safe area in one update, are checked by hand in an APK.

#include "platform/builtin/platform.h"
#include "run.h"
#include "test.h"

#if defined(__ANDROID__)

static void report_window(cog_size size) {
    cog_window_state state = *cog_window_reported();
    state.size = size;
    cog_window_report(&state);
}

static void check_rect(cog_rect expected, cog_rect area) {
    CHECK_EQ_FLOAT(expected.x, area.x, 0);
    CHECK_EQ_FLOAT(expected.y, area.y, 0);
    CHECK_EQ_FLOAT(expected.w, area.w, 0);
    CHECK_EQ_FLOAT(expected.h, area.h, 0);
}

static void check_safe_area(cog_rect expected) {
    check_rect(expected, cog_window_reported()->safe_area);
}

static void check_keyboard_area(cog_rect expected) {
    check_rect(expected, cog_window_reported()->keyboard_area);
}

constexpr cog_size portrait = {1080, 2400};
constexpr cog_size landscape = {2400, 1080};

// A phone's portrait insets: a cutout at the top, under a deeper status bar on one side and a shallower one elsewhere,
// and the navigation bar at the bottom.
static const cog_android_insets portrait_insets = {
    .cutout = {.left = 4, .top = 90, .right = 0, .bottom = 0},
    .bars = {.left = 0, .top = 70, .right = 6, .bottom = 120},
    .window_size = portrait,
};

static const cog_android_insets landscape_insets = {
    .cutout = {.left = 90},
    .bars = {.top = 70, .right = 120},
    .window_size = landscape,
};

TEST_CHILD(android_insets_deeper_edge) {
    cog_plugin_register_builtins();
    test_get_apis();
    report_window(portrait);
    cog_android_insets_told(&portrait_insets);
    cog_android_report_insets();
    check_safe_area((cog_rect){4, 90, 1080 - 4 - 6, 2400 - 90 - 120});
}

TEST(android_insets_and_the_window_size_they_are_for_give_the_window_less_the_deeper_inset_at_each_edge) {
    struct test_child child;
    SPAWN(android_insets_deeper_edge, &child);
    check_child(&child);
}

static void count_resize(void *payload, cog_size) {
    (*(uint32_t *)payload)++;
}

TEST_CHILD(android_insets_wait_for_their_size) {
    cog_plugin_register_builtins();
    test_get_apis();
    report_window(portrait);
    cog_android_insets_told(&portrait_insets);
    cog_android_report_insets();
    // A turn: Android tells the insets for the turned window first, then its size.
    cog_android_insets_told(&landscape_insets);
    cog_android_report_insets();
    check_safe_area((cog_rect){4, 90, 1070, 2190});
    report_window(landscape);
    cog_android_report_insets();
    check_safe_area((cog_rect){90, 70, 2400 - 90 - 120, 1080 - 70});
    // One resize, which the update taking it reads with the safe area.
    uint32_t resizes = 0;
    platform_api->on_window_resize(count_resize, &resizes);
    cog_events_take();
    cog_events_deliver();
    CHECK_EQ_UINT(1, resizes);
}

TEST(android_insets_told_for_another_size_wait_for_a_report_of_theirs) {
    struct test_child child;
    SPAWN(android_insets_wait_for_their_size, &child);
    check_child(&child);
}

TEST_CHILD(android_insets_laid_out) {
    cog_plugin_register_builtins();
    test_get_apis();
    // A window kept off the cutout, smaller than its metrics: its insets fit once the view's layout tells its size.
    cog_size letterboxed = {1080, 2310};
    report_window(letterboxed);
    cog_android_insets told = {.bars = {.bottom = 120}, .window_size = portrait};
    cog_android_insets_told(&told);
    cog_android_report_insets();
    check_safe_area((cog_rect){0, 0, 1080, 2310});
    told.laid_out_size = letterboxed;
    cog_android_insets_told(&told);
    cog_android_report_insets();
    check_safe_area((cog_rect){0, 0, 1080, 2310 - 120});
    // A turn whose layout passes through a size of its own still fits the window's metrics.
    told = landscape_insets;
    cog_android_insets_told(&told);
    told.laid_out_size = (cog_size){1080, 1080};
    cog_android_insets_told(&told);
    report_window(landscape);
    cog_android_report_insets();
    check_safe_area((cog_rect){90, 70, 2400 - 90 - 120, 1080 - 70});
}

TEST(android_insets_fit_the_size_the_view_was_laid_out_at_as_well_as_the_window_metrics) {
    struct test_child child;
    SPAWN(android_insets_laid_out, &child);
    check_child(&child);
}

TEST_CHILD(android_insets_without_size) {
    cog_plugin_register_builtins();
    test_get_apis();
    report_window(landscape);
    cog_android_insets_told(&(cog_android_insets){.cutout = {.left = 90}, .bars = {.top = 70, .right = 120}});
    cog_android_report_insets();
    check_safe_area((cog_rect){90, 70, 2190, 1010});
    report_window(portrait);
    cog_android_report_insets();
    check_safe_area((cog_rect){90, 70, 1080 - 90 - 120, 2400 - 70});
}

TEST(android_insets_told_with_no_size_as_at_api_29_fit_any_size) {
    struct test_child child;
    SPAWN(android_insets_without_size, &child);
    check_child(&child);
}

TEST_CHILD(android_insets_keyboard) {
    cog_plugin_register_builtins();
    test_get_apis();
    report_window(portrait);
    cog_android_insets told = portrait_insets;
    told.keyboard_bottom = 900;
    cog_android_insets_told(&told);
    cog_android_report_insets();
    check_keyboard_area((cog_rect){0, 2400 - 900, 1080, 900});
    // The safe area never counts it.
    check_safe_area((cog_rect){4, 90, 1080 - 4 - 6, 2400 - 90 - 120});
    // Hidden, it is empty again.
    cog_android_insets_told(&portrait_insets);
    cog_android_report_insets();
    check_keyboard_area((cog_rect){});
    // An inset deeper than the window covers the window alone.
    told.keyboard_bottom = 3000;
    cog_android_insets_told(&told);
    cog_android_report_insets();
    check_keyboard_area((cog_rect){0, 0, 1080, 2400});
}

TEST(android_the_keyboards_inset_gives_the_strip_of_the_window_it_covers_at_the_bottom_apart_from_the_safe_area) {
    struct test_child child;
    SPAWN(android_insets_keyboard, &child);
    check_child(&child);
}

TEST_CHILD(android_insets_keyboard_without_size) {
    cog_plugin_register_builtins();
    test_get_apis();
    // At API 29 the keyboard's inset comes with no size, so it fits any.
    report_window(landscape);
    cog_android_insets_told(&(cog_android_insets){.keyboard_bottom = 500});
    cog_android_report_insets();
    check_keyboard_area((cog_rect){0, 1080 - 500, 2400, 500});
}

TEST(android_the_keyboards_inset_told_with_no_size_as_at_api_29_fits_any_size) {
    struct test_child child;
    SPAWN(android_insets_keyboard_without_size, &child);
    check_child(&child);
}

TEST_CHILD(android_insets_none_told) {
    cog_plugin_register_builtins();
    test_get_apis();
    report_window(portrait);
    cog_android_report_insets();
    check_safe_area((cog_rect){0, 0, 1080, 2400});
    check_keyboard_area((cog_rect){});
}

TEST(android_with_no_insets_told_as_without_cog_activity_the_safe_area_is_the_whole_window_and_no_keyboard_shows) {
    struct test_child child;
    SPAWN(android_insets_none_told, &child);
    check_child(&child);
}

TEST_CHILD(android_insets_before_the_window) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_android_insets_told(&portrait_insets);
    cog_android_report_insets();
    CHECK_EQ_INT(0, cog_window_reported()->size.w);
    // So the window's first report is still its first: no resize.
    report_window(portrait);
    CHECK(!cog_events_recorded());
    cog_android_report_insets();
    check_safe_area((cog_rect){4, 90, 1070, 2190});
}

TEST(android_insets_report_nothing_before_the_window_has_a_size) {
    struct test_child child;
    SPAWN(android_insets_before_the_window, &child);
    check_child(&child);
}

#endif
