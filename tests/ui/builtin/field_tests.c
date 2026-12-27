// Text fields (api.md, ui; architecture.md, UI, Text fields), each in a child stepping a headless cog_test_run of a
// 640 by 200 target under an orthographic camera of one unit a pixel, eight steps a second, one update each, whose
// update takes the input, keeps its interactions and lays the tree out: editing started by a left press and by the
// press action, typing, Backspace and Delete into the field's own string by gfx's characters, max_length and allow,
// Enter submitting, dismiss, a press elsewhere, focus moving and the field disabled or gone ending editing, focus a click
// gave going back, keys held as editing starts, the game starting and stopping editing, text input of the
// field's kind, the editing state, the caret child at gfx's caret, blinking, and the text ui makes each field, its own
// where fields share an element's text or are a prefab's copies, and gone with the field.
//
// Go's text field tests at 6986f91c (libs/ui/textfield_test.go, editedtext_test.go and textfieldrequest_test.go) are
// each named where they are ported, with where cog changed. Throughout: an element is its entity, and a field's
// string is cog_ui_field's, which ui rewrites itself, so where Go's typist answered each edit and listed its string,
// these read it once the update is done; what is told is listed as Go's typist listed it, its editing, focus
// and clicks, and its other kinds left out; and the caret is placed through the press's place or the game's
// cog_ui_selection, where Go's moving keys placed it, which caret_tests.c ports.

#include "ui/builtin/ui.h"
#include "cog.h"
#include "run.h"
#include "test.h"
#include "ui/stand_ins.h"

#include "scene/builtin/scene_run.h"

#include <math.h>
#include <string.h>

static cog_ui ui;

// The interactions the last update's ui_api->input found.
static cog_ui_interaction told[64];
static uint32_t told_count;

static void update_ui(void *) {
    ui_api->input(ui);
    uint32_t count;
    const cog_ui_interaction *interactions = ui_api->get_interactions(ui, &count);
    told_count = count < 64 ? count : 64;
    if (told_count) memcpy(told, interactions, told_count * sizeof *told);
    ui_api->update(ui);
}

static const float step_time = 0.125f;

// What ui turned text input to, last, and how many times.
static cog_text_input text_input;
static uint32_t text_input_count;

static void record_text_input(cog_text_input kind) {
    text_input = kind;
    text_input_count++;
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

// The scene and its ui under an orthographic camera of one unit a pixel, with a root as large as the target, which
// shows nothing: a root's space is the window's. ui's text input goes to the recorder.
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

// A field of field's, holding string, in the default font at 20 units an em, by a text of its own, placed by its left
// and top edges at x, y, 200 by 30, higher than a line.
static cog_entity field_at(cog_entity parent, float x, float y, const char *string, cog_ui_field field) {
    field.string = (char *)string;
    const cog_ui_element e = {.flags = COG_UI_LEFT | COG_UI_TOP,
                              .edges = {x, y, 0, 0},
                              .width = 200,
                              .height = 30,
                              .text = gfx_api->text_create(core_api->new_resource_id(),
                                                           gfx_api->font_get("cog:fonts/default"), "",
                                                           &(cog_gfx_text_style){.size = 20})};
    return node_with(parent, (const cog_component[]){ui_api->element_component(), ui_api->field_component()},
                     (const void *const[]){&e, &field}, 2);
}

// A focusable grey colour panel at x, y, 100 by 20: Go's button.
static cog_entity button_at(cog_entity parent, float x, float y) {
    return element(parent, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP | COG_UI_FOCUSABLE,
                                            .edges = {x, y, 0, 0},
                                            .width = 100,
                                            .height = 20,
                                            .color = {100, 100, 100, 255}});
}

// Go's newFieldTypist's screen: a field of string at the top, a button below it, and an empty field below that, of
// which the first two take the given limits.
static cog_entity fields[2], button;

static void make_screen(const char *string, cog_ui_field limits) {
    cog_entity root = make_ui();
    fields[0] = field_at(root, 0, 0, string, limits);
    button = button_at(root, 0, 40);
    fields[1] = field_at(root, 0, 80, "", (cog_ui_field){});
    CHECK(settle_embedded("cog:fonts/default", &cog_gfx_font_resource));
    // Carets answer once the texts are READY.
    do CHECK(platform_api->test_step());
    while (gfx_api->text_get_state(text_in(fields[0])) != COG_RESOURCE_READY ||
           gfx_api->text_get_state(text_in(fields[1])) != COG_RESOURCE_READY);
    CHECK(platform_api->test_step());
}

// ---- injected input, as Go's player gives it

static void point_to(float x, float y) {
    platform_api->test_mouse_move((cog_vec2){x, y});
}

static void press_at(float x, float y) {
    point_to(x, y);
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
}

static void click_at(float x, float y) {
    press_at(x, y);
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
}

// Go's pressAndGoToTextEnd: a press on the first field past its text's end, which places the caret there.
static void press_at_end(void) {
    press_at(190, 10);
}

// Releases the left button away from every element.
static void release_elsewhere(void) {
    point_to(500, 150);
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
}

static void tap(cog_key key) {
    platform_api->test_key_down(key);
    platform_api->test_key_up(key);
}

// ---- what was told, as Go's typist lists it

// The name tests give entity: 1 and 3 for the fields and 2 for the button, as Go's IDs, 0 for any other.
static int name_of(cog_entity entity) {
    if (same_entity(entity, fields[0])) return 1;
    if (same_entity(entity, button)) return 2;
    if (same_entity(entity, fields[1])) return 3;
    return 0;
}

static const char *listed(uint8_t kind) {
    switch (kind) {
    case COG_UI_EDIT_START: return "start";
    case COG_UI_EDIT: return "edit";
    case COG_UI_SUBMIT: return "submit";
    case COG_UI_EDIT_END: return "end";
    case COG_UI_FOCUS_IN: return "in";
    case COG_UI_FOCUS_OUT: return "out";
    case COG_UI_CLICK: return "click";
    case COG_UI_DISMISS: return "dismiss";
    default: return nullptr;
    }
}

// Whether the last update told of want, "start 1, edit 1" and so on, of the kinds Go's typist lists.
static bool told_list(const char *want, const char *file, int line) {
    char list[512] = "";
    int at = 0;
    for (uint32_t i = 0; i < told_count && at < (int)sizeof list; i++) {
        const char *name = listed(told[i].kind);
        if (name)
            at += snprintf(list + at, sizeof list - (size_t)at, "%s%s %d", at ? ", " : "", name,
                           name_of(told[i].entity));
    }
    if (!strcmp(list, want)) return true;
    char message[1200];
    snprintf(message, sizeof message, "told of \"%s\", want \"%s\"", list, want);
    return test_check(false, file, line, message);
}

// Steps once, then checks the update told of want.
#define STEP_TOLD(want)                                                                                                \
    do {                                                                                                               \
        CHECK(platform_api->test_step());                                                                              \
        if (!told_list((want), __FILE__, __LINE__)) return;                                                           \
    } while (0)

#define CHECK_EDITING(entity) CHECK(same_entity((entity), ui_api->get_editing(ui)))
#define CHECK_FOCUS(entity) CHECK(same_entity((entity), ui_api->get_focus(ui)))

static cog_ui_selection selection_of(cog_entity field) {
    const cog_ui_selection *selection = ecs_api->entity_read(scene_world, field, ui_api->selection_component());
    return selection ? *selection : (cog_ui_selection){UINT32_MAX, UINT32_MAX};
}

// Writes field's selection, as the game sets it, drained at once.
static void select_in(cog_entity field, uint32_t anchor, uint32_t caret) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_set_or_add(buffer, &field, 1, ui_api->selection_component(),
                                       &(cog_ui_selection){anchor, caret});
    drain(scene_world, buffer);
}

// Sets field's string, as the game may at any time.
static void set_string(cog_entity field, const char *string) {
    cog_ui_field *typed = ecs_api->entity_write(scene_world, field, ui_api->field_component());
    ecs_api->string_set(&typed->string, string);
}

// What the children's log sink heard: the messages holding heard.text.
static struct {
    const char *text;
    uint32_t count;
} heard;

static void hear(void *, cog_log_level, const char *message) {
    if (strstr(message, heard.text)) __atomic_add_fetch(&heard.count, 1, __ATOMIC_RELAXED);
}

static uint32_t ui_states_of(cog_entity entity) {
    const cog_ui_state *state = ecs_api->entity_read(scene_world, entity, ui_api->state_component());
    return state ? state->states : 0;
}

#define FIELD_TEST(name, fn)                                                                                           \
    BODY(fn)                                                                                                           \
    TEST_CHILD(name##_child) {                                                                                         \
        test_stand_ins.set_text_input = record_text_input;                                                             \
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

// e and U+0301, its acute accent: one character.
#define ACCENT "\xCC\x81"

// ---- a press starts editing, and typing rewrites its string in the same update
// Go's TestAPressOnAFieldStartsEditingItAndWhatIsTypedIsToldOfInTheSameUpdate,
// TestWhatIsTypedInOneUpdateIsKeptInItsOrder and TestAnInteractionOfEditingIsOfTheFieldAndNoButton. Changed: each edit
// is told, and the string read once the update is done; the press places the caret, here past the
// text's end, where Go's moved it there by a key; and text input, of the field's kind, is checked on as
// editing starts and off as it ends.

static void typing(void) {
    make_screen("ab", (cog_ui_field){.kind = COG_TEXT_INPUT_EMAIL});
    CHECK_EDITING((cog_entity){});
    platform_api->test_text("x");
    STEP_TOLD("");
    CHECK_EQ_STR("ab", string_in(fields[0]));
    CHECK_EQ_UINT(0, text_input_count);

    press_at_end();
    platform_api->test_text("c");
    STEP_TOLD("start 1, edit 1");
    CHECK_EQ_STR("abc", string_in(fields[0]));
    CHECK_EDITING(fields[0]);
    CHECK(!ui_api->get_focus(ui).index);
    CHECK_EQ_INT(COG_TEXT_INPUT_EMAIL, text_input);
    CHECK_EQ_UINT(3, selection_of(fields[0]).caret);
    CHECK_EQ_UINT(3, selection_of(fields[0]).anchor);
    CHECK(ui_api->is_navigation_taken(ui));
    CHECK(ui_states_of(fields[0]) & COG_UI_EDITING);
    platform_api->test_text("\xC3\xA9");
    STEP_TOLD("edit 1");
    CHECK_EQ_STR("abc\xC3\xA9", string_in(fields[0]));
    CHECK_EQ_UINT(5, selection_of(fields[0]).caret);

    // In their order, each edit told, of the field and no button.
    platform_api->test_text("he");
    tap(COG_KEY_BACKSPACE);
    platform_api->test_text("y");
    STEP_TOLD("edit 1, edit 1, edit 1");
    CHECK_EQ_STR("abc\xC3\xA9hy", string_in(fields[0]));
    for (uint32_t i = 0; i < told_count; i++)
        if (told[i].kind == COG_UI_EDIT) CHECK_EQ_UINT(0, told[i].button);
    // What is typed just before another field starts keeps its selection, kept once editing ends.
    platform_api->test_text("z");
    release_elsewhere();
    press_at(5, 85);
    STEP_TOLD("edit 1, end 1, start 3");
    CHECK_EQ_UINT(8, selection_of(fields[0]).caret);
    CHECK(!(ui_states_of(fields[0]) & COG_UI_EDITING));
    tap(COG_KEY_ENTER);
    STEP_TOLD("submit 3, end 3");
    CHECK_EQ_INT(COG_TEXT_INPUT_OFF, text_input);
}

FIELD_TEST(ui_a_press_on_a_field_starts_editing_it_and_typing_rewrites_its_text_in_the_same_update, typing)

// ---- a press in the field being edited asks for text input again
// Not in Go: an on-screen keyboard the player closed comes back by it. Editing goes on, the press placing the caret.

static void pressing_again(void) {
    make_screen("ab", (cog_ui_field){.kind = COG_TEXT_INPUT_NUMBER});
    press_at_end();
    STEP_TOLD("start 1");
    release_elsewhere();
    platform_api->test_text("c");
    STEP_TOLD("edit 1");
    CHECK_EQ_UINT(1, text_input_count);

    press_at(1, 10);
    STEP_TOLD("");
    CHECK_EDITING(fields[0]);
    CHECK_EQ_UINT(2, text_input_count);
    CHECK_EQ_INT(COG_TEXT_INPUT_NUMBER, text_input);
    CHECK_EQ_UINT(0, selection_of(fields[0]).anchor);
    CHECK_EQ_UINT(0, selection_of(fields[0]).caret);
    // Holding it, dragging and releasing it ask nothing more, nor does another button's press.
    point_to(190, 10);
    STEP_TOLD("");
    CHECK_EQ_UINT(3, selection_of(fields[0]).caret);
    release_elsewhere();
    STEP_TOLD("");
    point_to(1, 10);
    platform_api->test_mouse_button_down(COG_MOUSE_MIDDLE);
    platform_api->test_mouse_button_up(COG_MOUSE_MIDDLE);
    STEP_TOLD("click 1, in 1");
    CHECK_EQ_UINT(2, text_input_count);
}

FIELD_TEST(ui_asks_for_text_input_again_by_a_press_in_the_field_being_edited, pressing_again)

// ---- Backspace and Delete remove a character as the player sees one
// Go's TestBackspaceAndDeleteRemoveACharacter and TestDeleteRemovesTheCharacterBehindTheCaret.

static void deleting(void) {
    make_screen("ae" ACCENT, (cog_ui_field){});
    press_at_end();
    tap(COG_KEY_DELETE);
    STEP_TOLD("start 1");
    CHECK_EQ_UINT(4, selection_of(fields[0]).caret);
    tap(COG_KEY_BACKSPACE);
    STEP_TOLD("edit 1");
    CHECK_EQ_STR("a", string_in(fields[0]));
    CHECK_EQ_UINT(1, selection_of(fields[0]).caret);
    platform_api->test_key_down(COG_KEY_BACKSPACE);
    platform_api->test_key_down(COG_KEY_BACKSPACE);
    STEP_TOLD("edit 1");
    platform_api->test_key_up(COG_KEY_BACKSPACE);
    CHECK_EQ_STR("", string_in(fields[0]));
    CHECK_EQ_UINT(0, selection_of(fields[0]).caret);

    // The game's longer text has the caret before its end, and Delete takes what is behind it.
    set_string(fields[0], "abc");
    select_in(fields[0], 1, 1);
    tap(COG_KEY_DELETE);
    platform_api->test_text("x");
    STEP_TOLD("edit 1, edit 1");
    CHECK_EQ_STR("axc", string_in(fields[0]));
    CHECK_EQ_UINT(2, selection_of(fields[0]).caret);
}

FIELD_TEST(ui_backspace_and_delete_remove_a_character_as_the_player_sees_one, deleting)

// ---- the caret's place is kept until the text reaches it, and one inside a character edits before it
// Go's TestTheCaretsPlaceIsKeptUntilTheTextReachesIt and TestACaretInsideACharacterEditsBeforeIt.

static void keeping_the_caret(void) {
    make_screen("ab", (cog_ui_field){});
    press_at_end();
    platform_api->test_text("c");
    STEP_TOLD("start 1, edit 1");
    set_string(fields[0], "a");
    // What changes nothing moves nothing.
    tap(COG_KEY_DELETE);
    STEP_TOLD("");
    CHECK_EQ_UINT(3, selection_of(fields[0]).caret);
    platform_api->test_text("x");
    STEP_TOLD("edit 1");
    CHECK_EQ_STR("ax", string_in(fields[0]));
    CHECK_EQ_UINT(2, selection_of(fields[0]).caret);

    set_string(fields[0], "\xC3\xA9");
    select_in(fields[0], 1, 1);
    platform_api->test_text("x");
    STEP_TOLD("edit 1");
    CHECK_EQ_STR("x\xC3\xA9", string_in(fields[0]));
}

FIELD_TEST(ui_keeps_the_carets_place_until_the_text_reaches_it_and_edits_before_a_character_inside, keeping_the_caret)

// ---- control characters and separators are never typed
// Go's TestControlCharactersAndLineBreaksAreNotTyped. Changed: platform drops control characters itself, so the line
// and paragraph separators and DEL are what reach ui here.

static void typing_no_controls(void) {
    make_screen("", (cog_ui_field){});
    press_at(2, 10);
    platform_api->test_text("\xE2\x80\xA8\xE2\x80\xA9\x7F\xC2\x85");
    STEP_TOLD("start 1");
    CHECK_EQ_STR("", string_in(fields[0]));
    // A joiner is none of them.
    platform_api->test_text("\xE2\x80\x8D");
    STEP_TOLD("edit 1");
    CHECK_EQ_STR("\xE2\x80\x8D", string_in(fields[0]));
}

FIELD_TEST(ui_types_no_control_characters_and_no_line_or_paragraph_separators, typing_no_controls)

// ---- max_length and allow
// Go's TestAFieldTakesNoMoreCharactersThanItsMaxLength, TestWhatIsSelectedMakesRoomForWhatTakesItsPlace,
// TestATextLongerThanItsMaxLengthTakesNothing and TestAFieldLeavesOutTheRunesItDoesNotAllow. Changed: the selection
// is the game's cog_ui_selection, where Go's moved it by Shift and the arrows.

static void limiting_the_length(void) {
    make_screen("a", (cog_ui_field){.max_length = 3});
    press_at_end();
    platform_api->test_text("bcd");
    STEP_TOLD("start 1, edit 1");
    CHECK_EQ_STR("abc", string_in(fields[0]));
    // An accent is of the character before it.
    platform_api->test_text(ACCENT "x");
    STEP_TOLD("edit 1");
    CHECK_EQ_STR("abc" ACCENT, string_in(fields[0]));
    tap(COG_KEY_BACKSPACE);
    platform_api->test_text("\xC3\xA9");
    STEP_TOLD("edit 1, edit 1");
    CHECK_EQ_STR("ab\xC3\xA9", string_in(fields[0]));

    // What is selected makes room for what takes its place.
    set_string(fields[0], "abc");
    select_in(fields[0], 3, 1);
    platform_api->test_text("xyz");
    STEP_TOLD("edit 1");
    CHECK_EQ_STR("axy", string_in(fields[0]));

    // A text the game made longer takes nothing, and the selection stays.
    set_string(fields[0], "abcde");
    select_in(fields[0], 5, 4);
    platform_api->test_text("x");
    STEP_TOLD("");
    CHECK_EQ_UINT(5, selection_of(fields[0]).anchor);
    CHECK_EQ_UINT(4, selection_of(fields[0]).caret);
    select_in(fields[0], 5, 2);
    platform_api->test_text("x");
    STEP_TOLD("edit 1");
    CHECK_EQ_STR("abx", string_in(fields[0]));
}

FIELD_TEST(ui_takes_no_more_characters_than_max_length_once_the_selection_is_gone, limiting_the_length)

// Allows digits alone.
static bool digits(void *payload, uint32_t code_point) {
    (*(uint32_t *)payload)++;
    return code_point >= '0' && code_point <= '9';
}

static uint32_t asked;

static void allowing(void) {
    make_screen("1", (cog_ui_field){.allow = digits, .allow_payload = &asked});
    press_at_end();
    platform_api->test_text("a2-3");
    STEP_TOLD("start 1, edit 1");
    CHECK_EQ_STR("123", string_in(fields[0]));
    CHECK_EQ_UINT(4, asked);
    select_in(fields[0], 2, 3);
    platform_api->test_text("x");
    STEP_TOLD("");
    CHECK_EQ_UINT(2, selection_of(fields[0]).anchor);
    CHECK_EQ_UINT(3, selection_of(fields[0]).caret);
    // The game's own string is not asked of.
    set_string(fields[0], "a");
    tap(COG_KEY_BACKSPACE);
    STEP_TOLD("edit 1");
    CHECK_EQ_STR("", string_in(fields[0]));
    CHECK_EQ_UINT(5, asked);
}

FIELD_TEST(ui_leaves_out_what_allow_refuses_keeping_the_selection_where_nothing_is_left, allowing)

// ---- Enter submits and ends editing, and types nothing more
// Go's TestEnterSubmitsAndEndsEditingAndTypesNothingMore. Changed: Go's Enter arrived as "\r" typed too, which
// platform drops here.

static void entering(void) {
    make_screen("a", (cog_ui_field){});
    click_at(190, 10);
    STEP_TOLD("start 1, click 1, in 1");
    platform_api->test_text("b");
    platform_api->test_key_down(COG_KEY_ENTER);
    STEP_TOLD("edit 1, submit 1, end 1, out 1");
    CHECK_EDITING((cog_entity){});
    platform_api->test_key_down(COG_KEY_ENTER);
    platform_api->test_key_up(COG_KEY_ENTER);
    platform_api->test_text("c");
    STEP_TOLD("");
    CHECK_EQ_STR("ab", string_in(fields[0]));
}

FIELD_TEST(ui_submits_and_ends_editing_by_enter_and_types_nothing_more, entering)

// ---- dismiss ends editing without submitting, a repeat doing nothing
// Go's TestCancelEndsEditingWithNothingFocused and the plugin's TestEscapeEndsEditing.

static void dismissing(void) {
    make_screen("a", (cog_ui_field){});
    press_at_end();
    STEP_TOLD("start 1");
    CHECK(!ui_api->get_focus(ui).index);
    platform_api->test_key_down(COG_KEY_ESCAPE);
    release_elsewhere();
    STEP_TOLD("end 1");
    // Its repeat and its release reach nothing.
    press_at_end();
    STEP_TOLD("start 1");
    platform_api->test_key_down(COG_KEY_ESCAPE);
    platform_api->test_key_up(COG_KEY_ESCAPE);
    STEP_TOLD("");
    CHECK_EDITING(fields[0]);
    tap(COG_KEY_ESCAPE);
    STEP_TOLD("end 1");
    CHECK_EQ_STR("a", string_in(fields[0]));
}

FIELD_TEST(ui_ends_editing_by_dismiss_without_submitting, dismissing)

// ---- a field in a focus keeper
// Not in Go, whose field kept no focus keepers' cancel: cog ends editing at the first cancel and dismisses the keeper at
// the next, and starts editing no field outside the innermost keeper.

// A focus keeper at the right of the screen, 300 by 100, holding the first field; the second stays outside it.
static void make_kept_screen(void) {
    cog_entity root = make_ui();
    cog_entity keeper = element(root, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP | COG_UI_KEEP_FOCUS_INSIDE,
                                                       .edges = {300, 0, 0, 0},
                                                       .width = 300,
                                                       .height = 100});
    fields[0] = field_at(keeper, 0, 0, "a", (cog_ui_field){});
    fields[1] = field_at(root, 0, 80, "", (cog_ui_field){});
    button = (cog_entity){};
    CHECK(settle_embedded("cog:fonts/default", &cog_gfx_font_resource));
    do CHECK(platform_api->test_step());
    while (gfx_api->text_get_state(text_in(fields[0])) != COG_RESOURCE_READY ||
           gfx_api->text_get_state(text_in(fields[1])) != COG_RESOURCE_READY);
    CHECK(platform_api->test_step());
}

static void dismissing_in_a_keeper(void) {
    make_kept_screen();
    CHECK_FOCUS(fields[0]);
    click_at(490, 10);
    STEP_TOLD("start 1, click 1");
    tap(COG_KEY_ESCAPE);
    STEP_TOLD("end 1");
    CHECK(!ui_api->get_editing(ui).index);
    tap(COG_KEY_ESCAPE);
    STEP_TOLD("dismiss 0");
    CHECK_FOCUS(fields[0]);
}

FIELD_TEST(ui_ends_editing_in_a_keeper_at_the_first_cancel_and_dismisses_it_at_the_next, dismissing_in_a_keeper)

static void outside_a_keeper(void) {
    make_kept_screen();
    // The pointer still clicks it.
    click_at(100, 90);
    STEP_TOLD("click 3");
    CHECK(!ui_api->get_editing(ui).index);
    CHECK_FOCUS(fields[0]);
}

FIELD_TEST(ui_starts_editing_no_field_outside_a_focus_keeper, outside_a_keeper)

// ---- a press elsewhere ends editing, and only the left button starts it
// Go's TestAPressElsewhereEndsEditing and TestOnlyTheLeftButtonStartsEditing.

static void pressing_elsewhere(void) {
    make_screen("a", (cog_ui_field){});
    struct {
        cog_mouse_button button;
        float y;
        const char *want;
    } presses[] = {
        {COG_MOUSE_LEFT, 45, "end 1"},   {COG_MOUSE_RIGHT, 45, "end 1"}, {COG_MOUSE_LEFT, 150, "end 1"},
        {COG_MOUSE_LEFT, 85, "end 1, start 3"}, {COG_MOUSE_LEFT, 5, ""}, {COG_MOUSE_MIDDLE, 5, ""},
    };
    for (uint32_t i = 0; i < sizeof presses / sizeof presses[0]; i++) {
        ui_api->stop_editing(ui);
        press_at(5, 5);
        point_to(500, 150);
        platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
        CHECK(platform_api->test_step());
        CHECK_EDITING(fields[0]);
        point_to(5, presses[i].y);
        platform_api->test_mouse_button_down(presses[i].button);
        STEP_TOLD(presses[i].want);
        point_to(500, 150);
        platform_api->test_mouse_button_up(presses[i].button);
        CHECK(platform_api->test_step());
    }
    ui_api->stop_editing(ui);
    point_to(5, 5);
    platform_api->test_mouse_button_down(COG_MOUSE_RIGHT);
    platform_api->test_mouse_button_up(COG_MOUSE_RIGHT);
    STEP_TOLD("end 1, click 1, in 1");
    CHECK_EDITING((cog_entity){});
}

FIELD_TEST(ui_ends_editing_by_a_press_elsewhere_and_starts_it_by_the_left_button_alone, pressing_elsewhere)

// ---- a disabled field is not edited, and editing ends with its field disabled or gone
// Go's TestADisabledFieldIsNotEdited and TestEditingEndsWithItsFieldDisabledOrGone. Changed: what the game changes is
// laid out by its update, so editing ends at the next input, with the text typed in between taken.

static void disabling(void) {
    make_screen("a", (cog_ui_field){});
    element_of(fields[0])->states = COG_UI_DISABLED;
    CHECK(platform_api->test_step());
    click_at(5, 5);
    STEP_TOLD("");
    ui_api->set_settings(ui, &(cog_ui_settings){.always_show_focus = true});
    ui_api->focus(ui, fields[0]);
    tap(COG_KEY_ENTER);
    STEP_TOLD("in 1");
    CHECK_EDITING((cog_entity){});
    ui_api->focus(ui, (cog_entity){});
    ui_api->set_settings(ui, &(cog_ui_settings){});
    STEP_TOLD("out 1");

    element_of(fields[0])->states = 0;
    CHECK(platform_api->test_step());
    click_at(190, 10);
    STEP_TOLD("start 1, click 1, in 1");
    element_of(fields[0])->states = COG_UI_DISABLED;
    platform_api->test_text("b");
    STEP_TOLD("edit 1");
    CHECK(!(ui_states_of(fields[0]) & COG_UI_EDITING));
    // Focus goes back to nothing, as it was.
    platform_api->test_text("c");
    STEP_TOLD("end 1, out 1");
    CHECK(!ui_api->get_focus(ui).index);
    CHECK_EQ_STR("ab", string_in(fields[0]));

    element_of(fields[0])->states = 0;
    CHECK(platform_api->test_step());
    click_at(5, 5);
    STEP_TOLD("start 1, click 1, in 1");
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_destroy_entities(buffer, &fields[0], 1);
    drain(scene_world, buffer);
    CHECK(platform_api->test_step());
    STEP_TOLD("end 1, out 1");
    CHECK(!ui_api->get_focus(ui).index);
    CHECK_EQ_INT(COG_TEXT_INPUT_OFF, text_input);
}

FIELD_TEST(ui_edits_no_disabled_field_and_ends_editing_with_its_field_disabled_or_gone, disabling)

// ---- the press action edits the focused field at its release, and ends it
// Go's TestOKEditsTheFocusedFieldAtItsReleaseAndEndsIt and TestOKPressesWhatHasFocusWhileAnotherFieldIsEdited.
// Changed: Go's typed text while the action was held, which here is Enter's, so typing nothing.

static void pressing_by_the_action(void) {
    make_screen("a", (cog_ui_field){});
    ui_api->set_settings(ui, &(cog_ui_settings){.always_show_focus = true});
    ui_api->focus(ui, fields[0]);
    STEP_TOLD("in 1");
    platform_api->test_key_down(COG_KEY_ENTER);
    STEP_TOLD("");
    CHECK_EDITING((cog_entity){});
    platform_api->test_key_up(COG_KEY_ENTER);
    STEP_TOLD("click 1, start 1");
    CHECK_EQ_UINT(1, selection_of(fields[0]).caret);
    platform_api->test_text("b");
    STEP_TOLD("edit 1");
    // The press that ends it is used up.
    platform_api->test_key_down(COG_KEY_ENTER);
    STEP_TOLD("submit 1, end 1");
    platform_api->test_key_up(COG_KEY_ENTER);
    STEP_TOLD("");
    CHECK_FOCUS(fields[0]);
    tap(COG_KEY_ENTER);
    STEP_TOLD("click 1, start 1");

    // By a gamepad's, while another field is edited, what has focus is pressed.
    press_at(5, 85);
    point_to(500, 150);
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
    STEP_TOLD("end 1, start 3");
    CHECK_FOCUS(fields[0]);
    platform_api->test_gamepad_connect(0, COG_GAMEPAD_FAMILY_UNKNOWN);
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_SOUTH);
    CHECK(platform_api->test_step());
    platform_api->test_gamepad_button_up(0, COG_GAMEPAD_SOUTH);
    STEP_TOLD("click 1, end 3, start 1");
    // And on the field edited, submits.
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_SOUTH);
    STEP_TOLD("submit 1, end 1");
    platform_api->test_gamepad_button_up(0, COG_GAMEPAD_SOUTH);
    STEP_TOLD("");
}

FIELD_TEST(ui_edits_the_focused_field_by_the_press_action_at_its_release_and_ends_it_by_another, pressing_by_the_action)

// ---- focus moving ends editing, and focus a click gave a field goes back
// Go's TestFocusMovingEndsEditing, TestNavigationActsAtOnceOnAFieldBeingEditedWhileTheFocusedLookIsHidden,
// TestFocusGoesBackWhereAClickOnAFieldTookItFromOnceEditingEnds and TestFocusGoesBackFromOneFieldClickedAfterAnother.

static void moving_focus(void) {
    make_screen("a", (cog_ui_field){});
    ui_api->set_settings(ui, &(cog_ui_settings){.always_show_focus = true});
    ui_api->focus(ui, fields[0]);
    tap(COG_KEY_ENTER);
    STEP_TOLD("in 1, click 1, start 1");
    tap(COG_KEY_TAB);
    STEP_TOLD("end 1, out 1, in 2");
    ui_api->focus(ui, fields[0]);
    tap(COG_KEY_ENTER);
    STEP_TOLD("out 2, in 1, click 1, start 1");
    ui_api->focus(ui, button);
    STEP_TOLD("end 1, out 1, in 2");

    // While the focused look is hidden, next acts at once on the field edited.
    ui_api->set_settings(ui, &(cog_ui_settings){});
    ui_api->focus(ui, (cog_entity){});
    STEP_TOLD("out 2");
    click_at(5, 5);
    STEP_TOLD("start 1, click 1, in 1");
    CHECK(!ui_api->is_focus_shown(ui));
    tap(COG_KEY_TAB);
    STEP_TOLD("end 1, out 1, in 2");
}

FIELD_TEST(ui_ends_editing_as_focus_moves_off_the_field, moving_focus)

// How a test ends editing: Enter, the press action by a gamepad, dismiss, or a press on nothing.
static void end_by(uint32_t way) {
    switch (way) {
    case 0: tap(COG_KEY_ENTER); break;
    case 1:
        platform_api->test_gamepad_button_down(0, COG_GAMEPAD_SOUTH);
        CHECK(platform_api->test_step());
        platform_api->test_gamepad_button_up(0, COG_GAMEPAD_SOUTH);
        break;
    case 2: tap(COG_KEY_ESCAPE); break;
    default: click_at(5, 150); break;
    }
    CHECK(platform_api->test_step());
}

static void giving_focus_back(void) {
    make_screen("a", (cog_ui_field){});
    platform_api->test_gamepad_connect(0, COG_GAMEPAD_FAMILY_UNKNOWN);
    for (uint32_t way = 0; way < 4; way++) {
        ui_api->focus(ui, (cog_entity){});
        CHECK(platform_api->test_step());
        click_at(5, 5);
        STEP_TOLD("start 1, click 1, in 1");
        CHECK_FOCUS(fields[0]);
        end_by(way);
        CHECK(!ui_api->get_focus(ui).index);
        CHECK_EDITING((cog_entity){});

        ui_api->focus(ui, button);
        CHECK(platform_api->test_step());
        click_at(5, 5);
        STEP_TOLD("start 1, click 1, out 2, in 1");
        end_by(way);
        CHECK_FOCUS(button);
    }

    // From one field clicked after another, focus goes back to what had it before the first.
    click_at(5, 5);
    STEP_TOLD("start 1, click 1, out 2, in 1");
    click_at(5, 85);
    STEP_TOLD("end 1, out 1, in 2, start 3, click 3, out 2, in 3");
    tap(COG_KEY_ENTER);
    STEP_TOLD("submit 3, end 3, out 3, in 2");
}

FIELD_TEST(ui_gives_focus_back_where_a_click_on_a_field_took_it_from_once_editing_ends, giving_focus_back)

// ---- a key held as editing starts types nothing until it is released
// Go's TestAKeyHeldAsEditingStartsTypesNothingUntilItIsReleased, TestAKeyReleasedBeforeEditingStartsIsNotUsedUp and
// TestARepeatedKeyHeldAsEditingStartsTypesNothing.

static void holding_keys(void) {
    make_screen("", (cog_ui_field){});
    platform_api->test_key_down(COG_KEY_W);
    platform_api->test_text("w");
    platform_api->test_key_down(COG_KEY_BACKSPACE);
    press_at(5, 5);
    STEP_TOLD("start 1");
    platform_api->test_key_down(COG_KEY_W);
    platform_api->test_text("w");
    STEP_TOLD("");
    // Another key types all the same, and what is typed with no key.
    platform_api->test_key_down(COG_KEY_S);
    platform_api->test_text("s");
    platform_api->test_key_up(COG_KEY_S);
    platform_api->test_text("\xC3\xA9");
    STEP_TOLD("edit 1, edit 1");
    platform_api->test_key_down(COG_KEY_BACKSPACE);
    STEP_TOLD("");
    platform_api->test_key_up(COG_KEY_W);
    platform_api->test_key_down(COG_KEY_W);
    platform_api->test_text("w");
    platform_api->test_key_down(COG_KEY_W);
    platform_api->test_text("w");
    STEP_TOLD("edit 1, edit 1");
    CHECK_EQ_STR("s\xC3\xA9ww", string_in(fields[0]));
    // Released, it is pressed anew.
    platform_api->test_key_up(COG_KEY_BACKSPACE);
    platform_api->test_key_down(COG_KEY_BACKSPACE);
    STEP_TOLD("edit 1");
    CHECK_EQ_STR("s\xC3\xA9w", string_in(fields[0]));

    // A key released before editing starts is not used up.
    ui_api->stop_editing(ui);
    tap(COG_KEY_X);
    release_elsewhere();
    press_at(5, 85);
    platform_api->test_text("x");
    STEP_TOLD("end 1, start 3, edit 3");
}

FIELD_TEST(ui_types_nothing_by_a_key_held_as_editing_starts_until_it_is_released, holding_keys)

// ---- the game starts and stops editing
// Go's TestTheGameStartsEditingAField, TestTheGameStopsEditing, TestFocusGoesBackAsTheGameStopsEditing and
// TestTheGameStartsEditingNoFieldThatCannotBe. Changed: ui_api->start_editing acts at once, and is told at the next
// ui_api->input, and fails for what is no field.

static void starting_by_the_game(void) {
    make_screen("ab", (cog_ui_field){});
    ui_api->start_editing(ui, fields[0]);
    CHECK_EDITING(fields[0]);
    platform_api->test_text("c");
    STEP_TOLD("start 1, edit 1");
    CHECK_EQ_STR("abc", string_in(fields[0]));
    CHECK(!ui_api->get_focus(ui).index);
    ui_api->start_editing(ui, fields[0]);
    STEP_TOLD("");
    // Another field ends this one.
    ui_api->start_editing(ui, fields[1]);
    STEP_TOLD("end 1, start 3");
    ui_api->stop_editing(ui);
    CHECK_EDITING((cog_entity){});
    platform_api->test_text("c");
    STEP_TOLD("end 3");
    ui_api->stop_editing(ui);
    STEP_TOLD("");
    // Editing resumes where it was.
    select_in(fields[0], 1, 1);
    ui_api->start_editing(ui, fields[0]);
    platform_api->test_text("x");
    STEP_TOLD("start 1, edit 1");
    CHECK_EQ_STR("axbc", string_in(fields[0]));

    // Focus a click gave goes back as the game stops editing.
    ui_api->focus(ui, button);
    STEP_TOLD("end 1, in 2");
    click_at(5, 5);
    STEP_TOLD("start 1, click 1, out 2, in 1");
    ui_api->stop_editing(ui);
    STEP_TOLD("end 1, out 1, in 2");

    // What is no field fails, and a disabled field is not edited.
    heard.text = "ui_api->start_editing: ";
    core_api->on_log(hear, nullptr);
    ui_api->start_editing(ui, button);
    CHECK_EQ_UINT(1, heard.count);
    element_of(fields[0])->states = COG_UI_DISABLED;
    CHECK(platform_api->test_step());
    ui_api->start_editing(ui, fields[0]);
    STEP_TOLD("");
    CHECK_EDITING((cog_entity){});
}

FIELD_TEST(ui_starts_and_stops_editing_as_the_game_asks, starting_by_the_game)

// ---- a masked field's text input is a password's
// The decision's kind, of which a field with a mask defaults to password.

static void masking(void) {
    make_screen("ab", (cog_ui_field){});
    cog_gfx_text text = element_of(fields[1])->text;
    gfx_api->text_update(text, nullptr, &(cog_gfx_text_style){.size = 20, .mask = '*'});
    CHECK(platform_api->test_step());
    press_at(5, 85);
    STEP_TOLD("start 3");
    CHECK_EQ_INT(COG_TEXT_INPUT_PASSWORD, text_input);
    release_elsewhere();
    press_at(5, 5);
    STEP_TOLD("end 3, start 1");
    CHECK_EQ_INT(COG_TEXT_INPUT_TEXT, text_input);
}

FIELD_TEST(ui_turns_text_input_on_of_a_passwords_kind_for_a_masked_field, masking)

// ---- the caret child stands at gfx's caret, and blinks
// Go's TestACaretOfItsOwnIsDrawnAsWideAsItIsSet, TestTheCaretBlinks and the plugin's TestTheCaretBlinksByConfig.
// Changed: the caret is the game's child entity, flagged COG_UI_CARET, which ui places and hides, by an empty clip; it
// blinks each 0.5 seconds here, four steps, where Go's default of 530 ms falls between steps.

static cog_entity caret;

// Whether the caret shows: cut by no clip.
static bool caret_shows(void) {
    return !ecs_api->entity_read(scene_world, caret, scene_api->clip_component());
}

// Whether the caret stands at field's caret, as gfx gives it from where the field's text is drawn, its transform, under
// the root's top left, +Y up, two wide as the game set it and a line high.
static bool caret_placed(cog_entity field) {
    const cog_ui_box *box = ecs_api->entity_read(scene_world, caret, ui_api->box_component());
    cog_rect at = gfx_api->text_get_caret(text_in(field), selection_of(field).caret);
    const cog_transform *drawn = ecs_api->entity_read(scene_world, field, scene_api->transform_component());
    cog_rect want = {drawn->position.x + at.x, -drawn->position.y - at.y - at.h, 2, at.h};
    return !memcmp(&box->rect, &want, sizeof want);
}

static void placing_the_caret(void) {
    make_screen("abc", (cog_ui_field){});
    caret = element(fields[0], (cog_ui_element){.flags = COG_UI_CARET, .width = 2, .color = {255, 255, 255, 255}});
    ui_api->set_settings(ui, &(cog_ui_settings){.caret_blink_time = 0.5f});
    CHECK(platform_api->test_step());
    CHECK(ecs_api->entity_read(scene_world, caret, scene_api->clip_component()));
    press_at_end();
    CHECK(platform_api->test_step());
    CHECK(caret_shows());
    CHECK(caret_placed(fields[0]));
    CHECK(gfx_api->text_get_caret(text_in(fields[0]), 2).x > 0);
    for (int i = 0; i < 3; i++) {
        CHECK(platform_api->test_step());
        CHECK(caret_shows());
    }
    CHECK(platform_api->test_step());
    CHECK(!caret_shows());
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    CHECK(!caret_shows());
    CHECK(platform_api->test_step());
    CHECK(caret_shows());
    // Solid while typing, and from then on, at the caret moved once the text's new layout is drawn, the next frame,
    // since what is typed is of a glyph it has already.
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    platform_api->test_text("c");
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(4, selection_of(fields[0]).caret);
    CHECK(caret_shows());
    for (int i = 0; i < 3; i++) {
        CHECK(platform_api->test_step());
        CHECK(caret_shows());
    }
    CHECK(caret_placed(fields[0]));
    CHECK(platform_api->test_step());
    CHECK(!caret_shows());
    ui_api->set_settings(ui, &(cog_ui_settings){.steady_caret = true});
    CHECK(platform_api->test_step());
    CHECK(caret_shows());
    // Hidden once editing ends.
    tap(COG_KEY_ESCAPE);
    CHECK(platform_api->test_step());
    CHECK(ecs_api->entity_read(scene_world, caret, scene_api->clip_component()));
}

FIELD_TEST(ui_places_the_caret_child_at_gfxs_caret_and_blinks_it_while_the_field_is_edited, placing_the_caret)

// ---- settings
// Go's TestACaretBlinkTimeBelowZeroPanics. Changed: cog fails the call, changing nothing.

static void refusing_blink_times(void) {
    make_ui();
    heard.text = "ui_api->set_settings: a setting of";
    core_api->on_log(hear, nullptr);
    ui_api->set_settings(ui, &(cog_ui_settings){.caret_blink_time = -1});
    ui_api->set_settings(ui, &(cog_ui_settings){.caret_blink_time = NAN});
    CHECK_EQ_UINT(2, heard.count);
    CHECK_EQ_FLOAT(0, ui_api->get_settings(ui).caret_blink_time, 0);
}

FIELD_TEST(ui_refuses_a_caret_blink_time_below_zero_or_not_finite, refusing_blink_times)

// ---- the pointer over a field shows the text shape, unless the field has its own
// Go's TestThePointerOverAFieldShowsTheTextShape and the plugin's
// TestThePointerOverAFieldShowsTheTextShapeAndAClickOnItsBackgroundIsOnIt. Changed: a field with COG_UI_OWN_CURSOR
// shows its own shape instead, and what is inside the field, here its caret, gives it the field's.

static void showing_the_text_shape(void) {
    make_screen("ab", (cog_ui_field){});
    caret = element(fields[0], (cog_ui_element){.flags = COG_UI_CARET, .width = 2, .color = {255, 255, 255, 255}});
    ui_api->set_settings(ui, &(cog_ui_settings){.steady_caret = true});
    platform_api->set_cursor(COG_CURSOR_CROSSHAIR);
    point_to(150, 10);
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_CURSOR_TEXT, platform_api->get_cursor());
    // Its caret, under the pointer, gives it the field's.
    click_at(190, 10);
    CHECK(platform_api->test_step());
    const cog_ui_box *box = ecs_api->entity_read(scene_world, caret, ui_api->box_component());
    point_to(box->rect.x + 1, box->rect.y + 1);
    CHECK(platform_api->test_step());
    CHECK(same_entity(fields[0], ui_api->get_target_at(ui, (cog_vec2){box->rect.x + 1, box->rect.y + 1})));
    CHECK_EQ_INT(COG_CURSOR_TEXT, platform_api->get_cursor());
    point_to(150, 45);
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_CURSOR_CROSSHAIR, platform_api->get_cursor());
    // One of its own shows that.
    element_of(fields[1])->flags |= COG_UI_OWN_CURSOR;
    element_of(fields[1])->cursor = COG_CURSOR_HAND;
    point_to(150, 90);
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_CURSOR_HAND, platform_api->get_cursor());
}

FIELD_TEST(ui_shows_the_text_shape_over_a_field_without_its_own_cursor, showing_the_text_shape)

// ---- a password field logs nothing, and two clicks select all of it
// Go's TestAMaskedFieldShowsEachCharacterAsOneRune and TestTheSelectionOfAMaskedFieldIsOfWhatItShows. Changed: the
// mask is the text's style's, which gfx lays out for each character, never the real ones, so nothing of the password
// reaches the log, here of characters the default font lacks, heard at every level; and two clicks select all of it,
// as cog decided, where Go's selected the word of what it shows.

// Ideographs the default font lacks: "password" in Chinese.
#define SECRET "\xE5\xAF\x86\xE7\xA0\x81"

static void hearing_no_password(void) {
    make_screen("", (cog_ui_field){});
    heard.text = SECRET;
    core_api->on_log(hear, nullptr);
    core_api->set_log_level(COG_LOG_TRACE);
    cog_gfx_text text = element_of(fields[0])->text;
    set_string(fields[0], SECRET);
    gfx_api->text_update(text, nullptr, &(cog_gfx_text_style){.size = 20, .mask = '*'});
    CHECK(platform_api->test_step());
    press_at_end();
    platform_api->test_text(SECRET);
    STEP_TOLD("start 1, edit 1");
    CHECK_EQ_INT(COG_TEXT_INPUT_PASSWORD, text_input);
    CHECK_EQ_STR(SECRET SECRET, string_in(fields[0]));
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
    for (int i = 0; i < 6; i++) CHECK(platform_api->test_step());
    click_at(20, 10);
    press_at(20, 10);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(0, selection_of(fields[0]).anchor);
    CHECK_EQ_UINT(12, selection_of(fields[0]).caret);
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(0, heard.count);
}

FIELD_TEST(ui_logs_nothing_of_a_password_and_selects_all_of_it_by_two_clicks, hearing_no_password)

// ---- the game inserts and deletes as typing does
// Go's TestTheGameInsertsAndDeletesInAFieldEdited, TestTheGameInsertsAndDeletesAtTheEndOfAFieldNeverEdited,
// TestAChangeTheGameAsksForIsToldOfTheField, TestTheGameInsertsWhereTheCaretOfAFieldEditedEarlierIs and
// TestAFieldDisabledKeepsItsCaret. Changed: a field keeps the selection its cog_ui_selection holds, which the game
// writes, where Go's SetSelection asked for it; editing resumes where it was, as cog decided, where Go's started at the
// end; and a call on what is no field fails, where Go's asked of an ID found in no tree.

static void driving_by_the_game(void) {
    make_screen("ab", (cog_ui_field){.max_length = 8});
    // At the end of a field never edited, which keeps no selection.
    ui_api->insert_text(ui, fields[0], "c");
    ui_api->insert_text(ui, fields[0], "d");
    ui_api->delete_backward(ui, fields[0]);
    STEP_TOLD("edit 1, edit 1, edit 1");
    CHECK_EQ_STR("abc", string_in(fields[0]));
    CHECK_EQ_UINT(UINT32_MAX, selection_of(fields[0]).caret);
    CHECK_EDITING((cog_entity){});
    // The press finds its place once gfx has laid the text out anew.
    cog_gfx_text text = text_in(fields[0]);
    while (gfx_api->text_get_line(text, 3).last != 3) CHECK(platform_api->test_step());

    // At the caret of the field edited, before what the player types in the same update.
    press_at_end();
    STEP_TOLD("start 1");
    release_elsewhere();
    STEP_TOLD("");
    platform_api->test_text("e");
    ui_api->insert_text(ui, fields[0], "d");
    STEP_TOLD("edit 1, edit 1");
    CHECK_EQ_STR("abcde", string_in(fields[0]));

    // Limits applied, in the order asked.
    select_in(fields[0], 1, 1);
    CHECK(platform_api->test_step());
    ui_api->insert_text(ui, fields[0], "xy");
    ui_api->delete_backward(ui, fields[0]);
    ui_api->insert_text(ui, fields[0], "z\x01w\nvu");
    STEP_TOLD("edit 1, edit 1, edit 1");
    CHECK_EQ_STR("axzwbcde", string_in(fields[0]));
    CHECK_EQ_UINT(4, selection_of(fields[0]).caret);
    // Each told of the field and no button.
    for (uint32_t i = 0; i < told_count; i++) {
        CHECK(same_entity(fields[0], told[i].entity));
        CHECK_EQ_UINT(0, told[i].button);
    }
    // Over the selection.
    select_in(fields[0], 1, 4);
    CHECK(platform_api->test_step());
    ui_api->delete_backward(ui, fields[0]);
    STEP_TOLD("edit 1");
    CHECK_EQ_STR("abcde", string_in(fields[0]));
    CHECK_EQ_UINT(1, selection_of(fields[0]).caret);

    // At the caret of a field edited before, which it moves.
    tap(COG_KEY_ENTER);
    STEP_TOLD("submit 1, end 1");
    ui_api->insert_text(ui, fields[0], "xy");
    STEP_TOLD("edit 1");
    CHECK_EQ_STR("axybcde", string_in(fields[0]));
    CHECK_EQ_UINT(3, selection_of(fields[0]).caret);
    ui_api->delete_backward(ui, fields[0]);
    ui_api->delete_backward(ui, fields[0]);
    STEP_TOLD("edit 1, edit 1");
    CHECK_EQ_STR("abcde", string_in(fields[0]));
    // Its place is kept while the game's text is shorter.
    set_string(fields[0], "");
    ui_api->delete_backward(ui, fields[0]);
    STEP_TOLD("");
    set_string(fields[0], "pq");
    ui_api->insert_text(ui, fields[0], "r");
    STEP_TOLD("edit 1");
    CHECK_EQ_STR("prq", string_in(fields[0]));

    // A disabled field takes none, and keeps its caret.
    element_of(fields[0])->states = COG_UI_DISABLED;
    CHECK(platform_api->test_step());
    ui_api->insert_text(ui, fields[0], "x");
    ui_api->delete_backward(ui, fields[0]);
    STEP_TOLD("");
    CHECK_EQ_STR("prq", string_in(fields[0]));
    element_of(fields[0])->states = 0;
    CHECK(platform_api->test_step());
    ui_api->insert_text(ui, fields[0], "y");
    STEP_TOLD("edit 1");
    CHECK_EQ_STR("pryq", string_in(fields[0]));

    // What is no field fails the call.
    heard.text = "is no element with cog_ui_field";
    core_api->on_log(hear, nullptr);
    ui_api->insert_text(ui, button, "x");
    ui_api->delete_backward(ui, button);
    CHECK_EQ_UINT(2, heard.count);
    STEP_TOLD("");
}

FIELD_TEST(ui_inserts_and_deletes_as_the_game_asks_at_the_next_input, driving_by_the_game)

// ---- the text ui makes each field

// An element's text in the default font at 20 units an em, for fields, its own string shown nowhere.
static cog_gfx_text make_shared_text(void) {
    return gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), "shared",
                                &(cog_gfx_text_style){.size = 20});
}

// Whether text is still there, asked silently.
static bool is_there(cog_gfx_text text) {
    return text.id && core_api->resource_object(text.id, &cog_gfx_text_resource, nullptr, nullptr, nullptr);
}

static void sharing_a_text(void) {
    make_screen("ab", (cog_ui_field){});
    cog_gfx_text shared = make_shared_text(), others = element_of(fields[1])->text;
    element_of(fields[0])->text = element_of(fields[1])->text = shared;
    press_at_end();
    platform_api->test_text("c");
    STEP_TOLD("start 1, edit 1");
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
    press_at(5, 85);
    platform_api->test_text("xy");
    STEP_TOLD("click 1, in 1, end 1, out 1, start 3, edit 3");
    CHECK_EQ_STR("abc", string_in(fields[0]));
    CHECK_EQ_STR("xy", string_in(fields[1]));
    CHECK_EQ_STR("abc", gfx_api->text_get_info(text_in(fields[0])).string);
    CHECK_EQ_STR("xy", gfx_api->text_get_info(text_in(fields[1])).string);
    CHECK_EQ_STR("shared", gfx_api->text_get_info(shared).string);

    // A change of the shared style reaches each.
    gfx_api->text_update(shared, nullptr, &(cog_gfx_text_style){.size = 10, .mask = '*'});
    CHECK(platform_api->test_step());
    for (int i = 0; i < 2; i++) CHECK_EQ_INT('*', gfx_api->text_get_info(text_in(fields[i])).style.mask);

    // With no text a field shows nothing, is edited no more, mid-composition too, and keeps its string.
    cog_gfx_text drawn = text_in(fields[1]);
    platform_api->test_composition("zz", 2, 2);
    CHECK(platform_api->test_step());
    element_of(fields[1])->text = (cog_gfx_text){};
    CHECK(platform_api->test_step());
    CHECK_EDITING((cog_entity){});
    CHECK(!is_there(drawn));
    CHECK(!text_in(fields[1]).id);
    element_of(fields[1])->text = others;
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("xy", gfx_api->text_get_info(text_in(fields[1])).string);
}

FIELD_TEST(ui_gives_each_of_two_fields_sharing_a_text_its_own, sharing_a_text)

// Copies of a prefab of one field holding "ab", under parent, count of them, into copies.
static void copy_field(cog_command_buffer buffer, cog_prefab prefab, cog_entity parent, uint32_t count,
                       cog_entity *copies) {
    cog_node nodes[3] = {{.parent = parent}, {.parent = parent}, {.parent = parent}};
    CHECK(ecs_api->command_buffer_instantiate_prefab(
        buffer, &(cog_prefab_copies){.prefab = prefab,
                                     .count = count,
                                     .components = (const cog_component[]){scene_api->node_component()},
                                     .values = (const void *const[]){nodes},
                                     .component_count = 1,
                                     .roots = copies}));
}

static void copying_and_ending(void) {
    make_screen("", (cog_ui_field){});
    cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
    const cog_ui_element e = {.flags = COG_UI_FLOATING, .width = 200, .height = 30, .text = make_shared_text()};
    const cog_component components[] = {scene_api->node_component(), ui_api->element_component(),
                                        ui_api->field_component()};
    cog_entity recorded, copies[3], brief;
    ecs_api->command_buffer_create_entities(
        buffer, 1, components, (const void *const[]){&(cog_node){}, &e, &(cog_ui_field){.string = "ab"}}, 3, &recorded);
    cog_prefab prefab = ecs_api->prefab_create(core_api->new_resource_id(), buffer, recorded);
    buffer = ecs_api->world_get_command_buffer(scene_world);
    copy_field(buffer, prefab, button, 3, copies);
    // One gone in the drain that makes it leaves nothing.
    copy_field(buffer, prefab, button, 1, &brief);
    ecs_api->command_buffer_destroy_entities(buffer, &brief, 1);
    drain(scene_world, buffer);
    CHECK(platform_api->test_step());

    // Each begins with the prefab's string, and then has its own.
    ui_api->insert_text(ui, copies[0], "c");
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("abc", string_in(copies[0]));
    CHECK_EQ_STR("ab", string_in(copies[1]));
    CHECK_EQ_STR("ab", ((const cog_ui_field *)ecs_api->prefab_read(prefab, recorded, ui_api->field_component()))->string);
    cog_gfx_text drawn[3];
    for (int i = 0; i < 3; i++) CHECK(is_there(drawn[i] = text_in(copies[i])));
    CHECK_EQ_STR("abc", gfx_api->text_get_info(drawn[0]).string);
    CHECK_EQ_STR("ab", gfx_api->text_get_info(drawn[1]).string);

    // The text goes with the entity, with its cog_ui_field, the element's own then showing, hidden or not, and with
    // the ui, which leaves no entity showing it.
    put(scene_world, copies[1], scene_api->visibility_component(), &(cog_visibility){.visible = false});
    CHECK(platform_api->test_step());
    CHECK(is_there(drawn[1]));
    buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_destroy_entities(buffer, &copies[0], 1);
    ecs_api->command_buffer_remove(buffer, &copies[1], 1, ui_api->field_component());
    drain(scene_world, buffer);
    CHECK(platform_api->test_step());
    CHECK(!is_there(drawn[0]) && !is_there(drawn[1]) && is_there(drawn[2]));
    CHECK(!text_in(copies[1]).id);
    put(scene_world, copies[1], scene_api->visibility_component(), &(cog_visibility){.visible = true, .layers = 1});
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(e.text.id, text_in(copies[1]).id);
    ui_api->destroy(ui);
    CHECK(!is_there(drawn[2]));
    CHECK(!text_in(copies[2]).id);
    platform_api->on_update(nullptr, nullptr);
    CHECK(platform_api->test_step());

    // A ui outliving its world destroys them too.
    ui = ui_api->create(scene);
    ui_api->update(ui);
    drawn[2] = text_in(copies[2]);
    CHECK(is_there(drawn[2]));
    platform_api->on_render(nullptr, nullptr);
    ecs_api->world_destroy(scene_world);
    ui_api->destroy(ui);
    CHECK(!is_there(drawn[2]));
}

FIELD_TEST(ui_gives_a_copy_of_a_field_its_own_string_and_leaves_no_text_of_one_gone, copying_and_ending)
