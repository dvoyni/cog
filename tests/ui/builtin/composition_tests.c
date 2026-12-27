// The composition in a field and the on-screen keyboard (api.md, ui; architecture.md, UI, Composition in a field), each
// in a child stepping a headless cog_test_run of a 640 by 200 target under an orthographic camera of one unit a
// pixel, eight steps a second, one update each, whose update takes the input, keeps its interactions and lays the tree
// out: the IME's composition shown in the field's text at its caret and underlined by its COG_UI_COMPOSITION children,
// the game's string never holding it, a selection deleted as one starts, committed text going to the field edited last
// once editing ends, the candidates' place given to text input, and the field edited kept clear of the on-screen
// keyboard, by its scroll areas and then by its root moved up.
//
// Go's UI drew no composition, so its tests are cog's own; Go's tests of what the on-screen keyboard covers at
// 6986f91c (libs/ui/coveredarea_test.go, and the plugin's coveredarea_test.go) are each named where they are ported,
// with where cog changed. Throughout: an element is its entity; the keyboard's area is injected through
// platform_api->test_window_keyboard_area, where Go's typist and harness set what is covered; and the screen is 640 by 200, the
// keyboard covering what lies below 140, where Go's covered below 400 of 600 and below 140 of 240, so the places are
// moved to fit, and its fields are 30 high, higher than a line, where Go's stand-ins were 20.

#include "ui/builtin/ui.h"
#include "cog.h"
#include "run.h"
#include "test.h"
#include "ui/stand_ins.h"

#include "scene/builtin/scene_run.h"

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

// What ui turned text input to, last, and the candidates' place it gave last, with how many times.
static cog_text_input text_input;
static uint32_t text_input_count;
static cog_rect input_area;
static float input_caret;
static uint32_t input_area_count;

static void record_text_input(cog_text_input kind) {
    text_input = kind;
    text_input_count++;
}

static void record_text_input_area(cog_rect area, float caret_x) {
    input_area = area;
    input_caret = caret_x;
    input_area_count++;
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

// The scene and its ui under an orthographic camera of one unit a pixel, scrolling at once and its caret steady, with
// a root as large as the target, of flags, which shows nothing: a root's space is the window's. ui's text input and the
// candidates' place go to the recorders.
static cog_entity make_ui(uint32_t flags) {
    scene_world = ecs_api->world_create();
    scene = scene_api->create(scene_world);
    ui = ui_api->create(scene);
    ui_api->set_settings(ui, &(cog_ui_settings){.instant = true, .steady_caret = true});
    platform_api->set_update_rate(1 / step_time, 0);
    platform_api->on_update(update_ui, nullptr);
    platform_api->on_render(draw_scene, nullptr);
    const cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = {0, 0, 0, 255}};
    scene_camera = node_with((cog_entity){}, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                             (const void *const[]){&at_origin, &camera}, 2);
    return element(scene_camera, (cog_ui_element){.flags = flags, .width = target_width, .height = target_height});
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

// A field holding string, in the default font at 20 units an em under parent, of flags beside its own, its left and top
// edges at left and top where flags set them, width wide and 30 high.
static cog_entity field_in(cog_entity parent, uint32_t flags, float left, float top, float width, const char *string) {
    const cog_ui_element e = {
        .flags = flags,
        .edges = {left, top, 0, 0},
        .width = width,
        .height = 30,
        .text = gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), "",
                                     &(cog_gfx_text_style){.size = 20}),
    };
    const cog_ui_field limits = {.string = (char *)string};
    return node_with(parent, (const cog_component[]){ui_api->element_component(), ui_api->field_component()},
                     (const void *const[]){&e, &limits}, 2);
}

// Steps until the text of entity is READY and laid out with length bytes shown, its composition's included, so its
// carets answer on what it shows: its last line ends there. gfx lays a text out apart, so it may have become so after
// that step's update placed the fields: one step more has ui place them by it.
static void settle_shown(cog_entity entity, uint32_t length) {
    do CHECK(platform_api->test_step());
    while (gfx_api->text_get_state(text_in(entity)) != COG_RESOURCE_READY ||
           gfx_api->text_get_line(text_in(entity), length).last != length);
    CHECK(platform_api->test_step());
}

static cog_rect box_of(cog_entity entity) {
    return ((const cog_ui_box *)ecs_api->entity_read(scene_world, entity, ui_api->box_component()))->rect;
}

#define CHECK_RECT(want, got)                                                                                          \
    do {                                                                                                               \
        cog_rect want_ = (want), got_ = (got);                                                                         \
        CHECK_EQ_FLOAT(want_.x, got_.x, 0.001f);                                                                       \
        CHECK_EQ_FLOAT(want_.y, got_.y, 0.001f);                                                                       \
        CHECK_EQ_FLOAT(want_.w, got_.w, 0.001f);                                                                       \
        CHECK_EQ_FLOAT(want_.h, got_.h, 0.001f);                                                                       \
    } while (0)

// Whether entity, a child ui places, shows: cut by no clip, or by one that leaves some of it.
static bool shows(cog_entity entity) {
    const cog_clip *clip = ecs_api->entity_read(scene_world, entity, scene_api->clip_component());
    return !clip || (clip->rect.w > 0 && clip->rect.h > 0);
}

// rect, in the units of the text field shows, +Y up from its origin, in the root's, +Y down.
static cog_rect in_root(cog_entity field, cog_rect rect) {
    const cog_transform *drawn = ecs_api->entity_read(scene_world, field, scene_api->transform_component());
    return (cog_rect){drawn->position.x + rect.x, -drawn->position.y - rect.y - rect.h, rect.w, rect.h};
}

// How many COG_UI_EDIT the last update told of entity.
static uint32_t edits_of(cog_entity entity) {
    uint32_t count = 0;
    for (uint32_t i = 0; i < told_count; i++) count += told[i].kind == COG_UI_EDIT && same_entity(told[i].entity, entity);
    return count;
}

static cog_ui_selection selection_of(cog_entity field) {
    const cog_ui_selection *selection = ecs_api->entity_read(scene_world, field, ui_api->selection_component());
    return selection ? *selection : (cog_ui_selection){UINT32_MAX, UINT32_MAX};
}

// Writes field's selection, as the game sets it, drained at once.
static void select_in(cog_entity field, uint32_t anchor, uint32_t caret) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_set_or_add(buffer, &field, 1, ui_api->selection_component(), &(cog_ui_selection){anchor, caret});
    drain(scene_world, buffer);
}

static void click_at(float x, float y) {
    platform_api->test_mouse_move((cog_vec2){x, y});
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
}

static void tap(cog_key key) {
    platform_api->test_key_down(key);
    platform_api->test_key_up(key);
}

#define COMPOSITION_TEST(name, fn)                                                                                     \
    BODY(fn)                                                                                                           \
    TEST_CHILD(name##_child) {                                                                                         \
        test_stand_ins.set_text_input = record_text_input;                                                             \
        test_stand_ins.set_text_input_area = record_text_input_area;                                                   \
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

// ---- the composition

// A field of string at the root's top left, 200 wide, with a caret child 2 wide and three composition children and
// three selection children, its text laid out.
static cog_entity field, caret, underlines[3], selections[3];

static void make_field(const char *string) {
    cog_entity root = make_ui(0);
    field = field_in(root, COG_UI_LEFT | COG_UI_TOP, 0, 0, 200, string);
    caret = element(field, (cog_ui_element){.flags = COG_UI_CARET, .width = 2, .color = {255, 255, 255, 255}});
    for (uint32_t i = 0; i < 3; i++) {
        underlines[i] = element(field, (cog_ui_element){.flags = COG_UI_COMPOSITION, .color = {255, 255, 255, 255}});
        selections[i] = element(field, (cog_ui_element){.flags = COG_UI_SELECTION, .color = {0, 0, 255, 96}});
    }
    CHECK(settle_embedded("cog:fonts/default", &cog_gfx_font_resource));
    settle_shown(field, (uint32_t)strlen(string));
}

// Starts editing the field with a click past its text's end, which puts the caret there.
static void start_editing(void) {
    click_at(190, 15);
    CHECK(platform_api->test_step());
    CHECK(same_entity(field, ui_api->get_editing(ui)));
}

static void composition_drawn(void) {
    make_field("ab");
    start_editing();
    for (uint32_t i = 0; i < 3; i++) CHECK(!shows(underlines[i]));

    // Shown at the caret, the string never holding it, and no edit told.
    platform_api->test_composition("xyz", 1, 1);
    settle_shown(field, 5);
    CHECK_EQ_STR("ab", string_in(field));
    CHECK_EQ_UINT(0, edits_of(field));
    CHECK_EQ_UINT(2, selection_of(field).caret);
    cog_gfx_text text = text_in(field);
    cog_rect from = gfx_api->text_get_caret(text, 2), to = gfx_api->text_get_caret(text, 5);
    CHECK(to.x > from.x);
    // Underlined on one line, by the first child, the others hidden.
    CHECK(shows(underlines[0]) && !shows(underlines[1]) && !shows(underlines[2]));
    CHECK_RECT(in_root(field, (cog_rect){from.x, from.y, to.x - from.x, from.h}), box_of(underlines[0]));
    // The caret child at the composition's caret, and no selection.
    cog_rect at = gfx_api->text_get_caret(text, 3);
    CHECK(shows(caret));
    CHECK_RECT(in_root(field, (cog_rect){at.x, at.y, 2, at.h}), box_of(caret));
    for (uint32_t i = 0; i < 3; i++) CHECK(!shows(selections[i]));
    // The candidates by the composition's caret, on the field's line, in window pixels.
    CHECK_RECT(((cog_rect){0, box_of(caret).y, 200, at.h}), input_area);
    CHECK_EQ_FLOAT(box_of(caret).x, input_caret, 0.001f);
    CHECK(input_area_count > 0);

    // A range puts the caret at its end.
    platform_api->test_composition("xyz", 0, 2);
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    cog_rect end = gfx_api->text_get_caret(text, 4);
    CHECK_RECT(in_root(field, (cog_rect){end.x, end.y, 2, end.h}), box_of(caret));

    // Committed, as platform lists it: the text typed, then the composition ended.
    platform_api->test_text("XYZ");
    platform_api->test_composition("", 0, 0);
    settle_shown(field, 5);
    CHECK_EQ_STR("abXYZ", string_in(field));
    CHECK_EQ_UINT(5, selection_of(field).caret);
    for (uint32_t i = 0; i < 3; i++) CHECK(!shows(underlines[i]));
    CHECK_EQ_INT(COG_TEXT_INPUT_TEXT, text_input);
}

COMPOSITION_TEST(ui_draws_the_composition_in_the_field_underlined_and_the_games_string_never_holds_it,
                 composition_drawn)

// A composition starting over a selection deletes it, told as an edit; one going on, or ended, deletes nothing.
static void selection_deleted(void) {
    make_field("abcd");
    start_editing();
    select_in(field, 1, 3);
    CHECK(platform_api->test_step());
    platform_api->test_composition("x", 1, 1);
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("ad", string_in(field));
    CHECK_EQ_UINT(1, edits_of(field));
    CHECK_EQ_UINT(1, selection_of(field).caret);
    CHECK_EQ_UINT(1, selection_of(field).anchor);
    platform_api->test_composition("xy", 2, 2);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(0, edits_of(field));
    platform_api->test_composition("", 0, 0);
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("ad", string_in(field));
    CHECK_EQ_UINT(0, edits_of(field));
}

COMPOSITION_TEST(ui_deletes_the_selection_as_a_composition_starts_over_it, selection_deleted)

// A press in the field being edited asks for text input again, of its kind, and leaves the composition: it goes on at
// the caret the press placed.
static void pressed_mid_composition(void) {
    make_field("ab");
    // Its left edge stays put as the composition widens it.
    gfx_api->text_update(element_of(field)->text, nullptr, &(cog_gfx_text_style){.size = 20, .pivot = {-0.5f, 0}});
    settle_shown(field, 2);
    start_editing();
    platform_api->test_composition("xyz", 1, 1);
    settle_shown(field, 5);
    uint32_t asked = text_input_count;
    click_at(1, 15);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(asked + 1, text_input_count);
    CHECK_EQ_INT(COG_TEXT_INPUT_TEXT, text_input);
    CHECK(same_entity(field, ui_api->get_editing(ui)));
    CHECK_EQ_UINT(0, edits_of(field));
    CHECK_EQ_UINT(0, selection_of(field).caret);
    settle_shown(field, 5);
    CHECK(shows(underlines[0]));
    CHECK_EQ_STR("xyz", text_input_api->get_text_composition().text);
    // Committed there.
    platform_api->test_text("XYZ");
    platform_api->test_composition("", 0, 0);
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("XYZab", string_in(field));
}

COMPOSITION_TEST(ui_keeps_the_composition_as_a_press_in_the_field_asks_for_text_input_again, pressed_mid_composition)

// Leaving a field mid-composition turns text input off, which commits it: platform's commit then comes as typed text
// with no field edited, in that update or a later one, and goes into the field left, until the composition changes
// again. Text typed while no field is edited goes nowhere otherwise, as field_tests.c's Go tests have it.
static void leaving_commits(void) {
    cog_entity root = make_ui(0);
    field = field_in(root, COG_UI_LEFT | COG_UI_TOP, 0, 0, 200, "ab");
    cog_entity other = field_in(root, COG_UI_LEFT | COG_UI_TOP, 0, 100, 200, "");
    CHECK(settle_embedded("cog:fonts/default", &cog_gfx_font_resource));
    settle_shown(field, 2);
    start_editing();
    platform_api->test_composition("xy", 2, 2);
    settle_shown(field, 4);

    // A click elsewhere ends editing; the composition is shown no more.
    click_at(500, 150);
    CHECK(platform_api->test_step());
    CHECK(!ui_api->get_editing(ui).index);
    CHECK_EQ_INT(COG_TEXT_INPUT_OFF, text_input);
    settle_shown(field, 2);
    CHECK_EQ_STR("ab", string_in(field));
    // A later update's commit goes into the field left, at the selection it kept.
    platform_api->test_text("xy");
    platform_api->test_composition("", 0, 0);
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("abxy", string_in(field));
    CHECK_EQ_UINT(1, edits_of(field));
    CHECK_EQ_UINT(4, selection_of(field).caret);

    // In the same update as the press that leaves it, too.
    start_editing();
    platform_api->test_composition("z", 1, 1);
    CHECK(platform_api->test_step());
    click_at(500, 150);
    platform_api->test_text("z");
    platform_api->test_composition("", 0, 0);
    CHECK(platform_api->test_step());
    CHECK(!ui_api->get_editing(ui).index);
    CHECK_EQ_STR("abxyz", string_in(field));
    CHECK_EQ_UINT(1, edits_of(field));

    // Once the composition has changed, nothing more goes there; nor does text after a field left with none.
    platform_api->test_text("q");
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("abxyz", string_in(field));
    click_at(190, 115);
    platform_api->test_text("w");
    CHECK(platform_api->test_step());
    CHECK(same_entity(other, ui_api->get_editing(ui)));
    tap(COG_KEY_ESCAPE);
    CHECK(platform_api->test_step());
    platform_api->test_text("v");
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("abxyz", string_in(field));
    CHECK_EQ_STR("w", string_in(other));
    CHECK_EQ_UINT(0, edits_of(other));
}

COMPOSITION_TEST(ui_commits_a_composition_into_the_field_left_mid_composition, leaving_commits)

// A part's own children are laid out in the box ui gives it: a thin child, as wide as its part, 2 high and at its
// bottom, underlines each rectangle of the composition and of the selection, hidden with its part; and a child filling
// the caret follows it.
static void parts_children_laid_out(void) {
    cog_entity root = make_ui(0);
    field = field_in(root, COG_UI_LEFT | COG_UI_TOP, 0, 0, 200, "ab\ncd\nef");
    element_of(field)->height = 100;
    const cog_color white = {255, 255, 255, 255};
    const cog_ui_element line = {.width_share = 1, .height = 2, .align_self_y = COG_UI_END, .color = white};
    caret = element(field, (cog_ui_element){.flags = COG_UI_CARET, .width = 2, .color = white});
    cog_entity in_caret = element(caret, (cog_ui_element){.width_share = 1, .height_share = 1, .color = white});
    cog_entity under_composition[3], under_selection[3];
    for (uint32_t i = 0; i < 3; i++) {
        underlines[i] = element(field, (cog_ui_element){.flags = COG_UI_COMPOSITION, .color = {0, 0, 0, 64}});
        under_composition[i] = element(underlines[i], line);
        selections[i] = element(field, (cog_ui_element){.flags = COG_UI_SELECTION, .color = {0, 0, 255, 96}});
        under_selection[i] = element(selections[i], line);
    }
    CHECK(settle_embedded("cog:fonts/default", &cog_gfx_font_resource));
    settle_shown(field, 8);
    start_editing();

    // The selection over three lines: a line at the bottom of each of its rectangles, inside its box.
    select_in(field, 1, 7);
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    for (uint32_t i = 0; i < 3; i++) {
        cog_rect part = box_of(selections[i]);
        CHECK(shows(selections[i]) && shows(under_selection[i]));
        CHECK_RECT(((cog_rect){part.x, part.y + part.h - 2, part.w, 2}), box_of(under_selection[i]));
    }
    // The caret's child over the caret.
    CHECK(shows(caret) && shows(in_caret));
    CHECK_RECT(box_of(caret), box_of(in_caret));

    // Over one line: the line under the first rectangle, those of the others hidden with them.
    select_in(field, 4, 5);
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    cog_rect part = box_of(selections[0]);
    CHECK_RECT(((cog_rect){part.x, part.y + part.h - 2, part.w, 2}), box_of(under_selection[0]));
    CHECK(shows(under_selection[0]) && !shows(under_selection[1]) && !shows(under_selection[2]));

    // A composition over three lines at the caret: a line at the bottom of each of its rectangles; the caret's child
    // following the caret to the composition's.
    select_in(field, 2, 2);
    CHECK(platform_api->test_step());
    platform_api->test_composition("x\ny\nz", 5, 5);
    settle_shown(field, 13);
    for (uint32_t i = 0; i < 3; i++) {
        CHECK(!shows(under_selection[i]));
        part = box_of(underlines[i]);
        CHECK(shows(underlines[i]) && shows(under_composition[i]));
        CHECK_RECT(((cog_rect){part.x, part.y + part.h - 2, part.w, 2}), box_of(under_composition[i]));
    }
    cog_gfx_text text = text_in(field);
    cog_rect at = gfx_api->text_get_caret(text, 7);
    CHECK_RECT(in_root(field, (cog_rect){at.x, at.y, 2, at.h}), box_of(caret));
    CHECK_RECT(box_of(caret), box_of(in_caret));

    // Ended, each part is hidden with its child.
    platform_api->test_composition("", 0, 0);
    settle_shown(field, 8);
    for (uint32_t i = 0; i < 3; i++) CHECK(!shows(underlines[i]) && !shows(under_composition[i]));
}

COMPOSITION_TEST(ui_lays_out_the_children_of_a_fields_parts_in_the_boxes_it_gives_them, parts_children_laid_out)

// ---- the on-screen keyboard

// The scroll area or column made, and its last spacer.
static cog_entity page, spacer;

// The keyboard covering what lies below 140, across the target, from the next step.
static void cover(void) {
    platform_api->test_window_keyboard_area((cog_rect){0, 140, target_width, target_height - 140});
}

// A vertical column under parent at its left, top down, 100 wide, of flags beside its own, holding count elements: of rows'
// heights, each a spacer but the one at field_row, a field 30 high, made into field.
static cog_entity column(cog_entity parent, uint32_t flags, float top, float height, const float *rows,
                         uint32_t count, uint32_t field_row) {
    cog_entity made = element(parent, (cog_ui_element){
                                          .flags = flags | COG_UI_LEFT | COG_UI_TOP | (height ? 0 : COG_UI_AUTO_HEIGHT),
                                          .edges = {0, top, 0, 0},
                                          .layout = COG_UI_VERTICAL,
                                          .width = 100,
                                          .height = height,
                                      });
    for (uint32_t i = 0; i < count; i++) {
        if (i == field_row) field = field_in(made, 0, 0, 0, 100, "");
        else spacer = element(made, (cog_ui_element){.width = 100, .height = rows[i]});
    }
    return made;
}

static void settle_field(void) {
    CHECK(settle_embedded("cog:fonts/default", &cog_gfx_font_resource));
    settle_shown(field, 0);
}

static float scrolled_of(cog_entity area) {
    const cog_ui_scroll *scroll = ecs_api->entity_read(scene_world, area, ui_api->scroll_component());
    return scroll ? scroll->position.y : 0;
}

// Go's TestTheScrollAreasAroundAnEditedFieldScrollItAboveWhatCoversIt and the plugin's
// TestAnEditedFieldIsScrolledAboveTheOnScreenKeyboard: the field lies at 160 in a page 200 high, which shows 100 more
// of its content when scrolled, and scrolls 50, the field's bottom at the keyboard's top.
static void scrolled_above(void) {
    cog_entity root = make_ui(0);
    page = column(root, COG_UI_SCROLL_Y, 0, 200, (const float[]){160, 0, 100}, 3, 1);
    settle_field();
    cover();
    click_at(5, 165);
    CHECK(platform_api->test_step());
    CHECK(same_entity(field, ui_api->get_editing(ui)));
    CHECK_RECT(((cog_rect){0, 110, 100, 30}), box_of(field));
    CHECK_RECT(((cog_rect){0, 0, 100, 200}), box_of(page));
    CHECK_EQ_FLOAT(50, scrolled_of(page), 0);
}

COMPOSITION_TEST(ui_scrolls_the_areas_around_an_edited_field_above_the_on_screen_keyboard, scrolled_above)

// Go's TestTheRootOfAnEditedFieldIsMovedUpByWhatScrollingLeavesCovered: the page at 30, 170 high, can scroll 20 alone,
// so the field, at 180, still lies 50 into what is covered, and its root moves up by that.
static void scrolled_then_moved(void) {
    cog_entity root = make_ui(0);
    page = column(root, COG_UI_SCROLL_Y, 30, 170, (const float[]){150, 0, 10}, 3, 1);
    settle_field();
    cover();
    click_at(5, 185);
    CHECK(platform_api->test_step());
    CHECK(same_entity(field, ui_api->get_editing(ui)));
    CHECK_EQ_FLOAT(20, scrolled_of(page), 0);
    CHECK_RECT(((cog_rect){0, 110, 100, 30}), box_of(field));
    CHECK_RECT(((cog_rect){0, -20, 100, 170}), box_of(page));
}

COMPOSITION_TEST(ui_moves_the_root_of_an_edited_field_up_by_what_scrolling_leaves_covered, scrolled_then_moved)

// Go's TestARootMovedUpForAnEditedFieldIsBackOnceTheEditingEnds and the plugin's
// TestTheRootOfAnEditedFieldIsShiftedAboveTheOnScreenKeyboardUntilEditingEnds: the field lies at 160 in a column at
// 140 that does not scroll, below a spacer in place of Go's button; and the keyboard going puts it back too.
static void moved_until_editing_ends(void) {
    cog_entity root = make_ui(0);
    page = column(root, 0, 140, 0, (const float[]){20, 0}, 2, 1);
    settle_field();
    cover();
    click_at(5, 165);
    CHECK(platform_api->test_step());
    CHECK_RECT(((cog_rect){0, 90, 100, 20}), box_of(spacer));
    CHECK_RECT(((cog_rect){0, 110, 100, 30}), box_of(field));
    // A click reaches the field where it is drawn.
    click_at(5, 125);
    CHECK(platform_api->test_step());
    CHECK(same_entity(field, ui_api->get_editing(ui)));
    tap(COG_KEY_ESCAPE);
    CHECK(platform_api->test_step());
    CHECK(!ui_api->get_editing(ui).index);
    CHECK_RECT(((cog_rect){0, 140, 100, 20}), box_of(spacer));
    CHECK_RECT(((cog_rect){0, 160, 100, 30}), box_of(field));

    click_at(5, 165);
    CHECK(platform_api->test_step());
    CHECK_RECT(((cog_rect){0, 110, 100, 30}), box_of(field));
    platform_api->test_window_keyboard_area((cog_rect){});
    CHECK(platform_api->test_step());
    CHECK(same_entity(field, ui_api->get_editing(ui)));
    CHECK_RECT(((cog_rect){0, 160, 100, 30}), box_of(field));
}

COMPOSITION_TEST(ui_moves_the_root_of_an_edited_field_above_the_on_screen_keyboard_until_editing_ends,
                 moved_until_editing_ends)

// Go's TestAFieldClearOfWhatIsCoveredMovesNothing and the plugin's TestAnEditedFieldClearOfTheOnScreenKeyboardMovesNothing.
static void clear_moves_nothing(void) {
    cog_entity root = make_ui(0);
    page = column(root, COG_UI_SCROLL_Y, 10, 190, (const float[]){100, 0, 200}, 3, 1);
    settle_field();
    cover();
    click_at(5, 115);
    CHECK(platform_api->test_step());
    CHECK(same_entity(field, ui_api->get_editing(ui)));
    CHECK_RECT(((cog_rect){0, 110, 100, 30}), box_of(field));
    CHECK_EQ_FLOAT(0, scrolled_of(page), 0);
}

COMPOSITION_TEST(ui_moves_nothing_for_an_edited_field_clear_of_the_on_screen_keyboard, clear_moves_nothing)

// Go's TestAFieldBesideWhatIsCoveredMovesNothing: what is covered lies to the right of the field.
static void beside_moves_nothing(void) {
    cog_entity root = make_ui(0);
    field = field_in(root, COG_UI_LEFT | COG_UI_TOP, 0, 150, 100, "");
    settle_field();
    platform_api->test_window_keyboard_area((cog_rect){100, 140, target_width - 100, target_height - 140});
    click_at(5, 155);
    CHECK(platform_api->test_step());
    CHECK(same_entity(field, ui_api->get_editing(ui)));
    CHECK_RECT(((cog_rect){0, 150, 100, 30}), box_of(field));
}

COMPOSITION_TEST(ui_moves_nothing_for_an_edited_field_beside_the_on_screen_keyboard, beside_moves_nothing)

// ---- a plugin over text input

// A text input wrapper of a game's own, as a store's plugin wraps it to show its keyboard: it counts each call ui makes
// and passes it on to the text input it was given, platform's.
static const cog_text_input_api *wrapped_text_input;
static cog_text_input_api text_input_wrapper;
static uint32_t kinds_passed, areas_passed, keyboard_areas_passed;

static void pass_text_input(cog_text_input kind) {
    record_text_input(kind);
    kinds_passed++;
    wrapped_text_input->set_text_input(kind);
}

static void pass_text_input_area(cog_rect area, float caret_x) {
    record_text_input_area(area, caret_x);
    areas_passed++;
    wrapped_text_input->set_text_input_area(area, caret_x);
}

static cog_rect pass_keyboard_area(void) {
    keyboard_areas_passed++;
    return wrapped_text_input->get_keyboard_area();
}

static void *wrap_text_input(void *, const void *current, uint32_t *out_version) {
    (void)out_version; // platform's, which the wrapper reports as it is
    wrapped_text_input = current;
    text_input_wrapper = *wrapped_text_input;
    text_input_wrapper.set_text_input = pass_text_input;
    text_input_wrapper.set_text_input_area = pass_text_input_area;
    text_input_wrapper.get_keyboard_area = pass_keyboard_area;
    return &text_input_wrapper;
}

// ui's calls reach the wrapper, and platform behind it: the keyboard's area platform tells comes back through it, so
// the field moves clear, and typed text still arrives.
static void text_input_wrapped(void) {
    cog_entity root = make_ui(0);
    page = column(root, COG_UI_SCROLL_Y, 0, 200, (const float[]){160, 0, 100}, 3, 1);
    settle_field();
    CHECK_EQ_UINT(0, kinds_passed);
    cover();
    click_at(5, 165);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(1, kinds_passed);
    CHECK_EQ_INT(COG_TEXT_INPUT_TEXT, text_input);
    CHECK(areas_passed > 0 && keyboard_areas_passed > 0);
    CHECK_RECT(((cog_rect){0, 110, 100, 30}), box_of(field));
    platform_api->test_text("a");
    settle_shown(field, 1);
    CHECK_EQ_STR("a", string_in(field));
    tap(COG_KEY_ESCAPE);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(2, kinds_passed);
    CHECK_EQ_INT(COG_TEXT_INPUT_OFF, text_input);
}

BODY(text_input_wrapped)

TEST_CHILD(wraps_text_input) {
    test_register_headless();
    cog_api_register(COG_TEXT_INPUT_API, wrap_text_input, nullptr);
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {target_width, target_height}, .frame_time = step_time},
                                 body_text_input_wrapped, nullptr));
}

TEST(a_plugin_over_text_input_sees_uis_calls_and_passes_them_on_to_platforms) {
    struct test_child child;
    SPAWN(wraps_text_input, &child);
    check_child(&child);
}

// Go's TestARootThatCoversTheScreenIsNotMovedForAnEditedField and the plugin's
// TestARootThatCoversTheScreenIsNotShiftedAboveTheOnScreenKeyboard: the page scrolls as far as it can, and the root
// covering the screen stays where it is laid out.
static void cover_screen_stays(void) {
    cog_entity root = make_ui(COG_UI_COVER_SCREEN);
    page = column(root, COG_UI_SCROLL_Y, 30, 170, (const float[]){150, 0, 10}, 3, 1);
    settle_field();
    cover();
    click_at(5, 185);
    CHECK(platform_api->test_step());
    CHECK(same_entity(field, ui_api->get_editing(ui)));
    CHECK_EQ_FLOAT(20, scrolled_of(page), 0);
    CHECK_RECT(((cog_rect){0, 30, 100, 170}), box_of(page));
    CHECK_RECT(((cog_rect){0, 160, 100, 30}), box_of(field));
}

COMPOSITION_TEST(ui_never_moves_a_root_that_covers_the_screen_for_an_edited_field, cover_screen_stays)

// Go's TestARootStaysPutWhileAScrollAreaGlidesToShowTheEditedField: while the page glides to show the field, its root
// stays where it is laid out, and the field ends above the keyboard.
static void root_stays_while_gliding(void) {
    cog_entity root = make_ui(0);
    ui_api->set_settings(ui, &(cog_ui_settings){.steady_caret = true});
    page = column(root, COG_UI_SCROLL_Y, 0, 200, (const float[]){160, 0, 100}, 3, 1);
    settle_field();
    cover();
    click_at(5, 165);
    CHECK(platform_api->test_step());
    CHECK(same_entity(field, ui_api->get_editing(ui)));
    CHECK_RECT(((cog_rect){0, 0, 100, 200}), box_of(page));
    CHECK_RECT(((cog_rect){0, 160, 100, 30}), box_of(field));
    // The glide, of 0.1 s, has arrived by the next step's input, 0.125 s later.
    CHECK(platform_api->test_step());
    CHECK_RECT(((cog_rect){0, 0, 100, 200}), box_of(page));
    CHECK_RECT(((cog_rect){0, 110, 100, 30}), box_of(field));
}

COMPOSITION_TEST(ui_keeps_a_root_put_while_a_scroll_area_glides_to_show_the_edited_field, root_stays_while_gliding)
