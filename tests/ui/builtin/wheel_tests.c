// Scrolling by the wheel and the game (api.md, ui; architecture.md, UI, Scroll areas), each in a child stepping a
// headless cog_test_run of a 640 by 200 target under an orthographic camera of one unit a pixel, 32 steps a second,
// one update each, whose update takes the input, gives the game its turn and lays the tree out: notches that glide and
// points that apply at once, which area the wheel moves and along which axis, Shift turning it sideways, the game's
// positions and FLT_MAX following a log's end, ui_api->scroll_into_view, and what scrolling costs.
//
// Go's tests at 6986f91c (libs/ui/wheel_test.go, the game's scrolling of libs/ui/scroll_test.go, and
// plugins/ui/scroll_test.go and wheel_test.go) are each named where they are ported, with where cog changed.
// Throughout: cog has no IDs, so an area is its entity, which keeps its position in its cog_ui_scroll, and Go's
// ScrollTo is the game writing that; ui steps its glides by its clock, at each ui_api->input, so an update's time passes
// before the wheel it takes, and Go's updates of 25 ms are steps of 1/32 s here, under a glide of 0.125 s, both exact
// in a float, so a glide takes four steps as Go's took four updates; Go's notches of a fraction are whole notches of a
// step set to match, since cog lists a fraction of a notch precise, as points; and its trees, windows and pointer
// locks, inspections and reports have no counterpart.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "run.h"
#include "test.h"
#include "ui/stand_ins.h"

#include "scene/builtin/scene_run.h"

#include <float.h>
#include <stdio.h>
#include <math.h>
#include <string.h>

static cog_ui ui;

// The game's turn in each update, between ui_api->input and ui_api->update; none where NULL.
static void (*game)(void);

static void update_ui(void *) {
    ui_api->input(ui);
    if (game) game();
    ui_api->update(ui);
}

static const float step_time = 1.0f / 32, glide_time = 0.125f;

// A notch's step, as the settings have it, which swipe goes by.
static float notch_step = 60;

static void run_ui(cog_test_fn body) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {target_width, target_height},
                                                  .frame_time = step_time},
                                 body, nullptr));
}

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

// Sets the settings, but for scroll_glide, which is glide_time but where settings says otherwise, and notch_step.
static void set_settings(cog_ui_settings settings) {
    if (!settings.scroll_glide) settings.scroll_glide = glide_time;
    ui_api->set_settings(ui, &settings);
    notch_step = settings.scroll_step ? settings.scroll_step : 60;
}

// The scene and its ui, its glides of glide_time, under an orthographic camera at the origin of one unit a pixel, with
// a root as large as the target, which shows nothing.
static cog_entity make_ui(void) {
    scene_world = ecs_api->world_create();
    scene = scene_api->create(scene_world);
    ui = ui_api->create(scene);
    game = nullptr;
    set_settings((cog_ui_settings){});
    platform_api->set_update_rate(1 / step_time, 0);
    platform_api->on_update(update_ui, nullptr);
    platform_api->on_render(draw_scene, nullptr);
    const cog_transform transform = {{0, 0, 0}, cog_quat_identity(), {1, 1, 1}};
    const cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = {0, 0, 0, 255}};
    scene_camera = node_with((cog_entity){}, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                             (const void *const[]){&transform, &camera}, 2);
    return element(scene_camera, (cog_ui_element){.width = target_width, .height = target_height});
}

static cog_ui_element *element_of(cog_entity entity) {
    return ecs_api->entity_write(scene_world, entity, ui_api->element_component());
}

static cog_rect rect_of(cog_entity entity) {
    const cog_ui_box *box = ecs_api->entity_read(scene_world, entity, ui_api->box_component());
    test_check(box, __FILE__, __LINE__, "the element has a box");
    return box ? box->rect : (cog_rect){};
}

static void destroy(cog_entity entity) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_destroy_entities(buffer, &entity, 1);
    drain(scene_world, buffer);
}

static void step(void) {
    CHECK(platform_api->test_step());
}

// Steps until whatever glides is where it is headed, and more.
static void finish(void) {
    for (int i = 0; i < 40; i++) step();
}

// ---- what the tests lay out, as Go's

static const cog_color grey = {100, 100, 100, 255};

// Go's declareBox: a grey panel width by height, with flags.
static cog_entity box(cog_entity parent, float width, float height, uint32_t flags) {
    return element(parent, (cog_ui_element){.flags = flags, .width = width, .height = height, .color = grey});
}

// Go's declareList: count rows of 20 by 20, into rows where it is not NULL, in a vertical up to most high that
// scrolls along Y, with flags.
static cog_entity list_of(cog_entity parent, uint32_t count, float most, uint32_t flags, cog_entity *rows) {
    cog_entity list = element(parent, (cog_ui_element){.flags = COG_UI_AUTO_SIZE | COG_UI_SCROLL_Y | flags,
                                                       .layout = COG_UI_VERTICAL,
                                                       .max_height = most});
    for (uint32_t i = 0; i < count; i++) {
        cog_entity row = box(list, 20, 20, 0);
        if (rows) rows[i] = row;
    }
    return list;
}

// Go's declareStrip: a horizontal of two boxes of 100 by 30 that scrolls sideways, 100 wide, with flags.
static cog_entity strip_of(cog_entity parent, uint32_t flags) {
    cog_entity strip = element(parent, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT | COG_UI_SCROLL_X | flags,
                                                        .layout = COG_UI_HORIZONTAL,
                                                        .width = 100});
    box(strip, 100, 30, 0);
    box(strip, 100, 30, 0);
    return strip;
}

// Go's declareWheelPage: a page 100 by 100 that scrolls along Y, 400 high inside, that starts with the list, 200 high
// inside, of which 50 show, and then has the strip and a box of 20 by 320.
static cog_entity page_of(cog_entity parent, cog_entity *list, cog_entity *strip) {
    cog_entity page = element(
        parent,
        (cog_ui_element){.flags = COG_UI_SCROLL_Y, .layout = COG_UI_VERTICAL, .width = 100, .height = 100});
    *list = list_of(page, 10, 50, COG_UI_KEEP_HEIGHT, nullptr);
    *strip = strip_of(page, 0);
    box(page, 20, 320, 0);
    return page;
}

// ---- the player and the game

// Go's wheel: notches turned at the window point x, y, +Y down the content, as Go's, which is towards the user.
static void notch(float x, float y, float notches_x, float notches_y) {
    platform_api->test_mouse_move((cog_vec2){x, y});
    platform_api->test_mouse_wheel((cog_vec2){notches_x, -notches_y});
}

// Go's swipe: points of a touchpad, as cog's fractions of a notch of notch_step, which none here is whole.
static void swipe(float x, float y, float points_x, float points_y) {
    platform_api->test_mouse_move((cog_vec2){x, y});
    platform_api->test_mouse_wheel((cog_vec2){points_x / notch_step, -points_y / notch_step});
}

static cog_ui_scroll scroll_of(cog_entity area) {
    const cog_ui_scroll *scroll = ecs_api->entity_read(scene_world, area, ui_api->scroll_component());
    test_check(scroll, __FILE__, __LINE__, "the area has a cog_ui_scroll");
    return scroll ? *scroll : (cog_ui_scroll){{NAN, NAN}, {NAN, NAN}};
}

// The game's jump: the area's position written.
static void scroll_to(cog_entity area, float x, float y) {
    const cog_ui_scroll *now = ecs_api->entity_read(scene_world, area, ui_api->scroll_component());
    cog_ui_scroll scroll = now ? *now : (cog_ui_scroll){};
    scroll.position = (cog_vec2){x, y};
    put(scene_world, area, ui_api->scroll_component(), &scroll);
}

// The case a test of several is on, which a failure names; "" for none.
static const char *case_name = "";

static bool check_at(cog_entity area, float x, float y, const char *file, int line) {
    cog_vec2 at = scroll_of(area).position;
    char message[160];
    snprintf(message, sizeof message, "%s%sat {%g, %g}, want {%g, %g}", case_name, *case_name ? ": " : "",
             (double)at.x, (double)at.y, (double)x, (double)y);
    return test_check(fabsf(at.x - x) <= 0.001f && fabsf(at.y - y) <= 0.001f, file, line, message);
}

// Fails the test unless area is at x, y.
#define CHECK_AT(area, x, y)                                                                                           \
    do {                                                                                                               \
        if (!check_at((area), (x), (y), __FILE__, __LINE__)) return;                                                   \
    } while (0)

static void check_rect(cog_rect expected, cog_rect actual) {
    CHECK_EQ_FLOAT(expected.x, actual.x, 0.001);
    CHECK_EQ_FLOAT(expected.y, actual.y, 0.001);
    CHECK_EQ_FLOAT(expected.w, actual.w, 0.001);
    CHECK_EQ_FLOAT(expected.h, actual.h, 0.001);
}

// What the children's log sink heard: the messages holding heard.text.
static struct {
    const char *text;
    uint32_t count;
} heard;

static void hear(void *, cog_log_level, const char *message) {
    if (strstr(message, heard.text)) __atomic_add_fetch(&heard.count, 1, __ATOMIC_RELAXED);
}

// Runs a TEST_CHILD of fn in a child of its own, as test name.
#define WHEEL_TEST(name, fn)                                                                                           \
    BODY(fn)                                                                                                           \
    TEST_CHILD(name##_child) {                                                                                         \
        test_compose_headless();                                                                                       \
        run_ui(body_##fn);                                                                                             \
    }                                                                                                                  \
    TEST(name) {                                                                                                       \
        struct test_child child;                                                                                       \
        SPAWN(name##_child, &child);                                                                                   \
        check_child(&child);                                                                                           \
    }

// ---- a notch glides a step and slows down
// Go's TestANotchGlidesAStepAndSlowsDown, and plugins' TestANotchGlidesTheListUnderThePointer: cog's one and a half
// notches up, a fraction, would be points, so they are two whole ones, as far up as the start all the same.

static void notch_gliding(void) {
    cog_entity rows[10];
    cog_entity list = list_of(make_ui(), 10, 100, 0, rows);
    step();
    notch(5, 5, 0, 1);
    // The time the update passed came before it.
    step();
    CHECK_AT(list, 0, 0);
    const float wants[] = {60 - 60 * 0.75f * 0.75f, 60 - 60 * 0.5f * 0.5f, 60 - 60 * 0.25f * 0.25f, 60, 60};
    for (int i = 0; i < 5; i++) {
        step();
        CHECK_AT(list, 0, wants[i]);
    }
    CHECK_EQ_FLOAT(-60, rect_of(rows[0]).y, 0);
    // Up again, past its start, where it slows down too.
    notch(5, 5, 0, -2);
    for (int i = 0; i < 3; i++) step();
    CHECK_AT(list, 0, 15);
    finish();
    CHECK_AT(list, 0, 0);
}

WHEEL_TEST(ui_glides_a_scroll_area_a_step_at_a_notch_slowing_down, notch_gliding)

// ---- a glide goes on from where it was after a pause and after a suspend

static void gliding_across_a_pause_and_a_suspend(void) {
    core_api->set_log_level(COG_LOG_WARN); // the pause's lines
    cog_entity list = list_of(make_ui(), 10, 100, 0, nullptr);
    step();
    notch(5, 5, 0, 1);
    step();
    step();
    CHECK_AT(list, 0, 60 - 60 * 0.75f * 0.75f);
    platform_api->loop_pause();
    for (int i = 0; i < 6; i++) step();
    platform_api->loop_step(1);
    step();
    CHECK_AT(list, 0, 60 - 60 * 0.5f * 0.5f);
    for (int i = 0; i < 6; i++) step();
    platform_api->test_app_suspend();
    for (int i = 0; i < 6; i++) step();
    platform_api->test_app_resume();
    platform_api->loop_resume();
    step();
    CHECK_AT(list, 0, 60 - 60 * 0.25f * 0.25f);
    finish();
    CHECK_AT(list, 0, 60);
}

WHEEL_TEST(ui_glides_on_from_where_it_was_after_a_pause_and_a_suspend, gliding_across_a_pause_and_a_suspend)

// ---- further notches add to where a glide is headed
// Go's TestFurtherNotchesAddToWhereAGlideIsHeaded: its notch and a half are two notches, so its numbers are 40 and 60
// for its 30 and 50; and the update of the third notch passes its time first, a step further on.

static void adding_notches(void) {
    cog_entity list = list_of(make_ui(), 10, 100, 0, nullptr);
    step();
    set_settings((cog_ui_settings){.scroll_step = 20});
    notch(5, 5, 0, 1);
    notch(5, 5, 0, 1);
    for (int i = 0; i < 3; i++) step();
    float at = 40 - 40 * 0.25f;
    CHECK_AT(list, 0, at);
    // It takes its whole time again.
    notch(5, 5, 0, 1);
    for (int i = 0; i < 3; i++) step();
    at = 40 - 10 * 0.25f;
    CHECK_AT(list, 0, 60 - (60 - at) * 0.25f);
    for (int i = 0; i < 2; i++) step();
    CHECK_AT(list, 0, 60);
}

WHEEL_TEST(ui_adds_further_notches_to_where_a_glide_is_headed, adding_notches)

// ---- the step and the glide are set
// Go's TestTheStepAndTheGlideAreSet, and plugins' TestAConfigSetsTheStepAndTheGlide: the default glide of 0.1 s takes
// three steps and a fifth here, so where it is after two is worked out from the same square.

static void setting_step_and_glide(void) {
    cog_entity list = list_of(make_ui(), 10, 100, 0, nullptr);
    step();
    set_settings((cog_ui_settings){.scroll_step = 10, .scroll_glide = 1});
    notch(5, 5, 0, 4);
    for (int i = 0; i < 17; i++) step();
    CHECK_AT(list, 0, 30);
    for (int i = 0; i < 16; i++) step();
    CHECK_AT(list, 0, 40);

    set_settings((cog_ui_settings){.scroll_step = 10, .instant = true});
    notch(5, 5, 0, 4);
    step();
    CHECK_AT(list, 0, 80);

    ui_api->set_settings(ui, &(cog_ui_settings){});
    notch(5, 5, 0, -1);
    for (int i = 0; i < 3; i++) step();
    float left = (0.1f - 2 * step_time) / 0.1f;
    CHECK_AT(list, 0, 20 + 60 * left * left);
}

WHEEL_TEST(ui_takes_the_step_and_the_glide_of_its_settings_and_0_for_their_defaults, setting_step_and_glide)

// ---- what is no step or glide is refused
// Go's TestSettersOfScrollingRefuseWhatIsNone, and plugins' TestAConfigOfScrollingThatCannotBePanics: refused and
// logged, as cog's other settings, rather than panicking.

static void refusing_settings(void) {
    heard.text = "ui_api->set_settings: a setting of";
    core_api->on_log(hear, nullptr);
    make_ui();
    set_settings((cog_ui_settings){.scroll_step = 5});
    const cog_ui_settings refused[] = {
        {.scroll_step = -1}, {.scroll_step = NAN}, {.scroll_step = INFINITY}, {.scroll_glide = -2}};
    for (int i = 0; i < 4; i++) ui_api->set_settings(ui, &refused[i]);
    CHECK_EQ_UINT(4, heard.count);
    cog_ui_settings settings = ui_api->get_settings(ui);
    CHECK_EQ_FLOAT(5, settings.scroll_step, 0);
    CHECK_EQ_FLOAT(glide_time, settings.scroll_glide, 0);
}

WHEEL_TEST(ui_refuses_a_scroll_step_or_glide_below_0_or_not_finite, refusing_settings)

// ---- touchpad points apply at once
// Go's TestTouchpadPointsApplyAtOnce, and plugins' TestTouchpadPointsMoveTheListInTheirUpdate: the point after the
// notch comes an update later, when the glide has gone a step further, so the list ends at 56.25 and 1 for Go's 46.

static void applying_points(void) {
    cog_entity list = list_of(make_ui(), 10, 100, 0, nullptr);
    step();
    swipe(5, 5, 0, 12.5f);
    step();
    CHECK_AT(list, 0, 12.5f);
    swipe(5, 5, 0, -2);
    swipe(5, 5, 0, -100);
    step();
    CHECK_AT(list, 0, 0);
    swipe(5, 5, 0, 200);
    swipe(5, 5, 0, -30);
    step();
    CHECK_AT(list, 0, 70);
    swipe(5, 5, 0, -70);
    step();
    // They end a glide where it is.
    notch(5, 5, 0, 1);
    for (int i = 0; i < 3; i++) step();
    swipe(5, 5, 0, 1);
    step();
    finish();
    CHECK_AT(list, 0, 56.25f + 1);
}

WHEEL_TEST(ui_moves_an_area_by_a_touchpads_points_at_once_ending_its_glide, applying_points)

// ---- points end one glide alone
// Go's TestTouchpadPointsEndOneGlideAlone: the glide has gone a step when the point comes.

static void ending_one_glide(void) {
    cog_entity root = make_ui();
    cog_entity list = element(root, (cog_ui_element){.flags = COG_UI_SCROLL_X | COG_UI_SCROLL_Y,
                                                     .width = 100,
                                                     .height = 100});
    box(list, 400, 400, 0);
    cog_entity page = element(root, (cog_ui_element){.flags = COG_UI_SCROLL_Y | COG_UI_LEFT,
                                                     .edges = {.left = 200},
                                                     .width = 100,
                                                     .height = 100});
    box(page, 400, 400, 0);
    step();
    notch(5, 5, 1, 1);
    notch(205, 5, 0, 1);
    step();
    swipe(5, 5, 0, 1);
    finish();
    CHECK_AT(list, 60, 26.25f + 1);
    CHECK_AT(page, 0, 60);
}

WHEEL_TEST(ui_ends_one_glide_alone_at_a_touchpads_points, ending_one_glide)

// ---- a list passes the wheel on at its end
// Go's TestAListPassesTheWheelOnAtItsEnd: its two and a half notches up are three.

static void passing_on(void) {
    cog_entity root = make_ui(), list, strip;
    cog_entity page = page_of(root, &list, &strip);
    step();
    notch(5, 5, 0, 2);
    finish();
    CHECK_AT(list, 0, 120);
    CHECK_AT(page, 0, 0);
    // What reaches its end passes nothing of it on, and what starts there does, told from where it is headed.
    notch(5, 5, 0, 1);
    notch(5, 5, 0, 1);
    finish();
    CHECK_AT(list, 0, 150);
    CHECK_AT(page, 0, 60);
    // The page is headed for its start, and the list is below the pointer again.
    notch(5, 60, 0, -1);
    finish();
    CHECK_AT(list, 0, 150);
    CHECK_AT(page, 0, 0);
    notch(5, 5, 0, -3);
    notch(5, 5, 0, -1);
    finish();
    CHECK_AT(list, 0, 0);
    CHECK_AT(page, 0, 0);
    // It goes up from what the pointer is over, not from what lies beneath that.
    box(root, 20, 20, 0);
    step();
    notch(5, 5, 0, 1);
    finish();
    CHECK_AT(list, 0, 0);
    CHECK_AT(page, 0, 0);
    notch(5, 25, 0, 1);
    finish();
    CHECK_AT(list, 0, 60);
    CHECK_AT(page, 0, 0);
}

WHEEL_TEST(ui_passes_the_wheel_from_an_area_at_its_end_to_the_one_around_it, passing_on)

// ---- the wheel goes up from the topmost element under the pointer
// Go's TestTheWheelGoesUpFromTheTopmostElementUnderThePointer: what passes the pointer lets the wheel through.

static void going_up_from_the_topmost(void) {
    cog_entity root = make_ui();
    cog_entity list = element(root, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH | COG_UI_SCROLL_Y,
                                                     .layout = COG_UI_VERTICAL,
                                                     .height = 100});
    box(list, 20, 300, 0);
    box(root, 0, 0, COG_UI_FILL | COG_UI_PASS_POINTER);
    step();
    notch(5, 5, 0, 1);
    finish();
    CHECK_AT(list, 0, 60);
}

WHEEL_TEST(ui_scrolls_from_the_topmost_under_the_pointer_but_what_passes_it, going_up_from_the_topmost)

// ---- a notch along Y moves a sideways area where nothing under the pointer scrolls along Y
// Go's TestAVerticalWheelMovesASidewaysAreaWhereNothingUnderThePointerScrollsVertically: its fractions of a notch are
// whole notches of a smaller step; and its disabled page around a strip that is not is left out, since in cog what is
// inside a disabled element is disabled.

typedef struct sideways_case {
    const char *name;
    // Lays out the case in root: the area expected[0] names, and that expected[1] names where it is not NULL.
    void (*lay_out)(cog_entity root, cog_entity *areas);
    float step;
    float notches[3];
    cog_vec2 expected[2];
} sideways_case;

static void strip_alone(cog_entity root, cog_entity *areas) {
    areas[0] = strip_of(root, 0);
}

static void in_a_page_that_fits(cog_entity root, cog_entity *areas) {
    areas[1] = element(root, (cog_ui_element){
                                 .flags = COG_UI_AUTO_WIDTH | COG_UI_SCROLL_Y, .layout = COG_UI_VERTICAL, .height = 100});
    areas[0] = strip_of(areas[1], 0);
}

static void in_a_page_at_its_end(cog_entity root, cog_entity *areas) {
    in_a_page_that_fits(root, areas);
    box(areas[1], 20, 80, 0);
}

static void scrolling_along_y_too(cog_entity root, cog_entity *areas) {
    areas[0] = element(root, (cog_ui_element){
                                 .flags = COG_UI_SCROLL_X | COG_UI_SCROLL_Y, .width = 100, .height = 100});
    box(areas[0], 200, 110, 0);
}

static cog_entity strip_around(cog_entity root) {
    return element(root, (cog_ui_element){
                             .flags = COG_UI_AUTO_HEIGHT | COG_UI_SCROLL_X, .layout = COG_UI_HORIZONTAL, .width = 100});
}

static void around_a_list_at_its_end(cog_entity root, cog_entity *areas) {
    areas[0] = strip_around(root);
    areas[1] = list_of(areas[0], 10, 100, 0, nullptr);
    box(areas[0], 100, 30, 0);
}

static void around_a_list_that_fits(cog_entity root, cog_entity *areas) {
    areas[0] = strip_around(root);
    areas[1] = list_of(areas[0], 3, 100, 0, nullptr);
    box(areas[0], 100, 30, 0);
}

static void around_a_disabled_list(cog_entity root, cog_entity *areas) {
    around_a_list_at_its_end(root, areas);
    element_of(areas[1])->states = COG_UI_DISABLED;
}

static void around_another_at_its_end(cog_entity root, cog_entity *areas) {
    areas[0] = strip_around(root);
    areas[1] = element(areas[0], (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT | COG_UI_SCROLL_X | COG_UI_KEEP_WIDTH,
                                                  .layout = COG_UI_HORIZONTAL,
                                                  .width = 90});
    box(areas[1], 100, 30, 0);
    box(areas[0], 100, 30, 0);
}

static void inside_another(cog_entity root, cog_entity *areas) {
    areas[1] = strip_around(root);
    areas[0] = strip_of(areas[1], COG_UI_KEEP_WIDTH);
    box(areas[1], 100, 30, 0);
}

static const sideways_case sideways_cases[] = {
    {"alone", strip_alone, 60, {1}, {{60, 0}}},
    {"alone, back", strip_alone, 30, {2, -1}, {{30, 0}}},
    {"in a page that fits", in_a_page_that_fits, 60, {1}, {{60, 0}, {0, 0}}},
    {"in a page at its end", in_a_page_at_its_end, 6, {1, 1, 1}, {{0, 0}, {0, 10}}},
    {"that scrolls along Y too", scrolling_along_y_too, 60, {1, 1}, {{0, 10}}},
    {"around a list at its end", around_a_list_at_its_end, 60, {2, 1}, {{0, 0}, {0, 100}}},
    {"around a list that fits", around_a_list_that_fits, 15, {1}, {{15, 0}, {0, 0}}},
    {"around a disabled list", around_a_disabled_list, 15, {1}, {{15, 0}, {0, 0}}},
    {"around another at its end", around_another_at_its_end, 60, {1, 1}, {{60, 0}, {10, 0}}},
    {"inside another", inside_another, 60, {1}, {{60, 0}, {0, 0}}},
};

static void turning_sideways(void) {
    for (uint32_t c = 0; c < sizeof sideways_cases / sizeof *sideways_cases; c++) {
        const sideways_case *test = &sideways_cases[c];
        case_name = test->name;
        cog_entity root = make_ui(), areas[2] = {};
        set_settings((cog_ui_settings){.scroll_step = test->step});
        test->lay_out(root, areas);
        step();
        for (int i = 0; i < 3 && test->notches[i]; i++) {
            notch(5, 5, 0, test->notches[i]);
            finish();
        }
        for (int i = 0; i < 2; i++)
            if (areas[i].generation) CHECK_AT(areas[i], test->expected[i].x, test->expected[i].y);
        ui_api->destroy(ui);
        scene_api->destroy(scene);
        ecs_api->world_destroy(scene_world);
    }
}

WHEEL_TEST(ui_turns_a_notch_sideways_where_nothing_under_the_pointer_scrolls_along_y, turning_sideways)

// ---- axes are routed separately
// Go's TestAxesAreRoutedSeparately: its half notches are whole ones of 30; and its strip alone is beside the page.

static void routing_axes(void) {
    cog_entity root = make_ui(), list, strip;
    cog_entity page = page_of(root, &list, &strip);
    cog_entity alone = strip_of(root, COG_UI_LEFT);
    element_of(alone)->edges.left = 300;
    step();
    swipe(5, 60, 7, 9);
    step();
    CHECK_AT(strip, 7, 0);
    CHECK_AT(page, 0, 9);
    CHECK_AT(list, 0, 0);
    set_settings((cog_ui_settings){.scroll_step = 30});
    notch(5, 60, 1, 1);
    finish();
    CHECK_AT(strip, 37, 0);
    CHECK_AT(page, 0, 39);
    CHECK_AT(list, 0, 0);
    // At the strip's end nothing around it scrolls sideways.
    swipe(5, 25, 100, 0);
    swipe(5, 25, 100, 0);
    step();
    CHECK_AT(strip, 100, 0);
    CHECK_AT(page, 0, 39);
    CHECK_AT(list, 0, 0);
    // Nor do points.
    swipe(305, 5, 0, 9);
    step();
    CHECK_AT(alone, 0, 0);
}

WHEEL_TEST(ui_routes_each_axis_of_the_wheel_to_the_first_that_scrolls_along_it, routing_axes)

// ---- a disabled area passes the wheel up and stops as the player glides it
// Go's TestADisabledAreaPassesTheWheelUpAndStopsAsThePlayerGlidesIt: the glide stops in the update after the one that
// disabled the list, which goes by the layout before it, so a step further on than Go's.

static void stopping_disabled(void) {
    cog_entity root = make_ui();
    cog_entity page = element(
        root, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH | COG_UI_SCROLL_Y, .layout = COG_UI_VERTICAL, .height = 100});
    cog_entity list = list_of(page, 10, 50, COG_UI_KEEP_HEIGHT, nullptr);
    box(page, 20, 320, 0);
    step();
    notch(5, 5, 0, 1);
    step();
    element_of(list)->states = COG_UI_DISABLED;
    step();
    CHECK_AT(list, 0, 26.25f);
    step();
    CHECK_AT(list, 0, 26.25f);
    step();
    CHECK_AT(list, 0, 26.25f);

    notch(5, 5, 0, 1);
    swipe(5, 5, 0, 1);
    finish();
    CHECK_AT(list, 0, 26.25f);
    CHECK_AT(page, 0, 1);
}

WHEEL_TEST(ui_passes_the_wheel_up_from_a_disabled_area_and_stops_the_players_glide_of_it, stopping_disabled)

// ---- the game's position stops a glide
// Go's TestScrollToStopsAGlide.

static cog_entity asked_area;
static cog_vec2 asked_position;

static void asking_position(void) {
    scroll_to(asked_area, asked_position.x, asked_position.y);
    game = nullptr;
}

static void stopping_by_the_game(void) {
    cog_entity area = element(make_ui(), (cog_ui_element){
                                             .flags = COG_UI_SCROLL_X | COG_UI_SCROLL_Y, .width = 100, .height = 100});
    box(area, 400, 400, 0);
    step();
    notch(5, 5, 1, 1);
    step();
    asked_area = area;
    asked_position = (cog_vec2){5, 7};
    game = asking_position;
    step();
    CHECK_AT(area, 5, 7);
    step();
    CHECK_AT(area, 5, 7);
    finish();
    CHECK_AT(area, 5, 7);
}

WHEEL_TEST(ui_stops_a_glide_along_each_axis_the_game_writes_a_position, stopping_by_the_game)

// ---- the game's position moves what the area holds in the same update and leaves its panel
// plugins' TestScrollToMovesWhatAnAreaHoldsInTheSameUpdateAndLeavesItsPanel and TestAScrollPositionIsKeptFromUpdateToUpdate:
// what is cut, clip_tests.c checks.

static void moving_by_the_game(void) {
    cog_entity rows[10];
    cog_entity list = list_of(make_ui(), 10, 100, 0, rows);
    step();
    scroll_to(list, 0, 30);
    step();
    check_rect((cog_rect){0, 0, 20, 100}, rect_of(list));
    check_rect((cog_rect){0, -30, 20, 20}, rect_of(rows[0]));
    check_rect((cog_rect){0, -10, 20, 20}, rect_of(rows[1]));
    CHECK_AT(list, 0, 30);
    CHECK_EQ_FLOAT(100, scroll_of(list).range.y, 0);
    // Drawn on a whole pixel, it is kept as it was given.
    scroll_to(list, 0, 30.25f);
    step();
    step();
    CHECK_EQ_FLOAT(-30, rect_of(rows[0]).y, 0);
    CHECK_AT(list, 0, 30.25f);
}

WHEEL_TEST(ui_moves_what_an_area_holds_by_the_games_position_in_the_same_update, moving_by_the_game)

// ---- FLT_MAX follows a growing log's end
// The ticket's: the game adds a row and writes FLT_MAX, and the same update shows it at the bottom.

static void following_a_log(void) {
    cog_entity list = list_of(make_ui(), 10, 100, 0, nullptr);
    scroll_to(list, 0, FLT_MAX);
    step();
    CHECK_AT(list, 0, 100);
    for (int i = 0; i < 3; i++) {
        cog_entity row = box(list, 20, 20, 0);
        scroll_to(list, 0, FLT_MAX);
        step();
        CHECK_AT(list, 0, 120 + 20 * (float)i);
        CHECK_EQ_FLOAT(120 + 20 * (float)i, scroll_of(list).range.y, 0);
        check_rect((cog_rect){0, 80, 20, 20}, rect_of(row));
    }
}

WHEEL_TEST(ui_takes_a_position_of_flt_max_as_the_end_following_a_growing_log, following_a_log)

// ---- a game's position that is not finite counts as 0, logged

static void not_finite(void) {
    heard.text = "a scroll position that is not finite";
    core_api->on_log(hear, nullptr);
    cog_entity list = list_of(make_ui(), 10, 100, 0, nullptr);
    scroll_to(list, 0, NAN);
    step();
    step();
    CHECK_AT(list, 0, 0);
    CHECK_EQ_UINT(1, heard.count);
}

WHEEL_TEST(ui_takes_a_scroll_position_not_finite_as_0_and_logs_it, not_finite)

// ---- the game scrolls a disabled area
// Go's TestTheGameScrollsADisabledArea, and plugins' TestADisabledListIsScrolledByTheGameAlone.

static cog_entity shown_entity;
static bool showing_each_update;

static void showing(void) {
    ui_api->scroll_into_view(ui, shown_entity);
    if (!showing_each_update) game = nullptr;
}

static void show(cog_entity entity, bool each_update) {
    shown_entity = entity;
    showing_each_update = each_update;
    game = showing;
}

static void scrolling_disabled(void) {
    cog_entity rows[10];
    cog_entity panel = element(make_ui(), (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .states = COG_UI_DISABLED});
    cog_entity list = list_of(panel, 10, 100, 0, rows);
    set_settings((cog_ui_settings){.instant = true});
    scroll_to(list, 0, 30);
    step();
    CHECK_AT(list, 0, 30);
    show(rows[9], false);
    step();
    CHECK_AT(list, 0, 100);
    set_settings((cog_ui_settings){});
    show(rows[0], false);
    finish();
    CHECK_AT(list, 0, 0);
    // The player's wheel moves it not.
    scroll_to(list, 0, 30);
    step();
    notch(5, 50, 0, 1);
    finish();
    CHECK_AT(list, 0, 30);
}

WHEEL_TEST(ui_lets_the_game_alone_scroll_a_disabled_area, scrolling_disabled)

// ---- into view glides
// Go's TestScrollIntoViewGlides: the step that asks passes its time first, taking the player's glide along X a step;
// and an area that is not there meanwhile is left out, as cog's entities do not come and go with each update.

static void gliding_into_view(void) {
    cog_entity area = element(make_ui(), (cog_ui_element){
                                             .flags = COG_UI_SCROLL_X | COG_UI_SCROLL_Y, .width = 100, .height = 100});
    box(area, 400, 400, 0);
    cog_entity shown = element(area, (cog_ui_element){
                                         .flags = COG_UI_TOP, .edges = {.top = 290}, .width = 10, .height = 10, .color = grey});
    step();
    notch(5, 5, 1, 0);
    step();
    show(shown, false);
    step();
    CHECK_AT(area, 26.25f, 0);
    // Before any time passed.
    CHECK_EQ_FLOAT(290, rect_of(shown).y, 0);
    step();
    step();
    CHECK_AT(area, 26.25f * 0.25f, 150);
    finish();
    CHECK_AT(area, 0, 200);
}

WHEEL_TEST(ui_glides_an_area_into_view_along_each_axis_from_where_it_is_headed, gliding_into_view)

// ---- asked again, into view goes on
// Go's TestScrollIntoViewAskedAgainGoesOn: in steps of half Go's updates.

static void asking_again(void) {
    cog_entity rows[10];
    cog_entity list = list_of(make_ui(), 10, 100, 0, rows);
    show(rows[9], true);
    const float wants[] = {0, 43.75f, 75, 93.75f, 100, 100};
    for (int i = 0; i < 6; i++) {
        step();
        CHECK_AT(list, 0, wants[i]);
    }
    // Nor does one that cannot be shown whole set off anything: the last asked wins.
    show(rows[0], false);
    step();
    show(rows[9], false);
    step();
    finish();
    CHECK_AT(list, 0, 100);
}

WHEEL_TEST(ui_goes_on_with_a_glide_into_view_asked_again, asking_again)

// ---- into view glides no further than the end
// Go's TestScrollIntoViewGlidesNoFurtherThanTheEnd.

static void no_further_than_the_end(void) {
    cog_entity rows[10];
    cog_entity list = list_of(make_ui(), 10, 100, 0, rows);
    cog_entity hanging = element(rows[9], (cog_ui_element){.flags = COG_UI_FLOATING | COG_UI_TOP,
                                                          .edges = {.top = 50},
                                                          .width = 5,
                                                          .height = 5,
                                                          .color = grey});
    show(hanging, true);
    for (int i = 0; i < 8; i++) {
        step();
        CHECK(scroll_of(list).position.y <= 100);
    }
    CHECK_AT(list, 0, 100);
}

WHEEL_TEST(ui_glides_into_view_no_further_than_the_end, no_further_than_the_end)

// ---- into view goes on from where another is headed
// Go's TestScrollIntoViewGoesOnFromWhereAnotherIsHeaded.

static void going_on_from_another(void) {
    cog_entity rows[10];
    cog_entity list = list_of(make_ui(), 10, 100, 0, rows);
    show(rows[7], false);
    for (int i = 0; i < 3; i++) step();
    CHECK_AT(list, 0, 45);
    show(rows[9], false);
    finish();
    CHECK_AT(list, 0, 100);
    show(rows[1], false);
    for (int i = 0; i < 3; i++) step();
    show(rows[0], false);
    finish();
    CHECK_AT(list, 0, 0);
    // One that is at once where it is shown ends the glide.
    show(rows[9], false);
    step();
    set_settings((cog_ui_settings){.instant = true});
    show(rows[3], false);
    finish();
    CHECK_AT(list, 0, 60);
}

WHEEL_TEST(ui_brings_into_view_from_where_another_glide_is_headed, going_on_from_another)

// ---- a notch adds to a glide of the game's
// Go's TestANotchAddsToAGlideOfTheGames.

static void adding_to_the_games(void) {
    cog_entity rows[10];
    cog_entity list = list_of(make_ui(), 10, 100, 0, rows);
    show(rows[6], false);
    step();
    set_settings((cog_ui_settings){.scroll_step = 10});
    notch(5, 5, 0, 1);
    finish();
    CHECK_AT(list, 0, 50);
}

WHEEL_TEST(ui_adds_a_notch_to_where_the_games_glide_is_headed, adding_to_the_games)

// ---- a glide past an end that came nearer stops there
// Go's TestAGlidePastAnEndThatCameNearerStopsThere: the rows are destroyed and made again, and its quarter notch back
// is a notch of 15.

static void make_rows(cog_entity list, cog_entity *rows, uint32_t from, uint32_t to) {
    for (uint32_t i = from; i < to; i++) rows[i] = box(list, 20, 20, 0);
}

static void destroy_rows(cog_entity *rows, uint32_t from, uint32_t to) {
    for (uint32_t i = from; i < to; i++) destroy(rows[i]);
}

static void nearer_end(void) {
    cog_entity root = make_ui();
    cog_entity page = element(
        root, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH | COG_UI_SCROLL_Y, .layout = COG_UI_VERTICAL, .height = 100});
    cog_entity rows[10];
    cog_entity list = list_of(page, 10, 50, COG_UI_KEEP_HEIGHT, rows);
    box(page, 20, 320, 0);
    step();
    notch(5, 5, 0, 2);
    step();
    destroy_rows(rows, 4, 10);
    for (int i = 0; i < 3; i++) step();
    CHECK_AT(list, 0, 30);
    notch(5, 5, 0, 1);
    finish();
    CHECK_AT(list, 0, 30);
    CHECK_AT(page, 0, 60);

    // Back from there, it goes from the end, not from where it was headed.
    make_rows(list, rows, 4, 10);
    step();
    notch(5, 5, 0, -1);
    finish();
    CHECK_AT(page, 0, 0);
    notch(5, 5, 0, 2);
    step();
    destroy_rows(rows, 4, 10);
    for (int i = 0; i < 3; i++) step();
    set_settings((cog_ui_settings){.scroll_step = 15});
    notch(5, 5, 0, -1);
    finish();
    CHECK_AT(list, 0, 15);
    CHECK_AT(page, 0, 0);
}

WHEEL_TEST(ui_stops_a_glide_at_an_end_that_came_nearer, nearer_end)

// ---- an area is never past an end, whatever moves it
// Go's TestAnAreaIsNeverPastAnEndWhateverMovesIt: steps of 1/32 s rather than of up to 60 ms.

static uint32_t random_state = 1;

// A number below count, from a linear congruential generator.
static uint32_t random_below(uint32_t count) {
    random_state = random_state * 1664525u + 1013904223u;
    return (random_state >> 8) % count;
}

static cog_entity random_areas[3], random_shown[23];
static cog_vec2 random_delta;
static uint32_t random_ask;

static void asking_at_random(void) {
    if (random_ask == 2) {
        cog_entity area = random_areas[random_below(3)];
        scroll_to(area, random_delta.x * 50, random_delta.y * 50);
    } else {
        ui_api->scroll_into_view(ui, random_shown[random_below(23)]);
    }
    game = nullptr;
}

static void never_past_an_end(void) {
    cog_entity root = make_ui(), list, strip;
    cog_entity page = page_of(root, &list, &strip);
    random_areas[0] = list, random_areas[1] = page, random_areas[2] = strip;
    uint32_t count = 0;
    random_shown[count++] = root;
    const cog_entity parents[] = {list, strip, page};
    for (int p = 0; p < 3; p++) {
        for (cog_entity child = scene_api->node_get_first_child(scene_world, parents[p]); child.generation && count < 23;
             child = scene_api->node_get_next_sibling(scene_world, child))
            random_shown[count++] = child;
    }
    while (count < 23) random_shown[count++] = page;
    step();
    for (int round = 0; round < 2000; round++) {
        random_delta = (cog_vec2){(float)random_below(9) - 4, (float)random_below(9) - 4};
        float x = (float)random_below(100), y = (float)random_below(100);
        switch (random_ask = random_below(8)) {
        case 0: notch(x, y, random_delta.x, random_delta.y); break;
        case 1:
            if (random_delta.x || random_delta.y) swipe(x, y, random_delta.x * 10, random_delta.y * 10);
            break;
        case 2:
        case 3: game = asking_at_random; break;
        case 4:
            platform_api->test_mouse_move((cog_vec2){x, y});
            platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
            break;
        case 5: platform_api->test_mouse_move((cog_vec2){x, y}); break;
        case 6:
            platform_api->test_mouse_move((cog_vec2){x, y});
            platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
            break;
        }
        step();
        for (int i = 0; i < 3; i++) {
            cog_ui_scroll scroll = scroll_of(random_areas[i]);
            if (!(scroll.position.x >= 0 && scroll.position.y >= 0 && scroll.position.x <= scroll.range.x &&
                  scroll.position.y <= scroll.range.y)) {
                char message[160];
                snprintf(message, sizeof message, "round %d: the area %d is at {%g, %g} of {%g, %g}", round, i,
                         (double)scroll.position.x, (double)scroll.position.y, (double)scroll.range.x,
                         (double)scroll.range.y);
                test_check(false, __FILE__, __LINE__, message);
                return;
            }
        }
    }
}

WHEEL_TEST(ui_never_has_an_area_past_an_end_whatever_moves_it, never_past_an_end)

// ---- Shift turns the wheel sideways
// plugins' TestShiftTurnsTheWheelSideways: its half notches are whole ones of 30. It goes by the Shift held as it
// turned.

static void shifting(void) {
    cog_entity root = make_ui();
    cog_entity page = element(
        root, (cog_ui_element){.flags = COG_UI_SCROLL_Y, .layout = COG_UI_VERTICAL, .width = 100, .height = 100});
    cog_entity strip = strip_around(page);
    box(strip, 100, 50, 0);
    box(strip, 100, 50, 0);
    box(page, 20, 250, 0);
    set_settings((cog_ui_settings){.scroll_step = 30, .instant = true});
    step();
    platform_api->test_key_down(COG_KEY_LEFT_SHIFT);
    notch(5, 5, 0, 1);
    step();
    CHECK_AT(strip, 30, 0);
    // A system that turns it too sends it turned.
    notch(5, 5, 1, 0);
    notch(5, 5, 0, 1);
    platform_api->test_key_up(COG_KEY_LEFT_SHIFT);
    step();
    CHECK_AT(strip, 90, 0);
    CHECK_AT(page, 0, 0);
    notch(5, 5, 0, 1);
    platform_api->test_key_down(COG_KEY_LEFT_SHIFT);
    step();
    CHECK_AT(strip, 90, 0);
    CHECK_AT(page, 0, 30);
}

WHEEL_TEST(ui_turns_the_wheel_sideways_while_shift_is_held, shifting)

// ---- into view moves an area just far enough
// Go's TestScrollIntoViewMovesAnAreaJustFarEnough: at one pixel a unit alone; the rows are targets, so the one the
// pointer is over is ui_api->get_target_at's.

static void just_far_enough(void) {
    const struct {
        const char *name;
        float from;
        int shown; // a row from 0, 10 the box in the eighth, -1 the area, -2 what is no element
        float expected;
    } cases[] = {
        {"shown", 30, 3, 30},        {"below", 30, 7, 60},       {"cut at the end", 30, 6, 40},
        {"above", 100, 1, 20},       {"cut at the start", 30, 1, 20}, {"the last", 0, 9, 100},
        {"the first", 100, 0, 0},    {"inside a row", 0, 10, 61}, {"no element", 30, -2, 30},
        {"the area itself", 30, -1, 30},
    };
    cog_entity rows[10];
    cog_entity root = make_ui();
    cog_entity list = element(root, (cog_ui_element){.flags = COG_UI_AUTO_SIZE | COG_UI_SCROLL_Y,
                                                     .layout = COG_UI_VERTICAL,
                                                     .padding = {10, 10, 10, 10},
                                                     .max_height = 120});
    for (int i = 0; i < 10; i++) rows[i] = box(list, 20, 20, COG_UI_TARGET);
    cog_entity inside = element(rows[7], (cog_ui_element){
                                             .flags = COG_UI_TOP, .edges = {.top = 16}, .width = 5, .height = 5, .color = grey});
    set_settings((cog_ui_settings){.instant = true});
    for (uint32_t c = 0; c < sizeof cases / sizeof *cases; c++) {
        case_name = cases[c].name;
        scroll_to(list, 0, cases[c].from);
        cog_entity shown = cases[c].shown == 10   ? inside
                           : cases[c].shown == -1 ? list
                           : cases[c].shown == -2 ? scene_camera
                                                  : rows[cases[c].shown];
        ui_api->scroll_into_view(ui, shown);
        step();
        CHECK_AT(list, 0, cases[c].expected);
        CHECK_EQ_FLOAT(100, scroll_of(list).range.y, 0);
        // Where it would have been with the position from the first.
        check_rect((cog_rect){10, 10 - cases[c].expected, 20, 20}, rect_of(rows[0]));
        if (cases[c].expected == 60) {
            cog_entity target = ui_api->get_target_at(ui, (cog_vec2){15, 11});
            CHECK_EQ_UINT(rows[3].index, target.index);
        }
    }
}

WHEEL_TEST(ui_moves_an_area_just_far_enough_to_bring_an_element_into_view, just_far_enough)

// ---- what is larger than the visible box is shown from its start
// Go's TestScrollIntoViewShowsWhatIsLargerThanTheVisibleBoxFromItsStart.

static void larger_than_visible(void) {
    cog_entity list = element(make_ui(), (cog_ui_element){
                                             .flags = COG_UI_AUTO_WIDTH | COG_UI_SCROLL_Y, .layout = COG_UI_VERTICAL, .height = 100});
    box(list, 20, 200, 0);
    cog_entity second = box(list, 20, 200, 0);
    box(list, 20, 200, 0);
    set_settings((cog_ui_settings){.instant = true});
    const float froms[] = {0, 150, 250, 500};
    for (int i = 0; i < 4; i++) {
        scroll_to(list, 0, froms[i]);
        ui_api->scroll_into_view(ui, second);
        step();
        CHECK_AT(list, 0, 200);
        CHECK_EQ_FLOAT(500, scroll_of(list).range.y, 0);
    }
}

WHEEL_TEST(ui_brings_into_view_what_is_larger_than_the_visible_box_from_its_start, larger_than_visible)

// ---- into view moves every area around
// Go's TestScrollIntoViewMovesEveryAreaAround: a page holds a tall strip of columns that scrolls both ways inside it,
// each moved, the page to show what the strip shows; and both glide there too, asked again on their way or not.

static cog_entity around_target(cog_entity inner, int kind) {
    if (kind == 0) return box(inner, 20, 20, 0);
    if (kind == 1) return box(inner, 20, 500, 0);
    cog_entity line = element(inner, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL});
    element(line, (cog_ui_element){.width = 250, .height = 0});
    return box(line, 20, 20, 0);
}

static void every_area_around(void) {
    const struct {
        const char *name;
        cog_vec2 inner;
        float outer;
    } cases[] = {{"a small one", {0, 140}, 280}, {"a tall one", {0, 200}, 280}, {"one far to the right", {170, 140}, 280}};
    for (int c = 0; c < 3; c++) {
        for (int run = 0; run < 3; run++) {
            const char *runs[] = {"at once", "gliding", "gliding, asked again"};
            char name[80];
            snprintf(name, sizeof name, "%s, %s", cases[c].name, runs[run]);
            case_name = name;
            cog_entity root = make_ui();
            cog_entity outer = element(root, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH | COG_UI_SCROLL_Y,
                                                              .layout = COG_UI_VERTICAL,
                                                              .height = 100});
            box(outer, 50, 300, 0);
            cog_entity inner = element(outer, (cog_ui_element){.flags = COG_UI_SCROLL_X | COG_UI_SCROLL_Y,
                                                               .layout = COG_UI_VERTICAL,
                                                               .width = 100,
                                                               .height = 80});
            box(inner, 400, 200, 0);
            cog_entity target = around_target(inner, c);
            box(outer, 50, 300, 0);
            if (run == 0) set_settings((cog_ui_settings){.instant = true});
            show(target, run == 2);
            for (int i = 0; i < (run ? 10 : 1); i++) step();
            CHECK_AT(inner, cases[c].inner.x, cases[c].inner.y);
            CHECK_AT(outer, 0, cases[c].outer);
            cog_rect rect = rect_of(target);
            game = nullptr;
            // Laid out again by the positions kept, it lands the same.
            step();
            check_rect(rect, rect_of(target));
            ui_api->destroy(ui);
            scene_api->destroy(scene);
            ecs_api->world_destroy(scene_world);
        }
    }
}

WHEEL_TEST(ui_moves_every_area_around_an_element_to_bring_it_into_view, every_area_around)

// ---- into view moves only what its area moves
// Go's TestScrollIntoViewMovesOnlyWhatItsAreaMoves: what floats on an area is not moved by it, and what stays on
// screen inside it is put back there once more.

static void only_what_it_moves(void) {
    cog_entity rows[10];
    cog_entity root = make_ui();
    cog_entity list = element(
        root, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH | COG_UI_SCROLL_Y, .layout = COG_UI_VERTICAL, .height = 100});
    for (int i = 0; i < 10; i++) rows[i] = box(list, 20, 20, 0);
    cog_entity first = box(rows[0], 30, 30, COG_UI_STAY_ON_SCREEN);
    cog_entity last = box(rows[9], 30, 30, COG_UI_STAY_ON_SCREEN);
    cog_entity floating = element(list, (cog_ui_element){.flags = COG_UI_FLOATING | COG_UI_TOP,
                                                        .edges = {.top = 400},
                                                        .width = 5,
                                                        .height = 5,
                                                        .color = grey});
    set_settings((cog_ui_settings){.instant = true});
    ui_api->scroll_into_view(ui, floating);
    step();
    CHECK_AT(list, 0, 0);
    CHECK_EQ_FLOAT(100, scroll_of(list).range.y, 0);
    ui_api->scroll_into_view(ui, rows[9]);
    step();
    CHECK_AT(list, 0, 100);
    check_rect((cog_rect){0, 0, 30, 30}, rect_of(first));
    check_rect((cog_rect){0, 80, 30, 30}, rect_of(last));
    check_rect((cog_rect){0, 400, 5, 5}, rect_of(floating));
}

WHEEL_TEST(ui_brings_into_view_moving_only_what_its_area_moves, only_what_it_moves)

// ---- into view shows what the game just added
// plugins' TestScrollIntoViewShowsWhatAnotherTasksTreeJustAdded: the row is added and shown by one update, the game's,
// and asked for in each of the glide's.

static cog_entity added_list, added_row;

static void adding_and_showing(void) {
    if (!added_row.generation) added_row = box(added_list, 20, 30, 0);
    ui_api->scroll_into_view(ui, added_row);
}

static void showing_what_was_added(void) {
    cog_entity rows[10];
    added_list = list_of(make_ui(), 10, 100, 0, rows);
    added_row = (cog_entity){};
    step();
    game = adding_and_showing;
    for (int i = 0; i < 10; i++) step();
    check_rect((cog_rect){0, 70, 20, 30}, rect_of(added_row));
    check_rect((cog_rect){0, -130, 20, 20}, rect_of(rows[0]));
}

WHEEL_TEST(ui_brings_into_view_what_the_game_added_in_the_same_update, showing_what_was_added)

// ---- what scrolling costs
// The ticket's: scrolling a list of 100 rows rewrites the transforms of those in sight and at its edges alone, as Go's
// plugins' TestRowsScrolledOutOfSightRecordNothingAndAreInspectedAsOutOfSight; a row out of sight is given an empty
// clip once and keeps its transform, so the mirror uploads only the chunks that hold a row that moved in sight, and
// those of rows that went out of sight or came into it. The mirror uploads whole chunks, so the count is of the
// chunks' rows.

static uint64_t uploaded_world;

static void render_counting(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    scene_api->render_forward(scene, target);
    const scene_upload *uploads = scene_uploads(scene);
    uploaded_world += uploads[SCENE_COLUMN_WORLD].entities;
}

// The entities of the chunks that hold rows from first to last, each chunk once.
static uint32_t chunk_rows(const cog_entity *rows, int first, int last) {
    const cog_world_head *world = ecs_api->world_head(scene_world, "test");
    uint32_t count = 0;
    for (int i = first; i <= last; i++) {
        const cog_chunk_head *chunk = cog_world_record(world, rows[i])->chunk;
        bool counted = false;
        for (int before = first; before < i; before++) counted |= cog_world_record(world, rows[before])->chunk == chunk;
        if (!counted) count += chunk->count;
    }
    return count;
}

static void costing(void) {
    cog_entity rows[100];
    cog_entity list = element(make_ui(), (cog_ui_element){
                                             .flags = COG_UI_AUTO_WIDTH | COG_UI_SCROLL_Y, .layout = COG_UI_VERTICAL, .height = 100});
    for (int i = 0; i < 100; i++) rows[i] = box(list, 20, 20, 0);
    platform_api->on_render(render_counting, nullptr);
    for (int i = 0; i < 3; i++) step();
    const cog_transform far = *(const cog_transform *)ecs_api->entity_read(scene_world, rows[99], scene_api->transform_component());
    uploaded_world = 0;
    // Row 0 goes out of sight, row 1 is cut at the top, row 6 comes to touch the bottom.
    scroll_to(list, 0, 20);
    step();
    CHECK_EQ_FLOAT(-20, rect_of(rows[0]).y, 0);
    CHECK_EQ_FLOAT(1960, rect_of(rows[99]).y, 0);
    CHECK(!memcmp(&far, ecs_api->entity_read(scene_world, rows[99], scene_api->transform_component()), sizeof far));
    uint32_t moved = chunk_rows(rows, 0, 6);
    CHECK(moved < 100);
    CHECK(uploaded_world <= moved);
    uploaded_world = 0;
    for (int i = 0; i < 3; i++) step();
    CHECK_EQ_UINT(0, uploaded_world);
}

WHEEL_TEST(ui_rewrites_only_the_rows_in_sight_and_at_the_edges_as_a_list_scrolls, costing)

// The same with rows that draw nothing themselves, as Go's rows, each of three that do, as Go's icon, name and count,
// under a header of three more: the rows, the header and the elements around them draw nothing, so they share a chunk,
// and a row that moves in sight stamps it, but neither the header nor a row out of sight, nor what any of them holds,
// uploads anything.
static void costing_rows_that_draw_nothing(void) {
    cog_entity column = element(make_ui(), (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL});
    cog_entity header = element(column, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL});
    for (int i = 0; i < 3; i++) box(header, 20, 20, 0);
    cog_entity list = element(
        column, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH | COG_UI_SCROLL_Y, .layout = COG_UI_VERTICAL, .height = 100});
    cog_entity rows[100], shown[300];
    for (int i = 0; i < 100; i++) {
        rows[i] = element(list, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL});
        for (int j = 0; j < 3; j++) shown[3 * i + j] = box(rows[i], 20, 20, 0);
    }
    platform_api->on_render(render_counting, nullptr);
    for (int i = 0; i < 3; i++) step();
    const cog_world_head *head = ecs_api->world_head(scene_world, "test");
    CHECK(cog_world_record(head, header)->chunk == cog_world_record(head, rows[0])->chunk);
    const cog_transform far = *(const cog_transform *)ecs_api->entity_read(scene_world, rows[99], scene_api->transform_component());
    uploaded_world = 0;
    // Row 0 goes out of sight, row 1 is cut at the top, row 6 comes to touch the bottom.
    scroll_to(list, 0, 20);
    step();
    CHECK_EQ_FLOAT(0, rect_of(rows[0]).y, 0);
    CHECK_EQ_FLOAT(1980, rect_of(rows[99]).y, 0);
    CHECK(!memcmp(&far, ecs_api->entity_read(scene_world, rows[99], scene_api->transform_component()), sizeof far));
    uint32_t moved = chunk_rows(shown, 0, 3 * 6 + 2);
    CHECK(moved < 300);
    CHECK(uploaded_world <= moved);
    uploaded_world = 0;
    for (int i = 0; i < 3; i++) step();
    CHECK_EQ_UINT(0, uploaded_world);
}

WHEEL_TEST(ui_uploads_only_the_rows_in_sight_and_at_the_edges_as_a_list_of_rows_drawing_nothing_scrolls,
           costing_rows_that_draw_nothing)
