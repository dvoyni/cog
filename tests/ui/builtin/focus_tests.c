// Focus (api.md, ui; architecture.md, UI, Focus), each in a child stepping a headless cog_test_run of a 640 by 200
// target under an orthographic camera of one unit a pixel, eight steps a second unless a test says otherwise, one update
// each, whose update takes the input, keeps its interactions, lets the game react where a test gives it a reaction, and
// lays the tree out: ui_api->focus and what it tells, directions, named neighbours, next and previous, the press action,
// clicks moving focus, focus passing on from what goes, the bindings with the gamepads' repeats and the system's, the
// focused look, and ui_api->is_navigation_taken.
//
// Go's focus and navigation tests at 6986f91c (libs/ui/focus_test.go and navigationaction_test.go, and the plugin's
// plugins/ui/focus_test.go for the bindings) are each named where they are ported, with where cog changed. Throughout:
// cog has no IDs, so an element is its entity and interactions carry no rectangle; it has one window, with no pointer
// entering or leaving it and no lock, so Go's tests of windows, of trees in several, of a minimized one and of a locked
// pointer are left out; the game's ui_api->focus acts at once, where Go met requests as a layout settled; an action is
// pressed by its default keys, the ordered events keeping their order, or by a gamepad, read once an update; and Go's
// updates of 100 ms are 125 ms here, exact in a float.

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

// What the game does between ui_api->input and ui_api->update, where a test gives it something to do.
static void (*react)(void);

static void update_ui(void *) {
    ui_api->input(ui);
    uint32_t count;
    const cog_ui_interaction *interactions = ui_api->get_interactions(ui, &count);
    told_count = count < 64 ? count : 64;
    if (told_count) memcpy(told, interactions, told_count * sizeof *told);
    if (react) react();
    ui_api->update(ui);
}

// Seconds a step, which a test may set before it runs.
static float step_time = 0.125f;

// Runs body, a step of step_time each, an update a step.
static void run_ui(cog_test_fn body) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {target_width, target_height},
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

static const cog_transform at_origin = {{0, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}};

// An orthographic camera of camera's, drawing into the target unless it says otherwise.
static cog_entity camera_of(cog_camera camera) {
    camera.projection = COG_CAMERA_ORTHOGRAPHIC;
    return node_with((cog_entity){}, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                     (const void *const[]){&at_origin, &camera}, 2);
}

// A root as large as camera's viewport under it, which shows nothing.
static cog_entity root_under(cog_entity camera, float width, float height) {
    return element(camera, (cog_ui_element){.width = width, .height = height});
}

// The scene and its ui under an orthographic camera at the origin of one unit a pixel, with a root as large as the
// target, which shows nothing and so takes no pointer: a root's space is the window's.
static cog_entity make_ui(void) {
    scene_world = ecs_api->world_create();
    scene = scene_api->create(scene_world);
    ui = ui_api->create(scene);
    platform_api->set_update_rate(1 / step_time, 0);
    platform_api->on_update(update_ui, nullptr);
    platform_api->on_render(draw_scene, nullptr);
    scene_camera = camera_of((cog_camera){.clear_color = {0, 0, 0, 255}});
    return root_under(scene_camera, target_width, target_height);
}

static cog_ui_element *element_of(cog_entity entity) {
    return ecs_api->entity_write(scene_world, entity, ui_api->element_component());
}

static const cog_color grey = {100, 100, 100, 255};

// Go's declareFocusable: a focusable grey colour panel placed by its left and top edges at x, y, of width by height.
static cog_ui_element focusable(float x, float y, float width, float height) {
    return (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP | COG_UI_FOCUSABLE,
                            .edges = {x, y, 0, 0},
                            .width = width,
                            .height = height,
                            .color = grey};
}

// Go's placeFocusableBoxes: count focusable boxes of 10 by 10 side by side from the root's top left, into boxes.
static void place_boxes(cog_entity root, uint32_t count, cog_entity *boxes) {
    for (uint32_t i = 0; i < count; i++) boxes[i] = element(root, focusable((float)i * 10, 0, 10, 10));
}

static void destroy(cog_entity entity) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_destroy_entities(buffer, &entity, 1);
    drain(scene_world, buffer);
}

// Gives entity neighbours, drained at once.
static void name_neighbours(cog_entity entity, cog_ui_neighbours neighbours) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_set_or_add(buffer, &entity, 1, ui_api->neighbours_component(), &neighbours);
    drain(scene_world, buffer);
}

// Focuses entity, the look shown always, and steps once past what that tells: Go's newNavigator.
static void navigate_from(cog_entity entity) {
    ui_api->set_settings(ui, &(cog_ui_settings){.always_show_focus = true});
    ui_api->focus(ui, entity);
    CHECK(platform_api->test_step());
}

// ---- injected input, as Go's player gives it

static void point_to(float x, float y) {
    platform_api->test_mouse_move((cog_vec2){x, y});
}

static void click(float x, float y) {
    point_to(x, y);
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
}

// Go's tap: a key's press and release.
static void tap(cog_key key) {
    platform_api->test_key_down(key);
    platform_api->test_key_up(key);
}

static void tap_shifted(cog_key key) {
    platform_api->test_key_down(COG_KEY_LEFT_SHIFT);
    tap(key);
    platform_api->test_key_up(COG_KEY_LEFT_SHIFT);
}

// Taps key and steps once.
static void tap_step(cog_key key) {
    tap(key);
    CHECK(platform_api->test_step());
}

// ---- what was told

typedef struct want {
    cog_entity entity;
    cog_ui_interaction_kind kind;
    uint8_t button;
    float x, y;
} want;

static const char *const kind_names[] = {"DOWN",  "UP",       "CLICK",     "DOUBLE_CLICK", "LONG_PRESS", "IN",   "OUT",
                                         "CANCEL", "DWELL",   "FOCUS_IN",  "FOCUS_OUT",    "DRAG_START", "DRAG", "DRAG_END"};

static bool is_hovering(uint8_t kind) {
    return kind == COG_UI_IN || kind == COG_UI_OUT || kind == COG_UI_DWELL;
}

// Whether the last update told of wants, count of them, and nothing else but the pointer's arriving, leaving and
// dwelling. Prints both lists where it did not.
static bool told_of(const want *wants, uint32_t count, const char *file, int line) {
    uint32_t matched = 0;
    bool same_list = true;
    for (uint32_t i = 0; i < told_count; i++) {
        const cog_ui_interaction *t = &told[i];
        if (is_hovering(t->kind)) continue;
        const want *w = matched < count ? &wants[matched] : nullptr;
        matched++;
        if (!w || !same_entity(w->entity, t->entity) || w->kind != t->kind || w->button != t->button ||
            w->x != t->position.x || w->y != t->position.y)
            same_list = false;
    }
    if (same_list && matched == count) return true;
    char message[1536];
    int at = snprintf(message, sizeof message, "told of:");
    for (uint32_t i = 0; i < told_count && at < (int)sizeof message; i++)
        at += snprintf(message + at, sizeof message - (size_t)at, " %u %s %u (%g, %g);", told[i].entity.index,
                       kind_names[told[i].kind], told[i].button, (double)told[i].position.x,
                       (double)told[i].position.y);
    at += snprintf(message + at, sizeof message - (size_t)at, " want:");
    for (uint32_t i = 0; i < count && at < (int)sizeof message; i++)
        at += snprintf(message + at, sizeof message - (size_t)at, " %u %s %u (%g, %g);", wants[i].entity.index,
                       kind_names[wants[i].kind], wants[i].button, (double)wants[i].x, (double)wants[i].y);
    return test_check(false, file, line, message);
}

// Steps once, then checks the update told of what follows, the pointer's arriving and leaving left out.
#define STEP_TOLD(...)                                                                                                 \
    do {                                                                                                               \
        CHECK(platform_api->test_step());                                                                              \
        const want wants_[] = {__VA_ARGS__};                                                                           \
        if (!told_of(wants_, sizeof wants_ / sizeof wants_[0], __FILE__, __LINE__)) return;                            \
    } while (0)

#define STEP_TOLD_NONE()                                                                                               \
    do {                                                                                                               \
        CHECK(platform_api->test_step());                                                                              \
        if (!told_of(nullptr, 0, __FILE__, __LINE__)) return;                                                         \
    } while (0)

#define CHECK_FOCUS(entity) CHECK(same_entity((entity), ui_api->get_focus(ui)))

// Focus's interaction of kind on entity, the pointer at x, y.
static want focus(cog_entity entity, cog_ui_interaction_kind kind, float x, float y) {
    return (want){entity, kind, 0, x, y};
}

// The press action's or the left button's interaction of kind on entity at x, y.
static want of_left(cog_entity entity, cog_ui_interaction_kind kind, float x, float y) {
    return (want){entity, kind, COG_MOUSE_LEFT, x, y};
}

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

// Runs a TEST_CHILD of fn in a child of its own, as test name, a step of step seconds.
#define FOCUS_TEST_AT(name, fn, step)                                                                                  \
    BODY(fn)                                                                                                           \
    TEST_CHILD(name##_child) {                                                                                         \
        test_compose_headless();                                                                                       \
        step_time = (step);                                                                                            \
        run_ui(body_##fn);                                                                                             \
    }                                                                                                                  \
    TEST(name) {                                                                                                       \
        struct test_child child;                                                                                       \
        SPAWN(name##_child, &child);                                                                                   \
        check_child(&child);                                                                                           \
    }

#define FOCUS_TEST(name, fn) FOCUS_TEST_AT(name, fn, 0.125f)

// ---- focus asked for is told of first at the next update
// Go's TestAFocusableElementIsFocusedWhenAskedAndTheNextUpdateIsToldFirst and TestAnElementWithTheZeroIDTakesFocus.

static void asking_for_focus(void) {
    cog_entity boxes[2];
    cog_entity root = make_ui();
    boxes[0] = element(root, focusable(0, 0, 10, 10));
    boxes[1] = element(root, focusable(20, 0, 10, 10));
    CHECK(platform_api->test_step());
    CHECK(!ui_api->get_focus(ui).index);
    ui_api->focus(ui, boxes[0]);
    CHECK_FOCUS(boxes[0]);
    point_to(25, 5);
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
    STEP_TOLD(focus(boxes[0], COG_UI_FOCUS_IN, 0, 0), of_left(boxes[1], COG_UI_DOWN, 25, 5));
    point_to(500, 150);
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
    CHECK(platform_api->test_step());
    point_to(0, 0);
    CHECK(platform_api->test_step());
    ui_api->focus(ui, boxes[1]);
    STEP_TOLD(focus(boxes[0], COG_UI_FOCUS_OUT, 0, 0), focus(boxes[1], COG_UI_FOCUS_IN, 0, 0));
    STEP_TOLD_NONE();
    ui_api->focus(ui, (cog_entity){});
    STEP_TOLD(focus(boxes[1], COG_UI_FOCUS_OUT, 0, 0));
    CHECK(!ui_api->get_focus(ui).index);
}

FOCUS_TEST(ui_focus_asked_for_is_told_of_first_at_the_next_input, asking_for_focus)

// ---- several asks in one update: what the last leaves is told of alone
// Go's TestRequestsForFocusAreMetInTheirOrder.

static void asking_several_times(void) {
    cog_entity boxes[2];
    place_boxes(make_ui(), 2, boxes);
    CHECK(platform_api->test_step());
    ui_api->focus(ui, boxes[0]);
    ui_api->focus(ui, (cog_entity){});
    ui_api->focus(ui, boxes[1]);
    STEP_TOLD(focus(boxes[1], COG_UI_FOCUS_IN, 0, 0));
    ui_api->focus(ui, boxes[0]);
    ui_api->focus(ui, (cog_entity){});
    STEP_TOLD(focus(boxes[1], COG_UI_FOCUS_OUT, 0, 0));
    CHECK(!ui_api->get_focus(ui).index);
}

FOCUS_TEST(ui_takes_several_asks_for_focus_in_their_order_telling_what_the_last_leaves, asking_several_times)

// ---- focus goes only to a focusable element in sight
// Go's TestFocusGoesOnlyToWhatIsDeclaredFocusableAndIsThere and TestATreeThatTakesNoFocusHasNone. Changed: ui_api->focus
// fails at once for what is no focusable element, and focus on one out of sight, here under a camera drawing into a
// texture, is cleared by the next layout, since it never showed.

static void focusing_only_focusable(void) {
    cog_entity root = make_ui();
    cog_ui_element plain = focusable(0, 0, 10, 10);
    plain.flags &= ~(uint32_t)COG_UI_FOCUSABLE;
    cog_entity not_focusable = element(root, plain);
    cog_entity bare = node_with(root, nullptr, nullptr, 0);
    cog_gfx_texture texture =
        gfx_api->texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB,
                                                                               .size = {64, 64},
                                                                               .render_target = true});
    cog_entity on_texture =
        element(root_under(camera_of((cog_camera){.target = texture, .order = -1}), 64, 64), focusable(0, 0, 10, 10));
    cog_entity box = element(root, focusable(20, 0, 10, 10));
    CHECK(platform_api->test_step());
    heard.text = "ui_api->focus: entity";
    core_api->on_log(hear, nullptr);
    ui_api->focus(ui, not_focusable);
    ui_api->focus(ui, bare);
    CHECK(!ui_api->get_focus(ui).index);
    CHECK_EQ_UINT(2, heard.count);
    ui_api->focus(ui, on_texture);
    CHECK_FOCUS(on_texture);
    STEP_TOLD(focus(on_texture, COG_UI_FOCUS_IN, 0, 0));
    STEP_TOLD(focus(on_texture, COG_UI_FOCUS_OUT, 0, 0));
    CHECK(!ui_api->get_focus(ui).index);
    ui_api->focus(ui, box);
    STEP_TOLD(focus(box, COG_UI_FOCUS_IN, 0, 0));
    gfx_api->texture_destroy(texture);
}

FOCUS_TEST(ui_focuses_only_a_focusable_element_in_sight, focusing_only_focusable)

// ---- while nothing has focus the bindings do nothing
// Go's TestWhileNothingIsFocusedNavigationDoesNothing, with a gamepad's d-pad held for its held action, and the
// plugin's TestWhileNothingIsFocusedTheButtonsAreTheGames.

static void navigating_nothing(void) {
    cog_entity boxes[2];
    place_boxes(make_ui(), 2, boxes);
    platform_api->test_gamepad_connect(0, COG_GAMEPAD_FAMILY_UNKNOWN);
    CHECK(platform_api->test_step());
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_DPAD_RIGHT);
    tap(COG_KEY_RIGHT);
    STEP_TOLD_NONE();
    CHECK(!ui_api->get_focus(ui).index);
    CHECK(!ui_api->is_navigation_taken(ui));
    // The look stays hidden, and what was pressed then is not held.
    ui_api->focus(ui, boxes[0]);
    for (int i = 0; i < 8; i++) CHECK(platform_api->test_step());
    CHECK_FOCUS(boxes[0]);
    CHECK(!ui_api->is_focus_shown(ui));
    CHECK(!(ui_states_of(boxes[0]) & COG_UI_FOCUSED));
    CHECK(ui_api->is_navigation_taken(ui));
}

FOCUS_TEST(ui_reads_no_binding_while_nothing_has_focus, navigating_nothing)

// ---- a direction moves focus to the nearest that way, preferably in line
// Go's TestADirectionMovesFocusToTheNearestThatWayPreferablyInLine, each case under a root of its own, the others
// hidden from navigation, here by being destroyed once the case is done.

typedef struct navigation_case {
    const char *name;
    cog_rect rects[4]; // the focusable elements', from 1 up, a rectangle of no width ending them
    cog_key key;
    uint32_t want; // the one, from 1 up, that has focus then
} navigation_case;

#define R(x_, y_, w_, h_) {x_, y_, w_, h_}
#define FROM R(100, 100, 20, 20)

static const navigation_case navigation_cases[] = {
    {"nothing else", {FROM}, COG_KEY_RIGHT, 1},
    {"right", {FROM, R(140, 100, 20, 20)}, COG_KEY_RIGHT, 2},
    {"left", {FROM, R(60, 100, 20, 20)}, COG_KEY_LEFT, 2},
    {"up", {FROM, R(100, 60, 20, 20)}, COG_KEY_UP, 2},
    {"down", {FROM, R(100, 140, 20, 20)}, COG_KEY_DOWN, 2},
    {"nothing that way, and no wrapping", {FROM, R(140, 100, 20, 20)}, COG_KEY_LEFT, 1},
    {"the nearest of two in line", {FROM, R(200, 100, 20, 20), R(140, 100, 20, 20)}, COG_KEY_RIGHT, 3},
    {"the one in line, the other nearer", {FROM, R(125, 125, 20, 20), R(300, 110, 20, 20)}, COG_KEY_RIGHT, 3},
    {"one out of line where none is in it", {FROM, R(200, 200, 20, 20), R(140, 130, 20, 20)}, COG_KEY_RIGHT, 3},
    {"out of line, straight distance counts", {FROM, R(130, 300, 20, 20), R(160, 140, 20, 20)}, COG_KEY_RIGHT, 3},
    {"touching corners are not in line", {FROM, R(120, 120, 20, 20), R(200, 100, 20, 20)}, COG_KEY_RIGHT, 3},
    {"one a little below is in no line down", {FROM, R(140, 110, 20, 20)}, COG_KEY_DOWN, 1},
    {"in line it may overlap", {FROM, R(110, 110, 20, 20)}, COG_KEY_RIGHT, 2},
    {"as near, the one whose middle is",
     {R(100, 100, 20, 100), R(140, 100, 20, 20), R(140, 140, 20, 20), R(140, 180, 20, 20)},
     COG_KEY_RIGHT,
     3},
    {"as near in every way, the first", {FROM, R(140, 90, 20, 20), R(140, 110, 20, 20)}, COG_KEY_RIGHT, 2},
    {"not a wider one below, starting level", {FROM, R(100, 140, 60, 20)}, COG_KEY_RIGHT, 1},
    {"nor one beside it, starting level", {FROM, R(100, 110, 60, 20)}, COG_KEY_RIGHT, 1},
    {"nor one inside it", {R(100, 100, 100, 100), R(150, 110, 20, 20)}, COG_KEY_RIGHT, 1},
    {"not one around it", {FROM, R(50, 50, 200, 200)}, COG_KEY_RIGHT, 1},
    {"next", {FROM, R(60, 60, 20, 20), R(140, 100, 20, 20)}, COG_KEY_TAB, 2},
    {"next, with no other", {FROM}, COG_KEY_TAB, 1},
};

static void navigating_by_direction(void) {
    cog_entity root = make_ui();
    for (size_t c = 0; c < sizeof navigation_cases / sizeof *navigation_cases; c++) {
        const navigation_case *test = &navigation_cases[c];
        cog_entity elements[4] = {};
        uint32_t count = 0;
        for (; count < 4 && test->rects[count].w; count++) {
            cog_rect r = test->rects[count];
            elements[count] = element(root, focusable(r.x, r.y, r.w, r.h));
        }
        CHECK(platform_api->test_step());
        navigate_from(elements[0]);
        tap(test->key);
        if (test->want == 1) {
            STEP_TOLD_NONE();
        } else {
            STEP_TOLD(focus(elements[0], COG_UI_FOCUS_OUT, 0, 0),
                      focus(elements[test->want - 1], COG_UI_FOCUS_IN, 0, 0));
        }
        CHECK_FOCUS(elements[test->want - 1]);
        ui_api->focus(ui, (cog_entity){});
        for (uint32_t i = 0; i < count; i++) destroy(elements[i]);
        CHECK(platform_api->test_step());
    }
}

FOCUS_TEST(ui_moves_focus_by_a_direction_to_the_nearest_that_way_preferably_in_line, navigating_by_direction)

// ---- previous wraps, and Shift turns next into previous
// Go's case "previous, wrapping", and the plugin's Shift+Tab.

static void navigating_back(void) {
    cog_entity root = make_ui();
    cog_entity first = element(root, focusable(100, 100, 20, 20));
    element(root, focusable(60, 60, 20, 20));
    cog_entity last = element(root, focusable(140, 100, 20, 20));
    CHECK(platform_api->test_step());
    navigate_from(first);
    tap_shifted(COG_KEY_TAB);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(last);
    tap_step(COG_KEY_TAB);
    CHECK_FOCUS(first);
}

FOCUS_TEST(ui_moves_focus_back_by_shift_tab_wrapping, navigating_back)

// ---- navigation moves onto nothing disabled, unfocusable or out of sight
// Go's TestNavigationMovesOnlyOntoWhatCanHaveFocusAndIsNotDisabled, its element with no ID and its unseen one an
// element of no flag and one in a grid's cells' excess, left out of layout; and
// TestNavigationMovesOntoNothingOfATreeThatTakesNoFocusOrShowsNothing, its tree a root drawn into a texture.

static void skipping_what_cannot_take_focus(void) {
    cog_entity root = make_ui();
    cog_entity row = element(root, (cog_ui_element){.layout = COG_UI_HORIZONTAL, .flags = COG_UI_AUTO_SIZE});
    cog_ui_element box = {.width = 10, .height = 10, .flags = COG_UI_FOCUSABLE, .color = grey};
    cog_entity first = element(row, box);
    cog_ui_element disabled = box;
    disabled.states = COG_UI_DISABLED;
    element(row, disabled);
    cog_ui_element plain = box;
    plain.flags = 0;
    element(row, plain);
    cog_entity grid = element(row, (cog_ui_element){.layout = COG_UI_GRID, .columns = 1, .rows = 1, .width = 10,
                                                    .height = 10});
    element(grid, plain);
    element(grid, box);
    cog_entity last = element(row, box);
    cog_gfx_texture texture =
        gfx_api->texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB,
                                                                               .size = {64, 64},
                                                                               .render_target = true});
    element(root_under(camera_of((cog_camera){.target = texture, .order = 1}), 64, 64), focusable(55, 0, 10, 10));
    CHECK(platform_api->test_step());
    navigate_from(first);
    const cog_key keys[] = {COG_KEY_RIGHT, COG_KEY_LEFT, COG_KEY_TAB, COG_KEY_TAB};
    for (int i = 0; i < 4; i++) {
        tap_step(keys[i]);
        CHECK_FOCUS(i % 2 ? first : last);
    }
    tap_shifted(COG_KEY_TAB);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(last);
    gfx_api->texture_destroy(texture);
}

FOCUS_TEST(ui_moves_focus_onto_nothing_disabled_unfocusable_or_out_of_sight, skipping_what_cannot_take_focus)

// ---- a named neighbour is moved onto in place of the nearest that way
// Go's TestANamedNeighborIsMovedToInPlaceOfTheNearestThatWay, its neighbour of ID 99 an entity destroyed.

static void naming_neighbours(void) {
    cog_entity root = make_ui();
    cog_entity row = element(root, (cog_ui_element){.layout = COG_UI_HORIZONTAL, .flags = COG_UI_AUTO_SIZE});
    cog_entity boxes[8];
    for (int i = 0; i < 8; i++) {
        cog_ui_element box = {.width = 10, .height = 10, .flags = COG_UI_FOCUSABLE, .color = grey};
        if (i == 5) box.states = COG_UI_DISABLED;
        if (i == 6) box.flags = 0;
        boxes[i] = element(row, box);
    }
    cog_entity gone = element(root, focusable(300, 0, 10, 10));
    destroy(gone);
    name_neighbours(boxes[0], (cog_ui_neighbours){.up = boxes[1], .down = boxes[2], .left = boxes[3], .right = boxes[4]});
    name_neighbours(boxes[1], (cog_ui_neighbours){.right = boxes[1]});
    name_neighbours(boxes[2], (cog_ui_neighbours){.right = boxes[5]});
    name_neighbours(boxes[3], (cog_ui_neighbours){.right = boxes[6]});
    name_neighbours(boxes[4], (cog_ui_neighbours){.right = gone});
    CHECK(platform_api->test_step());
    const struct {
        int from;
        cog_key key;
        int want;
    } cases[] = {
        {0, COG_KEY_UP, 1},    {0, COG_KEY_DOWN, 2},  {0, COG_KEY_LEFT, 3},  {0, COG_KEY_RIGHT, 4},
        {0, COG_KEY_TAB, 1},   {1, COG_KEY_RIGHT, 1}, {1, COG_KEY_LEFT, 0},  {2, COG_KEY_RIGHT, 3},
        {3, COG_KEY_RIGHT, 4}, {4, COG_KEY_RIGHT, 7},
    };
    for (size_t c = 0; c < sizeof cases / sizeof *cases; c++) {
        navigate_from(boxes[cases[c].from]);
        tap_step(cases[c].key);
        CHECK_FOCUS(boxes[cases[c].want]);
    }
}

FOCUS_TEST(ui_moves_focus_onto_a_named_neighbour_in_place_of_the_nearest_that_way, naming_neighbours)

// ---- navigation moves onto what is clipped away
// Go's TestNavigationMovesOntoWhatIsCutAway.

static void navigating_onto_the_clipped(void) {
    cog_entity root = make_ui();
    cog_entity area = element(root, (cog_ui_element){.width = 20, .height = 20});
    cog_entity first = element(area, focusable(0, 0, 10, 10));
    cog_entity clipped = element(area, focusable(0, 40, 10, 10));
    CHECK(platform_api->test_step());
    navigate_from(first);
    tap_step(COG_KEY_DOWN);
    CHECK_FOCUS(clipped);
}

FOCUS_TEST(ui_moves_focus_onto_what_is_clipped_away, navigating_onto_the_clipped)

// ---- each move brings the newly focused element into view
// cog's own: Go's scroll areas followed focus by its scrollIntoView too, which ui_api->scroll_into_view is.

static void bringing_into_view(void) {
    cog_entity root = make_ui();
    cog_entity list = element(root, (cog_ui_element){
                                        .flags = COG_UI_AUTO_WIDTH | COG_UI_SCROLL_Y, .layout = COG_UI_VERTICAL, .height = 40});
    cog_entity rows[5];
    for (int i = 0; i < 5; i++)
        rows[i] = element(list, (cog_ui_element){.flags = COG_UI_FOCUSABLE, .width = 20, .height = 20, .color = grey});
    CHECK(platform_api->test_step());
    navigate_from(rows[0]);
    tap_step(COG_KEY_DOWN);
    CHECK_FOCUS(rows[1]);
    tap_step(COG_KEY_DOWN);
    CHECK_FOCUS(rows[2]);
    // The glide of 0.1 s is over by the next step's end.
    CHECK(platform_api->test_step());
    const cog_ui_scroll *scroll = ecs_api->entity_read(scene_world, list, ui_api->scroll_component());
    CHECK(scroll);
    CHECK_EQ_FLOAT(20, scroll->position.y, 0);
    const cog_ui_box *box = ecs_api->entity_read(scene_world, rows[2], ui_api->box_component());
    CHECK(box);
    CHECK_EQ_FLOAT(20, box->rect.y, 0);
}

FOCUS_TEST(ui_brings_the_newly_focused_element_into_view_at_each_move, bringing_into_view)

// ---- navigation compares rectangles in window pixels across cameras
// Go's TestNavigationComparesRectanglesInWindowPointsAcrossScreens, its scaled screen a camera of two units a pixel
// over the right half of the target, drawn after the first, and its other window left out.

static void navigating_across_cameras(void) {
    cog_entity near = make_ui();
    cog_entity boxes[4];
    boxes[0] = element(near, focusable(0, 0, 10, 10));
    boxes[1] = element(near, focusable(300, 0, 10, 10));
    cog_entity scaled = root_under(
        camera_of((cog_camera){.height = 400, .viewport = {0.5f, 0, 0.5f, 1}, .order = 1, .keep_color = true}), 640,
        400);
    // In window pixels, the target's right half from 320, at half a unit a pixel: 340 and 560.
    boxes[2] = element(scaled, focusable(40, 0, 20, 20));
    boxes[3] = element(scaled, focusable(480, 0, 20, 20));
    CHECK(platform_api->test_step());
    navigate_from(boxes[0]);
    const int rights[] = {1, 2, 3, 3}, nexts[] = {0, 1, 2, 3, 0}, previouses[] = {3, 2, 1, 0, 3};
    for (int i = 0; i < 4; i++) {
        tap_step(COG_KEY_RIGHT);
        CHECK_FOCUS(boxes[rights[i]]);
    }
    for (int i = 0; i < 5; i++) {
        tap_step(COG_KEY_TAB);
        CHECK_FOCUS(boxes[nexts[i]]);
    }
    for (int i = 0; i < 5; i++) {
        tap_shifted(COG_KEY_TAB);
        CHECK(platform_api->test_step());
        CHECK_FOCUS(boxes[previouses[i]]);
    }
}

FOCUS_TEST(ui_navigates_by_rectangles_in_window_pixels_across_cameras, navigating_across_cameras)

// ---- next goes through a nested tree in its order, and previous back
// Go's TestNextGoesThroughEveryElementOfARandomTreeInItsOrderAndPreviousBack, on one tree of nested elements laid out
// against their order in space, in place of random ones.

static void going_through_a_tree(void) {
    cog_entity root = make_ui();
    cog_entity order[6];
    cog_entity outer = element(root, focusable(300, 100, 200, 90));
    order[0] = outer;
    order[1] = element(outer, focusable(150, 0, 10, 10));
    cog_entity inner = element(outer, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP, .width = 100, .height = 50});
    order[2] = element(inner, focusable(50, 30, 10, 10));
    order[3] = element(inner, focusable(0, 0, 10, 10));
    order[4] = element(root, focusable(0, 0, 10, 10));
    order[5] = element(root, focusable(600, 0, 10, 10));
    CHECK(platform_api->test_step());
    navigate_from(order[0]);
    for (int i = 1; i <= 6; i++) {
        tap_step(COG_KEY_TAB);
        CHECK_FOCUS(order[i % 6]);
    }
    for (int i = 5; i >= 0; i--) {
        tap_shifted(COG_KEY_TAB);
        CHECK(platform_api->test_step());
        CHECK_FOCUS(order[i]);
    }
}

FOCUS_TEST(ui_moves_focus_by_next_through_a_tree_in_its_order_and_by_previous_back, going_through_a_tree)

// ---- no tap between two updates is lost
// Go's TestNoTapBetweenTwoUpdatesIsLost, by keys, which the ordered events keep in their order.

static void tapping_often(void) {
    cog_entity boxes[5];
    place_boxes(make_ui(), 5, boxes);
    CHECK(platform_api->test_step());
    navigate_from(boxes[0]);
    tap(COG_KEY_RIGHT);
    tap(COG_KEY_RIGHT);
    tap(COG_KEY_LEFT);
    tap(COG_KEY_RIGHT);
    STEP_TOLD(focus(boxes[0], COG_UI_FOCUS_OUT, 0, 0), focus(boxes[1], COG_UI_FOCUS_IN, 0, 0),
              focus(boxes[1], COG_UI_FOCUS_OUT, 0, 0), focus(boxes[2], COG_UI_FOCUS_IN, 0, 0),
              focus(boxes[2], COG_UI_FOCUS_OUT, 0, 0), focus(boxes[1], COG_UI_FOCUS_IN, 0, 0),
              focus(boxes[1], COG_UI_FOCUS_OUT, 0, 0), focus(boxes[2], COG_UI_FOCUS_IN, 0, 0));
    CHECK_FOCUS(boxes[2]);
}

FOCUS_TEST(ui_loses_no_tap_between_two_updates, tapping_often)

// ---- a held gamepad direction repeats after the delay and then at each interval
// Go's TestAHeldActionActsAgainAfterTheDelayAndThenAtEachInterval, by the d-pad, each case a run of its own steps, and
// TestAfterALongUpdateAHeldActionActsAgainAnIntervalLater's rule in the case of once an update at most: what an update
// missed is not made up for.

static float repeat_delay, repeat_interval;

// The boxes focused after the update that presses the d-pad's right and each after it, want_count of them.
static void holding_a_direction(const uint32_t *want, uint32_t want_count) {
    cog_entity boxes[40];
    place_boxes(make_ui(), 40, boxes);
    platform_api->test_gamepad_connect(0, COG_GAMEPAD_FAMILY_UNKNOWN);
    CHECK(platform_api->test_step());
    navigate_from(boxes[0]);
    ui_api->set_settings(ui, &(cog_ui_settings){.always_show_focus = true,
                                               .focus_repeat_delay = repeat_delay,
                                               .focus_repeat_interval = repeat_interval});
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_DPAD_RIGHT);
    for (uint32_t i = 0; i < want_count; i++) {
        CHECK(platform_api->test_step());
        if (!same_entity(boxes[want[i] - 1], ui_api->get_focus(ui))) {
            char message[96];
            snprintf(message, sizeof message, "after update %u box %u has focus, want %u", i + 1,
                     ui_api->get_focus(ui).index - boxes[0].index + 1, want[i]);
            test_check(false, __FILE__, __LINE__, message);
            return;
        }
    }
    platform_api->test_gamepad_button_up(0, COG_GAMEPAD_DPAD_RIGHT);
    for (int i = 0; i < 20; i++) CHECK(platform_api->test_step());
    CHECK_FOCUS(boxes[want[want_count - 1] - 1]);
}

static void holding_by_default(void) {
    // The defaults, 400 ms and then every 100 ms, at 50 ms a step.
    holding_a_direction((const uint32_t[]){2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 4, 4, 5}, 13);
}

static void holding_as_set(void) {
    repeat_delay = 0.1f;
    repeat_interval = 0.03f;
    holding_a_direction((const uint32_t[]){2, 2, 2, 2, 2, 3, 3, 4, 5, 5, 6}, 11);
}

static void holding_long(void) {
    repeat_delay = 0.1f;
    repeat_interval = 0.01f;
    holding_a_direction((const uint32_t[]){2, 3, 4, 5}, 4);
}

FOCUS_TEST_AT(ui_repeats_a_held_d_pad_after_400_ms_every_100_ms, holding_by_default, 0.05f)
FOCUS_TEST_AT(ui_repeats_a_held_d_pad_after_the_delay_and_at_each_interval_set, holding_as_set, 0.02f)
FOCUS_TEST_AT(ui_repeats_a_held_d_pad_once_an_update_at_most, holding_long, 0.1f)

// ---- a key repeats as the system repeats it, and ui's timing leaves it alone
// Go's TestAnActionThatRepeatsItselfIsRepeatedByItsPressesAlone and the plugin's
// TestTheGameBindsKeysAndAKeyOfTheKeyboardRepeatsAsTheSystemHasIt: the system's repeats are injected.

static void repeating_a_key(void) {
    cog_entity boxes[5];
    place_boxes(make_ui(), 5, boxes);
    CHECK(platform_api->test_step());
    navigate_from(boxes[0]);
    platform_api->test_key_down(COG_KEY_RIGHT);
    for (int i = 0; i < 8; i++) CHECK(platform_api->test_step());
    CHECK_FOCUS(boxes[1]);
    platform_api->test_key_down(COG_KEY_RIGHT);
    platform_api->test_key_down(COG_KEY_RIGHT);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(boxes[3]);
    platform_api->test_key_up(COG_KEY_RIGHT);
    // Bound by the game, a letter moves as an arrow did, and the arrow no longer.
    cog_ui_bindings bindings = ui_api->get_bindings(ui);
    bindings.actions[COG_UI_ACTION_LEFT] = (cog_ui_binding){.keys = {COG_KEY_A}};
    ui_api->set_bindings(ui, &bindings);
    tap_step(COG_KEY_LEFT);
    CHECK_FOCUS(boxes[3]);
    platform_api->test_key_down(COG_KEY_A);
    platform_api->test_key_down(COG_KEY_A);
    platform_api->test_key_up(COG_KEY_A);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(boxes[1]);
}

FOCUS_TEST(ui_repeats_a_held_key_as_the_system_repeats_it, repeating_a_key)

// ---- a key's taps leave what a gamepad holds held
// Go's TestAPressThatRepeatsItselfLeavesWhatIsHeldHeld.

static void tapping_beside_a_hold(void) {
    cog_entity boxes[9];
    place_boxes(make_ui(), 9, boxes);
    platform_api->test_gamepad_connect(0, COG_GAMEPAD_FAMILY_UNKNOWN);
    CHECK(platform_api->test_step());
    navigate_from(boxes[0]);
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_DPAD_RIGHT);
    tap_step(COG_KEY_RIGHT);
    CHECK_FOCUS(boxes[2]);
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
    CHECK_FOCUS(boxes[3]);
}

FOCUS_TEST(ui_leaves_a_gamepads_hold_held_beside_a_keys_taps, tapping_beside_a_hold)

// ---- what is held is let go of once nothing has focus
// Go's TestWhatIsHeldIsLetGoOfOnceNothingHasFocus.

static void letting_go_without_focus(void) {
    cog_entity boxes[5];
    place_boxes(make_ui(), 5, boxes);
    platform_api->test_gamepad_connect(0, COG_GAMEPAD_FAMILY_UNKNOWN);
    CHECK(platform_api->test_step());
    navigate_from(boxes[0]);
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_DPAD_RIGHT);
    CHECK(platform_api->test_step());
    ui_api->focus(ui, (cog_entity){});
    ui_api->focus(ui, boxes[0]);
    for (int i = 0; i < 8; i++) CHECK(platform_api->test_step());
    CHECK_FOCUS(boxes[0]);
}

FOCUS_TEST(ui_lets_go_of_what_a_gamepad_holds_once_nothing_has_focus, letting_go_without_focus)

// ---- each action held repeats on its own, and a direction is held until nothing presses it
// Go's TestEachActionHeldIsRepeatedOnItsOwn, and the plugin's TestADirectionIsHeldUntilNothingPressesIt and
// TestAStickIsADirectionPastTheThresholdUntilItReturns.

static void holding_two(void) {
    cog_entity root = make_ui();
    cog_entity grid = element(root, (cog_ui_element){.layout = COG_UI_GRID, .columns = 3, .flags = COG_UI_AUTO_SIZE});
    cog_entity boxes[9];
    for (int i = 0; i < 9; i++)
        boxes[i] = element(grid, (cog_ui_element){.width = 10, .height = 10, .flags = COG_UI_FOCUSABLE, .color = grey});
    platform_api->test_gamepad_connect(0, COG_GAMEPAD_FAMILY_UNKNOWN);
    CHECK(platform_api->test_step());
    navigate_from(boxes[0]);
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_DPAD_RIGHT);
    platform_api->test_gamepad_axis(0, COG_GAMEPAD_LEFT_Y, 0.6f);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(boxes[4]);
    platform_api->test_gamepad_button_up(0, COG_GAMEPAD_DPAD_RIGHT);
    // The stick back within the threshold, held by the d-pad all the same.
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_DPAD_DOWN);
    platform_api->test_gamepad_axis(0, COG_GAMEPAD_LEFT_Y, 0.4f);
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    CHECK_FOCUS(boxes[4]);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(boxes[7]);
    platform_api->test_gamepad_button_up(0, COG_GAMEPAD_DPAD_DOWN);
    platform_api->test_gamepad_axis(0, COG_GAMEPAD_LEFT_Y, -0.6f);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(boxes[4]);
}

FOCUS_TEST(ui_repeats_each_held_action_on_its_own_held_until_nothing_presses_it, holding_two)

// ---- one gamepad alone drives ui where the bindings name one
// The plugin's TestOneGamepadAloneDrivesUIWhereTheGameNamesOne.

static void driving_by_one_pad(void) {
    cog_entity boxes[3];
    place_boxes(make_ui(), 3, boxes);
    platform_api->test_gamepad_connect(0, COG_GAMEPAD_FAMILY_UNKNOWN);
    platform_api->test_gamepad_connect(1, COG_GAMEPAD_FAMILY_UNKNOWN);
    CHECK(platform_api->test_step());
    navigate_from(boxes[0]);
    platform_api->test_gamepad_button_down(1, COG_GAMEPAD_DPAD_RIGHT);
    platform_api->test_gamepad_button_up(1, COG_GAMEPAD_DPAD_RIGHT);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(boxes[1]);
    cog_ui_bindings bindings = ui_api->get_bindings(ui);
    bindings.gamepad = 0;
    ui_api->set_bindings(ui, &bindings);
    platform_api->test_gamepad_button_down(1, COG_GAMEPAD_DPAD_RIGHT);
    platform_api->test_gamepad_button_up(1, COG_GAMEPAD_DPAD_RIGHT);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(boxes[1]);
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_DPAD_RIGHT);
    platform_api->test_gamepad_button_up(0, COG_GAMEPAD_DPAD_RIGHT);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(boxes[2]);
}

FOCUS_TEST(ui_takes_one_gamepad_alone_where_the_bindings_name_one, driving_by_one_pad)

// ---- bindings and settings that cannot be are refused
// The plugin's TestBindingWhatCannotBeBoundPanics and TestAConfigOfFocusThatCannotBePanics: the call fails, changing
// nothing.

static void refusing_bindings(void) {
    make_ui();
    CHECK(platform_api->test_step());
    cog_ui_bindings defaults = ui_api->get_bindings(ui);
    CHECK_EQ_UINT(COG_KEY_TAB, defaults.actions[COG_UI_ACTION_NEXT].keys[0]);
    CHECK_EQ_UINT(1u << COG_GAMEPAD_SOUTH, defaults.actions[COG_UI_ACTION_PRESS].buttons);
    CHECK_EQ_UINT(COG_UI_STICK_LEFT, defaults.move_stick);
    CHECK_EQ_UINT(COG_UI_ANY_GAMEPAD, defaults.gamepad);
    heard.text = "ui_api->set_bindings: ";
    core_api->on_log(hear, nullptr);
    cog_ui_bindings wrong = defaults;
    wrong.actions[COG_UI_ACTION_UP].keys[1] = COG_KEY_COUNT;
    ui_api->set_bindings(ui, &wrong);
    wrong = defaults;
    wrong.actions[COG_UI_ACTION_UP].buttons = 1u << COG_GAMEPAD_BUTTON_COUNT;
    ui_api->set_bindings(ui, &wrong);
    wrong = defaults;
    wrong.scroll_stick = 3;
    ui_api->set_bindings(ui, &wrong);
    wrong = defaults;
    wrong.gamepad = COG_GAMEPAD_COUNT;
    ui_api->set_bindings(ui, &wrong);
    CHECK_EQ_UINT(4, heard.count);
    cog_ui_bindings after = ui_api->get_bindings(ui);
    CHECK(!memcmp(&defaults, &after, sizeof defaults));
    heard.text = "ui_api->set_settings: a setting of";
    heard.count = 0;
    ui_api->set_settings(ui, &(cog_ui_settings){.focus_repeat_delay = -1});
    ui_api->set_settings(ui, &(cog_ui_settings){.stick_threshold = NAN});
    CHECK_EQ_UINT(2, heard.count);
}

FOCUS_TEST(ui_refuses_bindings_and_settings_that_cannot_be, refusing_bindings)

// ---- the focused look shows while the bindings were used last
// Go's TestTheFocusedLookShowsWhileNavigationWasUsedLast, but for the pointer leaving the window and being locked.

static void showing_the_look(void) {
    cog_entity boxes[2];
    place_boxes(make_ui(), 2, boxes);
    point_to(300, 150);
    CHECK(platform_api->test_step());
    ui_api->focus(ui, boxes[0]);
    CHECK(platform_api->test_step());
    CHECK(!ui_api->is_focus_shown(ui));
    CHECK_EQ_UINT(0, ui_states_of(boxes[0]));
    const struct {
        const char *name;
        int step;
        bool shown;
        int focused;
    } steps[] = {
        {"the first press only shows it", 0, true, 0},
        {"the next moves", 0, true, 1},
        {"nothing happens", 1, true, 1},
        {"a move of none", 2, true, 1},
        {"the pointer moves", 3, false, 1},
        {"next only shows it", 4, true, 1},
        {"a press", 5, false, 1},
        {"previous only shows it, with no press of the pointer's since", 6, true, 1},
        {"a release", 7, true, 1},
        {"moved and then navigated", 8, true, 1},
        {"navigated and then moved", 9, false, 0},
        {"shown by two presses", 10, true, 1},
    };
    for (size_t s = 0; s < sizeof steps / sizeof *steps; s++) {
        switch (steps[s].step) {
        case 0: tap(COG_KEY_RIGHT); break;
        case 2: point_to(300, 150); break;
        case 3: point_to(301, 150); break;
        case 4: tap(COG_KEY_TAB); break;
        case 5: platform_api->test_mouse_button_down(COG_MOUSE_LEFT); break;
        case 6: tap_shifted(COG_KEY_TAB); break;
        case 7: platform_api->test_mouse_button_up(COG_MOUSE_LEFT); break;
        case 8: point_to(302, 150), tap(COG_KEY_LEFT); break;
        case 9: tap(COG_KEY_LEFT), point_to(303, 150); break;
        case 10: tap(COG_KEY_LEFT), tap(COG_KEY_RIGHT); break;
        default: break;
        }
        CHECK(platform_api->test_step());
        CHECK_FOCUS(boxes[steps[s].focused]);
        CHECK(ui_api->is_focus_shown(ui) == steps[s].shown);
        CHECK_EQ_UINT(steps[s].shown ? COG_UI_FOCUSED : 0, ui_states_of(boxes[steps[s].focused]));
        CHECK_EQ_UINT(0, ui_states_of(boxes[1 - steps[s].focused]));
    }
}

FOCUS_TEST(ui_shows_the_focused_look_while_the_bindings_were_the_last_input_used, showing_the_look)

// ---- the focused look always shows where the settings say
// Go's TestTheFocusedLookIsAlwaysShownWhereTheOptionsSay.

static void always_showing_the_look(void) {
    cog_entity boxes[2];
    place_boxes(make_ui(), 2, boxes);
    CHECK(platform_api->test_step());
    navigate_from(boxes[0]);
    CHECK_EQ_UINT(COG_UI_FOCUSED, ui_states_of(boxes[0]));
    point_to(300, 150);
    tap(COG_KEY_RIGHT);
    point_to(310, 150);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(boxes[1]);
    CHECK(ui_api->is_focus_shown(ui));
    CHECK_EQ_UINT(0, ui_states_of(boxes[0]));
    CHECK_EQ_UINT(COG_UI_FOCUSED, ui_states_of(boxes[1]));
}

FOCUS_TEST(ui_always_shows_the_focused_look_where_the_settings_say, always_showing_the_look)

// ---- a disabled element keeps focus with its look, and is moved from
// Go's TestADisabledElementKeepsFocusWithItsLookAndIsMovedFrom.

static void keeping_focus_disabled(void) {
    cog_entity boxes[2];
    place_boxes(make_ui(), 2, boxes);
    CHECK(platform_api->test_step());
    navigate_from(boxes[0]);
    element_of(boxes[0])->states = COG_UI_DISABLED;
    CHECK(platform_api->test_step());
    CHECK_FOCUS(boxes[0]);
    CHECK_EQ_UINT(COG_UI_FOCUSED, ui_states_of(boxes[0]));
    const cog_key keys[] = {COG_KEY_RIGHT, COG_KEY_LEFT, COG_KEY_TAB, COG_KEY_TAB};
    for (int i = 0; i < 4; i++) {
        tap_step(keys[i]);
        CHECK_FOCUS(boxes[1]);
    }
    // Asked for, it is focused all the same.
    ui_api->focus(ui, boxes[0]);
    CHECK_FOCUS(boxes[0]);
}

FOCUS_TEST(ui_keeps_focus_on_a_disabled_element_with_its_look_and_moves_from_it, keeping_focus_disabled)

// ---- focus passes from an element gone to the nearest
// Go's TestFocusPassesFromAnElementNoLongerThereToTheNearest, each case under a root of its own, the element gone
// destroyed, and its case "declared, and not focusable" its flag taken away.

typedef struct passing_case {
    const char *name;
    cog_rect rects[2]; // the others', the second the one wanted
    bool first_disabled;
    bool unflagged; // the element keeps its place without its flag, in place of the first other
} passing_case;

static void passing_focus_on(void) {
    cog_entity root = make_ui();
    const passing_case cases[] = {
        {"the nearest", {R(10, 100, 20, 20), R(100, 140, 20, 20)}},
        {"the nearest, across", {R(100, 300, 20, 20), R(150, 100, 20, 20)}},
        {"of two as near, the one whose middle is", {R(120, 100, 90, 20), R(110, 110, 20, 20)}},
        {"not one that is disabled", {R(100, 100, 20, 20), R(300, 300, 20, 20)}, .first_disabled = true},
        {"without its flag", {R(0, 0, 0, 0), R(300, 300, 20, 20)}, .unflagged = true},
    };
    for (size_t c = 0; c < sizeof cases / sizeof *cases; c++) {
        cog_entity gone = element(root, focusable(100, 100, 20, 20));
        cog_entity others[2] = {};
        for (int i = 0; i < 2; i++) {
            if (!cases[c].rects[i].w) continue;
            cog_rect r = cases[c].rects[i];
            cog_ui_element e = focusable(r.x, r.y, r.w, r.h);
            if (i == 0 && cases[c].first_disabled) e.states = COG_UI_DISABLED;
            others[i] = element(root, e);
        }
        CHECK(platform_api->test_step());
        navigate_from(gone);
        if (cases[c].unflagged) element_of(gone)->flags &= ~(uint32_t)COG_UI_FOCUSABLE;
        else destroy(gone);
        CHECK(platform_api->test_step());
        CHECK_FOCUS(others[1]);
        STEP_TOLD(focus(gone, COG_UI_FOCUS_OUT, 0, 0), focus(others[1], COG_UI_FOCUS_IN, 0, 0));
        ui_api->focus(ui, (cog_entity){});
        if (cases[c].unflagged) destroy(gone);
        for (int i = 0; i < 2; i++)
            if (others[i].index) destroy(others[i]);
        CHECK(platform_api->test_step());
    }
    // With nothing to pass to, nothing has focus.
    cog_entity alone = element(root, focusable(0, 0, 10, 10));
    CHECK(platform_api->test_step());
    navigate_from(alone);
    destroy(alone);
    CHECK(platform_api->test_step());
    CHECK(!ui_api->get_focus(ui).index);
    STEP_TOLD(focus(alone, COG_UI_FOCUS_OUT, 0, 0));
}

FOCUS_TEST(ui_passes_focus_from_an_element_gone_to_the_nearest, passing_focus_on)

// ---- the nearest is to where the element was last
// Go's TestTheNearestIsToWhereTheElementWasLast.

static void passing_from_where_it_was(void) {
    cog_entity root = make_ui();
    cog_entity moving = element(root, focusable(0, 0, 10, 10));
    CHECK(platform_api->test_step());
    navigate_from(moving);
    element_of(moving)->edges.left = 500;
    CHECK(platform_api->test_step());
    cog_entity near_start = element(root, focusable(0, 0, 10, 10));
    cog_entity near_end = element(root, focusable(490, 0, 10, 10));
    destroy(moving);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(near_end);
    CHECK(!same_entity(near_start, ui_api->get_focus(ui)));
}

FOCUS_TEST(ui_passes_focus_to_the_nearest_to_where_the_element_was_last, passing_from_where_it_was)

// ---- focus is told of with where the pointer is
// Go's TestFocusIsToldOfWithWhereThePointerIs, its screen of two units a point a camera of two units a pixel.

static void telling_where_the_pointer_is(void) {
    make_ui();
    cog_entity scaled = root_under(camera_of((cog_camera){.height = 400, .order = 1, .keep_color = true}), 1280, 400);
    cog_entity box = element(scaled, focusable(0, 0, 10, 10));
    point_to(30, 40);
    CHECK(platform_api->test_step());
    ui_api->focus(ui, box);
    STEP_TOLD(focus(box, COG_UI_FOCUS_IN, 60, 80));
}

FOCUS_TEST(ui_tells_of_focus_with_where_the_pointer_is, telling_where_the_pointer_is)

// ---- moving focus by a held action allocates nothing
// Go's TestMovingFocusByAHeldActionAllocatesNothing.

static void moving_without_allocating(void) {
    cog_entity boxes[40];
    place_boxes(make_ui(), 40, boxes);
    platform_api->test_gamepad_connect(0, COG_GAMEPAD_FAMILY_UNKNOWN);
    CHECK(platform_api->test_step());
    navigate_from(boxes[0]);
    ui_api->set_settings(ui, &(cog_ui_settings){.always_show_focus = true, .focus_repeat_delay = 0.1f,
                                               .focus_repeat_interval = 0.1f});
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_DPAD_RIGHT);
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    uint64_t allocated = ui_allocations();
    for (int i = 0; i < 10; i++) CHECK(platform_api->test_step());
    CHECK_FOCUS(boxes[13]);
    CHECK_EQ_UINT(allocated, ui_allocations());
}

FOCUS_TEST(ui_moves_focus_by_a_held_action_allocating_nothing, moving_without_allocating)

// ---- press is a left press of what has focus at its centre, and its release a click
// Go's TestAPressOfTheActionIsALeftPressOfWhatHasFocusAndItsReleaseAClick. Changed: the position is the element's
// centre, not the pointer's.

static void pressing_by_the_action(void) {
    cog_entity boxes[3];
    place_boxes(make_ui(), 3, boxes);
    point_to(25, 5);
    CHECK(platform_api->test_step());
    navigate_from(boxes[1]);
    platform_api->test_key_down(COG_KEY_ENTER);
    STEP_TOLD(of_left(boxes[1], COG_UI_DOWN, 15, 5));
    CHECK_EQ_UINT(COG_UI_FOCUSED | COG_UI_PRESSED, ui_states_of(boxes[1]) & ~(uint32_t)COG_UI_HOVERED);
    STEP_TOLD_NONE();
    point_to(26, 6);
    platform_api->test_key_up(COG_KEY_ENTER);
    STEP_TOLD(of_left(boxes[1], COG_UI_UP, 15, 5), of_left(boxes[1], COG_UI_CLICK, 15, 5));
    // The second, in one update, comes soon after the first, which makes it a double one.
    tap(COG_KEY_ENTER);
    STEP_TOLD(of_left(boxes[1], COG_UI_DOWN, 15, 5), of_left(boxes[1], COG_UI_UP, 15, 5),
              of_left(boxes[1], COG_UI_CLICK, 15, 5), of_left(boxes[1], COG_UI_DOUBLE_CLICK, 15, 5));
    STEP_TOLD_NONE();
}

FOCUS_TEST(ui_presses_what_has_focus_at_its_centre_by_the_press_action, pressing_by_the_action)

// ---- the press follows its element
// Go's TestAPressByTheActionFollowsItsElement.

static void following_the_pressed(void) {
    cog_entity box;
    place_boxes(make_ui(), 1, &box);
    CHECK(platform_api->test_step());
    navigate_from(box);
    platform_api->test_key_down(COG_KEY_ENTER);
    CHECK(platform_api->test_step());
    element_of(box)->edges.left = 20;
    CHECK(platform_api->test_step());
    platform_api->test_key_up(COG_KEY_ENTER);
    STEP_TOLD(of_left(box, COG_UI_UP, 25, 5), of_left(box, COG_UI_CLICK, 25, 5));
}

FOCUS_TEST(ui_follows_the_element_the_press_action_holds, following_the_pressed)

// ---- what the action presses looks pressed until it is released
// Go's TestWhatTheActionPressesLooksPressedUntilItIsReleased.

static void looking_pressed(void) {
    cog_entity boxes[2];
    place_boxes(make_ui(), 2, boxes);
    point_to(500, 150);
    CHECK(platform_api->test_step());
    navigate_from(boxes[0]);
    platform_api->test_key_down(COG_KEY_ENTER);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(COG_UI_PRESSED | COG_UI_FOCUSED, ui_states_of(boxes[0]));
    // Focus moved away leaves it held.
    tap_step(COG_KEY_RIGHT);
    CHECK_EQ_UINT(COG_UI_PRESSED, ui_states_of(boxes[0]));
    CHECK_EQ_UINT(COG_UI_FOCUSED, ui_states_of(boxes[1]));
    platform_api->test_key_up(COG_KEY_ENTER);
    STEP_TOLD(of_left(boxes[0], COG_UI_UP, 5, 5));
    CHECK_EQ_UINT(0, ui_states_of(boxes[0]));
}

FOCUS_TEST(ui_shows_what_the_press_action_holds_pressed_until_its_release, looking_pressed)

// ---- the release clicks only while the element has focus
// Go's TestAReleaseOfTheActionClicksOnlyWhileTheElementHasFocus. Changed: the element gone, its hold is cancelled, as
// the pointer's is, after focus passed on is told of.

static void clicking_only_with_focus(void) {
    cog_entity boxes[3];
    place_boxes(make_ui(), 3, boxes);
    CHECK(platform_api->test_step());
    navigate_from(boxes[1]);
    // It was moved off it.
    platform_api->test_key_down(COG_KEY_ENTER);
    tap(COG_KEY_RIGHT);
    platform_api->test_key_up(COG_KEY_ENTER);
    STEP_TOLD(of_left(boxes[1], COG_UI_DOWN, 15, 5), focus(boxes[1], COG_UI_FOCUS_OUT, 0, 0),
              focus(boxes[2], COG_UI_FOCUS_IN, 0, 0), of_left(boxes[1], COG_UI_UP, 15, 5));
    // And back.
    tap_step(COG_KEY_LEFT);
    platform_api->test_key_down(COG_KEY_ENTER);
    tap(COG_KEY_RIGHT);
    tap(COG_KEY_LEFT);
    CHECK(platform_api->test_step());
    platform_api->test_key_up(COG_KEY_ENTER);
    STEP_TOLD(of_left(boxes[1], COG_UI_UP, 15, 5), of_left(boxes[1], COG_UI_CLICK, 15, 5));
    // Nothing has it any more.
    platform_api->test_key_down(COG_KEY_ENTER);
    CHECK(platform_api->test_step());
    ui_api->focus(ui, (cog_entity){});
    CHECK(platform_api->test_step());
    platform_api->test_key_up(COG_KEY_ENTER);
    STEP_TOLD(of_left(boxes[1], COG_UI_UP, 15, 5));
    // The element went, and focus passed on.
    navigate_from(boxes[1]);
    platform_api->test_key_down(COG_KEY_ENTER);
    CHECK(platform_api->test_step());
    destroy(boxes[1]);
    CHECK(platform_api->test_step());
    STEP_TOLD(focus(boxes[1], COG_UI_FOCUS_OUT, 0, 0), focus(boxes[0], COG_UI_FOCUS_IN, 0, 0),
              of_left(boxes[1], COG_UI_CANCEL, 15, 5));
    platform_api->test_key_up(COG_KEY_ENTER);
    STEP_TOLD_NONE();
}

FOCUS_TEST(ui_clicks_by_the_press_action_only_while_the_element_has_focus, clicking_only_with_focus)

// ---- while the look is hidden the press only shows it
// Go's TestWhileTheLookIsHiddenThePressOnlyShowsIt.

static void pressing_while_hidden(void) {
    cog_entity box;
    place_boxes(make_ui(), 1, &box);
    CHECK(platform_api->test_step());
    ui_api->focus(ui, box);
    CHECK(platform_api->test_step());
    tap(COG_KEY_ENTER);
    STEP_TOLD_NONE();
    CHECK_EQ_UINT(COG_UI_FOCUSED, ui_states_of(box));
    tap(COG_KEY_ENTER);
    STEP_TOLD(of_left(box, COG_UI_DOWN, 5, 5), of_left(box, COG_UI_UP, 5, 5), of_left(box, COG_UI_CLICK, 5, 5));
    // The pointer hides it again, the press it was held by clicking all the same, a double click of the one before.
    platform_api->test_key_down(COG_KEY_ENTER);
    CHECK(platform_api->test_step());
    point_to(300, 150);
    platform_api->test_key_up(COG_KEY_ENTER);
    STEP_TOLD(of_left(box, COG_UI_UP, 5, 5), of_left(box, COG_UI_CLICK, 5, 5), of_left(box, COG_UI_DOUBLE_CLICK, 5, 5));
    tap(COG_KEY_ENTER);
    STEP_TOLD_NONE();
}

FOCUS_TEST(ui_only_shows_the_focused_look_by_a_press_while_it_is_hidden, pressing_while_hidden)

// ---- what is disabled, or nothing focused, is not pressed
// Go's TestADisabledElementIsNotPressedByTheAction and TestWhileNothingIsFocusedThePressDoesNothing.

static void pressing_nothing(void) {
    cog_entity box;
    place_boxes(make_ui(), 1, &box);
    ui_api->set_settings(ui, &(cog_ui_settings){.always_show_focus = true});
    point_to(5, 5);
    CHECK(platform_api->test_step());
    tap(COG_KEY_ENTER);
    STEP_TOLD_NONE();
    navigate_from(box);
    element_of(box)->states = COG_UI_DISABLED;
    CHECK(platform_api->test_step());
    tap(COG_KEY_ENTER);
    STEP_TOLD_NONE();
}

FOCUS_TEST(ui_presses_nothing_disabled_and_nothing_while_nothing_has_focus, pressing_nothing)

// ---- a press lost ends with one cancel
// Go's TestAPressByTheActionLostEndsWithOneCancel: the release made up a key cancelled as the window loses focus, and
// its window closing left out.

static void losing_the_press(void) {
    cog_entity box;
    cog_entity root = make_ui();
    place_boxes(root, 1, &box);
    CHECK(platform_api->test_step());
    for (int lose = 0; lose < 2; lose++) {
        navigate_from(box);
        platform_api->test_key_down(COG_KEY_ENTER);
        CHECK(platform_api->test_step());
        if (lose == 0) platform_api->test_window_focus(false);
        else element_of(box)->states = COG_UI_DISABLED;
        if (lose == 1) CHECK(platform_api->test_step());
        STEP_TOLD(of_left(box, COG_UI_CANCEL, 5, 5));
        if (lose == 0) platform_api->test_window_focus(true);
        else platform_api->test_key_up(COG_KEY_ENTER);
        STEP_TOLD_NONE();
    }
}

FOCUS_TEST(ui_ends_a_press_action_lost_with_one_cancel, losing_the_press)

// ---- a press held already is made anew, and a held one acts once
// Go's TestAPressOfTheActionHeldAlreadyIsMadeAnew, by Enter beside the gamepad's south button, and
// TestAPressOfTheActionHeldActsOnce.

static void pressing_anew(void) {
    cog_entity boxes[2];
    place_boxes(make_ui(), 2, boxes);
    platform_api->test_gamepad_connect(0, COG_GAMEPAD_FAMILY_UNKNOWN);
    CHECK(platform_api->test_step());
    navigate_from(boxes[0]);
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_SOUTH);
    STEP_TOLD(of_left(boxes[0], COG_UI_DOWN, 5, 5));
    for (int i = 0; i < 8; i++) STEP_TOLD_NONE();
    tap(COG_KEY_ENTER);
    STEP_TOLD(of_left(boxes[0], COG_UI_CANCEL, 5, 5), of_left(boxes[0], COG_UI_DOWN, 5, 5),
              of_left(boxes[0], COG_UI_UP, 5, 5), of_left(boxes[0], COG_UI_CLICK, 5, 5));
    platform_api->test_gamepad_button_up(0, COG_GAMEPAD_SOUTH);
    STEP_TOLD_NONE();
}

FOCUS_TEST(ui_makes_a_press_held_already_anew_and_acts_once_on_a_held_one, pressing_anew)

// ---- a gamepad button released and pressed again between two updates is pressed anew
// New in cog: the hold never looks released, but the button was pressed since the last update, as
// platform_api->is_gamepad_button_pressed says, so it acts again, as a key's ordered events do.

static void pressing_again_between_updates(void) {
    cog_entity boxes[3];
    place_boxes(make_ui(), 3, boxes);
    platform_api->test_gamepad_connect(0, COG_GAMEPAD_FAMILY_UNKNOWN);
    CHECK(platform_api->test_step());
    navigate_from(boxes[0]);
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_DPAD_RIGHT);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(boxes[1]);
    platform_api->test_gamepad_button_up(0, COG_GAMEPAD_DPAD_RIGHT);
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_DPAD_RIGHT);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(boxes[2]);
    platform_api->test_gamepad_button_up(0, COG_GAMEPAD_DPAD_RIGHT);
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_SOUTH);
    STEP_TOLD(of_left(boxes[2], COG_UI_DOWN, 25, 5));
    platform_api->test_gamepad_button_up(0, COG_GAMEPAD_SOUTH);
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_SOUTH);
    STEP_TOLD(of_left(boxes[2], COG_UI_UP, 25, 5), of_left(boxes[2], COG_UI_CLICK, 25, 5),
              of_left(boxes[2], COG_UI_DOWN, 25, 5));
}

FOCUS_TEST(ui_presses_a_gamepad_button_released_and_pressed_again_between_two_updates_anew, pressing_again_between_updates)

// ---- a repeat of a press presses nothing
// Go's TestARepeatOfAPressPressesNothing, but for dismissing, which is another's.

static void repeating_a_press(void) {
    cog_entity box;
    place_boxes(make_ui(), 1, &box);
    CHECK(platform_api->test_step());
    navigate_from(box);
    platform_api->test_key_down(COG_KEY_ENTER);
    platform_api->test_key_down(COG_KEY_ENTER);
    STEP_TOLD(of_left(box, COG_UI_DOWN, 5, 5));
    platform_api->test_key_down(COG_KEY_ENTER);
    platform_api->test_key_up(COG_KEY_ENTER);
    STEP_TOLD(of_left(box, COG_UI_UP, 5, 5), of_left(box, COG_UI_CLICK, 5, 5));
}

FOCUS_TEST(ui_presses_nothing_on_a_repeat_of_the_press_action, repeating_a_press)

// ---- the pointer's button and the press action are held apart
// Go's TestThePointersButtonAndTheActionAreHeldApart, but for the cursor's shape and drags, which are others', and
// TestAClickByThePointerAndOneByTheActionMakeNoDoubleOne.

static void holding_apart(void) {
    cog_entity boxes[2];
    place_boxes(make_ui(), 2, boxes);
    point_to(300, 150);
    CHECK(platform_api->test_step());
    navigate_from(boxes[0]);
    platform_api->test_key_down(COG_KEY_ENTER);
    STEP_TOLD(of_left(boxes[0], COG_UI_DOWN, 5, 5));
    CHECK(!ui_api->is_pointer_taken(ui));
    click(15, 5);
    STEP_TOLD(of_left(boxes[1], COG_UI_DOWN, 15, 5), of_left(boxes[1], COG_UI_UP, 15, 5),
              of_left(boxes[1], COG_UI_CLICK, 15, 5), focus(boxes[0], COG_UI_FOCUS_OUT, 15, 5),
              focus(boxes[1], COG_UI_FOCUS_IN, 15, 5));
    ui_api->focus(ui, boxes[0]);
    CHECK(platform_api->test_step());
    platform_api->test_key_up(COG_KEY_ENTER);
    STEP_TOLD(of_left(boxes[0], COG_UI_UP, 5, 5), of_left(boxes[0], COG_UI_CLICK, 5, 5));
    // A click by each, twice, past the double-click time from that one, makes no double one.
    for (int i = 0; i < 5; i++) CHECK(platform_api->test_step());
    for (int i = 0; i < 2; i++) {
        tap(COG_KEY_ENTER);
        click(5, 5);
    }
    CHECK(platform_api->test_step());
    uint32_t doubles = 0;
    for (uint32_t i = 0; i < told_count; i++) doubles += told[i].kind == COG_UI_DOUBLE_CLICK;
    CHECK_EQ_UINT(0, doubles);
}

FOCUS_TEST(ui_holds_the_pointers_button_and_the_press_action_apart, holding_apart)

// ---- clicks by the action are double wherever the pointer is
// Go's TestClicksByTheActionAreDoubleWhereverThePointerIs.

static void double_clicking_by_the_action(void) {
    cog_entity box;
    place_boxes(make_ui(), 1, &box);
    CHECK(platform_api->test_step());
    navigate_from(box);
    tap_step(COG_KEY_ENTER);
    point_to(300, 150);
    tap(COG_KEY_ENTER);
    STEP_TOLD(of_left(box, COG_UI_DOWN, 5, 5), of_left(box, COG_UI_UP, 5, 5), of_left(box, COG_UI_CLICK, 5, 5),
              of_left(box, COG_UI_DOUBLE_CLICK, 5, 5));
    // Too late for one.
    for (int i = 0; i < 8; i++) CHECK(platform_api->test_step());
    tap_step(COG_KEY_ENTER);
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
    tap(COG_KEY_ENTER);
    STEP_TOLD(of_left(box, COG_UI_DOWN, 5, 5), of_left(box, COG_UI_UP, 5, 5), of_left(box, COG_UI_CLICK, 5, 5));
}

FOCUS_TEST(ui_double_clicks_by_the_press_action_wherever_the_pointer_is, double_clicking_by_the_action)

// ---- a click moves focus only where something has it, onto the focusable target clicked
// Go's TestAClickMovesFocusOnlyWhereSomethingHasIt, TestAClickMovesFocusOnlyOntoWhatIsFocusable and
// TestAButtonIsFocusableByItself, cog's focusable element a target by its flag alone.

static void clicking_focus_on(void) {
    cog_entity root = make_ui();
    cog_entity boxes[2];
    place_boxes(root, 2, boxes);
    cog_ui_element target = focusable(20, 0, 10, 10);
    target.flags = (target.flags & ~(uint32_t)COG_UI_FOCUSABLE) | COG_UI_TARGET;
    element(root, target);
    cog_entity holder = element(root, focusable(30, 0, 10, 10));
    element(holder, (cog_ui_element){.width = 10, .height = 10, .color = grey});
    CHECK(platform_api->test_step());
    click(15, 5);
    CHECK(platform_api->test_step());
    CHECK(!ui_api->get_focus(ui).index);
    const cog_mouse_button buttons[] = {COG_MOUSE_LEFT, COG_MOUSE_RIGHT};
    for (int b = 0; b < 2; b++) {
        ui_api->focus(ui, boxes[0]);
        CHECK(platform_api->test_step());
        point_to(15, 5);
        platform_api->test_mouse_button_down(buttons[b]);
        platform_api->test_mouse_button_up(buttons[b]);
        CHECK(platform_api->test_step());
        CHECK_FOCUS(boxes[1]);
        CHECK(told_count >= 2);
        CHECK_EQ_UINT(COG_UI_FOCUS_OUT, told[told_count - 2].kind);
        CHECK_EQ_UINT(COG_UI_FOCUS_IN, told[told_count - 1].kind);
    }
    // No click, no move.
    ui_api->focus(ui, boxes[0]);
    point_to(15, 5);
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
    CHECK(platform_api->test_step());
    point_to(300, 150);
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(boxes[0]);
    // Onto no target that takes no focus, and onto one that does by what is inside it.
    click(25, 5);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(boxes[0]);
    click(35, 5);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(holder);
}

FOCUS_TEST(ui_moves_focus_by_a_click_only_where_something_has_it_onto_the_focusable_target, clicking_focus_on)

// ---- navigation stays taken for the rest of the update though the game clears focus
// The ticket's Resume: Enter on a focused button that clears focus as it is clicked.

static cog_entity resume;
static bool taken_after_clearing;

static void clearing_on_resume(void) {
    for (uint32_t i = 0; i < told_count; i++) {
        if (told[i].kind != COG_UI_CLICK || !same_entity(told[i].entity, resume)) continue;
        ui_api->focus(ui, (cog_entity){});
        taken_after_clearing = ui_api->is_navigation_taken(ui);
    }
}

static void resuming(void) {
    place_boxes(make_ui(), 1, &resume);
    CHECK(platform_api->test_step());
    CHECK(!ui_api->is_navigation_taken(ui));
    navigate_from(resume);
    CHECK(ui_api->is_navigation_taken(ui));
    react = clearing_on_resume;
    tap_step(COG_KEY_ENTER);
    CHECK(taken_after_clearing);
    CHECK(ui_api->is_navigation_taken(ui));
    CHECK(!ui_api->get_focus(ui).index);
    CHECK(platform_api->test_step());
    CHECK(!ui_api->is_navigation_taken(ui));
}

FOCUS_TEST(ui_keeps_navigation_taken_for_the_rest_of_an_update_whose_enter_cleared_focus, resuming)
