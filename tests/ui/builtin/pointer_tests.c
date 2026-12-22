// The pointer (api.md, ui; architecture.md, UI, Pointer and touch), each in a child stepping a headless cog_test_run of
// a 640 by 200 target under an orthographic camera of one unit a pixel, eight steps a second, one update each, whose
// update takes the input, keeps its interactions and lays the tree out: presses, releases, clicks and double clicks,
// long presses, cancels, hovering and its dwell, what takes the pointer and what lets it through, the states hovered
// and pressed, touch, ui_api->get_window_rect, ui_api->get_target_at and ui_api->test_click, the settings, offset
// sliding an element with what is inside it, drags and their drop targets, cameras tried topmost down and a panel in 3D
// hit by the camera's ray, and the cursor's shape.
//
// Go's pointer tests at 6986f91c (libs/ui/interface_test.go, hover_test.go, longpress_test.go and the double clicks and
// lost holds of hold_test.go) are each named where they are ported, with where cog changed. Throughout: cog has no IDs,
// so an element is its entity and interactions carry no rectangle; it has one window, with no pointer entering or
// leaving it and no lock; Go's Hover kind is cog_ui_state's hovered; and Go's updates of 100 ms are 125 ms here, exact
// in a float, its 400 ms long press 500 ms.

#include "ui/builtin/ui.h"
#include "cog.h"
#include "platform_calls.h"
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

// Runs body, a step of step_time each, an update a step, with no window on builtin platform either.
static void run_ui(cog_test_fn body) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true,
                                                  .size = {target_width, target_height},
                                                  .frame_time = step_time},
                                 body, nullptr));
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

// The scene and its ui under an orthographic camera at the origin of one unit a pixel, clearing to black, with a root
// as large as the target, which shows nothing and so takes no pointer: a root's space is the window's.
static cog_entity make_ui(void) {
    scene_world = ecs_api->world_create();
    scene = scene_api->create(scene_world);
    ui = ui_api->create(scene);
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

static const cog_color grey = {100, 100, 100, 255}, green = {0, 255, 0, 255}, red = {255, 0, 0, 255};

// An element placed by its left and top edges at x, y, of width by height, a grey colour panel.
static cog_ui_element panel(float x, float y, float width, float height) {
    return (cog_ui_element){
        .flags = COG_UI_LEFT | COG_UI_TOP, .edges = {x, y, 0, 0}, .width = width, .height = height, .color = grey};
}

// panel's, a target.
static cog_ui_element button(float x, float y, float width, float height) {
    cog_ui_element shape = panel(x, y, width, height);
    shape.flags |= COG_UI_TARGET;
    return shape;
}

// Go's placeBoxes: count targets of 10 by 10 side by side from the root's top left, into boxes.
static void place_boxes(cog_entity root, uint32_t count, cog_entity *boxes) {
    for (uint32_t i = 0; i < count; i++) boxes[i] = element(root, button((float)i * 10, 0, 10, 10));
}

// Destroys entity at once.
static void destroy(cog_entity entity) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_destroy_entities(buffer, &entity, 1);
    drain(scene_world, buffer);
}

// ---- injected input, as Go's player gives it

static void point_to(float x, float y) {
    platform_api->test_mouse_move((cog_vec2){x, y});
}

static void press(cog_mouse_button button, float x, float y) {
    point_to(x, y);
    platform_api->test_mouse_button_down(button);
}

static void release(cog_mouse_button button, float x, float y) {
    point_to(x, y);
    platform_api->test_mouse_button_up(button);
}

static void click(float x, float y) {
    press(COG_MOUSE_LEFT, x, y);
    release(COG_MOUSE_LEFT, x, y);
}

// ---- what was told

// An interaction a test expects, a drag's with what moved and what it is over.
typedef struct want {
    cog_entity entity;
    cog_ui_interaction_kind kind;
    uint8_t button;
    float x, y;
    float moved_x, moved_y;
    cog_entity over;
} want;

static const char *const kind_names[] = {"DOWN",  "UP",       "CLICK",     "DOUBLE_CLICK", "LONG_PRESS", "IN",   "OUT",
                                         "CANCEL", "DWELL",   "FOCUS_IN",  "FOCUS_OUT",    "DRAG_START", "DRAG", "DRAG_END"};

static bool is_hovering(uint8_t kind) {
    return kind == COG_UI_IN || kind == COG_UI_OUT || kind == COG_UI_DWELL;
}

// Whether the last update told of wants, count of them, and nothing else, but for the pointer's arriving, leaving and
// dwelling unless all says: Go's update and updateAll. Prints both lists where it did not.
static bool told_of(const want *wants, uint32_t count, bool all, const char *file, int line) {
    uint32_t matched = 0;
    bool same_list = true;
    for (uint32_t i = 0; i < told_count; i++) {
        const cog_ui_interaction *t = &told[i];
        if (!all && is_hovering(t->kind)) continue;
        const want *w = matched < count ? &wants[matched] : nullptr;
        matched++;
        if (!w || !same_entity(w->entity, t->entity) || w->kind != t->kind || w->button != t->button ||
            w->x != t->position.x || w->y != t->position.y || w->moved_x != t->moved.x || w->moved_y != t->moved.y ||
            !same_entity(w->over, t->over))
            same_list = false;
    }
    if (same_list && matched == count) return true;
    char message[4096];
    int at = snprintf(message, sizeof message, "told of:");
    for (uint32_t i = 0; i < told_count && at < (int)sizeof message; i++)
        at += snprintf(message + at, sizeof message - (size_t)at, " %u %s %u (%g, %g) moved (%g, %g) over %u;",
                       told[i].entity.index, kind_names[told[i].kind], told[i].button, (double)told[i].position.x,
                       (double)told[i].position.y, (double)told[i].moved.x, (double)told[i].moved.y,
                       told[i].over.index);
    at += snprintf(message + at, sizeof message - (size_t)at, " want:");
    for (uint32_t i = 0; i < count && at < (int)sizeof message; i++)
        at += snprintf(message + at, sizeof message - (size_t)at, " %u %s %u (%g, %g) moved (%g, %g) over %u;",
                       wants[i].entity.index, kind_names[wants[i].kind], wants[i].button, (double)wants[i].x,
                       (double)wants[i].y, (double)wants[i].moved_x, (double)wants[i].moved_y, wants[i].over.index);
    return test_check(false, file, line, message);
}

// Steps once, then checks the update told of what follows, the pointer's arriving and leaving left out.
#define STEP_TOLD(...)                                                                                                 \
    do {                                                                                                               \
        CHECK(platform_api->test_step());                                                                              \
        const want wants_[] = {__VA_ARGS__};                                                                           \
        if (!told_of(wants_, sizeof wants_ / sizeof wants_[0], false, __FILE__, __LINE__)) return;                     \
    } while (0)

// STEP_TOLD's, with the pointer's arriving, leaving and dwelling.
#define STEP_TOLD_ALL(...)                                                                                             \
    do {                                                                                                               \
        CHECK(platform_api->test_step());                                                                              \
        const want wants_[] = {__VA_ARGS__};                                                                           \
        if (!told_of(wants_, sizeof wants_ / sizeof wants_[0], true, __FILE__, __LINE__)) return;                      \
    } while (0)

// Steps once, then checks the update told of nothing, all saying whether of the pointer's arriving and leaving either.
#define STEP_TOLD_NONE(all)                                                                                            \
    do {                                                                                                               \
        CHECK(platform_api->test_step());                                                                              \
        if (!told_of(nullptr, 0, (all), __FILE__, __LINE__)) return;                                                   \
    } while (0)

// The left button's interaction of kind on entity, the pointer at x, y; of_right's and hovering's the others'.
static want of_left(cog_entity entity, cog_ui_interaction_kind kind, float x, float y) {
    return (want){entity, kind, COG_MOUSE_LEFT, x, y};
}

static want of_right(cog_entity entity, cog_ui_interaction_kind kind, float x, float y) {
    return (want){entity, kind, COG_MOUSE_RIGHT, x, y};
}

static want hovering(cog_entity entity, cog_ui_interaction_kind kind, float x, float y) {
    return (want){entity, kind, 0, x, y};
}

// ui's own states of entity.
static uint32_t ui_states_of(cog_entity entity) {
    const cog_ui_state *state = ecs_api->entity_read(scene_world, entity, ui_api->state_component());
    return state ? state->states : 0;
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
#define POINTER_TEST(name, fn)                                                                                         \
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

// ---- a press and a release over one target are its click, in one update or two
// Go's TestAPressAndAReleaseOverTheSameElementAreAClickInOneUpdateOrTwo, and TestAHolderThatMovedIsToldOfWhereItIsNow:
// cog's interactions carry no rectangle, so the holder moved is told of the pointer alone.

static void clicking_in_one_update_or_two(void) {
    cog_entity boxes[2];
    place_boxes(make_ui(), 2, boxes);
    CHECK(platform_api->test_step());
    press(COG_MOUSE_LEFT, 15, 5);
    release(COG_MOUSE_LEFT, 16, 6);
    STEP_TOLD(of_left(boxes[1], COG_UI_DOWN, 15, 5), of_left(boxes[1], COG_UI_UP, 16, 6),
              of_left(boxes[1], COG_UI_CLICK, 16, 6));
    // Past the double-click time.
    for (int i = 0; i < 5; i++) CHECK(platform_api->test_step());
    press(COG_MOUSE_LEFT, 15, 5);
    STEP_TOLD(of_left(boxes[1], COG_UI_DOWN, 15, 5));
    STEP_TOLD_NONE(false);
    // Moved under the pointer while held, it is clicked still.
    element_of(boxes[1])->edges.left = 12;
    STEP_TOLD_NONE(false);
    release(COG_MOUSE_LEFT, 16, 6);
    STEP_TOLD(of_left(boxes[1], COG_UI_UP, 16, 6), of_left(boxes[1], COG_UI_CLICK, 16, 6));
}

POINTER_TEST(ui_takes_a_press_and_a_release_over_one_target_as_its_click_in_one_update_or_two,
             clicking_in_one_update_or_two)

// ---- a release elsewhere is the holder's up and no click
// Go's TestAReleaseOverSomethingElseIsNoClickAndIsTheHoldersUp.

static void releasing_elsewhere(void) {
    cog_entity boxes[2];
    place_boxes(make_ui(), 2, boxes);
    CHECK(platform_api->test_step());
    press(COG_MOUSE_LEFT, 5, 5);
    CHECK(platform_api->test_step());
    release(COG_MOUSE_LEFT, 15, 5);
    STEP_TOLD(of_left(boxes[0], COG_UI_UP, 15, 5));
    press(COG_MOUSE_LEFT, 5, 5);
    release(COG_MOUSE_LEFT, 500, 150);
    STEP_TOLD(of_left(boxes[0], COG_UI_DOWN, 5, 5), of_left(boxes[0], COG_UI_UP, 500, 150));
}

POINTER_TEST(ui_takes_a_release_over_something_else_as_the_holders_up_and_no_click, releasing_elsewhere)

// ---- what the pointer is over: the topmost that blocks it, its target the nearest around it
// Go's TestAPressIsTheTopmostElementsAlone, TestAPressOverNothingOrOverWhatHasNoIDHoldsNothing and
// TestWhatIsHoveredIsThePointersTargetUnlessItIsDisabled, each case under a root of its own, the others hidden from
// the pointer by a camera drawing into a texture. Changed: what shows nothing and is no target, such as a bare
// container, lets the pointer through in cog; Go's layer is cog_draw_order; states are only added in cog, so an element
// in a disabled one is disabled too, and Go's "one in a disabled one that is not" is left out.

// Where the root of the case of index lies.
static cog_vec2 origin(uint32_t index) {
    return (cog_vec2){110 * (float)(index % 5), 40 * (float)(index / 5)};
}

typedef struct hover_case {
    const char *name;
    float x;
    cog_entity root, want;
} hover_case;

static void finding_targets(void) {
    cog_entity root = make_ui();
    hover_case cases[16];
    uint32_t count = 0;
    // Each case's root, 100 by 20, lies in a grid of five columns.
    cog_entity lower, upper, inside, outer;
#define CASE(case_name, case_x)                                                                                        \
    cases[count] = (hover_case){.name = case_name, .x = case_x};                                                       \
    cases[count].root = element(root, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP,                              \
                                                       .edges = {origin(count).x, origin(count).y, 0, 0},              \
                                                       .width = 100,                                                   \
                                                       .height = 20});
    CASE("of two, the upper", 5);
    lower = element(cases[count].root, button(0, 0, 20, 20));
    upper = element(cases[count].root, button(0, 0, 10, 10));
    cases[count++].want = upper;
    CASE("beside the upper, the lower", 15);
    lower = element(cases[count].root, button(0, 0, 20, 20));
    element(cases[count].root, button(0, 0, 10, 10));
    cases[count++].want = lower;
    CASE("under one that lets the pointer through", 15);
    lower = element(cases[count].root, button(0, 0, 20, 20));
    cog_ui_element passing = panel(0, 0, 20, 20);
    passing.flags |= COG_UI_PASS_POINTER;
    outer = element(cases[count].root, passing);
    element(outer, button(0, 0, 10, 10));
    cases[count++].want = lower;
    CASE("in one that lets the pointer through", 5);
    element(cases[count].root, button(0, 0, 20, 20));
    outer = element(cases[count].root, passing);
    inside = element(outer, button(0, 0, 10, 10));
    cases[count++].want = inside;
    CASE("the innermost target", 5);
    outer = element(cases[count].root, button(0, 0, 20, 20));
    inside = element(outer, button(0, 0, 10, 10));
    cases[count++].want = inside;
    CASE("the nearest target around one that is none", 5);
    outer = element(cases[count].root, button(0, 0, 20, 20));
    element(element(outer, (cog_ui_element){.width = 20, .height = 20}), panel(0, 0, 10, 10));
    cases[count++].want = outer;
    CASE("under one that is none and shows something", 5);
    element(cases[count].root, button(0, 0, 10, 10));
    element(cases[count].root, panel(0, 0, 10, 10));
    cases[count++].want = (cog_entity){};
    CASE("under one that is none and shows nothing", 5);
    lower = element(cases[count].root, button(0, 0, 10, 10));
    element(cases[count].root, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP, .width = 10, .height = 10});
    cases[count++].want = lower;
    CASE("an earlier one drawn later by its order", 5);
    lower = element(cases[count].root, button(0, 0, 10, 10));
    put(scene_world, lower, scene_api->draw_order_component(), &(cog_draw_order){1});
    element(cases[count].root, button(0, 0, 10, 10));
    cases[count++].want = lower;
    CASE("the order before the nesting", 5);
    outer = element(cases[count].root, button(0, 0, 10, 10));
    put(scene_world, element(outer, button(0, 0, 10, 10)), scene_api->draw_order_component(), &(cog_draw_order){-1});
    cases[count++].want = outer;
    CASE("a disabled one", 5);
    element(cases[count].root, button(0, 0, 10, 10));
    cog_ui_element disabled = button(0, 0, 10, 10);
    disabled.states = COG_UI_DISABLED;
    element(cases[count].root, disabled);
    cases[count++].want = (cog_entity){};
    CASE("one in a disabled one", 5);
    disabled.width = disabled.height = 20;
    element(element(cases[count].root, disabled), button(0, 0, 10, 10));
    cases[count++].want = (cog_entity){};
    CASE("cut away", 12);
    outer = element(cases[count].root, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP, .width = 10, .height = 10});
    element(outer, button(8, 0, 10, 10));
    cases[count++].want = (cog_entity){};
    CASE("past its parent, floating free of its clip", 12);
    outer = element(cases[count].root, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP, .width = 10, .height = 10});
    cog_ui_element floating = button(8, 0, 10, 10);
    floating.flags |= COG_UI_FLOATING;
    inside = element(outer, floating);
    cases[count++].want = inside;
#undef CASE
    CHECK(platform_api->test_step());
    for (uint32_t i = 0; i < count; i++) {
        const hover_case *c = &cases[i];
        cog_vec2 point = {origin(i).x + c->x, origin(i).y + 5};
        cog_entity target = ui_api->get_target_at(ui, point);
        // A disabled target is what the pointer hits, and hovers nothing.
        bool disabled_case = i == 10 || i == 11;
        if (!disabled_case && !same_entity(target, c->want)) {
            printf("%s: the target is %u, want %u\n", c->name, target.index, c->want.index);
            CHECK(false);
        }
        if (disabled_case) CHECK(target.index);
        point_to(point.x, point.y);
        CHECK(platform_api->test_step());
        cog_entity hovered = {};
        for (uint32_t t = 0; t < told_count; t++)
            if (told[t].kind == COG_UI_IN) hovered = told[t].entity;
        if (!same_entity(hovered, c->want)) {
            printf("%s: hovered %u, want %u\n", c->name, hovered.index, c->want.index);
            CHECK(false);
        }
        // It looks so too, laid out by the same update.
        if (c->want.index) CHECK(ui_states_of(c->want) & COG_UI_HOVERED);
    }
}

POINTER_TEST(ui_finds_the_topmost_that_blocks_the_pointer_and_the_nearest_target_around_it, finding_targets)

// ---- each button held on its own, and lost holds leaving the others in their order
// Go's TestEachButtonIsHeldOnItsOwn and TestALostHoldLeavesTheOthersInTheirOrder.

static void holding_each_button(void) {
    cog_entity boxes[3];
    place_boxes(make_ui(), 3, boxes);
    CHECK(platform_api->test_step());
    press(COG_MOUSE_LEFT, 5, 5);
    press(COG_MOUSE_RIGHT, 15, 5);
    release(COG_MOUSE_LEFT, 6, 5);
    CHECK(platform_api->test_step());
    release(COG_MOUSE_RIGHT, 16, 5);
    STEP_TOLD(of_right(boxes[1], COG_UI_UP, 16, 5), of_right(boxes[1], COG_UI_CLICK, 16, 5));

    press(COG_MOUSE_LEFT, 5, 5);
    press(COG_MOUSE_RIGHT, 15, 5);
    press(COG_MOUSE_MIDDLE, 25, 5);
    CHECK(platform_api->test_step());
    element_of(boxes[1])->states = COG_UI_DISABLED;
    CHECK(platform_api->test_step());
    STEP_TOLD(of_right(boxes[1], COG_UI_CANCEL, 25, 5));
    // Lost with the window's focus, the others are cancelled in the order pressed.
    platform_api->test_window_focus(false);
    STEP_TOLD(of_left(boxes[0], COG_UI_CANCEL, 25, 5), (want){boxes[2], COG_UI_CANCEL, COG_MOUSE_MIDDLE, 25, 5});
}

POINTER_TEST(ui_holds_each_button_on_its_own_and_a_lost_hold_leaves_the_others_in_order, holding_each_button)

// ---- a disabled target takes the press and reports nothing
// Go's TestADisabledTargetTakesThePressAndReportsNothing and TestAnElementIsDisabledAsItsVisualStatesSay, whose child
// of a disabled container is disabled with it in cog.

static void pressing_disabled(void) {
    cog_entity root = make_ui();
    element(root, button(0, 0, 20, 20));
    cog_ui_element disabled = button(0, 0, 10, 10);
    disabled.states = COG_UI_DISABLED;
    cog_entity container = element(root, disabled);
    element(container, button(0, 0, 5, 5));
    CHECK(platform_api->test_step());
    press(COG_MOUSE_LEFT, 2, 2);
    release(COG_MOUSE_LEFT, 7, 7);
    STEP_TOLD_NONE(true);
    CHECK(ui_api->is_pointer_taken(ui));
    CHECK_EQ_UINT(0, ui_states_of(container));
}

POINTER_TEST(ui_lets_a_disabled_target_take_the_press_and_report_nothing, pressing_disabled)

// ---- a hold lost to its target disabled or gone, or to the window's focus, ends with one cancel
// Go's TestAReleaseOverAHolderDisabledSinceIsNoClick, TestAnElementDisabledUnderThePointerIsLeft,
// TestALostHoldEndsWithOneCancel and TestAClosedWindowsPointerAndHoldsAreLetGoOf, the window's focus lost in place of
// its closing; and TestAHoldStaysWithAnElementNoLongerDeclaredWithTheLastRectangleItHad, changed: a target gone takes
// its hold with it in cog, cancelled.

static void losing_holds(void) {
    cog_entity root = make_ui();
    cog_entity box = element(root, button(0, 0, 10, 10));
    CHECK(platform_api->test_step());
    press(COG_MOUSE_LEFT, 5, 5);
    STEP_TOLD_ALL(of_left(box, COG_UI_DOWN, 5, 5), hovering(box, COG_UI_IN, 5, 5));
    element_of(box)->states = COG_UI_DISABLED;
    CHECK(platform_api->test_step());
    release(COG_MOUSE_LEFT, 5, 5);
    STEP_TOLD_ALL(of_left(box, COG_UI_CANCEL, 5, 5), hovering(box, COG_UI_OUT, 5, 5));
    STEP_TOLD_NONE(true);
    element_of(box)->states = 0;
    CHECK(platform_api->test_step());
    STEP_TOLD_ALL(hovering(box, COG_UI_IN, 5, 5));

    // Gone.
    press(COG_MOUSE_RIGHT, 6, 5);
    STEP_TOLD(of_right(box, COG_UI_DOWN, 6, 5));
    destroy(box);
    CHECK(platform_api->test_step());
    STEP_TOLD_ALL(of_right(box, COG_UI_CANCEL, 6, 5), hovering(box, COG_UI_OUT, 6, 5));
    CHECK(!ui_api->is_pointer_taken(ui));
    release(COG_MOUSE_RIGHT, 6, 5);
    STEP_TOLD_NONE(true);

    // The window's focus lost, from a hold moved off its target too.
    box = element(root, button(0, 0, 10, 10));
    CHECK(platform_api->test_step());
    press(COG_MOUSE_RIGHT, 5, 5);
    CHECK(platform_api->test_step());
    point_to(15, 5);
    CHECK(platform_api->test_step());
    platform_api->test_window_focus(false);
    STEP_TOLD(of_right(box, COG_UI_CANCEL, 15, 5));
    CHECK(!ui_api->is_pointer_taken(ui));
    platform_api->test_window_focus(true);
    release(COG_MOUSE_RIGHT, 5, 5);
    STEP_TOLD_NONE(false);
    point_to(100, 100);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(0, ui_states_of(box));
}

POINTER_TEST(ui_ends_a_hold_lost_to_its_target_disabled_or_gone_or_to_the_focus_with_one_cancel, losing_holds)

// ---- the pointer taken while over something that blocks it or while a press is held
// Go's TestThePointerIsTakenWhileItIsOverAnElementOrHoldsAButtonForOne, without the window's leaving.

static void over_nothing(void) {
    point_to(100, 100);
}

static void over_a_target(void) {
    point_to(5, 5);
}

static void over_one_that_is_none(void) {
    point_to(25, 5);
}

static void pressed_over_nothing(void) {
    press(COG_MOUSE_LEFT, 100, 100);
}

static void pressed_over_a_target(void) {
    press(COG_MOUSE_RIGHT, 5, 5);
}

static void released_off_it(void) {
    release(COG_MOUSE_RIGHT, 101, 101);
}

static void taking_the_pointer(void) {
    cog_entity root = make_ui();
    element(root, button(0, 0, 10, 10));
    element(root, panel(20, 0, 10, 10));
    const struct {
        const char *name;
        void (*input)(void);
        bool taken;
    } steps[] = {
        {"over nothing", over_nothing, false},
        {"over a target", over_a_target, true},
        {"over one that is none", over_one_that_is_none, true},
        {"pressed over nothing", pressed_over_nothing, false},
        {"pressed over a target", pressed_over_a_target, true},
        {"held and moved off", over_nothing, true},
        {"released off it", released_off_it, false},
        {"back over a target", over_a_target, true},
    };
    for (uint32_t i = 0; i < sizeof steps / sizeof steps[0]; i++) {
        steps[i].input();
        CHECK(platform_api->test_step());
        if (ui_api->is_pointer_taken(ui) != steps[i].taken) printf("%s\n", steps[i].name);
        CHECK(ui_api->is_pointer_taken(ui) == steps[i].taken);
    }
    // The tree gone, nothing takes it.
    put(scene_world, scene_camera, scene_api->camera_component(), nullptr);
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    CHECK(!ui_api->is_pointer_taken(ui));
}

POINTER_TEST(ui_takes_the_pointer_while_over_something_that_blocks_it_or_holding_a_press, taking_the_pointer)

// ---- the pointer arriving at a target and leaving it, told after the update's presses and releases
// Go's TestThePointerArrivingStayingAndLeavingIsToldOf, TestHoveringIsToldOfWhereThePointerIsAfterAllOfAnUpdatesInput,
// TestHoveringComesAfterThePressesAndReleasesOfTheUpdate and TestAButtonHeldOnAnElementLeavesWhatIsHoveredToThePointer,
// without its drag.

static void arriving_and_leaving(void) {
    cog_entity boxes[2];
    place_boxes(make_ui(), 2, boxes);
    CHECK(platform_api->test_step());
    point_to(5, 5);
    STEP_TOLD_ALL(hovering(boxes[0], COG_UI_IN, 5, 5));
    STEP_TOLD_NONE(true);
    point_to(6, 5);
    STEP_TOLD_NONE(true);
    point_to(15, 5);
    STEP_TOLD_ALL(hovering(boxes[0], COG_UI_OUT, 15, 5), hovering(boxes[1], COG_UI_IN, 15, 5));
    point_to(500, 5);
    STEP_TOLD_ALL(hovering(boxes[1], COG_UI_OUT, 500, 5));
    STEP_TOLD_NONE(true);

    // What it passes over within an update is not told of.
    point_to(5, 5);
    CHECK(platform_api->test_step());
    point_to(15, 5);
    click(15, 5);
    point_to(5, 5);
    STEP_TOLD_ALL(of_left(boxes[1], COG_UI_DOWN, 15, 5), of_left(boxes[1], COG_UI_UP, 15, 5),
                  of_left(boxes[1], COG_UI_CLICK, 15, 5));

    // Arriving comes after a press.
    point_to(500, 5);
    CHECK(platform_api->test_step());
    press(COG_MOUSE_LEFT, 5, 5);
    STEP_TOLD_ALL(of_left(boxes[0], COG_UI_DOWN, 5, 5), hovering(boxes[0], COG_UI_IN, 5, 5));
    // Held, what the pointer goes over is hovered.
    point_to(15, 5);
    STEP_TOLD_ALL(hovering(boxes[0], COG_UI_OUT, 15, 5), hovering(boxes[1], COG_UI_IN, 15, 5));
    release(COG_MOUSE_LEFT, 15, 5);
    STEP_TOLD_ALL(of_left(boxes[0], COG_UI_UP, 15, 5));
}

POINTER_TEST(ui_tells_of_the_pointer_arriving_and_leaving_after_the_presses_and_releases_of_its_update,
             arriving_and_leaving)

// ---- a hovered target left however the pointer comes to be elsewhere, and told of where it is or last was
// Go's TestAHoveredElementIsLeftHoweverThePointerComesToBeElsewhere, its cases cog has: the element gone, the tree
// out of reach, drawn into a texture, and covered; TestAnElementLeftIsToldOfWhereItIsOrLastWas, in the units of a
// camera of height 400, two to a pixel.

static void leaving_however(void) {
    cog_entity root = make_ui();
    cog_entity box = element(root, button(0, 0, 10, 10));
    CHECK(platform_api->test_step());
    point_to(5, 5);
    STEP_TOLD_ALL(hovering(box, COG_UI_IN, 5, 5));
    // Covered.
    cog_entity cover = element(root, panel(0, 0, 10, 10));
    STEP_TOLD_NONE(true);
    STEP_TOLD_ALL(hovering(box, COG_UI_OUT, 5, 5));
    destroy(cover);
    CHECK(platform_api->test_step());
    STEP_TOLD_ALL(hovering(box, COG_UI_IN, 5, 5));
    // Drawn into a texture.
    cog_gfx_texture texture = gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .size = {64, 64}, .render_target = true});
    ((cog_camera *)ecs_api->entity_write(scene_world, scene_camera, scene_api->camera_component()))->target = texture;
    CHECK(platform_api->test_step());
    STEP_TOLD_ALL(hovering(box, COG_UI_OUT, 5, 5));
    ((cog_camera *)ecs_api->entity_write(scene_world, scene_camera, scene_api->camera_component()))->target = (cog_gfx_texture){};
    CHECK(platform_api->test_step());
    STEP_TOLD_ALL(hovering(box, COG_UI_IN, 5, 5));
    // Moved, it is told of where it is now, in its root's units.
    ((cog_camera *)ecs_api->entity_write(scene_world, scene_camera, scene_api->camera_component()))->height = 400;
    cog_ui_element *shape = element_of(box);
    shape->edges.left = 100;
    shape->width = shape->height = 20;
    CHECK(platform_api->test_step());
    STEP_TOLD_ALL(hovering(box, COG_UI_OUT, 10, 10));
    point_to(55, 5);
    STEP_TOLD_ALL(hovering(box, COG_UI_IN, 110, 10));
    // Gone, where it last was.
    point_to(56, 5);
    destroy(box);
    STEP_TOLD_NONE(true);
    STEP_TOLD_ALL(hovering(box, COG_UI_OUT, 112, 10));
    gfx_api->texture_destroy(texture);
}

POINTER_TEST(ui_tells_of_the_pointer_leaving_a_target_however_it_comes_to_be_elsewhere, leaving_however)

// ---- what is under the pointer looks hovered with what is inside it, and what holds a press pressed, but for what
// floats; a disabled element neither
// Go's TestWhatIsUnderThePointerLooksHoveredWithWhatIsInsideItButWhatFloats,
// TestWhatHoldsAButtonLooksPressedWithWhatIsInsideItButWhatFloats, TestTheParamsForHoveredAreDrawnUnderThePointer,
// TestTheParamsForPressedAreDrawnWhileAButtonIsHeld, TestADisabledElementDoesNotLookPressedAndWhatItHoldsMay and
// TestADisabledElementUnderThePointerLooksHoveredInNothingItsIDHas, through cog_ui_looks' colours. Changed: no element
// removes a state in cog, so Go's "never hovered" is left out.

static const cog_color hovered_color = {0, 0, 40, 255}, pressed_color = {0, 0, 50, 255};

// The colour of entity's derived cog_sprite.
static cog_color shown_color(cog_entity entity) {
    const cog_sprite *derived = ecs_api->entity_read(scene_world, entity, scene_api->sprite_component());
    return derived ? derived->color : (cog_color){1, 2, 3, 4};
}

static void check_color(cog_color expected, cog_color actual) {
    CHECK_EQ_UINT(expected.r, actual.r);
    CHECK_EQ_UINT(expected.g, actual.g);
    CHECK_EQ_UINT(expected.b, actual.b);
    CHECK_EQ_UINT(expected.a, actual.a);
}

static cog_entity with_looks(cog_entity parent, cog_ui_element shape) {
    const cog_ui_looks looks = {{{COG_UI_HOVERED, hovered_color}, {COG_UI_PRESSED, pressed_color}}};
    return node_with(parent, (const cog_component[]){ui_api->element_component(), ui_api->looks_component()},
                     (const void *const[]){&shape, &looks}, 2);
}

static void looking_hovered_and_pressed(void) {
    cog_entity root = make_ui();
    cog_entity target = with_looks(root, button(0, 0, 10, 10));
    cog_entity inside = with_looks(target, panel(0, 0, 5, 5));
    cog_ui_element shape = panel(0, 0, 5, 5);
    shape.flags |= COG_UI_FLOATING;
    cog_entity floating = with_looks(target, shape);
    cog_entity other = with_looks(root, button(10, 0, 10, 10));
    point_to(5, 5);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(COG_UI_HOVERED, ui_states_of(target));
    check_color(hovered_color, shown_color(target));
    check_color(hovered_color, shown_color(inside));
    check_color(grey, shown_color(floating));
    check_color(grey, shown_color(other));
    press(COG_MOUSE_MIDDLE, 5, 5);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(COG_UI_HOVERED | COG_UI_PRESSED, ui_states_of(target));
    check_color(pressed_color, shown_color(inside));
    // The holder stays pressed, and what the pointer is over is hovered.
    point_to(15, 5);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(COG_UI_PRESSED, ui_states_of(target));
    check_color(pressed_color, shown_color(inside));
    check_color(grey, shown_color(floating));
    check_color(hovered_color, shown_color(other));
    release(COG_MOUSE_MIDDLE, 500, 150);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(0, ui_states_of(target));
    CHECK_EQ_UINT(0, ui_states_of(other));
    check_color(grey, shown_color(inside));
    // A disabled one looks neither.
    press(COG_MOUSE_LEFT, 5, 5);
    CHECK(platform_api->test_step());
    element_of(target)->states = COG_UI_DISABLED;
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(0, ui_states_of(target));
    check_color(grey, shown_color(inside));
    release(COG_MOUSE_LEFT, 5, 5);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(0, ui_states_of(target));
}

POINTER_TEST(ui_puts_what_is_under_the_pointer_in_hovered_and_what_holds_a_press_in_pressed_with_what_is_inside,
             looking_hovered_and_pressed)

// ---- what is laid out under a still pointer looks hovered at once, and is told of at the next input
// Go's TestWhatIsLaidOutUnderAStillPointerLooksHoveredAtOnce.

static void hovered_at_once(void) {
    cog_entity root = make_ui();
    cog_entity moving = element(root, button(50, 0, 10, 10));
    point_to(5, 5);
    STEP_TOLD_NONE(true);
    CHECK_EQ_UINT(0, ui_states_of(moving));
    element_of(moving)->edges.left = 0;
    STEP_TOLD_NONE(true);
    CHECK_EQ_UINT(COG_UI_HOVERED, ui_states_of(moving));
    STEP_TOLD_ALL(hovering(moving, COG_UI_IN, 5, 5));
    // As one that moved from under it does not.
    element_of(moving)->edges.left = 50;
    STEP_TOLD_NONE(true);
    CHECK_EQ_UINT(0, ui_states_of(moving));
}

POINTER_TEST(ui_puts_what_is_laid_out_under_a_still_pointer_in_hovered_at_once, hovered_at_once)

// ---- a hold kept still for the long-press time is a long press and no click
// Go's longpress_test.go but for its drags and navigation: TestAHoldKeptStillForTheLongPressTimeIsALongPressAndNoClick,
// TestAHoldReleasedInTheUpdateItsTimeIsReachedIsALongPress, TestAHoldMovedPastTheThresholdBeforeTheTimeIsNoLongPress,
// TestALongPressMovedPastTheThresholdDragsADraggableTarget's target that is not draggable,
// TestAHoldLostBeforeTheLongPressTimeIsCancelledAsAnyIs and TestWithTheLongPressTimeZeroAHoldIsNeverALongPress.

static void pressing_long(void) {
    cog_entity boxes[2];
    place_boxes(make_ui(), 2, boxes);
    ui_api->set_settings(ui, &(cog_ui_settings){.long_press_time = 0.5f});
    CHECK(platform_api->test_step());
    const cog_mouse_button buttons[] = {COG_MOUSE_LEFT, COG_MOUSE_RIGHT};
    for (uint32_t b = 0; b < 2; b++) {
        uint8_t button = (uint8_t)buttons[b];
        press(buttons[b], 5, 5);
        STEP_TOLD(((want){boxes[0], COG_UI_DOWN, button, 5, 5}));
        point_to(8, 7);
        for (int i = 0; i < 3; i++) STEP_TOLD_NONE(false);
        // Within the threshold still, and wherever it is now.
        point_to(9, 5);
        STEP_TOLD(((want){boxes[0], COG_UI_LONG_PRESS, button, 9, 5}));
        STEP_TOLD_NONE(false);
        release(buttons[b], 9, 5);
        STEP_TOLD(((want){boxes[0], COG_UI_UP, button, 9, 5}));
        // The next click is a first.
        press(buttons[b], 5, 5);
        release(buttons[b], 5, 5);
        STEP_TOLD(((want){boxes[0], COG_UI_DOWN, button, 5, 5}), ((want){boxes[0], COG_UI_UP, button, 5, 5}),
                  ((want){boxes[0], COG_UI_CLICK, button, 5, 5}));
    }

    // Released in the update its time is reached.
    press(COG_MOUSE_LEFT, 5, 5);
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
    release(COG_MOUSE_LEFT, 5, 5);
    STEP_TOLD(of_left(boxes[0], COG_UI_LONG_PRESS, 5, 5), of_left(boxes[0], COG_UI_UP, 5, 5));

    // Moved past the threshold, though back within it, it is too late.
    press(COG_MOUSE_LEFT, 5, 5);
    CHECK(platform_api->test_step());
    point_to(5, 9.5f);
    CHECK(platform_api->test_step());
    point_to(5, 5);
    for (int i = 0; i < 5; i++) STEP_TOLD_NONE(false);
    release(COG_MOUSE_LEFT, 5, 5);
    STEP_TOLD(of_left(boxes[0], COG_UI_UP, 5, 5), of_left(boxes[0], COG_UI_CLICK, 5, 5));

    // A long press moved off its target clicks nothing still.
    press(COG_MOUSE_LEFT, 5, 5);
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
    STEP_TOLD(of_left(boxes[0], COG_UI_LONG_PRESS, 5, 5));
    point_to(15, 5);
    CHECK(platform_api->test_step());
    release(COG_MOUSE_LEFT, 5, 5);
    STEP_TOLD(of_left(boxes[0], COG_UI_UP, 5, 5));

    // Lost before its time, it is cancelled as any is.
    press(COG_MOUSE_LEFT, 5, 5);
    CHECK(platform_api->test_step());
    platform_api->test_window_focus(false);
    STEP_TOLD(of_left(boxes[0], COG_UI_CANCEL, 5, 5));
    platform_api->test_window_focus(true);
    for (int i = 0; i < 5; i++) STEP_TOLD_NONE(false);
    release(COG_MOUSE_LEFT, 5, 5);
    STEP_TOLD_NONE(false);

    // With the time 0, never.
    ui_api->set_settings(ui, &(cog_ui_settings){});
    press(COG_MOUSE_LEFT, 5, 5);
    STEP_TOLD(of_left(boxes[0], COG_UI_DOWN, 5, 5));
    for (int i = 0; i < 20; i++) STEP_TOLD_NONE(false);
    release(COG_MOUSE_LEFT, 5, 5);
    STEP_TOLD(of_left(boxes[0], COG_UI_UP, 5, 5), of_left(boxes[0], COG_UI_CLICK, 5, 5));
}

POINTER_TEST(ui_takes_a_hold_kept_still_for_the_long_press_time_as_a_long_press_and_no_click, pressing_long)

// ---- a second click soon after another, near it, is a double one, told last
// Go's TestASecondClickSoonAfterAnotherIsADoubleOne, TestADoubleClickComesLastAndCarriesWhatItsClickDoes,
// TestAClickIsNoDoubleOneUnlessTheOneBeforeItFits but for its other window, TestAClickOnAnotherElementIsNoDoubleOne,
// TestTheTimeOfADoubleClickIsFromPressToPress and TestTheTimeOfADoubleClickIsSet, in steps of 125 ms.

// The kinds of the clicks and double clicks the last update told of, as a string of c and d.
static void clicks_told(char *kinds) {
    for (uint32_t i = 0; i < told_count; i++) {
        if (told[i].kind == COG_UI_CLICK) *kinds++ = 'c';
        if (told[i].kind == COG_UI_DOUBLE_CLICK) *kinds++ = 'd';
    }
    *kinds = 0;
}

// Whether the last update ended with a double click.
static bool ended_double(void) {
    return told_count && told[told_count - 1].kind == COG_UI_DOUBLE_CLICK;
}

static void double_clicking(void) {
    cog_entity boxes[2];
    place_boxes(make_ui(), 2, boxes);
    CHECK(platform_api->test_step());
    click(2, 5);
    for (int i = 0; i < 4; i++) click(6, 5);
    CHECK(platform_api->test_step());
    char kinds[16];
    clicks_told(kinds);
    CHECK(!strcmp("ccdccdc", kinds));

    // Coming last, where its click is.
    for (int i = 0; i < 5; i++) CHECK(platform_api->test_step());
    click(5, 5);
    CHECK(platform_api->test_step());
    press(COG_MOUSE_LEFT, 6, 5);
    release(COG_MOUSE_LEFT, 7, 5);
    STEP_TOLD(of_left(boxes[0], COG_UI_DOWN, 6, 5), of_left(boxes[0], COG_UI_UP, 7, 5),
              of_left(boxes[0], COG_UI_CLICK, 7, 5), of_left(boxes[0], COG_UI_DOUBLE_CLICK, 7, 5));

    // As long after as may be, 500 ms, and too long after.
    for (int i = 0; i < 5; i++) CHECK(platform_api->test_step());
    click(5, 5);
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
    click(5, 5);
    CHECK(platform_api->test_step());
    CHECK(ended_double());
    for (int i = 0; i < 5; i++) CHECK(platform_api->test_step());
    click(5, 5);
    for (int i = 0; i < 5; i++) CHECK(platform_api->test_step());
    click(5, 5);
    CHECK(platform_api->test_step());
    CHECK(!ended_double());

    // From press to press: released 375 ms after its press, the second pressed 125 ms later and released a second on.
    for (int i = 0; i < 5; i++) CHECK(platform_api->test_step());
    press(COG_MOUSE_LEFT, 5, 5);
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    release(COG_MOUSE_LEFT, 5, 5);
    CHECK(platform_api->test_step());
    press(COG_MOUSE_LEFT, 5, 5);
    for (int i = 0; i < 8; i++) CHECK(platform_api->test_step());
    release(COG_MOUSE_LEFT, 5, 5);
    CHECK(platform_api->test_step());
    CHECK(ended_double());

    // As far off as may be, the threshold of 4, and too far off, on another element, by another button, after a press
    // of another button, over nothing, or that was no click.
    struct {
        float x;
        cog_mouse_button button;
        float between_x, between_y;
        cog_mouse_button between_button;
        bool between_releases_far, want;
    } cases[] = {
        {9, COG_MOUSE_LEFT, -1, -1, 0, false, true},
        {9.5f, COG_MOUSE_LEFT, -1, -1, 0, false, false},
        {12, COG_MOUSE_LEFT, -1, -1, 0, false, false},
        {5, COG_MOUSE_RIGHT, -1, -1, 0, false, false},
        {5, COG_MOUSE_LEFT, 5, 5, COG_MOUSE_RIGHT, false, false},
        {5, COG_MOUSE_LEFT, 5, 150, COG_MOUSE_LEFT, false, false},
        {5, COG_MOUSE_LEFT, 5, 5, COG_MOUSE_LEFT, true, false},
    };
    for (uint32_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        for (int s = 0; s < 5; s++) CHECK(platform_api->test_step());
        click(5, 5);
        CHECK(platform_api->test_step());
        if (cases[i].between_x >= 0) {
            press(cases[i].between_button, cases[i].between_x, cases[i].between_y);
            release(cases[i].between_button, cases[i].between_x, cases[i].between_releases_far ? 150 : cases[i].between_y);
        }
        press(cases[i].button, cases[i].x, 5);
        release(cases[i].button, cases[i].x, 5);
        CHECK(platform_api->test_step());
        if (ended_double() != cases[i].want) printf("case %u\n", i);
        CHECK(ended_double() == cases[i].want);
    }

    // The time set: a second, and 0 for 500 ms.
    ui_api->set_settings(ui, &(cog_ui_settings){.double_click_time = 1});
    for (int s = 0; s < 9; s++) CHECK(platform_api->test_step());
    click(5, 5);
    for (int i = 0; i < 8; i++) CHECK(platform_api->test_step());
    click(5, 5);
    CHECK(platform_api->test_step());
    CHECK(ended_double());
    for (int s = 0; s < 9; s++) CHECK(platform_api->test_step());
    click(5, 5);
    for (int i = 0; i < 9; i++) CHECK(platform_api->test_step());
    click(5, 5);
    CHECK(platform_api->test_step());
    CHECK(!ended_double());
}

POINTER_TEST(ui_takes_a_second_click_soon_after_another_near_it_as_a_double_one, double_clicking)

// ---- the settings: 0 for each default, and one below 0 or not finite refused

static void setting(void) {
    heard.text = "ui_api->set_settings: a setting of";
    core_api->on_log(hear, nullptr);
    make_ui();
    cog_ui_settings settings = ui_api->get_settings(ui);
    CHECK_EQ_FLOAT(0, settings.drag_threshold, 0);
    CHECK_EQ_FLOAT(0, settings.double_click_time, 0);
    CHECK_EQ_FLOAT(0, settings.long_press_time, 0);
    CHECK_EQ_FLOAT(0, settings.dwell_time, 0);
    ui_api->set_settings(ui, &(cog_ui_settings){.drag_threshold = 2, .dwell_time = 1});
    ui_api->set_settings(ui, &(cog_ui_settings){.long_press_time = -1});
    CHECK(strstr(core_api->get_last_error(), "ui_api->set_settings"));
    ui_api->set_settings(ui, &(cog_ui_settings){.double_click_time = INFINITY});
    settings = ui_api->get_settings(ui);
    CHECK_EQ_FLOAT(2, settings.drag_threshold, 0);
    CHECK_EQ_FLOAT(1, settings.dwell_time, 0);
    CHECK_EQ_FLOAT(0, settings.long_press_time, 0);
    CHECK_EQ_FLOAT(0, settings.double_click_time, 0);
    CHECK_EQ_UINT(2, heard.count);
    // The threshold set: 2 points.
    cog_entity boxes[1];
    place_boxes(element(scene_camera, (cog_ui_element){.width = 100, .height = 100}), 1, boxes);
    CHECK(platform_api->test_step());
    click(5, 5);
    CHECK(platform_api->test_step());
    click(7.5f, 5);
    CHECK(platform_api->test_step());
    CHECK(!ended_double());
}

POINTER_TEST(ui_takes_0_for_each_settings_default_and_refuses_one_below_0, setting)

// ---- dwelling: told once, when the pointer has rested on a target for the dwell time

static void dwelling(void) {
    cog_entity boxes[2];
    place_boxes(make_ui(), 2, boxes);
    ui_api->set_settings(ui, &(cog_ui_settings){.dwell_time = 0.5f});
    CHECK(platform_api->test_step());
    point_to(5, 5);
    STEP_TOLD_ALL(hovering(boxes[0], COG_UI_IN, 5, 5));
    point_to(6, 5);
    for (int i = 0; i < 3; i++) STEP_TOLD_NONE(true);
    STEP_TOLD_ALL(hovering(boxes[0], COG_UI_DWELL, 6, 5));
    for (int i = 0; i < 5; i++) STEP_TOLD_NONE(true);
    // On another, the time counts anew.
    point_to(15, 5);
    STEP_TOLD_ALL(hovering(boxes[0], COG_UI_OUT, 15, 5), hovering(boxes[1], COG_UI_IN, 15, 5));
    for (int i = 0; i < 3; i++) STEP_TOLD_NONE(true);
    point_to(500, 5);
    STEP_TOLD_ALL(hovering(boxes[1], COG_UI_OUT, 500, 5));
    point_to(15, 5);
    STEP_TOLD_ALL(hovering(boxes[1], COG_UI_IN, 15, 5));
    for (int i = 0; i < 3; i++) STEP_TOLD_NONE(true);
    STEP_TOLD_ALL(hovering(boxes[1], COG_UI_DWELL, 15, 5));
}

POINTER_TEST(ui_tells_of_a_dwell_once_when_the_pointer_has_rested_on_a_target_for_the_dwell_time, dwelling)

// ---- a click on a button's label is the button's

static void clicking_a_label(void) {
    cog_entity root = make_ui();
    cog_ui_element shape = button(40, 50, 240, 100);
    shape.align_x = shape.align_y = COG_UI_CENTER;
    cog_entity play = element(root, shape);
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), "Play",
                                             &(cog_gfx_text_style){.size = 40});
    cog_entity label = element(play, (cog_ui_element){.text = text, .color = green, .flags = COG_UI_AUTO_SIZE});
    while (gfx_api->text_get_info(text).unwrapped_size.x == 0) CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    cog_rect label_box = ui_api->get_window_rect(ui, label);
    CHECK(label_box.w > 0 && label_box.h > 0);
    cog_vec2 centre = {label_box.x + label_box.w / 2, label_box.y + label_box.h / 2};
    CHECK(same_entity(play, ui_api->get_target_at(ui, centre)));
    click(centre.x, centre.y);
    STEP_TOLD(of_left(play, COG_UI_DOWN, centre.x, centre.y), of_left(play, COG_UI_UP, centre.x, centre.y),
              of_left(play, COG_UI_CLICK, centre.x, centre.y));
    // And ui_api->test_click clicks the button, its label in its middle.
    CHECK(ui_api->test_click(ui, play));
    STEP_TOLD(of_left(play, COG_UI_DOWN, 160, 100), of_left(play, COG_UI_UP, 160, 100),
              of_left(play, COG_UI_CLICK, 160, 100), of_left(play, COG_UI_DOUBLE_CLICK, 160, 100));
    gfx_api->text_destroy(text);
}

POINTER_TEST(ui_gives_a_click_on_a_buttons_label_to_the_button, clicking_a_label)

// ---- ui_api->test_click injects its move, press and release through the registry's platform, as a plugin in ui's
// place would

static void clicking_through_platform(void) {
    cog_entity root = make_ui();
    cog_entity target = element(root, button(0, 0, 40, 40));
    CHECK(platform_api->test_step());
    CHECK(ui_api->test_click(ui, target));
    CHECK_EQ_INT(1, TEST_PLATFORM_CALLS(test_mouse_move));
    CHECK_EQ_INT(1, TEST_PLATFORM_CALLS(test_mouse_button_down));
    CHECK_EQ_INT(1, TEST_PLATFORM_CALLS(test_mouse_button_up));
    STEP_TOLD(of_left(target, COG_UI_DOWN, 20, 20), of_left(target, COG_UI_UP, 20, 20),
              of_left(target, COG_UI_CLICK, 20, 20));
}

BODY(clicking_through_platform)

TEST_CHILD(clicks_through_a_counting_platform) {
    test_register_headless();
    cog_api_register(COG_PLATFORM_API, test_platform_calls_platform, nullptr);
    test_compose_stand_ins();
    run_ui(body_clicking_through_platform);
}

TEST(ui_api_test_click_injects_its_move_press_and_release_through_the_registry_s_platform) {
    struct test_child child;
    SPAWN(clicks_through_a_counting_platform, &child);
    check_child(&child);
}

// ---- ui_api->test_click on a covered button returns false and injects nothing, and ui_api->get_window_rect gives the
// visible box in window pixels

static void clicking_in_tests(void) {
    heard.text = "ui_api->test_click: entity";
    core_api->on_log(hear, nullptr);
    cog_entity root = make_ui();
    cog_entity covered = element(root, button(0, 0, 40, 40));
    cog_entity cover = element(root, panel(10, 10, 20, 20));
    // Under a camera of height 400, two to a pixel, cut by its parent.
    cog_entity side = element(scene_camera, (cog_ui_element){.width = 1280, .height = 400});
    cog_entity parent = element(side, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP,
                                                       .edges = {400, 100, 0, 0},
                                                       .width = 100,
                                                       .height = 100});
    cog_entity cut = element(parent, button(50, 20, 100, 40));
    CHECK(platform_api->test_step());
    cog_rect rect = ui_api->get_window_rect(ui, covered);
    CHECK_EQ_FLOAT(0, rect.x, 0);
    CHECK_EQ_FLOAT(40, rect.w, 0);
    CHECK(!ui_api->test_click(ui, covered));
    CHECK(strstr(core_api->get_last_error(), "ui_api->test_click"));
    STEP_TOLD_NONE(true);
    CHECK(!ui_api->is_pointer_taken(ui));
    destroy(cover);
    CHECK(platform_api->test_step());
    CHECK(ui_api->test_click(ui, covered));
    STEP_TOLD(of_left(covered, COG_UI_DOWN, 20, 20), of_left(covered, COG_UI_UP, 20, 20),
              of_left(covered, COG_UI_CLICK, 20, 20));

    // Nothing is laid out under a camera of height 400 but where the target's root is: the side root covers the
    // window too, in its own units.
    ((cog_camera *)ecs_api->entity_write(scene_world, scene_camera, scene_api->camera_component()))->height = 400;
    CHECK(platform_api->test_step());
    rect = ui_api->get_window_rect(ui, cut);
    // At (450, 120) to (500, 160) in units, cut at its parent's right: (225, 60) to (250, 80) in pixels.
    CHECK_EQ_FLOAT(225, rect.x, 0);
    CHECK_EQ_FLOAT(60, rect.y, 0);
    CHECK_EQ_FLOAT(25, rect.w, 0);
    CHECK_EQ_FLOAT(20, rect.h, 0);
    CHECK(ui_api->test_click(ui, cut));
    STEP_TOLD(of_left(cut, COG_UI_DOWN, 475, 140), of_left(cut, COG_UI_UP, 475, 140),
              of_left(cut, COG_UI_CLICK, 475, 140));
    // Wholly clipped away, out of sight.
    element_of(cut)->edges.left = 200;
    CHECK(platform_api->test_step());
    rect = ui_api->get_window_rect(ui, cut);
    CHECK(rect.w == 0 && rect.h == 0);
    CHECK(!ui_api->test_click(ui, cut));
    STEP_TOLD_ALL(hovering(cut, COG_UI_OUT, 475, 140));
    CHECK_EQ_UINT(2, heard.count);
    (void)root;
}

POINTER_TEST(ui_test_click_on_a_covered_button_returns_false_and_injects_nothing, clicking_in_tests)

// ---- two clicks in one update are two, and a tap leaves nothing hovered

static void tapping(void) {
    cog_entity boxes[1];
    place_boxes(make_ui(), 1, boxes);
    CHECK(platform_api->test_step());
    click(5, 5);
    click(5, 5);
    STEP_TOLD(of_left(boxes[0], COG_UI_DOWN, 5, 5), of_left(boxes[0], COG_UI_UP, 5, 5),
              of_left(boxes[0], COG_UI_CLICK, 5, 5), of_left(boxes[0], COG_UI_DOWN, 5, 5),
              of_left(boxes[0], COG_UI_UP, 5, 5), of_left(boxes[0], COG_UI_CLICK, 5, 5),
              of_left(boxes[0], COG_UI_DOUBLE_CLICK, 5, 5));
    // Each tap after the last click's double-click time.
    point_to(500, 150);
    for (int i = 0; i < 5; i++) CHECK(platform_api->test_step());

    // A tap in one update: clicked, never hovered.
    platform_api->test_touch_down(1, (cog_vec2){5, 5});
    platform_api->test_touch_up(1);
    STEP_TOLD_ALL(of_left(boxes[0], COG_UI_DOWN, 5, 5), of_left(boxes[0], COG_UI_UP, 5, 5),
                  of_left(boxes[0], COG_UI_CLICK, 5, 5));
    CHECK_EQ_UINT(0, ui_states_of(boxes[0]));
    CHECK(!ui_api->is_pointer_taken(ui));
    // In two, hovered until the finger lifts.
    for (int i = 0; i < 5; i++) CHECK(platform_api->test_step());
    platform_api->test_touch_down(2, (cog_vec2){6, 5});
    STEP_TOLD_ALL(of_left(boxes[0], COG_UI_DOWN, 6, 5), hovering(boxes[0], COG_UI_IN, 6, 5));
    CHECK_EQ_UINT(COG_UI_HOVERED | COG_UI_PRESSED, ui_states_of(boxes[0]));
    platform_api->test_touch_up(2);
    STEP_TOLD_ALL(of_left(boxes[0], COG_UI_UP, 6, 5), of_left(boxes[0], COG_UI_CLICK, 6, 5),
                  hovering(boxes[0], COG_UI_OUT, 6, 5));
    CHECK_EQ_UINT(0, ui_states_of(boxes[0]));
    STEP_TOLD_NONE(true);
    // Until the mouse moves again.
    point_to(4, 4);
    STEP_TOLD_ALL(hovering(boxes[0], COG_UI_IN, 4, 4));
}

POINTER_TEST(ui_takes_two_clicks_in_one_update_as_two_and_leaves_nothing_hovered_after_a_tap, tapping)

// ---- offset slides an element and what is inside it after layout, unrounded: its box, its transform, its clip and
// what the pointer hits

static cog_ui_box box_of(cog_entity entity) {
    const cog_ui_box *box = ecs_api->entity_read(scene_world, entity, ui_api->box_component());
    return box ? *box : (cog_ui_box){};
}

static void sliding(void) {
    cog_entity root = make_ui();
    cog_ui_element shape = button(100, 50, 40, 40);
    shape.color = green;
    shape.offset = (cog_vec2){30.5f, 10};
    cog_entity slid = element(root, shape);
    shape = button(0, 0, 10, 10);
    shape.color = red;
    cog_entity inside = element(slid, shape);
    // A child slid past its parent's right is cut there.
    cog_entity parent = element(root, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP,
                                                       .edges = {300, 50, 0, 0},
                                                       .width = 40,
                                                       .height = 40});
    shape = button(0, 0, 40, 40);
    shape.color = green;
    shape.offset = (cog_vec2){30, 0};
    cog_entity past = element(parent, shape);
    CHECK(step_until_sprite_ready(gfx_api->sprite_get("cog:sprites/white")));
    cog_rect rect = box_of(slid).rect;
    CHECK_EQ_FLOAT(130.5f, rect.x, 0);
    CHECK_EQ_FLOAT(60, rect.y, 0);
    CHECK_EQ_FLOAT(130.5f, box_of(inside).rect.x, 0);
    CHECK_EQ_FLOAT(60, box_of(inside).rect.y, 0);
    // Its transform at its sprite's centre, (150.5, 80), from its root's top left, +Y up.
    const cog_transform *transform = ecs_api->entity_read(scene_world, slid, scene_api->transform_component());
    CHECK_EQ_FLOAT(150.5f, transform->position.x, 0);
    CHECK_EQ_FLOAT(-80, transform->position.y, 0);
    CHECK_EQ_FLOAT(330, box_of(past).rect.x, 0);
    CHECK(ecs_api->entity_read(scene_world, past, scene_api->clip_component()));
    CHECK(same_entity(slid, ui_api->get_target_at(ui, (cog_vec2){155, 85})));
    CHECK(same_entity(inside, ui_api->get_target_at(ui, (cog_vec2){133, 63})));
    CHECK(!ui_api->get_target_at(ui, (cog_vec2){105, 55}).index);
    CHECK(same_entity(past, ui_api->get_target_at(ui, (cog_vec2){335, 60})));
    CHECK(!ui_api->get_target_at(ui, (cog_vec2){345, 60}).index);
    click(155, 85);
    STEP_TOLD(of_left(slid, COG_UI_DOWN, 155, 85), of_left(slid, COG_UI_UP, 155, 85),
              of_left(slid, COG_UI_CLICK, 155, 85));
}

BODY(sliding)

TEST_CHILD(ui_slides_by_offset) {
    test_compose_headless();
    run_ui(body_sliding);
}

TEST(ui_slides_an_element_by_its_offset_with_what_is_inside_it_in_its_box_transform_clip_and_hits) {
    struct test_child child;
    SPAWN(ui_slides_by_offset, &child);
    check_child(&child);
}

// ---- a still screen under a resting pointer and a held press stamps nothing and allocates nothing

// The version of component in entity's chunk, read through ecs's readers, the world's pending stamps landed.
static uint64_t version_of(cog_entity entity, cog_component component) {
    const cog_record *record = cog_world_record(ecs_api->world_head(scene_world, "test"), entity);
    return cog_table_find(record->table, component) == UINT32_MAX ? UINT64_MAX : cog_record_version(record, component);
}

static void staying_still(void) {
    cog_entity boxes[2];
    place_boxes(make_ui(), 2, boxes);
    ui_api->set_settings(ui, &(cog_ui_settings){.long_press_time = 0.5f, .dwell_time = 0.5f});
    CHECK(platform_api->test_step());
    press(COG_MOUSE_LEFT, 5, 5);
    for (int i = 0; i < 6; i++) CHECK(platform_api->test_step());
    uint64_t versions[2];
    for (int i = 0; i < 2; i++) versions[i] = version_of(boxes[i], ui_api->state_component());
    uint64_t allocated = ui_allocations();
    for (int i = 0; i < 4; i++) STEP_TOLD_NONE(true);
    for (int i = 0; i < 2; i++) CHECK_EQ_UINT(versions[i], version_of(boxes[i], ui_api->state_component()));
    CHECK_EQ_UINT(allocated, ui_allocations());
}

POINTER_TEST(ui_input_and_update_of_a_still_screen_under_a_resting_pointer_stamp_nothing, staying_still)

// ---- drags
// Go's drag tests at 6986f91c (libs/ui/hold_test.go, and the drags of longpress_test.go and hover_test.go), each named
// where it is ported. Throughout: a drag's interactions carry no press position, which the game keeps from its
// COG_UI_DOWN; a target gone or disabled cancels its hold in cog, so Go's drag carrying on with the last rectangle of
// an element gone, TestADragThatOutlivesItsElementCarriesOnWithTheLastRectangleItHad, and the "gone" case of
// TestWhetherAButtonDragsIsSettledAsItIsPressed are a cancel; and with one window, TestADragFollowsThePointerOfItsWindow
// has nothing to port.

// The left button's drag interaction of kind on entity, the pointer at x, y, moved by moved_x, moved_y, over over.
static want dragging(cog_entity entity, cog_ui_interaction_kind kind, float x, float y, float moved_x, float moved_y,
                     cog_entity over) {
    return (want){entity, kind, COG_MOUSE_LEFT, x, y, moved_x, moved_y, over};
}

// Go's placeDraggables: place_boxes', the boxes COG_UI_DRAGGABLE in place of COG_UI_TARGET, which it implies.
static void place_draggables(cog_entity root, uint32_t count, cog_entity *boxes) {
    place_boxes(root, count, boxes);
    for (uint32_t i = 0; i < count; i++)
        element_of(boxes[i])->flags = (element_of(boxes[i])->flags & ~(uint32_t)COG_UI_TARGET) | COG_UI_DRAGGABLE;
}

// Go's TestADragIsToldOfInEveryUpdateFromThatItBeginsInToThatBeforeItsRelease, TestADragThatNoUpdateEndsWithBeginsAndEnds
// and TestADraggableElementReleasedWithinTheThresholdIsClicked: outside the window the pointer is over nothing.

static void dragging_each_update(void) {
    cog_entity boxes[3];
    place_draggables(make_ui(), 3, boxes);
    CHECK(platform_api->test_step());
    press(COG_MOUSE_LEFT, 5, 5);
    STEP_TOLD(of_left(boxes[0], COG_UI_DOWN, 5, 5));
    // Four points are no drag.
    point_to(9, 5);
    STEP_TOLD_NONE(false);
    // Moves are handled together, and the movement is all since the press.
    point_to(12, 5);
    point_to(15, 7);
    STEP_TOLD(dragging(boxes[0], COG_UI_DRAG_START, 15, 7, 0, 0, boxes[1]),
              dragging(boxes[0], COG_UI_DRAG, 15, 7, 10, 2, boxes[1]));
    STEP_TOLD(dragging(boxes[0], COG_UI_DRAG, 15, 7, 0, 0, boxes[1]));
    // Back where it was pressed it is a drag still, over the dragged box, and outside the window too, over nothing.
    point_to(6, 5);
    STEP_TOLD(dragging(boxes[0], COG_UI_DRAG, 6, 5, -9, -2, boxes[0]));
    point_to(-10, 5);
    STEP_TOLD(dragging(boxes[0], COG_UI_DRAG, -10, 5, -16, 0, (cog_entity){}));
    release(COG_MOUSE_LEFT, 6, 6);
    STEP_TOLD(dragging(boxes[0], COG_UI_DRAG_END, 6, 6, 16, 1, boxes[0]), of_left(boxes[0], COG_UI_UP, 6, 6));
    STEP_TOLD_NONE(false);

    // Released past the threshold in the update of its press, as a flick is, it begins and ends.
    for (int i = 0; i < 5; i++) CHECK(platform_api->test_step());
    press(COG_MOUSE_LEFT, 5, 5);
    release(COG_MOUSE_LEFT, 25, 5);
    STEP_TOLD(of_left(boxes[0], COG_UI_DOWN, 5, 5), dragging(boxes[0], COG_UI_DRAG_START, 25, 5, 0, 0, boxes[2]),
              dragging(boxes[0], COG_UI_DRAG_END, 25, 5, 20, 0, boxes[2]), of_left(boxes[0], COG_UI_UP, 25, 5));

    // Released within the threshold, it is clicked.
    for (int i = 0; i < 5; i++) CHECK(platform_api->test_step());
    press(COG_MOUSE_LEFT, 2, 2);
    release(COG_MOUSE_LEFT, 6, 2);
    STEP_TOLD(of_left(boxes[0], COG_UI_DOWN, 2, 2), of_left(boxes[0], COG_UI_UP, 6, 2),
              of_left(boxes[0], COG_UI_CLICK, 6, 2));
}

POINTER_TEST(ui_tells_of_a_drag_in_every_update_from_its_start_to_its_release, dragging_each_update)

// Go's TestOnlyTheHoldingElementDragsAndOnlyOneThatIsDraggable: what is inside a draggable target and no target, a
// colour panel here, gives it its press and its drag, and a target inside it that is not draggable drags nothing.

static void dragging_only_the_holder(void) {
    cog_entity root = make_ui();
    cog_ui_element shape = button(0, 0, 100, 100);
    shape.flags |= COG_UI_DRAGGABLE;
    cog_entity draggable = element(root, shape);
    cog_entity inside = element(draggable, button(0, 0, 10, 10));
    element(draggable, panel(20, 0, 10, 10));
    CHECK(platform_api->test_step());
    press(COG_MOUSE_LEFT, 5, 5);
    STEP_TOLD(of_left(inside, COG_UI_DOWN, 5, 5));
    point_to(55, 5);
    STEP_TOLD_NONE(false);
    release(COG_MOUSE_LEFT, 55, 5);
    STEP_TOLD(of_left(inside, COG_UI_UP, 55, 5));

    press(COG_MOUSE_LEFT, 25, 5);
    STEP_TOLD(of_left(draggable, COG_UI_DOWN, 25, 5));
    point_to(75, 5);
    STEP_TOLD(dragging(draggable, COG_UI_DRAG_START, 75, 5, 0, 0, draggable),
              dragging(draggable, COG_UI_DRAG, 75, 5, 50, 0, draggable));
}

POINTER_TEST(ui_drags_only_the_holding_target_and_only_one_that_is_draggable, dragging_only_the_holder)

// Go's TestEachButtonDragsOnItsOwn: each told of its own movement, the first pressed first.

static void dragging_each_button(void) {
    cog_entity boxes[2];
    place_draggables(make_ui(), 2, boxes);
    CHECK(platform_api->test_step());
    press(COG_MOUSE_RIGHT, 8, 5);
    press(COG_MOUSE_MIDDLE, 12, 5);
    CHECK(platform_api->test_step());
    point_to(13, 5);
    STEP_TOLD(((want){boxes[0], COG_UI_DRAG_START, COG_MOUSE_RIGHT, 13, 5, 0, 0, boxes[1]}),
              ((want){boxes[0], COG_UI_DRAG, COG_MOUSE_RIGHT, 13, 5, 5, 0, boxes[1]}));
    point_to(25, 5);
    STEP_TOLD(((want){boxes[0], COG_UI_DRAG, COG_MOUSE_RIGHT, 25, 5, 12, 0, {}}),
              ((want){boxes[1], COG_UI_DRAG_START, COG_MOUSE_MIDDLE, 25, 5, 0, 0, {}}),
              ((want){boxes[1], COG_UI_DRAG, COG_MOUSE_MIDDLE, 25, 5, 13, 0, {}}));
}

POINTER_TEST(ui_drags_each_button_on_its_own, dragging_each_button)

// Go's TestADragIsToldOfInTheUnitsOfTheScreen: the threshold in window pixels, what is told in the root's units, under
// a camera of height 100, two pixels to a unit. Changed: a root is the camera's child in cog, so a camera that moves
// moves its roots with it, and the drag goes on in their units as before.

static void dragging_in_units(void) {
    cog_entity boxes[1];
    place_draggables(make_ui(), 1, boxes);
    ((cog_camera *)ecs_api->entity_write(scene_world, scene_camera, scene_api->camera_component()))->height = 100;
    CHECK(platform_api->test_step());
    press(COG_MOUSE_LEFT, 4, 4);
    STEP_TOLD(of_left(boxes[0], COG_UI_DOWN, 2, 2));
    point_to(8, 4);
    STEP_TOLD_NONE(false);
    point_to(14, 4);
    STEP_TOLD(dragging(boxes[0], COG_UI_DRAG_START, 7, 2, 0, 0, boxes[0]),
              dragging(boxes[0], COG_UI_DRAG, 7, 2, 5, 0, boxes[0]));
    ((cog_transform *)ecs_api->entity_write(scene_world, scene_camera, scene_api->transform_component()))->position.x = 100;
    point_to(16, 4);
    STEP_TOLD(dragging(boxes[0], COG_UI_DRAG, 8, 2, 1, 0, boxes[0]));
}

POINTER_TEST(ui_tells_of_a_drag_in_its_roots_units, dragging_in_units)

// Go's TestADragsDropTargetIsTheTargetUnderThePointer: a disabled target, what is none, nothing, what is laid out under
// the pointer, and what lies beneath one that lets the pointer through.

static cog_entity last_over(void) {
    return told_count ? told[told_count - 1].over : (cog_entity){};
}

static void dropping(void) {
    cog_entity root = make_ui();
    cog_entity boxes[1];
    place_draggables(root, 1, boxes);
    cog_ui_element shape = button(20, 0, 10, 10);
    shape.states = COG_UI_DISABLED;
    cog_entity disabled = element(root, shape);
    element(root, panel(30, 0, 10, 10));
    CHECK(platform_api->test_step());
    press(COG_MOUSE_LEFT, 5, 5);
    CHECK(platform_api->test_step());
    point_to(25, 5);
    CHECK(platform_api->test_step());
    CHECK(same_entity(disabled, last_over()));
    point_to(35, 5);
    CHECK(platform_api->test_step());
    CHECK(!last_over().index);
    point_to(500, 5);
    CHECK(platform_api->test_step());
    CHECK(!last_over().index);
    // Laid out by an update, it is under the pointer in the next.
    cog_entity above = element(root, button(20, 0, 10, 10));
    point_to(25, 5);
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    CHECK(same_entity(above, last_over()));
    element_of(above)->flags |= COG_UI_PASS_POINTER;
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    CHECK(same_entity(disabled, last_over()));
}

POINTER_TEST(ui_gives_a_drag_the_target_under_the_pointer_as_its_drop_target, dropping)

// Go's TestWhetherAButtonDragsIsSettledAsItIsPressed, its cases cog has: no longer draggable, and moved from under the
// pointer; and pressed while it was not draggable, it never drags.

static void settling_at_the_press(void) {
    cog_entity boxes[1];
    place_draggables(make_ui(), 1, boxes);
    CHECK(platform_api->test_step());
    press(COG_MOUSE_LEFT, 5, 5);
    CHECK(platform_api->test_step());
    // A target still, as COG_UI_DRAGGABLE made it.
    element_of(boxes[0])->flags = (element_of(boxes[0])->flags & ~(uint32_t)COG_UI_DRAGGABLE) | COG_UI_TARGET;
    point_to(20, 5);
    STEP_TOLD(dragging(boxes[0], COG_UI_DRAG_START, 20, 5, 0, 0, (cog_entity){}), dragging(boxes[0], COG_UI_DRAG, 20, 5, 15, 0, (cog_entity){}));
    release(COG_MOUSE_LEFT, 20, 5);
    STEP_TOLD(dragging(boxes[0], COG_UI_DRAG_END, 20, 5, 0, 0, (cog_entity){}), of_left(boxes[0], COG_UI_UP, 20, 5));

    press(COG_MOUSE_LEFT, 5, 5);
    CHECK(platform_api->test_step());
    element_of(boxes[0])->flags |= COG_UI_DRAGGABLE;
    CHECK(platform_api->test_step());
    point_to(20, 5);
    STEP_TOLD_NONE(false);
    release(COG_MOUSE_LEFT, 20, 5);
    STEP_TOLD(of_left(boxes[0], COG_UI_UP, 20, 5));

    press(COG_MOUSE_LEFT, 5, 5);
    CHECK(platform_api->test_step());
    element_of(boxes[0])->edges.left = 100;
    CHECK(platform_api->test_step());
    point_to(20, 5);
    STEP_TOLD(dragging(boxes[0], COG_UI_DRAG_START, 20, 5, 0, 0, (cog_entity){}), dragging(boxes[0], COG_UI_DRAG, 20, 5, 15, 0, (cog_entity){}));
}

POINTER_TEST(ui_settles_whether_a_hold_drags_as_it_is_pressed, settling_at_the_press)

// Go's TestTheDragThresholdIsSet: 2 points, and 0 for 4.

static void setting_the_threshold(void) {
    cog_entity boxes[1];
    place_draggables(make_ui(), 1, boxes);
    ui_api->set_settings(ui, &(cog_ui_settings){.drag_threshold = 2});
    CHECK(platform_api->test_step());
    press(COG_MOUSE_LEFT, 5, 5);
    CHECK(platform_api->test_step());
    point_to(7, 5);
    STEP_TOLD_NONE(false);
    point_to(5, 7.1f);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(2, told_count);

    ui_api->set_settings(ui, &(cog_ui_settings){});
    release(COG_MOUSE_LEFT, 5, 5);
    press(COG_MOUSE_LEFT, 5, 5);
    CHECK(platform_api->test_step());
    point_to(5, 8.9f);
    STEP_TOLD_NONE(false);
}

POINTER_TEST(ui_starts_a_drag_past_the_drag_threshold_set, setting_the_threshold)

// Go's TestALostHoldEndsWithOneCancel, dragged and not, its cases cog has: the release made up as the window's focus is
// lost, and the element disabled.

static void losing_drags(void) {
    cog_entity boxes[2];
    place_draggables(make_ui(), 2, boxes);
    CHECK(platform_api->test_step());
    for (int lose_focus = 0; lose_focus < 2; lose_focus++) {
        for (int dragged = 0; dragged < 2; dragged++) {
            float x = dragged ? 15 : 6;
            press(COG_MOUSE_RIGHT, 5, 5);
            CHECK(platform_api->test_step());
            point_to(x, 5);
            CHECK(platform_api->test_step());
            if (lose_focus) {
                platform_api->test_window_focus(false);
            } else {
                element_of(boxes[0])->states = COG_UI_DISABLED;
                CHECK(platform_api->test_step());
            }
            STEP_TOLD(of_right(boxes[0], COG_UI_CANCEL, x, 5));
            platform_api->test_window_focus(true);
            element_of(boxes[0])->states = 0;
            release(COG_MOUSE_RIGHT, 5, 5);
            STEP_TOLD_NONE(false);
        }
    }
}

POINTER_TEST(ui_ends_a_lost_drag_with_one_cancel, losing_drags)

// Go's TestADragIsNoPartOfADoubleClick: the drag after a click ends with its up, and the click after it is a first.

static void dragging_between_clicks(void) {
    cog_entity boxes[1];
    place_draggables(make_ui(), 1, boxes);
    CHECK(platform_api->test_step());
    point_to(2, 5);
    CHECK(platform_api->test_step());
    click(2, 5);
    press(COG_MOUSE_LEFT, 2, 5);
    release(COG_MOUSE_LEFT, 8, 5);
    STEP_TOLD(of_left(boxes[0], COG_UI_DOWN, 2, 5), of_left(boxes[0], COG_UI_UP, 2, 5),
              of_left(boxes[0], COG_UI_CLICK, 2, 5), of_left(boxes[0], COG_UI_DOWN, 2, 5),
              dragging(boxes[0], COG_UI_DRAG_START, 8, 5, 0, 0, boxes[0]),
              dragging(boxes[0], COG_UI_DRAG_END, 8, 5, 6, 0, boxes[0]), of_left(boxes[0], COG_UI_UP, 8, 5));
    click(2, 5);
    STEP_TOLD(of_left(boxes[0], COG_UI_DOWN, 2, 5), of_left(boxes[0], COG_UI_UP, 2, 5),
              of_left(boxes[0], COG_UI_CLICK, 2, 5));
}

POINTER_TEST(ui_takes_no_drag_as_part_of_a_double_click, dragging_between_clicks)

// Go's TestALongPressMovedPastTheThresholdDragsADraggableTarget, the drag going on as one of
// TestAHoldKeptStillForTheLongPressTimeIsALongPressAndNoClick, and TestAButtonHeldOnAnElementLeavesWhatIsHoveredToThePointer
// with its drag: what is dragged over is hovered, told before the drag.

static void dragging_after_a_long_press(void) {
    cog_entity boxes[3];
    place_draggables(make_ui(), 3, boxes);
    ui_api->set_settings(ui, &(cog_ui_settings){.long_press_time = 0.5f});
    CHECK(platform_api->test_step());
    press(COG_MOUSE_LEFT, 5, 5);
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
    STEP_TOLD(of_left(boxes[0], COG_UI_LONG_PRESS, 5, 5));
    point_to(15, 5);
    STEP_TOLD_ALL(hovering(boxes[0], COG_UI_OUT, 15, 5), hovering(boxes[1], COG_UI_IN, 15, 5),
                  dragging(boxes[0], COG_UI_DRAG_START, 15, 5, 0, 0, boxes[1]),
                  dragging(boxes[0], COG_UI_DRAG, 15, 5, 10, 0, boxes[1]));
    for (int i = 0; i < 5; i++) STEP_TOLD(dragging(boxes[0], COG_UI_DRAG, 15, 5, 0, 0, boxes[1]));
    release(COG_MOUSE_LEFT, 25, 5);
    STEP_TOLD(dragging(boxes[0], COG_UI_DRAG_END, 25, 5, 10, 0, boxes[2]), of_left(boxes[0], COG_UI_UP, 25, 5));
}

POINTER_TEST(ui_drags_a_draggable_target_moved_past_the_threshold_after_a_long_press, dragging_after_a_long_press)

// ---- cameras and free roots
// Go's cameras are its trees' screens, tried topmost down; cog's are its cameras, and a free root, a panel in the 3D
// world, is hit where the camera's ray meets its plane.

// A perspective camera at z 10 looking down -Z, of order, drawing onto what the scene's own camera drew, on layers.
static cog_entity perspective_camera(int32_t order, uint32_t layers) {
    const cog_transform transform = {{0, 0, 10}, cog_quat_identity(), {1, 1, 1}};
    const cog_camera camera = {
        .projection = COG_CAMERA_PERSPECTIVE, .order = order, .layers = layers, .keep_color = true};
    return node_with((cog_entity){}, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                     (const void *const[]){&transform, &camera}, 2);
}

// A free root, a target 200 by 100 showing a colour, centred at position, turned by turn about Y, a hundredth of a world
// unit to a unit, drawn on layers.
static cog_entity panel_in_3d(cog_vec3 position, float turn, uint32_t layers) {
    cog_ui_element shape = {.width = 200, .height = 100, .color = green, .flags = COG_UI_TARGET};
    const cog_transform transform = {position, cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, turn),
                                     {0.01f, 0.01f, 0.01f}};
    const cog_visibility visibility = {.visible = true, .layers = layers};
    return node_with((cog_entity){},
                     (const cog_component[]){ui_api->element_component(), scene_api->transform_component(),
                                             scene_api->visibility_component()},
                     (const void *const[]){&shape, &transform, &visibility}, 3);
}

// Whether the last update told of a press, release and click on entity, each at x, y within a thousandth, and nothing
// else but the pointer's arriving and leaving.
static bool clicked_near(cog_entity entity, float x, float y) {
    uint32_t count = 0;
    for (uint32_t i = 0; i < told_count; i++) {
        if (is_hovering(told[i].kind)) continue;
        if (!same_entity(told[i].entity, entity) || told[i].kind != (uint8_t)count++ ||
            fabsf(told[i].position.x - x) > 1e-3f || fabsf(told[i].position.y - y) > 1e-3f) {
            printf("told of %u kind %u at (%g, %g)\n", told[i].entity.index, told[i].kind,
                   (double)told[i].position.x, (double)told[i].position.y);
            return false;
        }
    }
    return count == 3;
}

static void clicking_in_3d(void) {
    cog_entity root = make_ui();
    cog_entity camera = perspective_camera(1, 2);
    // Turned, so it is foreshortened.
    cog_entity panel = panel_in_3d((cog_vec3){0, 0, 0}, 0.4f, 2);
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    // At its centre's projected position, the click is at its centre.
    cog_vec2 centre;
    CHECK(scene_api->camera_get_target_pixel(scene, camera, (cog_vec3){0, 0, 0}, &centre));
    CHECK(same_entity(panel, ui_api->get_target_at(ui, centre)));
    click(centre.x, centre.y);
    CHECK(platform_api->test_step());
    CHECK(clicked_near(panel, 100, 50));
    // At its top left corner's, a hair inside, the click is there.
    cog_vec2 corner;
    cog_vec3 top_left = cog_mat4_transform_point(scene_api->entity_world_transform(scene_world, panel),
                                                 (cog_vec3){-99.9f, 49.9f, 0});
    CHECK(scene_api->camera_get_target_pixel(scene, camera, top_left, &corner));
    for (int i = 0; i < 5; i++) CHECK(platform_api->test_step());
    click(corner.x, corner.y);
    CHECK(platform_api->test_step());
    CHECK(clicked_near(panel, 0.1f, 0.1f));
    // Its window rectangle holds both, and ui_api->test_click clicks it.
    cog_rect rect = ui_api->get_window_rect(ui, panel);
    CHECK(rect.x <= corner.x && rect.y <= corner.y && rect.x + rect.w > centre.x && rect.y + rect.h > centre.y);
    CHECK(ui_api->test_click(ui, panel));
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(COG_UI_CLICK, told[told_count - 1].kind);
    // Past its corner, nothing.
    CHECK(!ui_api->get_target_at(ui, (cog_vec2){corner.x - 2, corner.y - 2}).index);

    // The nearer of two is hit, though earlier in the tree.
    cog_entity nearer = panel;
    cog_entity farther = panel_in_3d((cog_vec3){0, 0, -1}, 0, 2);
    CHECK(platform_api->test_step());
    CHECK(same_entity(nearer, ui_api->get_target_at(ui, centre)));
    ((cog_transform *)ecs_api->entity_write(scene_world, farther, scene_api->transform_component()))->position.z = 1;
    CHECK(same_entity(farther, ui_api->get_target_at(ui, centre)));
    destroy(farther);
    CHECK(platform_api->test_step());

    // Cameras are tried topmost down: a target under the scene's own camera, of order 0, lies beneath the panel's,
    // until the panel's camera draws first.
    cog_entity beneath = element(root, button(0, 0, target_width, target_height));
    CHECK(platform_api->test_step());
    CHECK(same_entity(panel, ui_api->get_target_at(ui, centre)));
    ((cog_camera *)ecs_api->entity_write(scene_world, camera, scene_api->camera_component()))->order = -1;
    CHECK(platform_api->test_step());
    CHECK(same_entity(beneath, ui_api->get_target_at(ui, centre)));
    destroy(beneath);
    // In sight, it keeps focus.
    element_of(panel)->flags |= COG_UI_FOCUSABLE;
    ui_api->focus(ui, panel);
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    CHECK(same_entity(panel, ui_api->get_focus(ui)));
    // A camera whose layers do not show the panel gives it no pointer and no focus, nor does one drawing into a
    // texture.
    ((cog_camera *)ecs_api->entity_write(scene_world, camera, scene_api->camera_component()))->layers = 4;
    CHECK(platform_api->test_step());
    CHECK(!ui_api->get_target_at(ui, centre).index);
    CHECK(!ui_api->get_window_rect(ui, panel).w);
    CHECK(!ui_api->get_focus(ui).index);
    cog_gfx_texture texture = gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .size = {64, 64}, .render_target = true});
    cog_camera *drawn = ecs_api->entity_write(scene_world, camera, scene_api->camera_component());
    drawn->layers = 2;
    drawn->target = texture;
    CHECK(platform_api->test_step());
    CHECK(!ui_api->get_target_at(ui, centre).index);
    ((cog_camera *)ecs_api->entity_write(scene_world, camera, scene_api->camera_component()))->target = (cog_gfx_texture){};
    gfx_api->texture_destroy(texture);
}

POINTER_TEST(ui_takes_a_click_and_keeps_focus_on_a_panel_in_3d_at_its_projected_position, clicking_in_3d)

// ---- the cursor
// Go's cursorshape_test.go, its cases cog has: cog's shapes are platform's, and an element takes its own with
// COG_UI_OWN_CURSOR, in place of Go's Maybe; with one window and no lock, Go's leaving and locking are left out; and
// cog's bare container lets the pointer through, so the one around the first boxes shows a colour.

// The game's own shape, which ui gives back.
static const cog_cursor game_cursor = COG_CURSOR_NOT_ALLOWED;

// element with its own cursor, shape.
static cog_ui_element with_cursor(cog_ui_element element, cog_cursor shape) {
    element.flags |= COG_UI_OWN_CURSOR;
    element.cursor = (uint8_t)shape;
    return element;
}

// Go's TestTheCursorsShapeIsThatOfTheTopmostElementUnderThePointer.

static void shaping_the_cursor(void) {
    cog_entity root = make_ui();
    platform_api->set_cursor(game_cursor);
    cog_ui_element around = with_cursor(panel(0, 0, 100, 10), COG_CURSOR_MOVE);
    cog_entity outer = element(root, around);
    // Inherited, its own, and the arrow as its own.
    element(outer, button(0, 0, 10, 10));
    element(outer, with_cursor(button(10, 0, 10, 10), COG_CURSOR_TEXT));
    element(outer, with_cursor(button(20, 0, 10, 10), COG_CURSOR_ARROW));
    cog_ui_element disabled = {.flags = COG_UI_LEFT | COG_UI_TOP,
                               .edges = {30, 0, 0, 0},
                               .width = 10,
                               .height = 10,
                               .states = COG_UI_DISABLED};
    element(element(element(outer, disabled), (cog_ui_element){.width = 10, .height = 10}), button(0, 0, 10, 10));
    // A floating one takes its anchor's.
    cog_ui_element floating = button(10, 0, 10, 10);
    floating.flags |= COG_UI_FLOATING;
    element(element(outer, button(40, 0, 10, 10)), floating);
    element(root, button(100, 0, 10, 10));
    // One beneath gives none where what lies over it has none.
    element(root, with_cursor(button(110, 0, 10, 10), COG_CURSOR_WAIT));
    element(root, button(110, 0, 10, 10));
    element(root, with_cursor(button(120, 0, 10, 10), COG_CURSOR_WAIT));
    cog_ui_element passing = with_cursor(button(120, 0, 10, 10), COG_CURSOR_CROSSHAIR);
    passing.flags |= COG_UI_PASS_POINTER;
    element(root, passing);
    const struct {
        float x;
        cog_cursor want;
    } cases[] = {
        {5, COG_CURSOR_MOVE},   {15, COG_CURSOR_TEXT},   {25, COG_CURSOR_ARROW}, {35, COG_CURSOR_MOVE},
        {45, COG_CURSOR_MOVE},  {55, COG_CURSOR_MOVE},   {95, COG_CURSOR_MOVE},  {105, game_cursor},
        {115, game_cursor},     {125, COG_CURSOR_WAIT},  {200, game_cursor},
    };
    for (uint32_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        point_to(cases[i].x, 5);
        CHECK(platform_api->test_step());
        if (platform_api->get_cursor() != cases[i].want) printf("at %g: %d\n", (double)cases[i].x, platform_api->get_cursor());
        CHECK_EQ_INT(cases[i].want, platform_api->get_cursor());
    }
}

POINTER_TEST(ui_gives_the_cursor_the_shape_of_the_topmost_element_under_the_pointer, shaping_the_cursor)

// Go's TestWhileAButtonIsHeldTheCursorsShapeIsItsHolders and TestTheCursorsShapeIsFoundInTheTreesGiven: a holder's
// shape as laid out now. Changed: a holder gone loses its hold in cog, so Go's shape it last had, and
// TestAHoldersShapeIsKnownFromItsPress, are left out.

static void holding_the_cursor(void) {
    cog_entity root = make_ui();
    platform_api->set_cursor(game_cursor);
    cog_entity row = element(root, with_cursor((cog_ui_element){.width = 10, .height = 10}, COG_CURSOR_MOVE));
    element(row, button(0, 0, 10, 10));
    element(root, with_cursor(button(10, 0, 10, 10), COG_CURSOR_TEXT));
    element(root, button(20, 0, 10, 10));
    CHECK(platform_api->test_step());
    press(COG_MOUSE_LEFT, 5, 5);
    point_to(15, 5);
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_CURSOR_MOVE, platform_api->get_cursor());
    // Of the first pressed of two.
    press(COG_MOUSE_RIGHT, 15, 5);
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_CURSOR_MOVE, platform_api->get_cursor());
    // As it is laid out now.
    element_of(row)->cursor = COG_CURSOR_WAIT;
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_CURSOR_WAIT, platform_api->get_cursor());
    release(COG_MOUSE_LEFT, 15, 5);
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_CURSOR_TEXT, platform_api->get_cursor());
    // A holder with none has none, whatever the pointer is over.
    release(COG_MOUSE_RIGHT, 15, 5);
    press(COG_MOUSE_LEFT, 25, 5);
    point_to(15, 5);
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(game_cursor, platform_api->get_cursor());
    release(COG_MOUSE_LEFT, 15, 5);
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_CURSOR_TEXT, platform_api->get_cursor());
}

POINTER_TEST(ui_gives_the_cursor_the_holders_shape_while_a_button_is_held, holding_the_cursor)

// ---- hovering a field shows the text shape and leaving gives the game's back, the one it set last
// A text field's own shape comes with the field; here an element whose own is the text shape stands for one.

static void restoring_the_cursor(void) {
    heard.text = "cursor 99 is no cog_cursor";
    core_api->on_log(hear, nullptr);
    cog_entity root = make_ui();
    platform_api->set_cursor(COG_CURSOR_CROSSHAIR);
    cog_entity field = element(root, with_cursor(button(0, 0, 100, 20), COG_CURSOR_TEXT));
    element(root, with_cursor(button(0, 30, 10, 10), (cog_cursor)99));
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_CURSOR_CROSSHAIR, platform_api->get_cursor());
    point_to(50, 10);
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_CURSOR_TEXT, platform_api->get_cursor());
    CHECK_EQ_UINT(1, heard.count);
    point_to(300, 100);
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_CURSOR_CROSSHAIR, platform_api->get_cursor());
    // A shape that is no cog_cursor is none of its own.
    point_to(5, 35);
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_CURSOR_CROSSHAIR, platform_api->get_cursor());
    // The game's shape set while ui shows its own is the one given back.
    point_to(50, 10);
    CHECK(platform_api->test_step());
    platform_api->set_cursor(COG_CURSOR_HAND);
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_CURSOR_TEXT, platform_api->get_cursor());
    point_to(300, 100);
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_CURSOR_HAND, platform_api->get_cursor());
    // A tap leaves, and destroying the ui gives the game's back too.
    platform_api->test_touch_down(1, (cog_vec2){50, 10});
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_CURSOR_TEXT, platform_api->get_cursor());
    platform_api->test_touch_up(1);
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_CURSOR_HAND, platform_api->get_cursor());
    point_to(51, 10);
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_CURSOR_TEXT, platform_api->get_cursor());
    ui_api->destroy(ui);
    ui = (cog_ui){};
    CHECK_EQ_INT(COG_CURSOR_HAND, platform_api->get_cursor());
    (void)field;
}

POINTER_TEST(ui_shows_a_fields_text_shape_while_hovered_and_gives_the_games_back_as_it_leaves, restoring_the_cursor)

// ---- what an offset slides, drawn on builtin gfx's device

#include "scene/builtin/offscreen.h"

static void reading_what_slid(void) {
    sliding();
    CHECK(start_probing());
    PROBE({155, 85, GREEN}, {133, 63, RED}, {105, 55, BLACK}, {335, 60, GREEN}, {345, 60, BLACK});
}

BODY(reading_what_slid)

TEST_CHILD(ui_reads_what_slid) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_ui(body_reading_what_slid);
}

TEST(ui_draws_an_element_with_what_is_inside_it_slid_by_its_offset) {
    struct test_child child;
    SPAWN_DRAWN(ui_reads_what_slid, &child);
    check_child(&child);
}
