// Typed text on Android through CogActivity's field: the edits its natives hand C on the UI thread give Backspace
// presses and typed text, the composition with its selection in bytes, and the keyboard's action key Enter, at the next
// update, in order; text input turned on or off, of each kind, is what the field follows, and the candidate area's
// caret what its input connection sends (api.md, Input; architecture.md, Input, Platform code). The field itself, the
// keyboard and an IME need an app, so they are checked by hand in an APK, since adb shell runs no activity.
// cog_test_run runs once per process, so each engine test runs its body in a child.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "input_events.h"
#include "run.h"
#include "test.h"

#if defined(__ANDROID__)

#include <pthread.h>
#include <stdio.h>
#include <string.h>

// What one update read of Backspace, Enter and the text typed.
typedef struct reading {
    char backspace[32], enter[32];
    char text[64];
} reading;

constexpr uint32_t most_readings = 4;
static reading readings[most_readings];
static uint32_t updates_read;

static void describe(char *words, size_t size, cog_key key) {
    snprintf(words, size, "%s%s%s", platform_api->is_key_down(key) ? "down " : "", platform_api->is_key_pressed(key) ? "pressed " : "",
             platform_api->is_key_released(key) ? "released " : "");
    size_t length = strlen(words);
    if (length) words[length - 1] = 0;
}

static void read_in_update(void *) {
    if (updates_read < most_readings) {
        reading *read = &readings[updates_read];
        describe(read->backspace, sizeof read->backspace, COG_KEY_BACKSPACE);
        describe(read->enter, sizeof read->enter, COG_KEY_ENTER);
        snprintf(read->text, sizeof read->text, "%s", text_input_api->get_text_input());
    }
    updates_read++;
}

// A fake surface, so these tests make no GPU device.
static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

// The field's edits, made on a thread of their own as the UI thread makes them: "ab" typed, one character deleted, "c"
// and "é" typed, the action key, then Del in the empty field, which edits nothing yet deletes one character.
static void *edit_as_the_ui_thread(void *) {
    cog_android_record_text_edit(0, "ab", 2, "", 0, 0, 0);
    cog_android_record_text_edit(1, "", 0, "", 0, 0, 0);
    cog_android_record_text_edit(0, "c\xc3\xa9", 3, "", 0, 0, 0);
    cog_android_record_action_key();
    cog_android_record_text_edit(1, "", 0, "", 0, 0, 0);
    return nullptr;
}

static int body_editing(void *) {
    platform_api->test_step();
    pthread_t thread;
    pthread_create(&thread, nullptr, edit_as_the_ui_thread, nullptr);
    pthread_join(thread, nullptr);
    platform_api->test_step();
    platform_api->test_step();
    return 0;
}

TEST_CHILD(android_text_edits) {
    cog_plugin_register_builtins();
    test_get_apis();
    // Step 1 takes what the field recorded, as Android's begin_frame does.
    cog_hooks.begin_frame = cog_android_take_text_edits;
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    platform_api->on_update(read_in_update, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_editing, nullptr));
    CHECK_EQ_UINT(3, updates_read);
    CHECK_EQ_STR("", readings[0].backspace);
    CHECK_EQ_STR("", readings[0].text);
    CHECK_EQ_STR("pressed released", readings[1].backspace);
    CHECK_EQ_STR("pressed released", readings[1].enter);
    CHECK_EQ_STR("abc\xc3\xa9", readings[1].text);
    CHECK_EQ_STR("", readings[2].backspace);
    CHECK_EQ_STR("", readings[2].enter);
    CHECK_EQ_STR("", readings[2].text);
}

TEST(the_fields_edits_give_backspace_presses_the_action_key_enter_and_the_text_typed_in_order_at_the_next_update) {
    struct test_child child;
    SPAWN(android_text_edits, &child);
    check_child(&child);
}

// A composing edit gives the composition, its selection turned from UTF-16 units to bytes, one inside a surrogate pair
// moved back to the character's start; committing it types it and ends the composition before the action key's Enter.

constexpr uint32_t most_event_readings = 3;
static char event_readings[most_event_readings][160];
static char composition_readings[most_event_readings][64];

static void read_events_and_composition(void *) {
    if (updates_read < most_event_readings) {
        describe_input_events(event_readings[updates_read], sizeof *event_readings);
        cog_text_composition composition = text_input_api->get_text_composition();
        snprintf(composition_readings[updates_read], sizeof *composition_readings, "\"%s\" %u-%u", composition.text,
                 composition.selection_start, composition.selection_end);
    }
    updates_read++;
}

// "😀にほ": 4 bytes and 2 units, then 3 bytes and 1 unit each.
static const char composed[] = "\xf0\x9f\x98\x80\xe3\x81\xab\xe3\x81\xbb";

static void *compose_as_the_ui_thread(void *) {
    cog_android_record_text_edit(0, "", 0, composed, sizeof composed - 1, 3, 3);
    return nullptr;
}

static void *commit_as_the_ui_thread(void *) {
    cog_android_record_text_edit(0, composed, sizeof composed - 1, "", 0, 0, 0);
    cog_android_record_action_key();
    return nullptr;
}

static void as_the_ui_thread(void *(*edit)(void *)) {
    pthread_t thread;
    pthread_create(&thread, nullptr, edit, nullptr);
    pthread_join(thread, nullptr);
}

static int body_composing(void *) {
    as_the_ui_thread(compose_as_the_ui_thread);
    platform_api->test_step();
    as_the_ui_thread(commit_as_the_ui_thread);
    platform_api->test_step();
    platform_api->test_step();
    return 0;
}

TEST_CHILD(android_composition) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_hooks.begin_frame = cog_android_take_text_edits;
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    platform_api->on_update(read_events_and_composition, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_composing, nullptr));
    CHECK_EQ_UINT(3, updates_read);
    CHECK_EQ_STR("composition \"\xf0\x9f\x98\x80\xe3\x81\xab\xe3\x81\xbb\" 7-7", event_readings[0]);
    CHECK_EQ_STR("\"\xf0\x9f\x98\x80\xe3\x81\xab\xe3\x81\xbb\" 7-7", composition_readings[0]);
    CHECK_EQ_STR("text \"\xf0\x9f\x98\x80\xe3\x81\xab\xe3\x81\xbb\" | composition \"\" 0-0 | key-press Enter | "
                 "key-release Enter",
                 event_readings[1]);
    CHECK_EQ_STR("\"\" 0-0", composition_readings[1]);
    CHECK_EQ_STR("", event_readings[2]);
}

TEST(a_composing_edit_gives_the_composition_and_its_caret_in_bytes_and_committing_it_types_it_before_the_action_key) {
    struct test_child child;
    SPAWN(android_composition, &child);
    check_child(&child);
}

// A composition's selection in UTF-16 units, inside a surrogate pair and past the end, is turned to bytes at the
// characters' starts.

static void *select_as_the_ui_thread(void *) {
    cog_android_record_text_edit(0, "", 0, composed, sizeof composed - 1, 1, 9);
    return nullptr;
}

static int body_selecting(void *) {
    as_the_ui_thread(select_as_the_ui_thread);
    platform_api->test_step();
    return 0;
}

TEST_CHILD(android_composition_selection) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_hooks.begin_frame = cog_android_take_text_edits;
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    platform_api->on_update(read_events_and_composition, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_selecting, nullptr));
    CHECK_EQ_STR("\"\xf0\x9f\x98\x80\xe3\x81\xab\xe3\x81\xbb\" 0-10", composition_readings[0]);
}

TEST(a_compositions_selection_inside_a_surrogate_pair_or_past_its_end_is_turned_to_bytes_at_a_characters_start) {
    struct test_child child;
    SPAWN(android_composition_selection, &child);
    check_child(&child);
}

TEST(the_candidate_areas_caret_is_kept_for_the_field_as_a_line_at_the_caret_with_the_areas_top_and_height) {
    cog_android_apply_text_input(&(cog_window_changes){
        .text_input_area_set = true, .text_input_area = {100, 200, 300, 40}, .text_input_caret_x = 25});
    cog_rect caret = cog_android_text_input_caret();
    CHECK_EQ_FLOAT(125, caret.x, 0);
    CHECK_EQ_FLOAT(200, caret.y, 0);
    CHECK_EQ_FLOAT(0, caret.w, 0);
    CHECK_EQ_FLOAT(40, caret.h, 0);
    cog_android_apply_text_input(&(cog_window_changes){.title = "unchanged area"});
    CHECK_EQ_FLOAT(125, cog_android_text_input_caret().x, 0);
}

// android.text.InputType's values, as Android numbers them.
enum {
    TEXT = 0x1,
    NUMBER = 0x2,
    DECIMAL = 0x2000,
    URI = 0x10,
    EMAIL_ADDRESS = 0x20,
    PASSWORD = 0x80,
    NO_SUGGESTIONS = 0x80000,
};

TEST(text_input_of_each_kind_gives_the_field_its_input_type_off_none_and_outside_an_app_no_call_reaches_it) {
    CHECK_EQ_INT(0, cog_android_text_input_type());
    static const struct {
        cog_text_input kind;
        int32_t input_type;
    } kinds[] = {
        {COG_TEXT_INPUT_TEXT, TEXT | NO_SUGGESTIONS},
        {COG_TEXT_INPUT_NUMBER, NUMBER},
        {COG_TEXT_INPUT_DECIMAL, NUMBER | DECIMAL},
        {COG_TEXT_INPUT_EMAIL, TEXT | EMAIL_ADDRESS | NO_SUGGESTIONS},
        {COG_TEXT_INPUT_URL, TEXT | URI | NO_SUGGESTIONS},
        {COG_TEXT_INPUT_PASSWORD, TEXT | PASSWORD | NO_SUGGESTIONS},
    };
    for (size_t i = 0; i < sizeof kinds / sizeof kinds[0]; i++) {
        cog_android_apply_text_input(&(cog_window_changes){.text_input_set = true, .text_input = kinds[i].kind});
        CHECK_EQ_INT(kinds[i].input_type, cog_android_text_input_type());
    }
    cog_android_apply_text_input(&(cog_window_changes){.title = "unchanged text input"});
    CHECK_EQ_INT(TEXT | PASSWORD | NO_SUGGESTIONS, cog_android_text_input_type());
    cog_android_apply_text_input(&(cog_window_changes){.text_input_set = true, .text_input = COG_TEXT_INPUT_OFF});
    CHECK_EQ_INT(0, cog_android_text_input_type());
}

#endif
