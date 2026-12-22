// Text input on macOS: asked from the update and applied at the next frame, the content view the window's first
// responder only while it is on; the content view's NSTextInputClient calls committing text without its controls,
// giving the composition with its selection, applying a replacement range as one Backspace and answering the
// candidate area's caret as the first rect; turning it off committing a composition and discarding it only where one is
// marked; keys read while text is marked withheld; and real key events posted to the application's queue, typing
// while it is on and read as keys only while it is off (api.md, Input; architecture.md, Input). cog_test_run runs once
// per process, so each engine test runs its body in a child.
//
// Posting keys acts on the whole machine as the user's own would, so those tests run only on CI's disposable runner,
// where GITHUB_ACTIONS is "true"; a key made and read at once, never posted, runs everywhere.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "input_events.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

// Every test here reads AppKit's NSTextInputClient or posts AppKit's key events: macOS's own translation, which
// Windows' tests check in win32_keys_tests.c and Linux's in compose_tests.c, ibus_tests.c and x11_keys_tests.c;
// input_tests.c injects text through cog/test.h on every system.

#if TARGET_OS_OSX

#include <Carbon/Carbon.h>

// A fake surface, so these tests make no GPU device.
static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

// Text input asked by the next update, from its job's thread: -1 for nothing.
static int ask = -1;
static uint32_t asked_on_thread;

static void update(void *) {
    if (ask < 0) return;
    text_input_api->set_text_input(ask ? COG_TEXT_INPUT_TEXT : COG_TEXT_INPUT_OFF);
    asked_on_thread = core_api->job_get_thread_index();
    ask = -1;
}

static int run_windowed(cog_test_fn body) {
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    platform_api->on_update(update, nullptr);
    return cog_test_run(&(cog_test_desc){.size = {320, 240}}, body, nullptr);
}

// Text input asked through the update, then the step that applies it.
static void turn(bool enabled) {
    ask = enabled;
    platform_api->test_step();
    platform_api->test_step();
}

// The text the last update read.
static void copy_text(char out[64]) {
    snprintf(out, 64, "%s", text_input_api->get_text_input());
}

// Asked from the update, applied at the next frame.

static bool responds[6];

static int body_asking_from_the_update(void *) {
    platform_api->test_step();
    responds[0] = cog_macos_text_view_responds();
    ask = true;
    platform_api->test_step();
    responds[1] = cog_macos_text_view_responds();
    platform_api->test_step();
    responds[2] = cog_macos_text_view_responds();
    ask = false;
    platform_api->test_step();
    responds[3] = cog_macos_text_view_responds();
    platform_api->test_step();
    responds[4] = cog_macos_text_view_responds();
    text_input_api->set_text_input(COG_TEXT_INPUT_TEXT);
    text_input_api->set_text_input(COG_TEXT_INPUT_OFF);
    platform_api->test_step();
    responds[5] = cog_macos_text_view_responds();
    return 0;
}

TEST_CHILD(asks_from_the_update) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_asking_from_the_update));
    if (core_api->job_get_worker_count()) CHECK(asked_on_thread != 0);
    CHECK(!responds[0]);
    CHECK(!responds[1]);
    CHECK(responds[2]);
    CHECK(responds[3]);
    CHECK(!responds[4]);
    CHECK(!responds[5]);
}

TEST(text_input_asked_from_the_update_applies_at_the_next_frame_the_view_first_responder_only_while_it_is_on) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(asks_from_the_update, &child);
    check_child(&child);
}

// The client's calls, as the text input system makes them: control characters dropped by the shared input code, the
// function keys' by the client.

static char committed[5][64];
static bool marked[3];

static int body_calling_the_client(void *) {
    turn(true);
    cog_macos_insert_text("a", false);
    cog_macos_insert_text("é", true);
    cog_macos_insert_text("\x01\t\r\x1b\x7f\xc2\x85\xef\x9c\x84\xef\x9f\xbf", false); // controls, U+F704, U+F7FF
    cog_macos_insert_text("漢😀\xef\xa3\xbf", false); // U+F8FF, the Apple logo
    platform_api->test_step();
    copy_text(committed[0]);
    cog_macos_mark_text("かん", 2, 0);
    marked[0] = cog_macos_has_marked_text();
    platform_api->test_step();
    copy_text(committed[1]);
    cog_macos_unmark_text();
    marked[1] = cog_macos_has_marked_text();
    platform_api->test_step();
    copy_text(committed[2]);
    cog_macos_mark_text("x", 1, 0);
    cog_macos_insert_text("y", false);
    marked[2] = cog_macos_has_marked_text();
    platform_api->test_step();
    copy_text(committed[3]);
    turn(false);
    cog_macos_insert_text("z", false);
    cog_macos_mark_text("z", 1, 0);
    platform_api->test_step();
    copy_text(committed[4]);
    return 0;
}

TEST_CHILD(calls_the_client) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_calling_the_client));
    CHECK_EQ_STR("aé漢😀\xef\xa3\xbf", committed[0]);
    CHECK(marked[0]);
    CHECK_EQ_STR("", committed[1]);
    CHECK(!marked[1]);
    CHECK_EQ_STR("かん", committed[2]);
    CHECK(!marked[2]);
    CHECK_EQ_STR("y", committed[3]);
    CHECK_EQ_STR("", committed[4]);
}

TEST(committed_text_reads_without_controls_or_function_keys_a_composition_only_once_committed_and_nothing_while_off) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(calls_the_client, &child);
    check_child(&child);
}

// Turning text input off with nothing marked makes no call into the input context, which in a window that is not key
// held the main thread for seconds on a fresh runner; with a composition marked, one, after committing it.

static uint32_t discards[2];
static bool marked_after, responds_after;
static char committed_off[64], composition_off[64];

static int body_turning_off(void *) {
    turn(true);
    turn(false);
    discards[0] = cog_macos_marked_text_discards();
    turn(true);
    cog_macos_mark_text("かん", 2, 0);
    turn(false);
    discards[1] = cog_macos_marked_text_discards();
    marked_after = cog_macos_has_marked_text();
    responds_after = cog_macos_text_view_responds();
    copy_text(committed_off);
    snprintf(composition_off, sizeof composition_off, "%s", text_input_api->get_text_composition().text);
    return 0;
}

TEST_CHILD(turns_off) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_turning_off));
    CHECK_EQ_UINT(0, discards[0]);
    CHECK_EQ_UINT(1, discards[1]);
    CHECK(!marked_after);
    CHECK(!responds_after);
    CHECK_EQ_STR("かん", committed_off);
    CHECK_EQ_STR("", composition_off);
}

TEST(turning_text_input_off_commits_the_marked_text_and_discards_it_only_where_some_is_marked) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(turns_off, &child);
    check_child(&child);
}

// The composition from setMarkedText:, its selection from UTF-16 units to UTF-8 bytes, clamped and moved out of a
// surrogate pair; a commit listed before the composition's end.

static char composition_events[4][256];
static cog_text_composition compositions[4];
static char composition_texts[4][64];

static void read_composition(int at) {
    describe_input_events(composition_events[at], sizeof composition_events[at]);
    compositions[at] = text_input_api->get_text_composition();
    snprintf(composition_texts[at], sizeof composition_texts[at], "%s", compositions[at].text);
}

static int body_composing(void *) {
    turn(true);
    cog_macos_mark_text("かん", 1, 1);
    platform_api->test_step();
    read_composition(0);
    cog_macos_mark_text("漢😀", 1, 1); // its range ends inside 😀's surrogate pair
    platform_api->test_step();
    read_composition(1);
    cog_macos_mark_text("ab", 10, 0);
    platform_api->test_step();
    read_composition(2);
    cog_macos_insert_text("漢", true);
    platform_api->test_step();
    read_composition(3);
    return 0;
}

TEST_CHILD(marks_text) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_composing));
    CHECK_EQ_STR("composition \"かん\" 3-6", composition_events[0]);
    CHECK_EQ_STR("かん", composition_texts[0]);
    CHECK_EQ_UINT(3, compositions[0].selection_start);
    CHECK_EQ_UINT(6, compositions[0].selection_end);
    CHECK_EQ_STR("composition \"漢😀\" 3-3", composition_events[1]);
    CHECK_EQ_STR("composition \"ab\" 2-2", composition_events[2]);
    CHECK_EQ_STR("text \"漢\" | composition \"\" 0-0", composition_events[3]);
    CHECK_EQ_STR("", composition_texts[3]);
}

TEST(marked_text_gives_the_composition_with_its_selection_in_utf8_bytes_and_a_commit_ends_it) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(marks_text, &child);
    check_child(&child);
}

// The accent picker a held key opens replaces the letter typed with a replacement range: one Backspace before the new
// text, so a field applying the events in order keeps one letter.

static char replaced_events[256];
static char replaced_field[64];

static int body_replacing(void *) {
    turn(true);
    cog_macos_insert_text("e", false);
    cog_macos_replace_text("é", false, 0, 1);
    platform_api->test_step();
    describe_input_events(replaced_events, sizeof replaced_events);
    uint32_t count = 0;
    const cog_input_event *events = platform_api->get_input_events(&count);
    size_t length = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (events[i].kind == COG_INPUT_TEXT) {
            length += (size_t)snprintf(replaced_field + length, sizeof replaced_field - length, "%s", events[i].text);
        } else if (events[i].kind == COG_INPUT_KEY_PRESS && events[i].key == COG_KEY_BACKSPACE) {
            while (length && ((unsigned char)replaced_field[length - 1] & 0xC0) == 0x80) length--;
            if (length) length--;
            replaced_field[length] = 0;
        }
    }
    return 0;
}

TEST_CHILD(replaces_a_letter) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_replacing));
    CHECK_EQ_STR("text \"e\" | key-press Backspace | key-release Backspace | text \"é\"", replaced_events);
    CHECK_EQ_STR("é", replaced_field);
}

TEST(a_replacement_range_is_one_backspace_before_the_new_text_so_the_accent_picker_leaves_one_letter) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(replaces_a_letter, &child);
    check_child(&child);
}

// firstRectForCharacterRange: answers the candidate area's caret, the height of its line, on the screen.

static double first_rect[4], content[4];
static float scale;

static int body_placing(void *) {
    turn(true);
    text_input_api->set_text_input_area((cog_rect){40, 60, 100, 20}, 12);
    platform_api->test_step();
    cog_macos_first_rect(first_rect);
    cog_macos_content_on_screen(content);
    scale = platform_api->get_window_scale();
    return 0;
}

TEST_CHILD(places_candidates) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_placing));
    CHECK_EQ_FLOAT(content[0] + 52 / scale, first_rect[0], 1e-6);
    CHECK_EQ_FLOAT(content[1] + content[3] - 80 / scale, first_rect[1], 1e-6);
    CHECK_EQ_FLOAT(0, first_rect[2], 1e-6);
    CHECK_EQ_FLOAT(20 / scale, first_rect[3], 1e-6);
}

TEST(the_first_rect_is_the_candidate_areas_caret_on_the_screen) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(places_candidates, &child);
    check_child(&child);
}

// A key read while text is marked is the input method's, withheld; one that types nothing outside a composition, an
// arrow, is read. The keys are made and read as the pump reads them, never posted.

static char withheld_events[2][256];
static bool letter_pressed, enter_pressed, left_pressed;

static int body_withholding(void *) {
    turn(true);
    cog_macos_mark_text("かん", 2, 0);
    cog_macos_read_made_key(COG_MACOS_KEY_DOWN, kVK_Return, "\r");
    cog_macos_read_made_key(COG_MACOS_KEY_UP, kVK_Return, "\r");
    cog_macos_mark_text("か", 1, 0);
    cog_macos_read_made_key(COG_MACOS_KEY_DOWN, kVK_ANSI_A, "a");
    platform_api->test_step();
    describe_input_events(withheld_events[0], sizeof withheld_events[0]);
    enter_pressed = platform_api->is_key_pressed(COG_KEY_ENTER);
    letter_pressed = platform_api->is_key_pressed(COG_KEY_A);
    cog_macos_read_made_key(COG_MACOS_KEY_UP, kVK_ANSI_A, "a");
    cog_macos_unmark_text();
    cog_macos_read_made_key(COG_MACOS_KEY_DOWN, kVK_LeftArrow, "\xef\x9c\x82"); // NSLeftArrowFunctionKey
    platform_api->test_step();
    describe_input_events(withheld_events[1], sizeof withheld_events[1]);
    left_pressed = platform_api->is_key_pressed(COG_KEY_LEFT);
    return 0;
}

TEST_CHILD(withholds_keys) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_withholding));
    CHECK(!enter_pressed);
    CHECK(!letter_pressed);
    CHECK(!strstr(withheld_events[0], "key-press"));
    CHECK(left_pressed);
    CHECK(strstr(withheld_events[1], "key-press Left"));
}

TEST(a_key_read_while_text_is_marked_is_withheld_and_one_that_types_nothing_is_read) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(withholds_keys, &child);
    check_child(&child);
}

// Posted events.

#define SKIP_UNLESS_POSTING()                                                                                          \
    do {                                                                                                               \
        SKIP_WITHOUT_WINDOW_SERVER();                                                                                  \
        if (!on_github_actions()) SKIP("posts key events, which only CI's disposable runner may");                    \
    } while (0)

// What a key read, as words.
static void describe(char out[48], cog_key key) {
    snprintf(out, 48, "%s%s%s", platform_api->is_key_down(key) ? "down " : "", platform_api->is_key_pressed(key) ? "pressed " : "",
             platform_api->is_key_released(key) ? "released " : "");
    size_t length = strlen(out);
    if (length) out[length - 1] = 0;
}

// The keys posted, each down and up in one step, with the characters set on their CGEvent: three typing text, then
// Return, Backspace, Tab and the arrows, with the characters AppKit gives them.
typedef struct posted {
    cog_key key;
    uint16_t code;
    const char *typed;
} posted;

static const posted typing[] = {
    {COG_KEY_A, kVK_ANSI_A, "a"},
    {COG_KEY_E, kVK_ANSI_E, "é"},
    {COG_KEY_K, kVK_ANSI_K, "漢"},
};

static const posted controls[] = {
    {COG_KEY_ENTER, kVK_Return, "\r"},
    {COG_KEY_BACKSPACE, kVK_Delete, "\x7f"},
    {COG_KEY_TAB, kVK_Tab, "\t"},
    {COG_KEY_LEFT, kVK_LeftArrow, "\xef\x9c\x82"},  // NSLeftArrowFunctionKey
    {COG_KEY_RIGHT, kVK_RightArrow, "\xef\x9c\x83"}, // NSRightArrowFunctionKey
    {COG_KEY_UP, kVK_UpArrow, "\xef\x9c\x80"},       // NSUpArrowFunctionKey
    {COG_KEY_DOWN, kVK_DownArrow, "\xef\x9c\x81"},   // NSDownArrowFunctionKey
};

constexpr size_t typing_count = sizeof typing / sizeof *typing;
constexpr size_t control_count = sizeof controls / sizeof *controls;

static void post(const posted *keys, size_t count) {
    for (size_t i = 0; i < count; i++) {
        cog_macos_post_key(COG_MACOS_KEY_DOWN, keys[i].code, 0, false, keys[i].typed);
        cog_macos_post_key(COG_MACOS_KEY_UP, keys[i].code, 0, false, keys[i].typed);
    }
}

// What the keys posted and the text read, the step after.
typedef struct reading {
    char typing[typing_count][48], controls[control_count][48];
    char typed[64], typed_by_controls[64];
} reading;

static reading on_reading, off_reading;

static void post_and_read(reading *read) {
    post(typing, typing_count);
    platform_api->test_step();
    copy_text(read->typed);
    for (size_t i = 0; i < typing_count; i++) describe(read->typing[i], typing[i].key);
    post(controls, control_count);
    platform_api->test_step();
    copy_text(read->typed_by_controls);
    for (size_t i = 0; i < control_count; i++) describe(read->controls[i], controls[i].key);
}

static int body_posting(void *) {
    platform_api->test_step();
    post_and_read(&off_reading);
    turn(true);
    post_and_read(&on_reading);
    return 0;
}

TEST_CHILD(posts_keys) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_posting));
    CHECK_EQ_STR("aé漢", on_reading.typed);
    CHECK_EQ_STR("", on_reading.typed_by_controls);
    CHECK_EQ_STR("", off_reading.typed);
    CHECK_EQ_STR("", off_reading.typed_by_controls);
    for (size_t i = 0; i < typing_count; i++) {
        CHECK_EQ_STR("pressed released", on_reading.typing[i]);
        CHECK_EQ_STR("pressed released", off_reading.typing[i]);
    }
    for (size_t i = 0; i < control_count; i++) {
        CHECK_EQ_STR("pressed released", on_reading.controls[i]);
        CHECK_EQ_STR("pressed released", off_reading.controls[i]);
    }
}

TEST(posted_keys_type_their_characters_only_while_text_input_is_on_controls_type_nothing_and_all_read_as_keys) {
    SKIP_UNLESS_POSTING();
    struct test_child child;
    SPAWN(posts_keys, &child);
    check_child(&child);
}

#endif
