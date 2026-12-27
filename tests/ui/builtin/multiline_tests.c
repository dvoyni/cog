// One line and many in a text field (api.md, ui; architecture.md, UI, Text fields), each in a child stepping a
// headless cog_test_run of a 640 by 200 target under an orthographic camera of one unit a pixel, eight steps a
// second, one update each, whose update takes the input, keeps its interactions and lays the tree out: a multi-line
// field as high as its lines up to its maximum, then scrolling, the caret kept in view as it is typed at and moved,
// the wheel moving the field until the caret moves, Enter breaking lines or submitting, pages, a press and a drag
// scrolling it, the game's breaks, and a masked one; and a field of one line sliding to keep its caret in view.
//
// Go's tests at 6986f91c (libs/ui/multiline_test.go, and textfield_test.go's lines that scroll) are each named where
// they are ported, with where cog changed. Throughout: an element is its entity, and a field's string is the game's
// text, which ui rewrites itself, read once the update is done; heights and places are gfx's lines and carets in the
// default font at 20 units an em, where Go's stand-in made each line 20 high and each character 10 wide, so a field's
// maximum is counted in lines; the scroll is the field's cog_ui_scroll, its position and range in the root's units;
// and the keys are Linux's habits on every system, ui made on a stand-in Linux, since caret_tests.c checks each
// system's own.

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

static void ignore_text_input(cog_text_input) {}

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

// The scene and its ui, created on Linux's habits, under an orthographic camera of one unit a pixel, with a root as
// large as the target, which shows nothing: a root's space is the window's. Nothing glides.
static cog_entity make_ui(void) {
    scene_world = ecs_api->world_create();
    scene = scene_api->create(scene_world);
    ui = ui_api->create(scene);
    ui_api->set_settings(ui, &(cog_ui_settings){.instant = true});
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

// The text ui made entity, a field, which it draws: {0} before the first ui_api->update.
static cog_gfx_text text_in(cog_entity entity) {
    const cog_text *drawn = ecs_api->entity_read(scene_world, entity, scene_api->text_component());
    return drawn ? drawn->text : (cog_gfx_text){};
}

static const char *string_in(cog_entity entity) {
    const char *string =
        ((const cog_ui_field *)ecs_api->entity_read(scene_world, entity, ui_api->field_component()))->string;
    return string ? string : "";
}

// Sets the string of entity, a field, as the game may at any time.
static void set_string(cog_entity entity, const char *string) {
    cog_ui_field *typed = ecs_api->entity_write(scene_world, entity, ui_api->field_component());
    ecs_api->string_set(&typed->string, string);
}

// The height of a line of the default font at 20 units an em, which the first text made finds.
static float line;

// Steps until the text of entity, a field, is READY with its string laid out, so carets answer on its layout: its last
// line ends at the string's end.
static void settle_text(cog_entity entity) {
    uint32_t length;
    cog_gfx_text text;
    do {
        CHECK(platform_api->test_step());
        text = text_in(entity);
        length = (uint32_t)strlen(string_in(entity));
    } while (gfx_api->text_get_state(text) != COG_RESOURCE_READY || gfx_api->text_get_line(text, length).last != length);
    line = gfx_api->text_get_caret(text, 0).h;
}

// The field under test, and its root.
static cog_entity field, root;

// A field of limits holding string, in the default font at 20 units an em, under parent, of e's layout
// but its text: placed by its left and top edges, as high as its content, where e sets no flags, and 200 wide where e
// sets no width and it is not as wide as its content.
static cog_entity field_under(cog_entity parent, const char *string, cog_ui_element e, cog_ui_field limits) {
    if (!e.flags) e.flags = COG_UI_LEFT | COG_UI_TOP | COG_UI_AUTO_HEIGHT;
    if (!e.width && !(e.flags & COG_UI_AUTO_WIDTH)) e.width = 200;
    e.text = gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), "",
                                  &(cog_gfx_text_style){.size = 20});
    limits.string = (char *)string;
    cog_entity made = node_with(parent, (const cog_component[]){ui_api->element_component(), ui_api->field_component()},
                                (const void *const[]){&e, &limits}, 2);
    settle_text(made);
    return made;
}

// Makes field anew, of limits, showing string, at the root's top left, the screen made where it is not yet, and the
// field before destroyed.
static void make_field(const char *string, cog_ui_field limits) {
    if (!root.index) {
        root = make_ui();
        CHECK(settle_embedded("cog:fonts/default", &cog_gfx_font_resource));
    } else {
        cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
        ecs_api->command_buffer_destroy_entities(buffer, &field, 1);
        drain(scene_world, buffer);
    }
    field = field_under(root, string, (cog_ui_element){}, limits);
}

// Makes field anew as a multi-line field of string, up to lines lines high, of limits besides.
static void make_multiline(const char *string, float lines, cog_ui_field limits) {
    limits.flags |= COG_UI_FIELD_MULTILINE;
    make_field(string, limits);
    element_of(field)->max_height = lines * line;
    CHECK(platform_api->test_step());
}

static cog_rect box_of(cog_entity entity) {
    return ((const cog_ui_box *)ecs_api->entity_read(scene_world, entity, ui_api->box_component()))->rect;
}

static cog_ui_scroll scroll_of(cog_entity entity) {
    const cog_ui_scroll *scroll = ecs_api->entity_read(scene_world, entity, ui_api->scroll_component());
    return scroll ? *scroll : (cog_ui_scroll){{-1, -1}, {-1, -1}};
}

// The height a multi-line field of text needs: whole pixels.
static float height_of(cog_gfx_text text) {
    return ceilf(gfx_api->text_get_info(text).size.y - 0.001f);
}

// How far down field's block of text the top of the line of offset lies, in the root's units: the block is the text's
// height on whole pixels, the text in its middle, as its pivot has it.
static float line_top(uint32_t offset) {
    cog_gfx_text text = text_in(field);
    cog_rect first = gfx_api->text_get_caret(text, 0), at = gfx_api->text_get_caret(text, offset);
    float height = gfx_api->text_get_info(text).size.y;
    return (height_of(text) - height) / 2 + first.y + first.h - at.y - at.h;
}

// Whether field is scrolled to position along Y, which can go as far as range.
static bool scrolled(const char *doing, float position, float range, const char *file, int line_number) {
    cog_ui_scroll now = scroll_of(field);
    if (fabsf(now.position.y - position) < 0.01f && fabsf(now.range.y - range) < 0.01f) return true;
    char message[256];
    snprintf(message, sizeof message, "%s: scrolled to %g of %g, want %g of %g", doing, (double)now.position.y,
             (double)now.range.y, (double)position, (double)range);
    return test_check(false, file, line_number, message);
}

#define CHECK_SCROLLED(doing, position, range)                                                                         \
    do {                                                                                                               \
        if (!scrolled((doing), (position), (range), __FILE__, __LINE__)) return;                                      \
    } while (0)

// The range field scrolls through: its text's height past its box's.
static float range_of(void) {
    return height_of(text_in(field)) - box_of(field).h;
}

static cog_ui_selection selection_of(void);

// Where field is scrolled to with the line of offset at its top, or at its bottom, that line on whole pixels.
static float line_at_top(uint32_t offset) {
    return roundf(line_top(offset));
}

static float line_at_bottom(uint32_t offset) {
    return roundf(line_top(offset) + line) - box_of(field).h;
}

static float caret_at_bottom(void) {
    return line_at_bottom(selection_of().caret);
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

static bool selected(const char *doing, uint32_t anchor, uint32_t caret, const char *file, int line_number) {
    cog_ui_selection now = selection_of();
    if (now.anchor == anchor && now.caret == caret) return true;
    char message[256];
    snprintf(message, sizeof message, "%s: selected from %u to %u, want from %u to %u", doing, now.anchor, now.caret,
             anchor, caret);
    return test_check(false, file, line_number, message);
}

#define CHECK_SELECTED(doing, anchor, caret)                                                                           \
    do {                                                                                                               \
        if (!selected((doing), (anchor), (caret), __FILE__, __LINE__)) return;                                        \
    } while (0)

#define CHECK_STRING(want) CHECK_EQ_STR((want), string_in(field))

// Steps through an update that edits field's text, then until gfx has laid the text out anew, and once more: a caret
// an edit moves is brought into view once its place is known.
static void step_edit(void) {
    settle_text(field);
    CHECK(platform_api->test_step());
}

// ---- what was told

static bool told_of(cog_ui_interaction_kind kind) {
    for (uint32_t i = 0; i < told_count; i++)
        if (told[i].kind == kind && same_entity(told[i].entity, field)) return true;
    return false;
}

// ---- injected input, as Go's player gives it

// Where offset of field's text stands in the window, dx across from it, halfway up its line.
static cog_vec2 point_of(uint32_t offset, float dx) {
    cog_rect at = gfx_api->text_get_caret(text_in(field), offset);
    const cog_transform *drawn = ecs_api->entity_read(scene_world, field, scene_api->transform_component());
    return (cog_vec2){drawn->position.x + at.x + dx, -drawn->position.y - at.y - at.h / 2};
}

static void tap(cog_key key) {
    platform_api->test_key_down(key);
    platform_api->test_key_up(key);
}

static void tap_with(cog_key held, cog_key key) {
    platform_api->test_key_down(held);
    tap(key);
    platform_api->test_key_up(held);
}

// Clicks field near its top left, goes to its text's end by Ctrl+End, and steps: editing starts with the caret there,
// as Go's newMultilineTypist had it.
static void start_editing(void) {
    cog_rect box = box_of(field);
    platform_api->test_mouse_move((cog_vec2){box.x + 5, box.y + 5});
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
    tap_with(COG_KEY_LEFT_CTRL, COG_KEY_END);
    CHECK(platform_api->test_step());
    CHECK(same_entity(field, ui_api->get_editing(ui)));
    // Past the double-click time, so the next press is one of its own.
    for (int i = 0; i < 6; i++) CHECK(platform_api->test_step());
}

#define MULTILINE_TEST(name, fn)                                                                                       \
    BODY(fn)                                                                                                           \
    TEST_CHILD(name##_child) {                                                                                         \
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

// Five lines, each its number: "0\n1\n2\n3\n4", Go's makeLines(5).
static const char *const five_lines = "0\n1\n2\n3\n4";

// ---- a multi-line field is as high as its lines up to its maximum, and then scrolls
// Go's TestAMultilineFieldIsAsHighAsItsLinesUpToItsMaximumAndThenScrolls and
// TestAMultilineFieldGivesUpRoomAndAFieldOfALineDoesNot. Changed: the heights are gfx's, the text's own; and its
// wrapping is the max_width ui writes on the game's text, as COG_UI_WRAP's is.

static void growing(void) {
    root = make_ui();
    CHECK(settle_embedded("cog:fonts/default", &cog_gfx_font_resource));
    const char *wrapped = "aaaa bbbb cccc dddd eeee";
    struct {
        const char *name, *string;
        cog_ui_element e;
        float lines; // the lines it is high, 0 for its text's height
        bool scrolls;
    } cases[] = {
        {"a line", "aaaa", {.width = 100}, 1, false},
        {"broken", "a\n\nb\n", {.width = 100}, 4, false},
        {"wrapped", wrapped, {.width = 100}, 0, false},
        {"up to a maximum", wrapped, {.width = 100, .max_height = 30}, -1, true},
        {"of a set height", wrapped, {.width = 100, .height = 30}, -1, true},
        {"of a minimum", wrapped, {.width = 100, .min_height = 190}, -1, false},
    };
    cog_entity made[6];
    for (uint32_t i = 0; i < 6; i++) {
        cases[i].e.flags = COG_UI_LEFT | COG_UI_TOP | (cases[i].e.height ? 0 : COG_UI_AUTO_HEIGHT);
        cases[i].e.edges.left = 100.0f * (float)i;
        made[i] = field_under(root, cases[i].string, cases[i].e, (cog_ui_field){.flags = COG_UI_FIELD_MULTILINE});
    }
    // One update lays out what is read: ui wraps each text and measures it at once from its font's metrics, and
    // applies its boxes and scrolls from its own buffer before the update ends.
    CHECK(platform_api->test_step());
    for (uint32_t i = 0; i < 6; i++) {
        cog_gfx_text text = text_in(made[i]);
        cog_rect box = box_of(made[i]);
        float want = cases[i].lines > 0 ? ceilf(cases[i].lines * line - 0.001f) : height_of(text);
        if (cases[i].e.max_height) want = cases[i].e.max_height;
        if (cases[i].e.height) want = cases[i].e.height;
        if (cases[i].e.min_height) want = cases[i].e.min_height;
        CHECK_EQ_FLOAT(100, box.w, 0);
        CHECK_EQ_FLOAT(want, box.h, 0.01f);
        // It wraps at its content box's width.
        CHECK_EQ_FLOAT(100, gfx_api->text_get_info(text).style.max_width, 0);
        cog_ui_scroll scroll = scroll_of(made[i]);
        CHECK_EQ_FLOAT(cases[i].scrolls ? height_of(text) - want : 0, scroll.range.y, 0.01f);
    }
    CHECK(height_of(text_in(made[2])) > 2 * line);

    // In a vertical too low for both, a multi-line field gives up room, and one of a line does not.
    cog_entity column = element(root, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP,
                                                       .edges = {0, 100, 0, 0},
                                                       .layout = COG_UI_VERTICAL,
                                                       .width = 100,
                                                       .height = 3 * line});
    cog_entity many = field_under(column, five_lines, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width = 100},
                                  (cog_ui_field){.flags = COG_UI_FIELD_MULTILINE});
    cog_entity one = field_under(column, "a", (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width = 100},
                                 (cog_ui_field){});
    CHECK(platform_api->test_step());
    float one_line = ceilf(line - 0.001f);
    CHECK_EQ_FLOAT(one_line, box_of(one).h, 0.01f);
    CHECK_EQ_FLOAT(box_of(column).h - one_line, box_of(many).h, 0.01f);
    CHECK(scroll_of(many).range.y > 0);
}

MULTILINE_TEST(ui_grows_a_multiline_field_to_its_maximum_and_then_scrolls_it, growing)

// ---- the caret is kept in view as it is typed at and moved
// Go's TestACaretIsKeptInViewAsItIsTypedAtAndMoved, TestACaretNoLongerMovesAFieldThatIsNotEdited and
// TestHomeAndEndGoByTheLinesAsTheyWrap's moves. Changed: the field is two lines and a half high, where Go's was 50
// units of 20 a line; and the text's start and end are Ctrl+Home and Ctrl+End, Linux's.

static void keeping_in_view(void) {
    make_multiline(five_lines, 2.5f, (cog_ui_field){});
    start_editing();
    CHECK_SCROLLED("at the end", caret_at_bottom(), range_of());

    tap(COG_KEY_ENTER);
    CHECK(platform_api->test_step());
    CHECK_STRING("0\n1\n2\n3\n4\n");
    CHECK(told_of(COG_UI_EDIT));
    step_edit();
    float range = range_of();
    CHECK_SCROLLED("with a line more", caret_at_bottom(), range);

    // The line shown is moved no further than it need be.
    tap(COG_KEY_UP);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("a line up", 8, 8);
    CHECK_SCROLLED("a line up", line_at_bottom(10), range);
    tap(COG_KEY_UP);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("two lines up", 6, 6);
    CHECK_SCROLLED("two lines up", line_at_top(6), range);
    tap_with(COG_KEY_LEFT_CTRL, COG_KEY_HOME);
    CHECK(platform_api->test_step());
    CHECK_SCROLLED("at the start", 0, range);
    tap_with(COG_KEY_LEFT_CTRL, COG_KEY_END);
    tap(COG_KEY_BACKSPACE);
    CHECK(platform_api->test_step());
    CHECK_STRING(five_lines);
    step_edit();
    CHECK_SCROLLED("a line less", caret_at_bottom(), range_of());

    // Editing ended in the same update, the caret moves it no more.
    tap_with(COG_KEY_LEFT_CTRL, COG_KEY_HOME);
    tap(COG_KEY_ESCAPE);
    CHECK(platform_api->test_step());
    CHECK(same_entity((cog_entity){}, ui_api->get_editing(ui)));
    CHECK_SCROLLED("edited no more", line_at_bottom(9), range_of());
}

MULTILINE_TEST(ui_keeps_a_multiline_fields_caret_in_view_as_it_is_typed_at_and_moved, keeping_in_view)

// ---- the wheel moves a multi-line field from its caret until the player moves that
// Go's TestTheWheelMovesAMultilineFieldFromItsCaretUntilThePlayerMovesThat. Changed: nothing glides, by the settings,
// where Go's let a second pass.

static void wheeling(void) {
    make_multiline(five_lines, 2.5f, (cog_ui_field){});
    start_editing();
    float range = range_of();
    platform_api->test_mouse_wheel((cog_vec2){0, 10});
    CHECK(platform_api->test_step());
    CHECK_SCROLLED("wheeled to the start", 0, range);
    CHECK(platform_api->test_step());
    CHECK_SCROLLED("still", 0, range);
    tap(COG_KEY_LEFT);
    CHECK(platform_api->test_step());
    CHECK_SCROLLED("moved", caret_at_bottom(), range);
    platform_api->test_mouse_wheel((cog_vec2){0, 10});
    CHECK(platform_api->test_step());
    platform_api->test_text("x");
    CHECK(platform_api->test_step());
    CHECK_STRING("0\n1\n2\n3\nx4");
    step_edit();
    CHECK_SCROLLED("typed", caret_at_bottom(), range);
    platform_api->test_mouse_wheel((cog_vec2){0, 10});
    CHECK(platform_api->test_step());
    tap(COG_KEY_END);
    CHECK(platform_api->test_step());
    CHECK_SCROLLED("a move that goes nowhere", caret_at_bottom(), range);
}

MULTILINE_TEST(ui_lets_the_wheel_move_a_multiline_field_until_its_caret_moves, wheeling)

// ---- Enter breaks the line of a multi-line field unless it submits
// Go's TestEnterBreaksTheLineOfAMultilineFieldUnlessItSubmits, TestAFieldOfALineSubmitsWithShiftToo,
// TestABreakTakesThePlaceOfWhatIsSelected and TestABreakIsLimitedAsWhatIsTypedIs. Changed: the press action is the
// gamepad's south button; and Go's Enter typed "\r" too, which platform never sends.

// Whether field submitted in the last update.
static bool submitted(void) {
    return told_of(COG_UI_SUBMIT);
}

static bool only_letters(void *, uint32_t code_point) {
    return (code_point | 0x20) >= 'a' && (code_point | 0x20) <= 'z';
}

static void entering(void) {
    static const struct {
        const char *name;
        uint32_t flags;
        bool shift, repeat, pad;
        const char *string;
        bool submits, editing;
    } cases[] = {
        {"Enter", 0, false, false, false, "ab\nc", false, true},
        {"Enter held", 0, false, true, false, "ab\n\nc", false, true},
        {"Shift+Enter", 0, true, false, false, "ab\nc", false, true},
        {"the press action", 0, false, false, true, "abc", false, false},
        {"Enter where it submits", COG_UI_FIELD_SUBMIT_ON_ENTER, false, false, false, "abc", true, false},
        {"Shift+Enter where Enter submits", COG_UI_FIELD_SUBMIT_ON_ENTER, true, false, false, "ab\nc", false, true},
        {"Enter held where it submits", COG_UI_FIELD_SUBMIT_ON_ENTER, false, true, false, "abc", true, false},
        {"the press action where Enter submits", COG_UI_FIELD_SUBMIT_ON_ENTER, false, false, true, "abc", true, false},
    };
    platform_api->test_gamepad_connect(0, COG_GAMEPAD_FAMILY_UNKNOWN);
    for (uint32_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        make_multiline("abc", 10, (cog_ui_field){.flags = cases[i].flags});
        start_editing();
        ui_api->focus(ui, field);
        select_in(2, 2);
        CHECK(platform_api->test_step());
        if (cases[i].pad) {
            platform_api->test_gamepad_button_down(0, COG_GAMEPAD_SOUTH);
        } else {
            if (cases[i].shift) platform_api->test_key_down(COG_KEY_LEFT_SHIFT);
            platform_api->test_key_down(COG_KEY_ENTER);
            // A key already down is the system's repeat, which never submits.
            if (cases[i].repeat) platform_api->test_key_down(COG_KEY_ENTER);
            if (cases[i].shift) platform_api->test_key_up(COG_KEY_LEFT_SHIFT);
        }
        CHECK(platform_api->test_step());
        CHECK_EQ_STR(cases[i].string, string_in(field));
        CHECK(submitted() == cases[i].submits);
        CHECK(same_entity(field, ui_api->get_editing(ui)) == cases[i].editing);
        if (cases[i].pad) platform_api->test_gamepad_button_up(0, COG_GAMEPAD_SOUTH);
        else platform_api->test_key_up(COG_KEY_ENTER);
        CHECK(platform_api->test_step());
    }

    // On one line, Enter submits with Shift too.
    make_field("a", (cog_ui_field){});
    start_editing();
    tap_with(COG_KEY_LEFT_SHIFT, COG_KEY_ENTER);
    CHECK(platform_api->test_step());
    CHECK(submitted());
    CHECK_STRING("a");

    // A break takes the place of what is selected.
    make_multiline("abcd", 10, (cog_ui_field){});
    start_editing();
    select_in(4, 2);
    CHECK(platform_api->test_step());
    tap(COG_KEY_ENTER);
    platform_api->test_text("e");
    CHECK(platform_api->test_step());
    CHECK_STRING("ab\ne");
    CHECK_SELECTED("typed behind a break", 4, 4);

    // A break is a character, limited as what is typed is.
    make_multiline("ab", 10, (cog_ui_field){.max_length = 3});
    start_editing();
    tap(COG_KEY_ENTER);
    tap(COG_KEY_ENTER);
    platform_api->test_text("c");
    CHECK(platform_api->test_step());
    CHECK_STRING("ab\n");
    make_multiline("ab", 10, (cog_ui_field){.allow = only_letters});
    start_editing();
    tap(COG_KEY_ENTER);
    platform_api->test_text("c");
    CHECK(platform_api->test_step());
    CHECK_STRING("abc");
    CHECK(same_entity(field, ui_api->get_editing(ui)));
}

MULTILINE_TEST(ui_breaks_a_multiline_fields_line_on_enter_unless_it_submits, entering)

// ---- pages
// Go's TestMovesByPageGoByTheLinesThatShowWhole, TestAMoveByPageIsByALineWhereNoneShowsWhole and
// TestMovesByPageSelectWithShiftAndRepeat. Changed: the field shows three lines whole and a half of the next, where
// Go's showed three of 20 in 70 units; and Linux's habits alone, whose moves up and down go nowhere from the ends, as
// pages do on every system.

static void paging(void) {
    const char *text = "abcd\nef\nghij\nklmn\nopqr\nst\nuvwx";
#define AT(of) ((uint32_t)(strstr(text, of) - text))
    make_multiline(text, 3.5f, (cog_ui_field){});
    start_editing();
    select_in(3, 3);
    CHECK(platform_api->test_step());
    static const struct {
        const char *doing;
        cog_key key;
        const char *at;
        uint32_t past;
    } moves[] = {
        {"down", COG_KEY_PAGE_DOWN, "klmn", 3},
        {"down to the last", COG_KEY_PAGE_DOWN, "uvwx", 3},
        {"nowhere", COG_KEY_PAGE_DOWN, "uvwx", 3},
        {"a line up, to a short one", COG_KEY_UP, "st", 2},
        {"up to its place on a long one", COG_KEY_PAGE_UP, "ghij", 3},
        {"up to the first", COG_KEY_PAGE_UP, "abcd", 3},
        {"nowhere", COG_KEY_PAGE_UP, "abcd", 3},
        {"a line down, to a short one", COG_KEY_DOWN, "ef", 2},
        {"down to its place on a long one", COG_KEY_PAGE_DOWN, "opqr", 3},
        // A move of another kind starts anew from where it goes.
        {"left", COG_KEY_LEFT, "opqr", 2},
        {"up from there", COG_KEY_PAGE_UP, "ef", 2},
    };
    for (uint32_t i = 0; i < sizeof moves / sizeof moves[0]; i++) {
        tap(moves[i].key);
        CHECK(platform_api->test_step());
        uint32_t want = AT(moves[i].at) + moves[i].past;
        CHECK_SELECTED(moves[i].doing, want, want);
        // The caret shows whole.
        float position = scroll_of(field).position.y;
        CHECK(position <= line_at_top(want) + 0.01f && position >= line_at_bottom(want) - 0.01f);
    }

    // With Shift it selects, and a repeat moves as a press does.
    tap_with(COG_KEY_LEFT_SHIFT, COG_KEY_PAGE_DOWN);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("down with Shift", AT("ef") + 2, AT("opqr") + 2);
    platform_api->test_key_down(COG_KEY_PAGE_UP);
    platform_api->test_key_down(COG_KEY_PAGE_UP);
    platform_api->test_key_up(COG_KEY_PAGE_UP);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("up, held", 2, 2);
#undef AT

    // Where no line shows whole, a page is a line.
    make_multiline(five_lines, 0.75f, (cog_ui_field){});
    start_editing();
    tap(COG_KEY_PAGE_UP);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("up", 7, 7);
}

MULTILINE_TEST(ui_moves_a_multiline_fields_caret_by_the_lines_that_show_whole_a_page, paging)

// ---- a press and a drag of a scrolled field
// Go's TestAPressPlacesTheCaretOnTheLineItIsOn, TestADragSelectsFromLineToLineOfAScrolledField and
// TestADragPastTheTopOrTheBottomOfAMultilineFieldScrollsIt. Changed: the pointer is put by gfx's carets, where Go's
// gave it in its stand-in's tens; and the drag goes on at eight updates a second, where Go's tried three rates.

static void pressing_and_dragging(void) {
    make_multiline("aaaa bbbb cccc\ndddd\neeee", 2.5f, (cog_ui_field){});
    start_editing();
    float range = range_of();
    CHECK_SCROLLED("at the end", caret_at_bottom(), range);
    // A press on the first line, which shows in part, brings it into view.
    uint32_t pressed = 3;
    cog_rect box = box_of(field);
    platform_api->test_mouse_move((cog_vec2){point_of(pressed, 1).x, box.y + 2});
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
    CHECK(platform_api->test_step());
    CHECK_SELECTED("pressed on the first line", pressed, pressed);
    CHECK_SCROLLED("pressed on the first line", 0, range);
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
    for (int i = 0; i < 6; i++) CHECK(platform_api->test_step());

    // Past the bottom it selects on by the time that passes, scrolling, and past the top back.
    char text[21];
    memset(text, '\n', 20);
    text[20] = 0;
    make_multiline(text, 3, (cog_ui_field){});
    ui_api->set_settings(ui, &(cog_ui_settings){.instant = true, .text_drag_scroll_time = 0.25f});
    start_editing();
    select_in(0, 0);
    CHECK(platform_api->test_step());
    CHECK_SCROLLED("at the start", 0, range_of());
    box = box_of(field);
    platform_api->test_mouse_move((cog_vec2){5, box.y + 5});
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
    CHECK(platform_api->test_step());
    // Two lines past the bottom, it goes on eight lines a second, one an update, from the last line shown.
    platform_api->test_mouse_move((cog_vec2){5, box.y + box.h + 2 * line});
    CHECK(platform_api->test_step());
    uint32_t first = selection_of().caret;
    CHECK(first >= 2 && first <= 4);
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(first + 4, selection_of().caret);
    CHECK_EQ_UINT(0, selection_of().anchor);
    // The caret's line shows at the bottom.
    CHECK_EQ_FLOAT(caret_at_bottom(), scroll_of(field).position.y, 0.01f);
    for (int i = 0; i < 20; i++) CHECK(platform_api->test_step());
    CHECK_SELECTED("to the end", 0, 20);
    platform_api->test_mouse_move((cog_vec2){5, box.y - 2 * line});
    for (int i = 0; i < 25; i++) CHECK(platform_api->test_step());
    CHECK_SELECTED("to the start", 0, 0);
    CHECK_SCROLLED("to the start", 0, range_of());
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
}

MULTILINE_TEST(ui_scrolls_a_multiline_field_to_a_press_and_a_drag_past_its_ends, pressing_and_dragging)

// ---- what the game does at the caret brings it into view
// Go's TestWhatTheGameDoesAtTheCaretBringsItIntoView and TestTheGameInsertsBreaksInAMultilineFieldAlone. Changed:
// the game's selection is read at the next ui_api->input, so it shows in the update after the one it is written in.

static void driving(void) {
    make_multiline(five_lines, 2.5f, (cog_ui_field){});
    start_editing();
    float range = range_of();
    select_in(9, 0);
    CHECK(platform_api->test_step());
    CHECK_SCROLLED("selected backwards", 0, range);
    select_in(0, 0);
    CHECK(platform_api->test_step());
    platform_api->test_mouse_wheel((cog_vec2){0, -10});
    CHECK(platform_api->test_step());
    CHECK_SCROLLED("wheeled to the end", range, range);
    ui_api->insert_text(ui, field, "x");
    CHECK(platform_api->test_step());
    CHECK_STRING("x0\n1\n2\n3\n4");
    step_edit();
    CHECK_SCROLLED("inserted at the start", 0, range);
    platform_api->test_mouse_wheel((cog_vec2){0, -10});
    CHECK(platform_api->test_step());
    ui_api->delete_backward(ui, field);
    CHECK(platform_api->test_step());
    CHECK_STRING(five_lines);
    step_edit();
    CHECK_SCROLLED("deleted at the start", 0, range);
    tap(COG_KEY_ESCAPE);
    CHECK(platform_api->test_step());
    platform_api->test_mouse_wheel((cog_vec2){0, -10});
    CHECK(platform_api->test_step());
    // The caret of a field not edited shows nowhere.
    ui_api->insert_text(ui, field, "y");
    CHECK(platform_api->test_step());
    CHECK_STRING("y0\n1\n2\n3\n4");
    step_edit();
    CHECK_SCROLLED("inserted while not edited", range, range);

    // The game's breaks go into a multi-line field alone, a line break counting as a character.
    cog_entity one = field_under(root, "a", (cog_ui_element){.edges = {300, 0, 0, 0}}, (cog_ui_field){});
    cog_entity limited = field_under(root, "a", (cog_ui_element){.edges = {300, 100, 0, 0}},
                                     (cog_ui_field){.flags = COG_UI_FIELD_MULTILINE, .max_length = 3});
    ui_api->insert_text(ui, one, "\nb\r\n\xE2\x80\xA8" "c");
    ui_api->insert_text(ui, limited, "\nb\r\n\xE2\x80\xA8" "c");
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("abc", string_in(one));
    CHECK_EQ_STR("a\nb", string_in(limited));
}

MULTILINE_TEST(ui_brings_a_multiline_fields_caret_into_view_as_the_game_edits_at_it, driving)

// ---- a masked multi-line field
// Go's TestAMaskedMultilineFieldWrapsWhatItShows. Changed: gfx lays out the mask, a glyph for each character and the
// line breaks too, so the field is as high as what it shows; and the caret goes by gfx's carets on that.

static void masked(void) {
    make_multiline("p\xC3\xA9\nxxxxxxxxxxxx\nab", 10, (cog_ui_field){});
    cog_gfx_text text = text_in(field);
    gfx_api->text_update(element_of(field)->text, nullptr, &(cog_gfx_text_style){.size = 20, .mask = '*'});
    settle_text(field);
    CHECK(platform_api->test_step());
    CHECK_EQ_FLOAT(height_of(text), box_of(field).h, 0.01f);
    start_editing();
    uint32_t length = (uint32_t)strlen(string_in(field));
    CHECK_SELECTED("at the end", length, length);
    tap(COG_KEY_ENTER);
    platform_api->test_text("\xC3\xA9");
    CHECK(platform_api->test_step());
    CHECK_STRING("p\xC3\xA9\nxxxxxxxxxxxx\nab\n\xC3\xA9");
    CHECK_SELECTED("typed behind a break", length + 3, length + 3);
}

MULTILINE_TEST(ui_wraps_a_masked_multiline_field_by_what_it_shows, masked)

// ---- a field of one line
// Go's TestAFieldIsAsHighAsItsTextAndAsWideAsItIsSet, TestALineScrollsToKeepTheCaretInView and
// TestTextThatFitsIsNotMovedOrCut. Changed: the line slides by gfx's carets, where Go's characters were 10 wide, so
// where it lies is found from them; the caret is the game's child, 1 wide, where Go's was a point; a field is as high
// as its text with COG_UI_AUTO_HEIGHT, as any element is; and a text wider than its field, cut to its box, is found by
// its cog_clip, where Go's drew it with a clip. Go's TestALineAlignedAtItsEndScrollsFromIt is left out: cog lays out
// a text wider than its box from its start, whatever its alignment.

// Where the start of field's text lies across the window.
static float text_start(void) {
    return point_of(0, 0).x;
}

// Where field's text lies with its caret slid to the right of its content box, from 5 to 105, a caret 1 wide behind
// it.
static float slid_to_caret(void) {
    cog_gfx_text text = text_in(field);
    float caret = gfx_api->text_get_caret(text, selection_of().caret).x - gfx_api->text_get_caret(text, 0).x;
    return 5 - roundf(caret - 99);
}

static bool cut(cog_entity entity) {
    return ecs_api->entity_read(scene_world, entity, scene_api->clip_component());
}

static void one_line(void) {
    root = make_ui();
    CHECK(settle_embedded("cog:fonts/default", &cog_gfx_font_resource));
    // The text sets no width, but sets the height.
    cog_entity sized = field_under(root, "a long text",
                                   (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP | COG_UI_AUTO_SIZE,
                                                    .edges = {0, 100, 0, 0},
                                                    .padding = {3, 3, 3, 3}},
                                   (cog_ui_field){});
    CHECK(platform_api->test_step());
    CHECK_EQ_FLOAT(6, box_of(sized).w, 0);
    CHECK_EQ_FLOAT(ceilf(line - 0.001f) + 6, box_of(sized).h, 0);

    field = field_under(root, "xxxxxxxxxxxxxxx",
                        (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP, .width = 110, .height = 40,
                                         .padding = {5, 5, 5, 5}},
                        (cog_ui_field){});
    cog_entity caret = element(field, (cog_ui_element){.flags = COG_UI_CARET, .width = 1, .color = {255, 255, 255, 255}});
    ui_api->set_settings(ui, &(cog_ui_settings){.instant = true, .steady_caret = true});
    CHECK(platform_api->test_step());
    // It lies as a label does until it is edited, cut to its box.
    CHECK_EQ_FLOAT(5, text_start(), 0.01f);
    CHECK(cut(field));
    start_editing();
    // The caret has room behind the text's end.
    CHECK_EQ_FLOAT(slid_to_caret(), text_start(), 0.01f);
    CHECK_EQ_FLOAT(104, box_of(caret).x, 0.01f);
    platform_api->test_text("y");
    step_edit();
    CHECK_EQ_FLOAT(slid_to_caret(), text_start(), 0.01f);
    CHECK_EQ_FLOAT(104, box_of(caret).x, 0.01f);
    // It slides no further than the text's end.
    tap(COG_KEY_BACKSPACE);
    tap(COG_KEY_BACKSPACE);
    CHECK(platform_api->test_step());
    step_edit();
    CHECK_EQ_FLOAT(slid_to_caret(), text_start(), 0.01f);
    CHECK_EQ_FLOAT(104, box_of(caret).x, 0.01f);
    // It slides no further than it must from where it was.
    float start = text_start();
    set_string(field, "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxx");
    settle_text(field);
    tap(COG_KEY_BACKSPACE);
    CHECK(platform_api->test_step());
    step_edit();
    CHECK_EQ_FLOAT(start, text_start(), 0.01f);
    CHECK_EQ_FLOAT(point_of(13, 0).x, box_of(caret).x, 0.01f);
    // Edited no more, it lies as a label does.
    tap(COG_KEY_ENTER);
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    CHECK_EQ_FLOAT(5, text_start(), 0.01f);

    // Text that fits is not slid or cut, and its caret shows inside the field.
    set_string(field, "xxxx");
    settle_text(field);
    start_editing();
    CHECK_EQ_FLOAT(5, text_start(), 0.01f);
    CHECK(!cut(field));
    CHECK_EQ_FLOAT(point_of(4, 0).x, box_of(caret).x, 0.01f);
}

MULTILINE_TEST(ui_slides_a_line_to_keep_its_caret_in_view_while_it_is_edited, one_line)
