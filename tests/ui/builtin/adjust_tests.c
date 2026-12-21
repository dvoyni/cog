// Adjusting, and scrolling without a pointer (api.md, ui; architecture.md, UI, Focus), each in a child stepping an
// offscreen cog_test_run of a 640 by 200 target under an orthographic camera of one unit a pixel, 32 steps a second,
// one update each, whose update takes the input, keeps its interactions, lets the game react where a test gives it a
// reaction, and lays the tree out: COG_UI_ADJUST by the directions an adjustable element takes, the scroll stick moving
// the area around focus, the pages, a focused area of nothing focusable scrolled by the directions, and what a keeper
// taking focus brings into view.
//
// Go's tests at 6986f91c (libs/ui/adjust_test.go and focusscroll_test.go, and the plugin's
// plugins/ui/focusscroll_test.go for the stick's bindings and settings) are each named where they are ported, with
// where cog changed. Throughout: cog has no IDs, windows or points apart from units, so Go's tests of areas without IDs,
// of other windows, of a minimized one and of scaled points have no counterpart, nor have those of coasts, which
// another part of ui keeps; a stick pushed is a gamepad's axis held over a step, moving its area by how far it is pushed
// past the threshold, times stick_scroll_speed, times the step, and the speed here is 512 units a second, so a stick
// at its end moves 16 units a step and Go's pushes of so many points are axes pushed to match; Go's glides of 100 ms in
// updates of 50 ms are glides of 0.125 s in steps of 1/32 s, a glide's half time two steps, both exact in a float.

#include "ui/builtin/ui.h"
#include "cog.h"
#include "test.h"

#include "scene/builtin/offscreen.h"

#include <math.h>
#include <string.h>

static cog_ui ui;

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

static const float step_time = 1.0f / 32, glide_time = 0.125f, stick_speed = 512;

static void run_ui(cog_test_fn body) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true,
                                                  .size = {target_width, target_height},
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

// Sets the settings, but for scroll_glide and stick_scroll_speed, which are this file's where settings has none.
static void set_settings(cog_ui_settings settings) {
    if (!settings.scroll_glide) settings.scroll_glide = glide_time;
    if (!settings.stick_scroll_speed) settings.stick_scroll_speed = stick_speed;
    ui_api->set_settings(ui, &settings);
}

// The scene and its ui under an orthographic camera at the origin of one unit a pixel, with a root as large as the
// target, which shows nothing, and a gamepad in slot 0.
static cog_entity make_ui(void) {
    scene_world = ecs_api->world_create();
    scene = scene_api->create(scene_world);
    ui = ui_api->create(scene);
    set_settings((cog_ui_settings){});
    platform_api->set_update_rate(1 / step_time, 0);
    platform_api->on_update(update_ui, nullptr);
    platform_api->on_render(render_scene, nullptr);
    const cog_transform transform = {{0, 0, 0}, cog_quat_identity(), {1, 1, 1}};
    const cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = {0, 0, 0, 255}};
    scene_camera = node_with((cog_entity){}, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                             (const void *const[]){&transform, &camera}, 2);
    platform_api->test_gamepad_connect(0);
    return element(scene_camera, (cog_ui_element){.width = target_width, .height = target_height});
}

static cog_ui_element *element_of(cog_entity entity) {
    return ecs_api->entity_write(scene_world, entity, ui_api->element_component());
}

static void destroy(cog_entity entity) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    scene_api->node_destroy_subtree(scene_world, buffer, entity);
    drain(scene_world, buffer);
}

static void step(void) {
    CHECK(platform_api->test_step());
}

// Steps until whatever glides is where it is headed, and more.
static void finish(void) {
    for (int i = 0; i < 16; i++) step();
}

static void tap(cog_key key) {
    platform_api->test_key_down(key);
    platform_api->test_key_up(key);
}

static void tap_step(cog_key key) {
    tap(key);
    step();
}

static void tap_and_finish(cog_key key) {
    tap(key);
    finish();
}

// Holds the scroll stick, the right one, at x, y over a step, and lets it go.
static void push_stick(float x, float y) {
    platform_api->test_gamepad_axis(0, COG_GAMEPAD_RIGHT_X, x);
    platform_api->test_gamepad_axis(0, COG_GAMEPAD_RIGHT_Y, y);
    step();
    platform_api->test_gamepad_axis(0, COG_GAMEPAD_RIGHT_X, 0);
    platform_api->test_gamepad_axis(0, COG_GAMEPAD_RIGHT_Y, 0);
}

// The axis a stick is pushed to, past the threshold of 0.5, to move units in a step at the speed here; 0 for none.
static float push_for(float units) {
    if (!units) return 0;
    float push = 0.5f + fabsf(units) / (stick_speed * step_time) * 0.5f;
    return units < 0 ? -push : push;
}

// Pushes the stick to move x, y units in a step: Go's pushStick and update.
static void push_by(float x, float y) {
    push_stick(push_for(x), push_for(y));
}

// Focuses entity, the look shown always, and steps once: Go's newScrollNavigator.
static void navigate_from(cog_entity entity) {
    set_settings((cog_ui_settings){.always_show_focus = true});
    ui_api->focus(ui, entity);
    step();
}

#define CHECK_FOCUS(entity) CHECK(same_entity((entity), ui_api->get_focus(ui)))

static cog_ui_scroll scroll_of(cog_entity area) {
    const cog_ui_scroll *scroll = ecs_api->entity_read(scene_world, area, ui_api->scroll_component());
    test_check(scroll, __FILE__, __LINE__, "the area has a cog_ui_scroll");
    return scroll ? *scroll : (cog_ui_scroll){{NAN, NAN}, {NAN, NAN}};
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

#define CHECK_AT(area, x, y)                                                                                           \
    do {                                                                                                               \
        if (!check_at((area), (x), (y), __FILE__, __LINE__)) return;                                                  \
    } while (0)

// Whether the last update told of nothing but the pointer's arriving, leaving and dwelling, and an adjust of entity by
// x, y, where count is 1, as many times as count says, at x_at, y_at.
static bool told_adjusts(cog_entity entity, uint32_t count, float x, float y, float x_at, float y_at, const char *file,
                         int line) {
    uint32_t found = 0;
    bool right = true;
    for (uint32_t i = 0; i < told_count; i++) {
        const cog_ui_interaction *t = &told[i];
        if (t->kind == COG_UI_IN || t->kind == COG_UI_OUT || t->kind == COG_UI_DWELL) continue;
        found++;
        right &= t->kind == COG_UI_ADJUST && same_entity(t->entity, entity) && !t->button && t->moved.x == x &&
                 t->moved.y == y && t->position.x == x_at && t->position.y == y_at;
    }
    char message[200];
    snprintf(message, sizeof message, "%s%stold of %u, %s, want %u adjusts of %u by {%g, %g}", case_name,
             *case_name ? ": " : "", found, right ? "each as wanted" : "not each as wanted", count, entity.index,
             (double)x, (double)y);
    return test_check(right && found == count, file, line, message);
}

#define STEP_ADJUSTED(entity, x, y)                                                                                    \
    do {                                                                                                               \
        step();                                                                                                        \
        if (!told_adjusts((entity), 1, (x), (y), 0, 0, __FILE__, __LINE__)) return;                                    \
    } while (0)

#define STEP_TOLD_NONE()                                                                                               \
    do {                                                                                                               \
        step();                                                                                                        \
        if (!told_adjusts((cog_entity){}, 0, 0, 0, 0, 0, __FILE__, __LINE__)) return;                                  \
    } while (0)

#define ADJUST_TEST(name, fn)                                                                                          \
    BODY(fn)                                                                                                           \
    TEST_CHILD(name##_child) {                                                                                         \
        cog_plugin_register_builtins();                                                                                \
        test_get_apis();                                                                                               \
        run_ui(body_##fn);                                                                                             \
    }                                                                                                                  \
    TEST(name) {                                                                                                       \
        struct test_child child;                                                                                       \
        SPAWN(name##_child, &child);                                                                                   \
        check_child(&child);                                                                                           \
    }

// What the children's log sink heard: the messages holding heard.text.
static struct {
    const char *text;
    uint32_t count;
} heard;

static void hear(void *, cog_log_level, const char *message) {
    if (strstr(message, heard.text)) __atomic_add_fetch(&heard.count, 1, __ATOMIC_RELAXED);
}

// ---- what the tests lay out, as Go's

static const cog_color grey = {100, 100, 100, 255};

// Go's declareBox: a grey panel width by height in its parent's line, with flags.
static cog_entity box(cog_entity parent, float width, float height, uint32_t flags) {
    return element(parent, (cog_ui_element){.flags = flags, .width = width, .height = height, .color = grey});
}

// Go's declareFocusable: a focusable box of width by height placed by its left and top edges at x, y, with flags more.
static cog_entity focusable_at(cog_entity parent, float x, float y, float width, float height, uint32_t flags) {
    return element(parent, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP | COG_UI_FOCUSABLE | flags,
                                            .edges = {x, y, 0, 0},
                                            .width = width,
                                            .height = height,
                                            .color = grey});
}

// A vertical with flags, as large as what is in it but where they say otherwise, height high where not 0.
static cog_entity vertical(cog_entity parent, uint32_t flags, float height) {
    return element(parent, (cog_ui_element){.flags = flags | (height ? COG_UI_AUTO_WIDTH : COG_UI_AUTO_SIZE),
                                            .layout = COG_UI_VERTICAL,
                                            .height = height});
}

// Go's declareFocusableList: a list of count focusable rows of 20 by 20, into rows, up to most high, that scrolls
// along Y, with flags more.
static cog_entity focusable_list(cog_entity parent, uint32_t count, float most, uint32_t flags, cog_entity *rows) {
    cog_entity list = element(parent, (cog_ui_element){.flags = COG_UI_AUTO_SIZE | COG_UI_SCROLL_Y | flags,
                                                       .layout = COG_UI_VERTICAL,
                                                       .max_height = most});
    for (uint32_t i = 0; i < count; i++) rows[i] = box(list, 20, 20, COG_UI_FOCUSABLE);
    return list;
}

// ---- an adjustable element takes the directions of its axes
// Go's TestAnAdjustableElementTakesTheDirectionsOfItsAxes and the plugin's TestASliderIsToldOfTheDirectionsItTakes,
// by the arrows and the d-pad: the slider at 100, 100, with a focusable box above, below, left and right of it.

typedef struct slider {
    cog_entity slider, up, down, left, right;
} slider;

static slider place_slider(cog_entity root, uint32_t flags) {
    return (slider){.slider = focusable_at(root, 100, 100, 10, 10, flags),
                    .up = focusable_at(root, 100, 50, 10, 10, 0),
                    .down = focusable_at(root, 100, 150, 10, 10, 0),
                    .left = focusable_at(root, 50, 100, 10, 10, 0),
                    .right = focusable_at(root, 150, 100, 10, 10, 0)};
}

static void taking_directions(void) {
    const struct {
        const char *name;
        uint32_t flags;
    } cases[] = {{"along neither", 0},
                 {"along X", COG_UI_ADJUSTABLE_X},
                 {"along Y", COG_UI_ADJUSTABLE_Y},
                 {"along both", COG_UI_ADJUSTABLE_X | COG_UI_ADJUSTABLE_Y}};
    cog_entity root = make_ui();
    const cog_key keys[] = {COG_KEY_UP, COG_KEY_DOWN, COG_KEY_LEFT, COG_KEY_RIGHT};
    const cog_gamepad_button buttons[] = {COG_GAMEPAD_DPAD_UP, COG_GAMEPAD_DPAD_DOWN, COG_GAMEPAD_DPAD_LEFT,
                                          COG_GAMEPAD_DPAD_RIGHT};
    const float moved[][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};
    for (uint32_t c = 0; c < 4; c++) {
        case_name = cases[c].name;
        cog_entity panel = element(root, (cog_ui_element){.width = target_width, .height = target_height});
        slider s = place_slider(panel, cases[c].flags);
        step();
        const cog_entity neighbours[] = {s.up, s.down, s.left, s.right};
        for (uint32_t d = 0; d < 4; d++) {
            for (uint32_t by_pad = 0; by_pad < 2; by_pad++) {
                navigate_from(s.slider);
                if (by_pad) platform_api->test_gamepad_button_down(0, buttons[d]);
                else tap(keys[d]);
                bool taken = cases[c].flags & (moved[d][0] ? COG_UI_ADJUSTABLE_X : COG_UI_ADJUSTABLE_Y);
                if (taken) STEP_ADJUSTED(s.slider, moved[d][0], moved[d][1]);
                else step();
                if (by_pad) platform_api->test_gamepad_button_up(0, buttons[d]);
                test_check(same_entity(taken ? s.slider : neighbours[d], ui_api->get_focus(ui)), __FILE__, __LINE__,
                           case_name);
            }
        }
        navigate_from(s.slider);
        tap_step(COG_KEY_TAB);
        test_check(same_entity(s.up, ui_api->get_focus(ui)), __FILE__, __LINE__, case_name);
        destroy(panel);
        step();
    }
}

ADJUST_TEST(ui_tells_of_the_directions_an_adjustable_element_takes_along_its_axes, taking_directions)

// ---- an adjust is told of with where the pointer is, before a neighbour named for its direction
// Go's TestAnAdjustIsToldOfWithWhereThePointerIs, without its scaled points, and
// TestWhatIsAdjustableTakesADirectionOfANamedNeighbor.

static void adjusting_where_the_pointer_is(void) {
    slider s = place_slider(make_ui(), COG_UI_ADJUSTABLE_X);
    const cog_ui_neighbours named = {.right = s.up};
    put(scene_world, s.slider, ui_api->neighbours_component(), &named);
    step();
    platform_api->test_mouse_move((cog_vec2){10, 20});
    navigate_from(s.slider);
    tap(COG_KEY_RIGHT);
    step();
    CHECK(told_adjusts(s.slider, 1, 1, 0, 10, 20, __FILE__, __LINE__));
    CHECK_FOCUS(s.slider);
}

ADJUST_TEST(ui_tells_of_an_adjust_where_the_pointer_is_before_a_named_neighbour, adjusting_where_the_pointer_is)

// ---- a held direction adjusts again and again
// Go's TestAHeldDirectionAdjustsAgainAndAgain, the d-pad held repeating after a delay of four steps and then each step,
// and a key repeated by the system's repeats alone.

static void adjusting_held(void) {
    slider s = place_slider(make_ui(), COG_UI_ADJUSTABLE_X);
    step();
    navigate_from(s.slider);
    set_settings((cog_ui_settings){.always_show_focus = true, .focus_repeat_delay = 0.125f,
                                   .focus_repeat_interval = step_time});
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_DPAD_LEFT);
    for (int i = 0; i < 8; i++) {
        step();
        uint32_t count = i == 0 || i >= 4;
        CHECK(told_adjusts(s.slider, count, count ? -1 : 0, 0, 0, 0, __FILE__, __LINE__));
    }
    platform_api->test_gamepad_button_up(0, COG_GAMEPAD_DPAD_LEFT);
    STEP_TOLD_NONE();
    for (int i = 0; i < 8; i++) STEP_TOLD_NONE();
    platform_api->test_key_down(COG_KEY_LEFT);
    platform_api->test_key_down(COG_KEY_LEFT);
    step();
    CHECK(told_adjusts(s.slider, 2, -1, 0, 0, 0, __FILE__, __LINE__));
    platform_api->test_key_up(COG_KEY_LEFT);
    STEP_TOLD_NONE();
}

ADJUST_TEST(ui_adjusts_again_and_again_by_a_held_direction, adjusting_held)

// ---- a disabled element is not adjusted and is moved from; only what has focus is adjusted
// Go's TestADisabledElementIsNotAdjustedAndIsMovedFrom and TestOnlyWhatHasFocusIsAdjusted: an adjustable element is
// not focusable for it, so ui_api->focus fails for one that is not.

static void adjusting_only_the_focused(void) {
    cog_entity root = make_ui();
    slider s = place_slider(root, COG_UI_ADJUSTABLE_X);
    step();
    navigate_from(s.left);
    tap_step(COG_KEY_RIGHT);
    CHECK_FOCUS(s.slider);
    element_of(s.slider)->states = COG_UI_DISABLED;
    step();
    tap_step(COG_KEY_RIGHT);
    CHECK_FOCUS(s.right);
    ui_api->focus(ui, (cog_entity){});
    step();
    tap(COG_KEY_RIGHT);
    STEP_TOLD_NONE();
    cog_entity alone = box(root, 10, 10, COG_UI_ADJUSTABLE_X);
    heard.text = "ui_api->focus: ";
    core_api->on_log(hear, nullptr);
    ui_api->focus(ui, alone);
    CHECK_EQ_UINT(1, heard.count);
    CHECK(!ui_api->get_focus(ui).index);
}

ADJUST_TEST(ui_adjusts_only_what_has_focus_and_is_not_disabled, adjusting_only_the_focused)

// ---- while the look is hidden a direction adjusts nothing
// Go's TestWhileTheLookIsHiddenADirectionAdjustsNothing.

static void adjusting_while_hidden(void) {
    slider s = place_slider(make_ui(), COG_UI_ADJUSTABLE_X);
    step();
    ui_api->focus(ui, s.slider);
    step();
    tap(COG_KEY_RIGHT);
    STEP_TOLD_NONE();
    tap(COG_KEY_RIGHT);
    STEP_ADJUSTED(s.slider, 1, 0);
}

ADJUST_TEST(ui_adjusts_nothing_by_the_direction_that_only_shows_the_look, adjusting_while_hidden)

// ---- a dialog that counts as focused is adjusted
// Go's TestADialogThatCountsAsFocusedIsAdjusted.

static void adjusting_a_keeper(void) {
    cog_entity root = make_ui();
    set_settings((cog_ui_settings){.always_show_focus = true});
    cog_entity dialog = element(root, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP | COG_UI_KEEP_FOCUS_INSIDE |
                                                                COG_UI_ADJUSTABLE_X,
                                                       .edges = {100, 100, 0, 0},
                                                       .width = 10,
                                                       .height = 10});
    step();
    CHECK_FOCUS(dialog);
    step();
    tap(COG_KEY_RIGHT);
    STEP_ADJUSTED(dialog, 1, 0);
}

ADJUST_TEST(ui_adjusts_a_keeper_that_has_focus_itself, adjusting_a_keeper)

// ---- a stick scrolls the innermost area around focus along each axis
// Go's TestAStickScrollsTheInnermostAreaAroundFocusAlongEachAxis and declareStickPage: a page 100 by 100, 400 high
// inside, of a focusable box, a list of focusable rows 50 high and a strip that scrolls sideways, of a focusable box and
// another.

typedef struct stick_page {
    cog_entity page, box, list, rows[10], strip, in_strip;
} stick_page;

static stick_page place_stick_page(cog_entity root) {
    stick_page p = {.page = element(root, (cog_ui_element){.flags = COG_UI_SCROLL_Y,
                                                            .layout = COG_UI_VERTICAL,
                                                            .width = 100,
                                                            .height = 100})};
    p.box = box(p.page, 20, 20, COG_UI_FOCUSABLE);
    p.list = vertical(p.page, COG_UI_SCROLL_Y | COG_UI_KEEP_HEIGHT, 50);
    for (uint32_t i = 0; i < 10; i++) p.rows[i] = box(p.list, 20, 20, COG_UI_FOCUSABLE);
    p.strip = element(p.page, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT | COG_UI_SCROLL_X,
                                               .layout = COG_UI_HORIZONTAL,
                                               .width = 100});
    p.in_strip = box(p.strip, 100, 30, COG_UI_FOCUSABLE);
    box(p.strip, 100, 30, 0);
    box(p.page, 20, 300, 0);
    return p;
}

static void sticking_around_focus(void) {
    cog_entity root = make_ui();
    stick_page p = place_stick_page(root);
    step();
    navigate_from(p.rows[0]);
    push_by(7, 9);
    CHECK_AT(p.list, 0, 9);
    CHECK_AT(p.page, 0, 0);
    CHECK_AT(p.strip, 0, 0);
    push_by(0, -4);
    CHECK_AT(p.list, 0, 5);
    // At its end it passes nothing on.
    for (int i = 0; i < 12; i++) push_stick(0, 1);
    CHECK_AT(p.list, 0, 150);
    CHECK_AT(p.page, 0, 0);

    destroy(p.page);
    p = place_stick_page(root);
    step();
    navigate_from(p.in_strip);
    push_by(7, 9);
    CHECK_AT(p.list, 0, 0);
    CHECK_AT(p.page, 0, 9);
    CHECK_AT(p.strip, 7, 0);

    destroy(p.page);
    p = place_stick_page(root);
    step();
    navigate_from(p.box);
    push_by(7, 9);
    CHECK_AT(p.list, 0, 0);
    CHECK_AT(p.page, 0, 9);
    CHECK_AT(p.strip, 0, 0);
}

ADJUST_TEST(ui_scrolls_the_innermost_area_around_focus_by_the_stick_along_each_axis, sticking_around_focus)

// ---- a stick passes over an area it cannot scroll, and scrolls a focused area itself
// Go's TestAStickPassesOverAnAreaItCannotScroll, but for an area without an ID, and
// TestAStickScrollsTheAreaThatHasFocusItself.

static void passing_over(void) {
    cog_entity root = make_ui();
    const char *names[] = {"all shows", "disabled", "sideways"};
    for (uint32_t c = 0; c < 3; c++) {
        case_name = names[c];
        cog_entity page = element(root, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH | COG_UI_SCROLL_Y,
                                                         .layout = COG_UI_VERTICAL,
                                                         .height = 100});
        cog_entity list = element(page, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH | COG_UI_KEEP_HEIGHT |
                                                                  (c == 2 ? COG_UI_SCROLL_X : COG_UI_SCROLL_Y),
                                                         .layout = COG_UI_VERTICAL,
                                                         .height = c == 0 ? 200 : 50});
        if (c == 1) element_of(list)->states = COG_UI_DISABLED;
        if (c == 2) {
            element_of(list)->flags &= ~(uint32_t)COG_UI_AUTO_WIDTH;
            element_of(list)->width = 5;
        }
        cog_entity first = box(list, 20, 20, COG_UI_FOCUSABLE);
        for (uint32_t i = 1; i < 10; i++) box(list, 20, 20, COG_UI_FOCUSABLE);
        box(page, 20, 300, 0);
        step();
        navigate_from(first);
        push_by(0, 9);
        CHECK_AT(page, 0, 9);
        destroy(page);
        step();
    }
    case_name = "";
    cog_entity rows[10];
    cog_entity list = focusable_list(root, 10, 100, COG_UI_FOCUSABLE, rows);
    step();
    navigate_from(list);
    push_by(0, 9);
    CHECK_AT(list, 0, 9);
}

ADJUST_TEST(ui_scrolls_by_the_stick_past_an_area_it_cannot_and_a_focused_area_itself, passing_over)

// ---- a stick ends a glide along its axis and leaves one along the other
// Go's TestAStickScrollsByTheWindowsPointsAndEndsAGlide, without its points, and
// TestAStickLeavesAGlideAlongTheOtherAxis: a notch of the wheel and the stick in one step.

static void ending_glides(void) {
    cog_entity root = make_ui();
    cog_entity rows[10];
    cog_entity list = focusable_list(root, 10, 100, 0, rows);
    step();
    navigate_from(rows[0]);
    platform_api->test_mouse_move((cog_vec2){5, 5});
    platform_api->test_mouse_wheel((cog_vec2){0, -1});
    push_by(0, 9);
    finish();
    CHECK_AT(list, 0, 9);
    destroy(list);

    cog_entity area = element(root, (cog_ui_element){.flags = COG_UI_SCROLL_X | COG_UI_SCROLL_Y,
                                                     .width = 100,
                                                     .height = 100});
    cog_entity inside = box(area, 400, 400, COG_UI_FOCUSABLE);
    step();
    navigate_from(inside);
    platform_api->test_mouse_wheel((cog_vec2){0, -1});
    push_by(7, 0);
    finish();
    CHECK_AT(area, 7, 60);
}

ADJUST_TEST(ui_ends_a_glide_by_the_stick_along_its_axis_alone, ending_glides)

// ---- a stick ends a coast along its axis and leaves one along the other
// As a glide: content of COG_UI_DRAG_SCROLL flicked 10 units a step along both axes, which coasts 80 along each over
// 16 steps, slowing evenly, and in the next step the stick along X, from where the coast has got to by then.

static void ending_coasts(void) {
    const uint32_t flags = COG_UI_SCROLL_X | COG_UI_SCROLL_Y | COG_UI_DRAG_SCROLL;
    cog_entity area = element(make_ui(), (cog_ui_element){.flags = flags, .width = 100, .height = 100});
    cog_entity inside = box(area, 400, 400, COG_UI_FOCUSABLE);
    step();
    navigate_from(inside);
    platform_api->test_mouse_move((cog_vec2){50, 50});
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
    step();
    platform_api->test_mouse_move((cog_vec2){40, 40});
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
    step();
    push_by(7, 0);
    finish();
    // A step of the coast, 9.6875 of its 80, before the stick's in the same update.
    CHECK_AT(area, 10 + 9.6875f + 7, 90);
}

ADJUST_TEST(ui_ends_a_coast_by_the_stick_along_its_axis_alone, ending_coasts)

// ---- scrolling by navigation acts while the look is hidden, and shows it
// Go's TestScrollingByNavigationActsWhileTheLookIsHidden.

static void scrolling_while_hidden(void) {
    cog_entity root = make_ui();
    for (uint32_t by_page = 0; by_page < 2; by_page++) {
        case_name = by_page ? "by page" : "by stick";
        cog_entity rows[10];
        cog_entity list = focusable_list(root, 10, 100, 0, rows);
        step();
        set_settings((cog_ui_settings){});
        ui_api->focus(ui, rows[0]);
        step();
        if (by_page) tap(COG_KEY_PAGE_DOWN);
        else
            for (int i = 0; i < 7; i++) push_stick(0, 1);
        finish();
        CHECK_AT(list, 0, 100);
        CHECK(ui_api->is_focus_shown(ui));
        tap_step(COG_KEY_DOWN);
        CHECK_FOCUS(rows[1]);
        destroy(list);
        step();
    }
}

ADJUST_TEST(ui_scrolls_by_the_stick_and_the_pages_while_the_look_is_hidden, scrolling_while_hidden)

// ---- scrolling by navigation does nothing where nothing that shows has focus
// Go's TestScrollingByNavigationDoesNothingWhereNothingThatShowsHasFocus: with nothing focused, and with focus on what
// is in no area at all.

static void scrolling_nothing(void) {
    cog_entity root = make_ui();
    cog_entity rows[10];
    cog_entity list = focusable_list(root, 10, 100, 0, rows);
    cog_entity alone = focusable_at(root, 200, 0, 10, 10, 0);
    step();
    push_stick(0, 1);
    tap_and_finish(COG_KEY_PAGE_DOWN);
    CHECK_AT(list, 0, 0);
    CHECK(!ui_api->is_focus_shown(ui));
    navigate_from(alone);
    push_stick(0, 1);
    tap_and_finish(COG_KEY_PAGE_DOWN);
    CHECK_AT(list, 0, 0);
    CHECK_FOCUS(alone);
}

ADJUST_TEST(ui_scrolls_nothing_by_navigation_where_nothing_shown_has_focus, scrolling_nothing)

// ---- a page scrolls by what shows
// Go's TestAPageScrollsByWhatShows, without its pixel ratio, and the plugin's
// TestThePageActionsScrollTheListAroundFocusWhereTheGameBindsThem for the held page, bound to a shoulder button and
// repeating after a delay of eight steps.

static void paging(void) {
    cog_entity root = make_ui();
    cog_entity list = element(root, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH | COG_UI_SCROLL_Y,
                                                     .layout = COG_UI_VERTICAL,
                                                     .height = 100,
                                                     .padding = {5, 5, 5, 5}});
    cog_entity first = box(list, 20, 20, COG_UI_FOCUSABLE);
    for (uint32_t i = 1; i < 13; i++) box(list, 20, 20, COG_UI_FOCUSABLE);
    step();
    navigate_from(first);
    tap_step(COG_KEY_PAGE_DOWN);
    step();
    step();
    CHECK_AT(list, 0, 67.5f);
    CHECK_FOCUS(first);
    // Another goes on from where it is headed.
    tap_and_finish(COG_KEY_PAGE_DOWN);
    CHECK_AT(list, 0, 170);
    tap_and_finish(COG_KEY_PAGE_UP);
    CHECK_AT(list, 0, 80);
    tap_and_finish(COG_KEY_PAGE_UP);
    CHECK_AT(list, 0, 0);

    // Held, it goes on.
    cog_ui_bindings bindings = ui_api->get_bindings(ui);
    bindings.actions[COG_UI_ACTION_PAGE_DOWN].buttons = 1u << COG_GAMEPAD_RIGHT_SHOULDER;
    ui_api->set_bindings(ui, &bindings);
    set_settings((cog_ui_settings){.always_show_focus = true, .focus_repeat_delay = 0.25f});
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_RIGHT_SHOULDER);
    for (int i = 0; i < 8; i++) step();
    CHECK_AT(list, 0, 90);
    step();
    platform_api->test_gamepad_button_up(0, COG_GAMEPAD_RIGHT_SHOULDER);
    finish();
    CHECK_AT(list, 0, 170);
}

ADJUST_TEST(ui_glides_the_area_around_focus_a_page_of_what_shows, paging)

// ---- a page goes sideways where nothing around focus scrolls vertically
// Go's TestAPageGoesSidewaysWhereNothingAroundFocusScrollsVertically.

static void paging_sideways(void) {
    cog_entity root = make_ui();
    stick_page p = place_stick_page(root);
    step();
    navigate_from(p.in_strip);
    tap_and_finish(COG_KEY_PAGE_DOWN);
    CHECK_AT(p.strip, 0, 0);
    CHECK_AT(p.page, 0, 100);
    destroy(p.page);

    cog_entity strip = element(root, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT | COG_UI_SCROLL_X,
                                                      .layout = COG_UI_HORIZONTAL,
                                                      .width = 60});
    cog_entity in_strip = box(strip, 100, 30, COG_UI_FOCUSABLE);
    box(strip, 100, 30, 0);
    step();
    navigate_from(in_strip);
    tap_and_finish(COG_KEY_PAGE_DOWN);
    CHECK_AT(strip, 60, 0);
    tap_and_finish(COG_KEY_PAGE_UP);
    CHECK_AT(strip, 0, 0);
}

ADJUST_TEST(ui_pages_sideways_where_nothing_around_focus_scrolls_vertically, paging_sideways)

// ---- a focusable area of nothing focusable is scrolled by the directions until its end
// Go's TestAFocusableAreaOfNothingFocusableIsScrolledByTheDirectionsUntilItsEnd and newReader: a focusable area of
// text 100 by 100, 230 high inside, between two focusable boxes, with another right of it.

typedef struct reader {
    cog_entity area, above, below, beside;
} reader;

static reader place_reader(cog_entity root, uint32_t flags) {
    cog_entity column = vertical(root, 0, 0);
    reader r = {.above = box(column, 20, 20, COG_UI_FOCUSABLE)};
    r.area = element(column, (cog_ui_element){.flags = COG_UI_FOCUSABLE | COG_UI_SCROLL_Y | flags,
                                              .layout = COG_UI_VERTICAL,
                                              .width = 100,
                                              .height = 100});
    box(r.area, 100, 230, 0);
    r.below = box(column, 20, 20, COG_UI_FOCUSABLE);
    r.beside = focusable_at(root, 200, 60, 10, 10, 0);
    return r;
}

static void reading(void) {
    cog_entity root = make_ui();
    reader r = place_reader(root, 0);
    step();
    navigate_from(r.area);
    // It glides a step of the wheel.
    tap_step(COG_KEY_DOWN);
    step();
    step();
    CHECK_AT(r.area, 0, 45);
    step();
    step();
    CHECK_AT(r.area, 0, 60);
    tap_and_finish(COG_KEY_DOWN);
    tap_step(COG_KEY_DOWN);
    CHECK_FOCUS(r.area);
    // Its end is told from where it is headed.
    tap_and_finish(COG_KEY_DOWN);
    CHECK_FOCUS(r.below);
    CHECK_AT(r.area, 0, 130);
    tap_and_finish(COG_KEY_UP);
    CHECK_FOCUS(r.area);
    for (int i = 0; i < 3; i++) {
        tap_and_finish(COG_KEY_UP);
        CHECK_FOCUS(r.area);
    }
    CHECK_AT(r.area, 0, 0);
    tap_and_finish(COG_KEY_UP);
    CHECK_FOCUS(r.above);
    // Along an axis it does not scroll, and to the next, focus moves.
    const cog_key keys[] = {COG_KEY_RIGHT, COG_KEY_TAB};
    for (int k = 0; k < 2; k++) {
        ui_api->focus(ui, r.area);
        step();
        tap_and_finish(keys[k]);
        CHECK(!same_entity(r.area, ui_api->get_focus(ui)));
        CHECK_AT(r.area, 0, 0);
    }
}

ADJUST_TEST(ui_scrolls_a_focused_area_of_nothing_focusable_by_the_directions_until_its_end, reading)

// ---- the directions scroll by the step set, and held scroll on and then move focus
// Go's TestTheDirectionsScrollByTheStepSetAndTheWindowsPoints, without its points, and
// TestAHeldDirectionScrollsOnAndThenMovesFocus, by the d-pad repeating each four steps.

static void reading_by_steps(void) {
    cog_entity root = make_ui();
    reader r = place_reader(root, 0);
    step();
    navigate_from(r.area);
    set_settings((cog_ui_settings){.always_show_focus = true, .scroll_step = 10});
    tap_and_finish(COG_KEY_DOWN);
    CHECK_AT(r.area, 0, 10);
    destroy(root);

    root = element(scene_camera, (cog_ui_element){.width = target_width, .height = target_height});
    r = place_reader(root, 0);
    step();
    navigate_from(r.area);
    set_settings((cog_ui_settings){.always_show_focus = true, .focus_repeat_delay = 0.125f,
                                   .focus_repeat_interval = 0.125f});
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_DPAD_DOWN);
    for (int i = 0; i < 13; i++) step();
    platform_api->test_gamepad_button_up(0, COG_GAMEPAD_DPAD_DOWN);
    finish();
    CHECK_FOCUS(r.below);
    CHECK_AT(r.area, 0, 130);
}

ADJUST_TEST(ui_scrolls_a_focused_area_by_the_step_set_held_on_and_then_moves_focus, reading_by_steps)

// ---- which focused areas the directions scroll
// Go's TestWhichFocusedAreasTheDirectionsScroll and TestAnAdjustableAreaIsAdjustedAndNotScrolled.

static void reading_which(void) {
    const struct {
        const char *name;
        uint32_t flags;
        bool scrolls;
    } cases[] = {{"something focusable inside", 0, false},
                 {"something disabled inside", 0, true},
                 {"disabled", 0, false},
                 {"all shows", 0, false},
                 {"adjustable along the other axis", COG_UI_ADJUSTABLE_X, true},
                 {"adjustable along its axis", COG_UI_ADJUSTABLE_Y, false}};
    cog_entity camera_root = {};
    for (uint32_t c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        case_name = cases[c].name;
        if (!camera_root.index) make_ui();
        camera_root = element(scene_camera, (cog_ui_element){.width = target_width, .height = target_height});
        reader r = place_reader(camera_root, cases[c].flags);
        if (c < 2) {
            cog_entity inside = box(c ? r.area : vertical(r.area, 0, 0), 10, 10, COG_UI_FOCUSABLE);
            if (c) element_of(inside)->states = COG_UI_DISABLED;
        }
        if (c == 2) element_of(r.area)->states = COG_UI_DISABLED;
        // Its text as high as it, where Go made it as high as its text, which the target here is too short for.
        if (c == 3) element_of(scene_api->node_get_first_child(scene_world, r.area))->height = 100;
        step();
        navigate_from(r.area);
        tap(COG_KEY_DOWN);
        step();
        if (c == 5) CHECK(told_adjusts(r.area, 1, 0, 1, 0, 0, __FILE__, __LINE__));
        finish();
        bool kept = cases[c].scrolls || c == 5;
        test_check(kept == same_entity(r.area, ui_api->get_focus(ui)), __FILE__, __LINE__, case_name);
        CHECK_AT(r.area, 0, cases[c].scrolls ? 60 : 0);
        destroy(camera_root);
        step();
    }
}

ADJUST_TEST(ui_scrolls_by_the_directions_a_focused_area_with_nothing_to_focus_inside_alone, reading_which)

// ---- while the look is hidden a direction scrolls nothing; a keeper with focus itself is scrolled
// Go's TestWhileTheLookIsHiddenADirectionScrollsNothing and TestADialogThatCountsAsFocusedIsScrolledByTheDirections.

static void reading_hidden_and_kept(void) {
    cog_entity root = make_ui();
    reader r = place_reader(root, 0);
    step();
    ui_api->focus(ui, r.area);
    step();
    tap_and_finish(COG_KEY_DOWN);
    CHECK_AT(r.area, 0, 0);
    tap_and_finish(COG_KEY_DOWN);
    CHECK_AT(r.area, 0, 60);
    destroy(root);

    set_settings((cog_ui_settings){.always_show_focus = true});
    cog_entity dialog = element(scene_camera, (cog_ui_element){.flags = COG_UI_AUTO_WIDTH | COG_UI_SCROLL_Y |
                                                                         COG_UI_KEEP_FOCUS_INSIDE,
                                                               .layout = COG_UI_VERTICAL,
                                                               .height = 100});
    box(dialog, 100, 230, 0);
    step();
    CHECK_FOCUS(dialog);
    tap_and_finish(COG_KEY_DOWN);
    CHECK_AT(dialog, 0, 60);
}

ADJUST_TEST(ui_scrolls_by_a_direction_neither_while_hidden_nor_a_keeper_with_focus_itself_not, reading_hidden_and_kept)

// ---- a dialog that takes focus brings it into view, once
// Go's TestADialogThatTakesFocusBringsItIntoView and TestTheGamesFocusInADialogThatAppearsBringsNothingIntoView: a list
// keeping focus inside, its eighth row marked to take it first. Changed: the game focuses what is inside in the update
// the dialog appears in, since cog brings into view in that update, where Go did at the next.

static void bringing_into_view(void) {
    cog_entity root = make_ui();
    focusable_at(root, 200, 0, 20, 20, 0);
    step();
    cog_entity rows[10];
    cog_entity list = focusable_list(root, 10, 100, COG_UI_KEEP_FOCUS_INSIDE, rows);
    element_of(rows[7])->flags |= COG_UI_FOCUS_FIRST;
    step();
    CHECK_FOCUS(rows[7]);
    finish();
    CHECK_AT(list, 0, 60);
    // It does so once: what the player scrolls off stays off.
    platform_api->test_mouse_move((cog_vec2){5, 5});
    platform_api->test_mouse_wheel((cog_vec2){0, 1});
    finish();
    CHECK_AT(list, 0, 0);
    destroy(list);
    step();

    list = focusable_list(root, 10, 100, COG_UI_KEEP_FOCUS_INSIDE, rows);
    ui_api->focus(ui, rows[9]);
    finish();
    CHECK_FOCUS(rows[9]);
    CHECK_AT(list, 0, 0);
}

ADJUST_TEST(ui_brings_into_view_what_a_keeper_takes_focus_to_but_not_the_games_focus, bringing_into_view)

// ---- the focus a keeper gives back is not brought into view
// Go's TestTheGamesFocusAndFocusPassedOnBringNothingIntoView, but for what goes and what is clicked, which are focus's.

static void giving_back_out_of_view(void) {
    cog_entity root = make_ui();
    cog_entity rows[10];
    cog_entity list = focusable_list(root, 10, 100, 0, rows);
    step();
    ui_api->focus(ui, rows[9]);
    finish();
    CHECK_AT(list, 0, 0);
    cog_entity dialog = element(root, (cog_ui_element){.flags = COG_UI_AUTO_SIZE | COG_UI_KEEP_FOCUS_INSIDE});
    cog_entity inside = focusable_at(dialog, 200, 0, 20, 20, 0);
    finish();
    CHECK_FOCUS(inside);
    destroy(dialog);
    finish();
    CHECK_FOCUS(rows[9]);
    CHECK_AT(list, 0, 0);
}

ADJUST_TEST(ui_brings_nothing_into_view_a_keeper_gives_focus_back_to, giving_back_out_of_view)

// ---- the press that only shows the look brings focus into view
// Go's TestThePressThatOnlyShowsTheLookBringsFocusIntoView, by a direction, next and press, and then press on what
// shows presses it where it is.

static void showing_into_view(void) {
    cog_entity root = make_ui();
    const cog_key keys[] = {COG_KEY_DOWN, COG_KEY_TAB, COG_KEY_ENTER};
    const char *names[] = {"down", "next", "press"};
    for (int k = 0; k < 3; k++) {
        case_name = names[k];
        // The pointer moving hides the look.
        platform_api->test_mouse_move((cog_vec2){5, 5 + (float)k});
        cog_entity rows[10];
        cog_entity list = focusable_list(root, 10, 100, 0, rows);
        step();
        ui_api->focus(ui, rows[7]);
        step();
        tap_and_finish(keys[k]);
        CHECK_FOCUS(rows[7]);
        CHECK_AT(list, 0, 60);
        platform_api->test_mouse_wheel((cog_vec2){0, 1});
        finish();
        tap_and_finish(COG_KEY_ENTER);
        CHECK_AT(list, 0, 0);
        destroy(list);
        step();
    }
}

ADJUST_TEST(ui_brings_into_view_what_has_focus_by_the_press_that_only_shows_its_look, showing_into_view)

// ---- the right stick scrolls the list around focus, as the settings and bindings say
// The plugin's TestTheRightStickScrollsTheListAroundFocus, TestAConfigSetsHowAStickScrolls,
// TestTheGameBindsTheStickThatScrolls and TestTheStickOfTheOneGamepadTheGameNamesAloneScrolls, and a speed that cannot
// be refused.

static void binding_the_stick(void) {
    cog_entity root = make_ui();
    cog_entity rows[10];
    cog_entity list = focusable_list(root, 10, 100, 0, rows);
    step();
    navigate_from(rows[0]);
    // At the threshold it scrolls nothing, and at the end at the speed.
    push_stick(0, 0.5f);
    CHECK_AT(list, 0, 0);
    push_stick(0, 1);
    CHECK_AT(list, 0, 16);
    set_settings((cog_ui_settings){.always_show_focus = true, .stick_threshold = 0.75f, .stick_scroll_speed = 256});
    push_stick(0, 0.75f);
    CHECK_AT(list, 0, 16);
    push_stick(0, 0.875f);
    CHECK_AT(list, 0, 20);
    // The left stick, bound to scroll, scrolls; the right then does not, and none where none is bound.
    cog_ui_bindings bindings = ui_api->get_bindings(ui);
    bindings.move_stick = COG_UI_STICK_NONE;
    bindings.scroll_stick = COG_UI_STICK_LEFT;
    ui_api->set_bindings(ui, &bindings);
    platform_api->test_gamepad_axis(0, COG_GAMEPAD_LEFT_Y, 1);
    step();
    platform_api->test_gamepad_axis(0, COG_GAMEPAD_LEFT_Y, 0);
    CHECK_AT(list, 0, 28);
    push_stick(0, 1);
    CHECK_AT(list, 0, 28);
    bindings.scroll_stick = COG_UI_STICK_NONE;
    ui_api->set_bindings(ui, &bindings);
    platform_api->test_gamepad_axis(0, COG_GAMEPAD_LEFT_Y, 1);
    step();
    platform_api->test_gamepad_axis(0, COG_GAMEPAD_LEFT_Y, 0);
    CHECK_AT(list, 0, 28);
    // Only the gamepad the bindings name scrolls.
    bindings.scroll_stick = COG_UI_STICK_RIGHT;
    bindings.gamepad = 1;
    ui_api->set_bindings(ui, &bindings);
    push_stick(0, 1);
    CHECK_AT(list, 0, 28);
    platform_api->test_gamepad_connect(1);
    platform_api->test_gamepad_axis(1, COG_GAMEPAD_RIGHT_Y, 1);
    step();
    platform_api->test_gamepad_axis(1, COG_GAMEPAD_RIGHT_Y, 0);
    CHECK_AT(list, 0, 36);
    heard.text = "ui_api->set_settings: a setting of";
    core_api->on_log(hear, nullptr);
    ui_api->set_settings(ui, &(cog_ui_settings){.stick_scroll_speed = -1});
    CHECK_EQ_UINT(1, heard.count);
    CHECK_EQ_FLOAT(256, ui_api->get_settings(ui).stick_scroll_speed, 0);
}

ADJUST_TEST(ui_scrolls_by_the_stick_the_settings_and_bindings_say, binding_the_stick)
