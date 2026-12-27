// The caret and selection by keys and pointer (api.md, ui; architecture.md, UI, Text fields), each in a child stepping
// a headless cog_test_run of a 640 by 200 target under an orthographic camera of one unit a pixel, eight steps a
// second, one update each, whose update takes the input and lays the tree out: the keys moving the caret by
// characters, words, lines and the text's ends by Linux's, Windows' and macOS's habits, selecting with Shift, select
// all, deleting by words and to the line's start, shortcuts typing nothing, the pointer placing the caret, dragging,
// two and three clicks, Shift and a press, a drag past the field's side, and the selection children; and the
// pointer's caret placed through a gfx wrapped after the builtins, which ui reaches through the registry.
//
// Go's caret and selection tests at 6986f91c (libs/ui/editingaction_test.go, textdrag_test.go, multiline_test.go's
// moves by line, and the plugin's editingaction_test.go, editingaction_internal_test.go and textselection_test.go) are
// each named where they are ported, with where cog changed. Throughout: an element is its entity, and a field's string
// is the game's text, which ui rewrites itself, read once the update is done; the caret is put in place by writing the
// game's cog_ui_selection, where Go's tapped keys to get there; the habits are picked by the system ui is created on,
// where Go's set them on the object; and places are where gfx's carets stand in the default font, where Go's
// stand-in made each character 10 wide.

#include "ui/builtin/ui.h"
#include "cog.h"
#include "gfx_calls.h"
#include "run.h"
#include "test.h"
#include "ui/stand_ins.h"

#include "scene/builtin/scene_run.h"

#include <string.h>

static cog_ui ui;

static void update_ui(void *) {
    ui_api->input(ui);
    ui_api->update(ui);
}

static const float step_time = 0.125f;

static void ignore_text_input(cog_text_input) {}

// The system ui is created on, whose habits its fields' keys follow.
static cog_platform platform = COG_PLATFORM_LINUX;
static const char *os_name = "";

static cog_platform_info platform_info(void) {
    return (cog_platform_info){.platform = platform, .os_name = os_name};
}

// A node of scene_world under parent with count more components of values, drained at once.
static cog_entity node_with(cog_entity parent, const cog_component *components, const void *const *values,
                            uint32_t count) {
    cog_component all[4] = {scene_api->node_component()};
    const cog_node node = {.parent = parent};
    const void *all_values[4] = {&node};
    for (uint32_t i = 0; i < count; i++) all[i + 1] = components[i], all_values[i + 1] = values[i];
    return entity_in(scene_world, all, all_values, count + 1);
}

static cog_entity element(cog_entity parent, cog_ui_element e) {
    return node_with(parent, (const cog_component[]){ui_api->element_component()}, (const void *const[]){&e}, 1);
}

static const cog_transform at_origin = {{0, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}};

// The scene and its ui, created on the system platform names, under an orthographic camera of one unit a pixel, with
// a root as large as the target, which shows nothing: a root's space is the window's.
static cog_entity make_ui(void) {
    scene_world = ecs_api->world_create();
    scene = scene_api->create(scene_world);
    ui = ui_api->create(scene);
    platform_api->set_update_rate(1 / step_time, 0);
    platform_api->on_update(update_ui, nullptr);
    platform_api->on_render(draw_scene, nullptr);
    const cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = {0, 0, 0, 255}};
    scene_camera = node_with((cog_entity){}, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                             (const void *const[]){&at_origin, &camera}, 2);
    return element(scene_camera, (cog_ui_element){.width = target_width, .height = target_height});
}

static cog_ui_element *element_of(cog_entity entity) {
    return ecs_api->entity_write(scene_world, entity, ui_api->element_component());
}

// The text ui made field, which it draws: {0} before the first ui_api->update.
static cog_gfx_text text_in(cog_entity field) {
    const cog_text *drawn = ecs_api->entity_read(scene_world, field, scene_api->text_component());
    return drawn ? drawn->text : (cog_gfx_text){};
}

static const char *string_in(cog_entity field) {
    const char *string =
        ((const cog_ui_field *)ecs_api->entity_read(scene_world, field, ui_api->field_component()))->string;
    return string ? string : "";
}

static cog_entity field;

// Steps until field's text is READY with its string laid out, which a text changed is once its glyphs are, so carets
// answer on its layout: its last line ends at the string's end.
static void settle_text(void) {
    uint32_t length = (uint32_t)strlen(string_in(field));
    do CHECK(platform_api->test_step());
    while (gfx_api->text_get_state(text_in(field)) != COG_RESOURCE_READY ||
           gfx_api->text_get_line(text_in(field), length).last != length);
}

// A field holding string, in the default font at 20 units an em, placed by its left and top edges at the
// root's top left, 200 wide and height high.
static void make_field(const char *string, float height) {
    cog_entity root = make_ui();
    const cog_ui_element e = {
        .flags = COG_UI_LEFT | COG_UI_TOP,
        .width = 200,
        .height = height,
        .text = gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), "",
                                     &(cog_gfx_text_style){.size = 20}),
    };
    const cog_ui_field limits = {.string = (char *)string};
    field = node_with(root, (const cog_component[]){ui_api->element_component(), ui_api->field_component()},
                      (const void *const[]){&e, &limits}, 2);
    CHECK(settle_embedded("cog:fonts/default", &cog_gfx_font_resource));
    settle_text();
}

// Sets field's string, as the game may at any time, and steps until it is laid out.
static void set_string(const char *string) {
    cog_ui_field *typed = ecs_api->entity_write(scene_world, field, ui_api->field_component());
    ecs_api->string_set(&typed->string, string);
    settle_text();
}

// ---- the selection

static cog_ui_selection selection_of(void) {
    const cog_ui_selection *selection = ecs_api->entity_read(scene_world, field, ui_api->selection_component());
    return selection ? *selection : (cog_ui_selection){UINT32_MAX, UINT32_MAX};
}

// Writes field's selection, as the game sets it, drained at once.
static void select_in(uint32_t anchor, uint32_t caret) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_set_or_add(buffer, &field, 1, ui_api->selection_component(), &(cog_ui_selection){anchor, caret});
    drain(scene_world, buffer);
}

// Whether field's selection is from anchor to caret, as doing did it.
static bool selected(const char *doing, uint32_t anchor, uint32_t caret, const char *file, int line) {
    cog_ui_selection now = selection_of();
    if (now.anchor == anchor && now.caret == caret) return true;
    char message[256];
    snprintf(message, sizeof message, "%s: selected from %u to %u, want from %u to %u", doing, now.anchor, now.caret,
             anchor, caret);
    return test_check(false, file, line, message);
}

#define CHECK_SELECTED(doing, anchor, caret)                                                                           \
    do {                                                                                                               \
        if (!selected((doing), (anchor), (caret), __FILE__, __LINE__)) return;                                        \
    } while (0)

#define CHECK_EDITING() CHECK(same_entity(field, ui_api->get_editing(ui)))

// The place of byte offset in string: where it starts.
static uint32_t place(const char *string, const char *of) {
    return (uint32_t)(strstr(string, of) - string);
}

// ---- injected input, as Go's player gives it

// Where offset of field's text stands in the window, dx across from it, halfway up its line.
static cog_vec2 point_of(uint32_t offset, float dx) {
    cog_rect at = gfx_api->text_get_caret(text_in(field), offset);
    const cog_transform *drawn = ecs_api->entity_read(scene_world, field, scene_api->transform_component());
    return (cog_vec2){drawn->position.x + at.x + dx, -drawn->position.y - at.y - at.h / 2};
}

// Moves the pointer to offset of field's text, 1 across from it, into the character after it.
static void point_to(uint32_t offset) {
    platform_api->test_mouse_move(point_of(offset, 1));
}

static void press_at(uint32_t offset) {
    point_to(offset);
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
}

static void release_at(uint32_t offset) {
    point_to(offset);
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
}

// count clicks at offset, soon after each other, the last left pressed.
static void click_times(uint32_t count, uint32_t offset) {
    for (uint32_t i = 0; i < count; i++) {
        if (i) platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
        press_at(offset);
    }
}

// Releases the left button where the pointer is, and steps on past the double-click time.
static void release_and_wait(void) {
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
    for (int i = 0; i < 6; i++) CHECK(platform_api->test_step());
}

// A key and the modifier held with it, COG_KEY_UNKNOWN for none.
typedef struct combo {
    cog_key key, held;
} combo;

// Taps combo, with Shift where shift says.
static void tap_combo(combo pressed, bool shift) {
    if (shift) platform_api->test_key_down(COG_KEY_LEFT_SHIFT);
    if (pressed.held) platform_api->test_key_down(pressed.held);
    platform_api->test_key_down(pressed.key);
    platform_api->test_key_up(pressed.key);
    if (pressed.held) platform_api->test_key_up(pressed.held);
    if (shift) platform_api->test_key_up(COG_KEY_LEFT_SHIFT);
}

static void tap(cog_key key) {
    tap_combo((combo){key, COG_KEY_UNKNOWN}, false);
}

// ---- the habits' keys, Go's table

static bool on_macos(void) {
    return platform == COG_PLATFORM_MACOS;
}

static cog_key word_modifier(void) {
    return on_macos() ? COG_KEY_LEFT_ALT : COG_KEY_LEFT_CTRL;
}

static cog_key shortcut_modifier(void) {
    return on_macos() ? COG_KEY_LEFT_SUPER : COG_KEY_LEFT_CTRL;
}

static combo plain(cog_key key) {
    return (combo){key, COG_KEY_UNKNOWN};
}

static combo word_left(void) {
    return (combo){COG_KEY_LEFT, word_modifier()};
}

static combo word_right(void) {
    return (combo){COG_KEY_RIGHT, word_modifier()};
}

static combo line_left(void) {
    return on_macos() ? (combo){COG_KEY_LEFT, COG_KEY_LEFT_SUPER} : plain(COG_KEY_HOME);
}

static combo line_right(void) {
    return on_macos() ? (combo){COG_KEY_RIGHT, COG_KEY_LEFT_SUPER} : plain(COG_KEY_END);
}

static combo text_start(void) {
    return on_macos() ? (combo){COG_KEY_UP, COG_KEY_LEFT_SUPER} : (combo){COG_KEY_HOME, COG_KEY_LEFT_CTRL};
}

static combo text_end(void) {
    return on_macos() ? (combo){COG_KEY_DOWN, COG_KEY_LEFT_SUPER} : (combo){COG_KEY_END, COG_KEY_LEFT_CTRL};
}

static combo shortcut(cog_key key) {
    return (combo){key, shortcut_modifier()};
}

#define CARET_TEST(name, fn)                                                                                           \
    BODY(fn)                                                                                                           \
    TEST_CHILD(name##_child) {                                                                                         \
        test_stand_ins.get_platform_info = platform_info;                                                              \
        test_stand_ins.set_text_input = ignore_text_input;                                                             \
        test_compose_headless();                                                                                       \
        CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {target_width, target_height},                           \
                                                      .frame_time = step_time},                                        \
                                     body_##fn, nullptr));                                                             \
    }                                                                                                                  \
    TEST(name) {                                                                                                       \
        struct test_child child;                                                                                       \
        SPAWN(name##_child, &child);                                                                                   \
        check_child(&child);                                                                                           \
    }

// Runs a test's checks on Linux's, Windows' and macOS's habits, each a test of its own.
#define HABITS_TEST(name, fn)                                                                                          \
    static void fn##_on_linux(void) {                                                                                  \
        platform = COG_PLATFORM_LINUX;                                                                                 \
        fn();                                                                                                          \
    }                                                                                                                  \
    static void fn##_on_windows(void) {                                                                                \
        platform = COG_PLATFORM_WINDOWS;                                                                               \
        fn();                                                                                                          \
    }                                                                                                                  \
    static void fn##_on_macos(void) {                                                                                  \
        platform = COG_PLATFORM_MACOS;                                                                                 \
        fn();                                                                                                          \
    }                                                                                                                  \
    CARET_TEST(name##_on_linux, fn##_on_linux)                                                                         \
    CARET_TEST(name##_on_windows, fn##_on_windows)                                                                     \
    CARET_TEST(name##_on_macos, fn##_on_macos)

// e and U+0301, its acute accent: one character.
#define ACCENT "\xCC\x81"

// Presses at the end of field's string, then releases, and steps: editing starts with the caret there.
static void start_editing(void) {
    press_at((uint32_t)strlen(string_in(field)));
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
    CHECK(platform_api->test_step());
}

// ---- ui reaching gfx through the registry

// A press in the field placing the caret, at the point's offset asked of the counting gfx.
static void pressing_through_a_counting_gfx(void) {
    make_field("ab", 100);
    int64_t asked = TEST_GFX_CALLS(text_get_offset_at);
    start_editing();
    CHECK_EDITING();
    CHECK(TEST_GFX_CALLS(text_get_offset_at) > asked);
}

BODY(pressing_through_a_counting_gfx)

TEST_CHILD(presses_through_a_counting_gfx) {
    test_stand_ins.get_platform_info = platform_info;
    test_stand_ins.set_text_input = ignore_text_input;
    test_register_headless();
    cog_api_register(COG_GFX_API, test_gfx_calls_gfx, nullptr);
    test_compose_stand_ins();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {target_width, target_height}, .frame_time = step_time},
                                 body_pressing_through_a_counting_gfx, nullptr));
}

TEST(a_gfx_wrapped_after_the_builtins_sees_a_press_in_a_field_ask_it_for_the_caret_place) {
    struct test_child child;
    SPAWN(presses_through_a_counting_gfx, &child);
    check_child(&child);
}

// ---- the keys move the caret
// Go's TestTheKeysMoveTheCaret, TestAMoveWithoutShiftSelectsNothingAnyMore,
// TestTheSelectionGrowsAndShrinksFromWhereItStarted, TestHeldKeysMoveAndSelectAgainAsTheyAreRepeated,
// TestWhatIsTypedMovedAndSelectedInOneUpdateIsDoneInItsOrder, and the plugin's TestTheKeyboardMovesTheCaretAndSelects
// and TestAKeyDoesInAFieldWhatItsSystemHasItDo. Changed: each runs on each system's habits, the keys being its own,
// where Go's set word jumps and line moves on the object; macOS's line's left and right are Home and End elsewhere, which
// go to the same places; and Go's mirrored arrows, of right-to-left text, are left out, since cog lays out none.

typedef struct key_move {
    const char *name;
    uint32_t from;
    combo pressed;
    // want, and want_on_windows, where a word forward goes to the next one's start, UINT32_MAX where it is want.
    uint32_t want, want_on_windows;
} key_move;

static void moving_by_keys(void) {
    const char *text = "ab, ce" ACCENT "d  ef\nxyz ij";
    make_field(text, 100);
    start_editing();
    CHECK_EDITING();
    uint32_t end = (uint32_t)strlen(text), none = UINT32_MAX;
    const key_move moves[] = {
        {"left", 2, plain(COG_KEY_LEFT), 1, none},
        {"left over an accent", place(text, "d "), plain(COG_KEY_LEFT), place(text, "e" ACCENT), none},
        {"left at the start", 0, plain(COG_KEY_LEFT), 0, none},
        {"left over a break", place(text, "x"), plain(COG_KEY_LEFT), place(text, "\n"), none},
        {"right", 1, plain(COG_KEY_RIGHT), 2, none},
        {"right over an accent", place(text, "e" ACCENT), plain(COG_KEY_RIGHT), place(text, "d "), none},
        {"right at the end", end, plain(COG_KEY_RIGHT), end, none},
        {"a word left in a word", place(text, "d "), word_left(), place(text, "ce"), none},
        {"a word left at its start", place(text, "ce"), word_left(), 0, none},
        {"a word left between words", place(text, " ef"), word_left(), place(text, "ce"), none},
        {"a word left at the start", 0, word_left(), 0, none},
        {"a word left over a break", place(text, "xyz"), word_left(), place(text, "ef"), none},
        {"a word right in a word", 1, word_right(), 2, place(text, "ce")},
        {"a word right at its end", 2, word_right(), place(text, "  ef"), place(text, "ce")},
        {"a word right at its start", place(text, "ef"), word_right(), place(text, "\n"), place(text, "xyz")},
        {"a word right from the last", place(text, "ij"), word_right(), end, none},
        {"a word right at the end", end, word_right(), end, none},
        {"the line's left", 4, line_left(), 0, none},
        {"the line's right", 4, line_right(), place(text, "\n"), none},
        {"the line's start", place(text, "yz"), plain(COG_KEY_HOME), place(text, "xyz"), none},
        {"the line's end", 0, plain(COG_KEY_END), place(text, "\n"), none},
        {"the last line's end", place(text, "yz"), plain(COG_KEY_END), end, none},
        {"the line's start from its end", place(text, "\n"), plain(COG_KEY_HOME), 0, none},
        {"the text's start", place(text, "yz"), text_start(), 0, none},
        {"the text's end", 1, text_end(), end, none},
        {"the text's end from there", end, text_end(), end, none},
        {"a shortcut the field knows not", 3, shortcut(COG_KEY_S), 3, none},
    };
    for (uint32_t i = 0; i < sizeof moves / sizeof moves[0]; i++) {
        const key_move *move = &moves[i];
        uint32_t want =
            platform == COG_PLATFORM_WINDOWS && move->want_on_windows != none ? move->want_on_windows : move->want;
        select_in(move->from, move->from);
        tap_combo(move->pressed, false);
        CHECK(platform_api->test_step());
        CHECK_SELECTED(move->name, want, want);
        select_in(move->from, move->from);
        tap_combo(move->pressed, true);
        CHECK(platform_api->test_step());
        CHECK_SELECTED(move->name, move->from, want);
    }
    CHECK_EQ_STR(text, string_in(field));

    // Without Shift a character's move leaves a selection at its side that way, and any other goes on from the caret.
    set_string("ab cd ef gh");
    const struct {
        const char *name;
        combo pressed;
        uint32_t want;
    } leaving[] = {
        {"left", plain(COG_KEY_LEFT), 3},   {"right", plain(COG_KEY_RIGHT), 8},
        {"word left", word_left(), 0},      {"word right", word_right(), platform == COG_PLATFORM_WINDOWS ? 6 : 5},
        {"home", plain(COG_KEY_HOME), 0},   {"end", plain(COG_KEY_END), 11},
    };
    for (uint32_t i = 0; i < sizeof leaving / sizeof leaving[0]; i++) {
        select_in(8, 8);
        tap_combo(word_left(), true);
        tap_combo(word_left(), true);
        CHECK(platform_api->test_step());
        CHECK_SELECTED("selected backwards", 8, 3);
        tap_combo(leaving[i].pressed, false);
        CHECK(platform_api->test_step());
        CHECK_SELECTED(leaving[i].name, leaving[i].want, leaving[i].want);
    }

    // The selection grows and shrinks from where it started.
    set_string("abcdef");
    select_in(3, 3);
    tap_combo(plain(COG_KEY_LEFT), true);
    tap_combo(plain(COG_KEY_LEFT), true);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("to the left", 3, 1);
    tap_combo(plain(COG_KEY_END), true);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("to the end", 3, 6);
    for (int i = 0; i < 3; i++) tap_combo(plain(COG_KEY_LEFT), true);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("back", 3, 3);

    // Held keys move and select again as they repeat.
    select_in(6, 6);
    platform_api->test_key_down(COG_KEY_LEFT);
    platform_api->test_key_down(COG_KEY_LEFT);
    platform_api->test_key_down(COG_KEY_LEFT);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("held", 3, 3);
    platform_api->test_key_down(COG_KEY_LEFT_SHIFT);
    platform_api->test_key_down(COG_KEY_LEFT);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("held with Shift", 3, 2);
    platform_api->test_key_up(COG_KEY_LEFT);
    platform_api->test_key_up(COG_KEY_LEFT_SHIFT);

    // What is typed, moved and selected in one update is done in its order.
    set_string("");
    platform_api->test_text("one two");
    tap_combo(word_left(), true);
    platform_api->test_text("2");
    tap(COG_KEY_HOME);
    platform_api->test_text("<");
    tap_combo(shortcut(COG_KEY_A), false);
    tap(COG_KEY_RIGHT);
    platform_api->test_text(">");
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("<one 2>", string_in(field));
}

HABITS_TEST(ui_moves_the_caret_by_the_keys_of_the_systems_habits, moving_by_keys)

// ---- Up and Down keep their column
// Go's TestMovesByLineKeepTheirPlaceAcross, TestMovesByLineSelectWithShift and
// TestMovesByLinePastTheFirstAndTheLastGoNowhereOrToTheTextsEnds, of multiline_test.go. Changed: the lines are the
// text's own breaks, since a field of many lines that wraps is another ticket's, and the column is where gfx's caret
// stands.

static void moving_by_lines(void) {
    const char *text = "abcdef\nab\nabcdefgh";
    make_field(text, 100);
    start_editing();
    uint32_t end = (uint32_t)strlen(text);
    select_in(5, 5);
    tap(COG_KEY_DOWN);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("down onto a shorter line", 9, 9);
    tap(COG_KEY_DOWN);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("down, keeping the column", 15, 15);
    tap(COG_KEY_UP);
    tap(COG_KEY_UP);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("back up", 5, 5);
    // Another move starts the column anew.
    tap(COG_KEY_DOWN);
    tap(COG_KEY_LEFT);
    tap(COG_KEY_DOWN);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("from a column moved", 11, 11);
    // With Shift it selects.
    select_in(5, 5);
    tap_combo(plain(COG_KEY_DOWN), true);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("down with Shift", 5, 9);
    // Past the first line and the last they go nowhere, or on macOS to the text's ends.
    select_in(2, 2);
    tap(COG_KEY_UP);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("up from the first line", on_macos() ? 0 : 2, on_macos() ? 0 : 2);
    select_in(12, 12);
    tap(COG_KEY_DOWN);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("down from the last line", on_macos() ? end : 12, on_macos() ? end : 12);
    // A move by a page does nothing in a field of one line, and still edits, so it moves no focus.
    tap(COG_KEY_PAGE_UP);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("a page", on_macos() ? end : 12, on_macos() ? end : 12);
    CHECK_EDITING();
}

HABITS_TEST(ui_moves_up_and_down_by_lines_keeping_the_column, moving_by_lines)

// ---- deleting by word and by line
// Go's TestDeletingByWordAndByLine, TestWhatIsSelectedIsReplacedByWhatIsTypedAndRemovedByAnyDeletion and the
// plugin's TestTheKeyboardDeletesByWord. Changed: to the line's start is macOS's alone, Cmd+Backspace, as Go's table
// has it.

static void deleting_by_words(void) {
    const char *text = "ab, cd  ef";
    make_field(text, 30);
    start_editing();
    bool windows = platform == COG_PLATFORM_WINDOWS;
    const struct {
        const char *name;
        uint32_t from;
        combo pressed;
        const char *want;
        uint32_t caret;
    } deletions[] = {
        {"a word backward", 5, {COG_KEY_BACKSPACE, word_modifier()}, "ab, d  ef", 4},
        {"a word between words", 7, {COG_KEY_BACKSPACE, word_modifier()}, "ab,  ef", 4},
        {"a word forward", 4, {COG_KEY_DELETE, word_modifier()}, windows ? "ab, ef" : "ab,   ef", 4},
        {"a word forward at an end", 6, {COG_KEY_DELETE, word_modifier()}, windows ? "ab, cdef" : "ab, cd", 6},
    };
    for (uint32_t i = 0; i < sizeof deletions / sizeof deletions[0]; i++) {
        set_string(text);
        select_in(deletions[i].from, deletions[i].from);
        tap_combo(deletions[i].pressed, false);
        CHECK(platform_api->test_step());
        CHECK_EQ_STR(deletions[i].want, string_in(field));
        CHECK_SELECTED(deletions[i].name, deletions[i].caret, deletions[i].caret);
    }
    if (on_macos()) {
        set_string(text);
        select_in(6, 6);
        tap_combo((combo){COG_KEY_BACKSPACE, COG_KEY_LEFT_SUPER}, false);
        CHECK(platform_api->test_step());
        CHECK_EQ_STR("  ef", string_in(field));
        CHECK_SELECTED("to the line's start", 0, 0);
    }
    // At the ends they delete nothing.
    set_string(text);
    select_in(10, 10);
    tap_combo((combo){COG_KEY_DELETE, word_modifier()}, false);
    CHECK(platform_api->test_step());
    select_in(0, 0);
    tap_combo((combo){COG_KEY_BACKSPACE, word_modifier()}, false);
    CHECK(platform_api->test_step());
    CHECK_EQ_STR(text, string_in(field));

    // What is selected is replaced by what is typed and removed alone by any deletion, selected either way.
    const struct {
        const char *name;
        combo pressed;
        bool shift;
    } changes[] = {
        {"typed", {COG_KEY_UNKNOWN, COG_KEY_UNKNOWN}, false},
        {"backspace", plain(COG_KEY_BACKSPACE), false},
        {"delete", plain(COG_KEY_DELETE), false},
        {"a word backward", {COG_KEY_BACKSPACE, word_modifier()}, false},
        {"a word forward", {COG_KEY_DELETE, word_modifier()}, false},
        {"a backspace with Shift", plain(COG_KEY_BACKSPACE), true},
    };
    for (uint32_t i = 0; i < sizeof changes / sizeof changes[0]; i++) {
        for (int forward = 0; forward < 2; forward++) {
            set_string("abcdef");
            select_in(forward ? 1 : 4, forward ? 4 : 1);
            CHECK(platform_api->test_step());
            if (changes[i].pressed.key) tap_combo(changes[i].pressed, changes[i].shift);
            else platform_api->test_text("x");
            CHECK(platform_api->test_step());
            bool typed = !changes[i].pressed.key;
            CHECK_EQ_STR(typed ? "axef" : "aef", string_in(field));
            CHECK_SELECTED(changes[i].name, typed ? 2 : 1, typed ? 2 : 1);
        }
    }
}

HABITS_TEST(ui_deletes_by_words_and_lines_by_the_systems_habits, deleting_by_words)

// ---- select all, and shortcuts type nothing
// Go's TestSelectingAllSelectsTheWholeText, TestAKeyThatDoesAnythingInAFieldTypesNothing and the plugin's
// TestAShortcutTypesNothing and TestSelectAllIsByTheKeysLabelOrWhereThatIsNoLatinLetterByItsUSPosition. Changed: select
// all is by the A key's place alone, since cog's keys are places and no label tells the letter; what is typed with Ctrl
// or Cmd held types nothing by the modifiers the text comes with, where Go's held it off until a key's release; and
// copy, cut and paste, of which there is no clipboard, change nothing.

static void shortcuts(void) {
    make_field("ab\ncd", 100);
    start_editing();
    tap(COG_KEY_LEFT);
    tap_combo(shortcut(COG_KEY_A), false);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("all", 0, 5);
    tap_combo(plain(COG_KEY_LEFT), true);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("less of it", 0, 4);
    tap_combo(shortcut(COG_KEY_A), false);
    tap(COG_KEY_LEFT);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("none", 0, 0);
    // With Shift, or the other system's modifier, it is no select all.
    tap_combo(shortcut(COG_KEY_A), true);
    tap_combo((combo){COG_KEY_A, on_macos() ? COG_KEY_LEFT_CTRL : COG_KEY_LEFT_SUPER}, false);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("not all", 0, 0);

    // Copy, cut and paste change nothing, the letters they come with typing nothing.
    select_in(1, 4);
    CHECK(platform_api->test_step());
    const cog_key clipboard[] = {COG_KEY_C, COG_KEY_X, COG_KEY_V};
    const char *letters[] = {"c", "x", "v"};
    for (uint32_t i = 0; i < 3; i++) {
        platform_api->test_key_down(shortcut_modifier());
        platform_api->test_key_down(clipboard[i]);
        platform_api->test_text(letters[i]);
        platform_api->test_key_up(clipboard[i]);
        platform_api->test_key_up(shortcut_modifier());
    }
    // Nor does anything else typed with Ctrl or Cmd.
    platform_api->test_key_down(COG_KEY_LEFT_SUPER);
    platform_api->test_text("s");
    platform_api->test_key_up(COG_KEY_LEFT_SUPER);
    platform_api->test_key_down(COG_KEY_LEFT_CTRL);
    platform_api->test_text("s");
    platform_api->test_key_up(COG_KEY_LEFT_CTRL);
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("ab\ncd", string_in(field));
    CHECK_SELECTED("a shortcut", 1, 4);
    // Ctrl with Alt types, as AltGr may be told so, and so does Alt alone, as macOS's Option.
    platform_api->test_key_down(COG_KEY_LEFT_CTRL);
    platform_api->test_key_down(COG_KEY_LEFT_ALT);
    platform_api->test_text("@");
    platform_api->test_key_up(COG_KEY_LEFT_ALT);
    platform_api->test_key_up(COG_KEY_LEFT_CTRL);
    platform_api->test_key_down(COG_KEY_LEFT_ALT);
    platform_api->test_text("\xC3\xA9");
    platform_api->test_key_up(COG_KEY_LEFT_ALT);
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("a@\xC3\xA9" "d", string_in(field));
}

HABITS_TEST(ui_selects_all_and_types_nothing_with_a_shortcut, shortcuts)

// ---- the habits by the system
// The plugin's TestAKeyDoesInAFieldWhatItsSystemHasItDo, as to which habits a system has. Changed: they follow
// platform_api->get_platform_info(), and on the web the browser's OS.

// In a child composed with a platform whose info is the test's, which ui_read_habits asks of it.
TEST_CHILD(picks_the_habits) {
    test_stand_ins.get_platform_info = platform_info;
    test_compose_headless();
    const struct {
        cog_platform platform;
        const char *os;
        ui_habits want;
    } systems[] = {
        {COG_PLATFORM_WINDOWS, "", UI_HABITS_WINDOWS},  {COG_PLATFORM_LINUX, "", UI_HABITS_LINUX},
        {COG_PLATFORM_MACOS, "", UI_HABITS_MACOS},      {COG_PLATFORM_IOS, "", UI_HABITS_MACOS},
        {COG_PLATFORM_ANDROID, "", UI_HABITS_LINUX},    {COG_PLATFORM_WEB, "macOS", UI_HABITS_MACOS},
        {COG_PLATFORM_WEB, "iOS", UI_HABITS_MACOS},     {COG_PLATFORM_WEB, "Windows", UI_HABITS_WINDOWS},
        {COG_PLATFORM_WEB, "Android", UI_HABITS_LINUX}, {COG_PLATFORM_WEB, "", UI_HABITS_LINUX},
        {COG_PLATFORM_LINUX, "Windows", UI_HABITS_LINUX},
    };
    for (uint32_t i = 0; i < sizeof systems / sizeof systems[0]; i++) {
        platform = systems[i].platform;
        os_name = systems[i].os;
        CHECK_EQ_INT(systems[i].want, ui_read_habits());
    }
}

TEST(ui_picks_the_habits_by_the_system_and_on_the_web_by_the_browsers_os) {
    struct test_child child;
    SPAWN(picks_the_habits, &child);
    check_child(&child);
}

// ---- the pointer places the caret, and a drag selects
// Go's TestAPressPlacesTheCaret, TestADragSelectsFromWhereItWasPressed, TestADragOfOneUpdateSelects and the plugin's
// TestTheMouseSelects. Changed: the release is a click of the field, focusing it, as Go's was, which this leaves
// unchecked.

static void dragging(void) {
    make_field("abcdef", 30);
    press_at(2);
    CHECK(platform_api->test_step());
    CHECK_EDITING();
    CHECK_SELECTED("pressed", 2, 2);
    const struct {
        const char *doing;
        cog_vec2 at;
        uint32_t anchor, caret;
    } moves[] = {
        {"to the right", point_of(4, 1), 2, 4},
        {"further, below the field", {point_of(5, 1).x, 150}, 2, 5},
        {"back over the press", point_of(0, 1), 2, 0},
        {"to the press", point_of(2, 1), 2, 2},
        {"past the text's end", point_of(6, 20), 2, 6},
    };
    for (uint32_t i = 0; i < sizeof moves / sizeof moves[0]; i++) {
        platform_api->test_mouse_move(moves[i].at);
        CHECK(platform_api->test_step());
        CHECK_SELECTED(moves[i].doing, moves[i].anchor, moves[i].caret);
    }
    release_at(3);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("released", 2, 3);
    point_to(5);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("moved, released", 2, 3);
    platform_api->test_text("x");
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("abxdef", string_in(field));
    for (int i = 0; i < 6; i++) CHECK(platform_api->test_step());

    // A drag of one update selects.
    set_string("abcdef");
    press_at(2);
    point_to(4);
    release_at(4);
    point_to(0);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("dragged in one update", 2, 4);
}

CARET_TEST(ui_places_the_caret_by_a_press_and_selects_by_a_drag, dragging)

// ---- Shift and a press extend what is selected
// Go's TestShiftAndAPressExtendsWhatIsSelected.

static void extending(void) {
    make_field("abcdef", 30);
    platform_api->test_key_down(COG_KEY_LEFT_SHIFT);
    press_at(4);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("not edited yet, it only places the caret", 4, 4);
    release_and_wait();
    const struct {
        const char *doing;
        uint32_t at, anchor, caret;
    } extensions[] = {
        {"to the left", 2, 4, 2},          {"less far", 3, 4, 3},           {"over where it started", 5, 4, 5},
        {"to where it started", 4, 4, 4}, {"to the left again", 2, 4, 2},
    };
    for (uint32_t i = 0; i < sizeof extensions / sizeof extensions[0]; i++) {
        press_at(extensions[i].at);
        CHECK(platform_api->test_step());
        CHECK_SELECTED(extensions[i].doing, extensions[i].anchor, extensions[i].caret);
        release_and_wait();
    }
    // A drag goes on from there.
    press_at(2);
    CHECK(platform_api->test_step());
    point_to(6);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("dragged", 4, 6);
    release_and_wait();
    platform_api->test_key_up(COG_KEY_LEFT_SHIFT);
    press_at(1);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("pressed without it", 1, 1);
    // What was selected backwards is extended from its end.
    tap(COG_KEY_END);
    tap_combo(plain(COG_KEY_LEFT), true);
    tap_combo(plain(COG_KEY_LEFT), true);
    CHECK(platform_api->test_step());
    release_and_wait();
    platform_api->test_key_down(COG_KEY_LEFT_SHIFT);
    press_at(3);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("what keys selected", 6, 3);
    release_and_wait();
    platform_api->test_key_up(COG_KEY_LEFT_SHIFT);
}

CARET_TEST(ui_extends_the_selection_by_shift_and_a_press, extending)

// ---- two clicks select a word and three a line
// Go's TestTwoClicksSelectAWordAndThreeALine, TestADragGoesOnByWhatItsPressSelected and the plugin's
// TestTwoClicksSelectTheWordUnderThePointer. Changed: the pointer is put inside a character, or in the space behind the
// text, by gfx's carets, where Go's gave x in its stand-in's tens; and two clicks select all of a masked field, as
// cog decided, where Go's took its words of what it shows.

static void clicking(void) {
    const char *text = " ab, cd";
    make_field(text, 100);
    const struct {
        const char *name;
        uint32_t count;
        cog_vec2 at;
        uint32_t from, to;
    } clicks[] = {
        {"two on a word", 2, point_of(1, 1), 1, 3},
        {"two on its last half", 2, point_of(3, -1), 1, 3},
        {"two behind it", 2, point_of(3, 1), 1, 3},
        {"two between", 2, point_of(4, 1), 1, 3},
        {"two on another", 2, point_of(6, 1), 5, 7},
        {"two behind the text", 2, point_of(7, 30), 5, 7},
        {"two where no word is before", 2, point_of(0, 1), 0, 3},
        {"three", 3, point_of(2, 1), 0, 7},
        {"four", 4, point_of(2, 1), 0, 7},
    };
    for (uint32_t i = 0; i < sizeof clicks / sizeof clicks[0]; i++) {
        for (uint32_t j = 0; j < clicks[i].count; j++) {
            if (j) platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
            platform_api->test_mouse_move(clicks[i].at);
            platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
        }
        CHECK(platform_api->test_step());
        CHECK_SELECTED(clicks[i].name, clicks[i].from, clicks[i].to);
        release_and_wait();
    }
    set_string("ab\ncd");
    click_times(3, 4);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("three on a line", 3, 5);
    release_and_wait();
    set_string("");
    for (uint32_t count = 2; count <= 3; count++) {
        click_times(count, 0);
        CHECK(platform_api->test_step());
        CHECK_SELECTED("no text", 0, 0);
        release_and_wait();
    }

    // A drag goes on by what its press selected.
    set_string("ab cd ef gh");
    click_times(2, 3);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("pressed", 3, 5);
    const struct {
        const char *doing;
        uint32_t at, anchor, caret;
    } moves[] = {
        {"within the word", 4, 3, 5},
        {"onto the next", 6, 3, 8},
        {"onto the one before", 0, 5, 0},
        {"back", 3, 3, 5},
    };
    for (uint32_t i = 0; i < sizeof moves / sizeof moves[0]; i++) {
        point_to(moves[i].at);
        CHECK(platform_api->test_step());
        CHECK_SELECTED(moves[i].doing, moves[i].anchor, moves[i].caret);
    }
    release_and_wait();
    set_string("ab\ncd\nef");
    click_times(3, 4);
    point_to(0);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("three clicks and a drag to another line", 5, 0);
    release_and_wait();

    // Two clicks select all of a masked field.
    gfx_api->text_update(element_of(field)->text, nullptr, &(cog_gfx_text_style){.size = 20, .mask = '*'});
    set_string("ab cde");
    settle_text();
    click_times(2, 1);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("two on a masked field", 0, 6);
}

CARET_TEST(ui_selects_a_word_by_two_clicks_and_a_line_by_three, clicking)

// ---- a drag past the field's side selects on as time passes
// Go's TestADragPastTheFieldsSideScrollsItsLineOn, TestADragReachesTheFurtherPastTheSideTheFurtherThePointerIs and the
// plugin's TestADragPastAFieldsSideSelectsOnAsTimePasses. Changed: the caret is checked against where the drag has
// got to in the text, gfx's nearest place there, at eight updates a second, the other side's start found where the line
// slid to, where Go's counted characters ten units wide.

// The place of field's text nearest x across from its origin.
static uint32_t place_at(float x) {
    return gfx_api->text_get_offset_at(text_in(field), (cog_vec2){x, gfx_api->text_get_caret(text_in(field), 0).y + 1});
}

static void dragging_past_the_side(void) {
    char text[201];
    memset(text, 'a', 200);
    text[200] = 0;
    make_field(text, 30);
    ui_api->set_settings(ui, &(cog_ui_settings){.text_drag_scroll_time = 0.25f});
    const cog_transform *drawn = ecs_api->entity_read(scene_world, field, scene_api->transform_component());
    float origin = drawn->position.x;
    press_at(0);
    CHECK(platform_api->test_step());
    // 50 units past the side, it goes on 25 an update, as 50 take a quarter of a second.
    platform_api->test_mouse_move((cog_vec2){250, point_of(0, 0).y});
    for (int i = 1; i <= 8; i++) {
        CHECK(platform_api->test_step());
        CHECK_SELECTED("past the right side", 0, place_at(200 - origin + 25.0f * (float)i));
    }
    // Past the other side it starts from that, where the line has slid to, however long it was past this one.
    float slid = ((const cog_transform *)ecs_api->entity_read(scene_world, field, scene_api->transform_component()))->position.x;
    CHECK(slid < origin);
    platform_api->test_mouse_move((cog_vec2){-50, point_of(0, 0).y});
    CHECK(platform_api->test_step());
    CHECK_SELECTED("past the left side", 0, place_at(-slid - 25));
    // On to the start, where the line slides back.
    for (int i = 0; i < 40; i++) CHECK(platform_api->test_step());
    CHECK_SELECTED("to the start", 0, 0);
    // Inside it stands where the pointer is.
    point_to(2);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("inside", 0, 2);
    release_and_wait();

    // The further past, the further it reaches.
    press_at(0);
    CHECK(platform_api->test_step());
    platform_api->test_mouse_move((cog_vec2){300, point_of(0, 0).y});
    CHECK(platform_api->test_step());
    CHECK_SELECTED("further past", 0, place_at(200 - origin + 50));
}

CARET_TEST(ui_selects_on_past_the_fields_side_as_time_passes, dragging_past_the_side)

// ---- a drag of text ends with its hold, and with a key that edits
// Go's TestADragOfTextEndsWithItsHold, TestAKeyThatDoesAnythingInTheFieldEndsTheDrag and
// TestADragOfTextTheGameChangesStartsWhereItShows. Changed: a hold is lost by its target disabled, as cog loses holds;
// and the game sets the selection by its cog_ui_selection, which ends the drag as Go's SetSelection did.

static void ending_drags(void) {
    make_field("abcdef", 30);
    const struct {
        const char *name;
        uint32_t anchor, caret;
    } endings[] = {{"moved", 6, 6}, {"typed", 3, 3}, {"deleted", 2, 2}, {"set by the game", 1, 5}};
    for (uint32_t i = 0; i < sizeof endings / sizeof endings[0]; i++) {
        set_string("abcdef");
        press_at(2);
        CHECK(platform_api->test_step());
        point_to(4);
        CHECK(platform_api->test_step());
        if (i == 0) tap(COG_KEY_END);
        if (i == 1) platform_api->test_text("x");
        if (i == 2) tap(COG_KEY_BACKSPACE);
        if (i == 3) select_in(1, 5);
        CHECK(platform_api->test_step());
        point_to(1);
        CHECK(platform_api->test_step());
        CHECK_SELECTED(endings[i].name, endings[i].anchor, endings[i].caret);
        release_and_wait();
    }

    // The game's text shorter while it is selected in: the drag goes on from where it shows.
    set_string("abcdef");
    press_at(5);
    CHECK(platform_api->test_step());
    set_string("abc");
    point_to(1);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("text that is shorter", 3, 1);
    release_and_wait();
}

CARET_TEST(ui_ends_a_drag_of_text_with_a_key_that_edits_or_the_games_selection, ending_drags)

// ---- the selection children
// Go's TestTheSelectionIsDrawnUnderTheTextOnceForEachLine, the plugin's TestTheSelectionIsDrawnUnderTheTextItCovers
// and TestASelectionOfTheGamesIsDrawnInItsPlace, and multiline_test.go's TestASelectionIsDrawnOnEachLineAndMovesWithThem.
// Changed: the selection is the game's child entities, flagged COG_UI_SELECTION, at most three, the rest of the
// first line, the block of whole lines between, as wide as the text's block, and the start of the last, which ui places
// in order and hides by an empty clip, where Go drew a stretch for each line; they draw over the text, by the tree, so
// the game gives them a translucent colour.

static cog_entity selection_children[3];

// Whether the index'th selection child shows: cut by no clip, or by one that leaves some of it.
static bool child_shows(uint32_t index) {
    const cog_clip *clip = ecs_api->entity_read(scene_world, selection_children[index], scene_api->clip_component());
    return !clip || (clip->rect.w > 0 && clip->rect.h > 0);
}

// The index'th selection child's box.
static cog_rect child_box(uint32_t index) {
    return ((const cog_ui_box *)ecs_api->entity_read(scene_world, selection_children[index], ui_api->box_component()))->rect;
}

// rect, in field's text's units, +Y up from its origin, in the root's, +Y down.
static cog_rect in_root(cog_rect rect) {
    const cog_transform *drawn = ecs_api->entity_read(scene_world, field, scene_api->transform_component());
    return (cog_rect){drawn->position.x + rect.x, -drawn->position.y - rect.y - rect.h, rect.w, rect.h};
}

// Whether the index'th selection child lies over rect, in the root's units.
static bool child_over(uint32_t index, cog_rect rect) {
    cog_rect box = child_box(index);
    return !memcmp(&box, &rect, sizeof box);
}

static void selection_children_placed(void) {
    const char *text = "abc\ndef\nghi";
    make_field(text, 100);
    for (uint32_t i = 0; i < 3; i++)
        selection_children[i] = element(field, (cog_ui_element){.flags = COG_UI_SELECTION, .color = {0, 0, 255, 96}});
    CHECK(platform_api->test_step());
    for (uint32_t i = 0; i < 3; i++) CHECK(!child_shows(i));
    cog_gfx_text drawn = text_in(field);

    // Three lines: the rest of the first, the block of the second, and the start of the last.
    start_editing();
    select_in(1, 9);
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    for (uint32_t i = 0; i < 3; i++) CHECK(child_shows(i));
    cog_rect start = gfx_api->text_get_caret(drawn, 1), first_end = gfx_api->text_get_caret(drawn, 3);
    cog_rect last_start = gfx_api->text_get_caret(drawn, 8), end = gfx_api->text_get_caret(drawn, 9);
    cog_rect first = in_root((cog_rect){start.x, start.y, first_end.x - start.x, start.h});
    cog_rect last = in_root((cog_rect){last_start.x, end.y, end.x - last_start.x, end.h});
    CHECK(child_over(0, first));
    CHECK(child_over(2, last));
    cog_rect block = child_box(1);
    CHECK_EQ_FLOAT(first.y + first.h, block.y, 0);
    CHECK_EQ_FLOAT(last.y - first.y - first.h, block.h, 0);
    CHECK_EQ_FLOAT(gfx_api->text_get_info(drawn).size.x, block.w, 0.01f);

    // Two lines: two, the third hidden.
    select_in(6, 2);
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    CHECK(child_shows(0) && child_shows(1) && !child_shows(2));
    float second = gfx_api->text_get_caret(drawn, 2).x;
    CHECK(child_over(0, in_root((cog_rect){second, start.y, first_end.x - second, start.h})));
    cog_rect line_start = gfx_api->text_get_caret(drawn, 4), line_end = gfx_api->text_get_caret(drawn, 6);
    CHECK(child_over(1, in_root((cog_rect){line_start.x, line_end.y, line_end.x - line_start.x, line_end.h})));

    // One line: one, the others hidden.
    select_in(5, 6);
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    CHECK(child_shows(0) && !child_shows(1) && !child_shows(2));
    cog_rect from = gfx_api->text_get_caret(drawn, 5), to = gfx_api->text_get_caret(drawn, 6);
    CHECK(child_over(0, in_root((cog_rect){from.x, from.y, to.x - from.x, from.h})));

    // A bare caret, or the field no longer edited, shows none.
    select_in(5, 5);
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    for (uint32_t i = 0; i < 3; i++) CHECK(!child_shows(i));
    select_in(0, 11);
    CHECK(platform_api->test_step());
    tap(COG_KEY_ESCAPE);
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    CHECK(!ui_api->get_editing(ui).index);
    for (uint32_t i = 0; i < 3; i++) CHECK(!child_shows(i));
}

CARET_TEST(ui_places_the_selection_children_by_lines_in_order, selection_children_placed)
