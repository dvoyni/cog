// Focus keepers and dismissing (api.md, ui; architecture.md, UI, Focus), each in a child stepping an offscreen
// cog_test_run of a 640 by 200 target under an orthographic camera of one unit a pixel, eight steps a second, one update
// each, whose update takes the input, keeps its interactions, lets the game react where a test gives it a reaction, and
// lays the tree out: keepers taking focus to the first inside, or the one with COG_UI_FOCUS_FIRST, and giving it back,
// navigation and clicks kept inside, keepers stacking, the game's ui_api->focus outside a keeper, a keeper with nothing
// inside having focus itself, COG_UI_DISMISS by cancel and by ui_api->dismiss from a close callback, and what keepers
// cost.
//
// Go's keeper tests at 6986f91c (libs/ui/focuskeeper_test.go, and the plugin's plugins/ui/focuskeeper_test.go for
// cancel's bindings) are each named where they are ported, with where cog changed. Throughout: cog has no IDs, so a
// keeper is its entity and Go's tests of keepers without IDs or sharing them have no counterpart, nor have those of
// windows, of trees declared anew, of a minimized window, of a random tree, or of what a layout settles apart from what
// is taken; interactions carry no rectangle; a keeper settles as ui_api->update lays the tree out, and what that does to
// focus is told at the next ui_api->input, where Go told it in the update that settled it; Go's menu of boxes 1 and 2 is
// a row of two at the root's top left, and its dialogs 10 and 20 are rows at 20 and 40 down, of boxes 11 and 12, and 21
// and 22.

#include "ui/builtin/ui.h"
#include "cog.h"
#include "test.h"

#include "scene/builtin/offscreen.h"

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

static const float step_time = 0.125f;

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

static const cog_transform at_origin = {{0, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}};

static cog_entity camera_of(cog_camera camera) {
    camera.projection = COG_CAMERA_ORTHOGRAPHIC;
    return node_with((cog_entity){}, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                     (const void *const[]){&at_origin, &camera}, 2);
}

static cog_entity root_under(cog_entity camera) {
    return element(camera, (cog_ui_element){.width = target_width, .height = target_height});
}

// The scene and its ui under an orthographic camera at the origin of one unit a pixel, with a root as large as the
// target, which shows nothing: a root's space is the window's.
static cog_entity make_ui(void) {
    scene_world = ecs_api->world_create();
    scene = scene_api->create(scene_world);
    ui = ui_api->create(scene);
    react = nullptr;
    platform_api->set_update_rate(1 / step_time, 0);
    platform_api->on_update(update_ui, nullptr);
    platform_api->on_render(render_scene, nullptr);
    scene_camera = camera_of((cog_camera){.clear_color = {0, 0, 0, 255}});
    return root_under(scene_camera);
}

static cog_ui_element *element_of(cog_entity entity) {
    return ecs_api->entity_write(scene_world, entity, ui_api->element_component());
}

static const cog_color grey = {100, 100, 100, 255};

// Go's declareBox: a grey panel 10 by 10 with flags, in its parent's line.
static cog_entity box(cog_entity parent, uint32_t flags) {
    return element(parent, (cog_ui_element){.flags = flags, .width = 10, .height = 10, .color = grey});
}

// Go's declareFocusableBox.
static cog_entity focusable_box(cog_entity parent) {
    return box(parent, COG_UI_FOCUSABLE);
}

// Go's declareFocusable: a focusable box of width by height placed by its left and top edges at x, y.
static cog_entity focusable_at(cog_entity parent, float x, float y, float width, float height) {
    return element(parent, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP | COG_UI_FOCUSABLE,
                                            .edges = {x, y, 0, 0},
                                            .width = width,
                                            .height = height,
                                            .color = grey});
}

// A row as large as what is in it, placed by its left and top edges at x, y, with flags.
static cog_entity row_at(cog_entity parent, float x, float y, uint32_t flags) {
    return element(parent, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP | COG_UI_AUTO_SIZE | flags,
                                            .layout = COG_UI_HORIZONTAL,
                                            .edges = {x, y, 0, 0}});
}

// Go's declareDialog: a row keeping focus inside it, at least 5 by 5, at 0, y, with flags more.
static cog_entity dialog_at(cog_entity parent, float y, uint32_t flags) {
    cog_entity dialog = row_at(parent, 0, y, COG_UI_KEEP_FOCUS_INSIDE | flags);
    element_of(dialog)->min_width = 5;
    element_of(dialog)->min_height = 5;
    return dialog;
}

// A dialog and the boxes inside it.
typedef struct dialog {
    cog_entity entity, boxes[2];
} dialog;

// Go's placeMenu: the root, and the menu of boxes 1 and 2 at its top left.
typedef struct menu {
    cog_entity root, boxes[2];
} menu;

static menu make_menu(void) {
    menu m = {.root = make_ui()};
    cog_entity row = row_at(m.root, 0, 0, 0);
    m.boxes[0] = focusable_box(row);
    m.boxes[1] = focusable_box(row);
    return m;
}

// Go's declareFirstDialog and declareSecondDialog: the dialog at y of two focusable boxes.
static dialog dialog_of_two(cog_entity parent, float y) {
    dialog d = {.entity = dialog_at(parent, y, 0)};
    d.boxes[0] = focusable_box(d.entity);
    d.boxes[1] = focusable_box(d.entity);
    return d;
}

static dialog first_dialog(cog_entity root) {
    return dialog_of_two(root, 20);
}

static dialog second_dialog(cog_entity root) {
    return dialog_of_two(root, 40);
}

// Go's declareEmptyDialog: a dialog at y of a box that is not focusable.
static cog_entity empty_dialog(cog_entity parent, float y) {
    cog_entity dialog = dialog_at(parent, y, 0);
    box(dialog, 0);
    return dialog;
}

// Destroys entity and all inside it, drained at once.
static void destroy(cog_entity entity) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    scene_api->node_destroy_subtree(scene_world, buffer, entity);
    drain(scene_world, buffer);
}

// Focuses entity, the look shown always, and steps once past what that tells: Go's newNavigator.
static void navigate_from(cog_entity entity) {
    ui_api->set_settings(ui, &(cog_ui_settings){.always_show_focus = true});
    ui_api->focus(ui, entity);
    CHECK(platform_api->test_step());
}

static void point_to(float x, float y) {
    platform_api->test_mouse_move((cog_vec2){x, y});
}

static void click(float x, float y) {
    point_to(x, y);
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
}

static void tap(cog_key key) {
    platform_api->test_key_down(key);
    platform_api->test_key_up(key);
}

static void tap_shifted(cog_key key) {
    platform_api->test_key_down(COG_KEY_LEFT_SHIFT);
    tap(key);
    platform_api->test_key_up(COG_KEY_LEFT_SHIFT);
}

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

static const char *const kind_names[] = {"DOWN",      "UP",        "CLICK",      "DOUBLE_CLICK", "LONG_PRESS",
                                         "IN",        "OUT",       "CANCEL",     "DWELL",        "FOCUS_IN",
                                         "FOCUS_OUT", "DRAG_START", "DRAG",      "DRAG_END",     "DISMISS",
                                         "ADJUST"};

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

// An interaction of kind on entity with no button, the pointer at x, y.
static want of(cog_entity entity, cog_ui_interaction_kind kind, float x, float y) {
    return (want){entity, kind, 0, x, y};
}

// Go's expectDismissed: steps once, then taps cancel and checks the update tells of keeper's dismissal alone, the
// pointer where it has not moved, at the origin.
#define CHECK_DISMISSED(keeper)                                                                                        \
    do {                                                                                                               \
        CHECK(platform_api->test_step());                                                                              \
        tap(COG_KEY_ESCAPE);                                                                                           \
        STEP_TOLD(of((keeper), COG_UI_DISMISS, 0, 0));                                                                 \
    } while (0)

// Go's expectNotDismissed.
#define CHECK_NOT_DISMISSED()                                                                                          \
    do {                                                                                                               \
        CHECK(platform_api->test_step());                                                                              \
        tap(COG_KEY_ESCAPE);                                                                                           \
        STEP_TOLD_NONE();                                                                                              \
    } while (0)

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

#define KEEPER_TEST(name, fn)                                                                                          \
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

// ---- focus moves into a dialog and back once it goes
// Go's TestFocusMovesIntoADialogAndBackOnceItGoes.

static void moving_in_and_back(void) {
    menu m = make_menu();
    CHECK(platform_api->test_step());
    navigate_from(m.boxes[1]);
    dialog d = first_dialog(m.root);
    CHECK(platform_api->test_step());
    STEP_TOLD(of(m.boxes[1], COG_UI_FOCUS_OUT, 0, 0), of(d.boxes[0], COG_UI_FOCUS_IN, 0, 0));
    STEP_TOLD_NONE();
    tap_step(COG_KEY_RIGHT);
    CHECK_FOCUS(d.boxes[1]);
    // It is not moved anew to the first while the dialog stays.
    CHECK(platform_api->test_step());
    CHECK_FOCUS(d.boxes[1]);
    destroy(d.entity);
    CHECK(platform_api->test_step());
    STEP_TOLD(of(d.boxes[1], COG_UI_FOCUS_OUT, 0, 0), of(m.boxes[1], COG_UI_FOCUS_IN, 0, 0));
    CHECK_NOT_DISMISSED();
}

KEEPER_TEST(ui_moves_focus_into_a_keeper_and_back_once_it_goes, moving_in_and_back)

// ---- a dialog takes focus where nothing has it, and leaves nothing with it
// Go's TestADialogTakesFocusWhereNothingHasItAndLeavesNothingWithIt: the player has not used navigation, so the look
// stays hidden.

static void taking_focus_from_nothing(void) {
    menu m = make_menu();
    CHECK(platform_api->test_step());
    dialog d = first_dialog(m.root);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(d.boxes[0]);
    const cog_entity all[] = {m.boxes[0], m.boxes[1], d.entity, d.boxes[0], d.boxes[1]};
    for (uint32_t i = 0; i < 5; i++) CHECK_EQ_UINT(0, ui_states_of(all[i]));
    destroy(d.entity);
    CHECK(platform_api->test_step());
    CHECK(!ui_api->get_focus(ui).index);
}

KEEPER_TEST(ui_has_a_keeper_take_focus_where_nothing_has_it_and_leave_nothing_with_it, taking_focus_from_nothing)

// ---- a dialog's first element is that marked or else the first in the tree
// Go's TestADialogsFirstElementIsThatMarkedOrElseTheFirstInTheTree, each case a dialog of its own at 20 down made,
// stepped and destroyed in turn. Changed: cog has no layers among a tree's elements, nor elements without IDs.

static void first_inside_cases(void) {
    menu m = make_menu();
    CHECK(platform_api->test_step());
    const char *names[] = {"the first in the tree",      "the one marked",
                           "the first of those marked",  "none disabled or not focusable",
                           "one deep inside",            "one that floats on what is inside",
                           "none its grid has no cell for", "what is inside before itself"};
    for (uint32_t c = 0; c < 8; c++) {
        cog_entity made = {}, want = {};
        if (c < 3) {
            made = dialog_at(m.root, 20, 0);
            cog_entity first = focusable_box(made);
            cog_entity second = box(made, COG_UI_FOCUSABLE | (c ? COG_UI_FOCUS_FIRST : 0));
            box(made, COG_UI_FOCUSABLE | (c == 2 ? COG_UI_FOCUS_FIRST : 0));
            want = c ? second : first;
        } else if (c == 3) {
            made = dialog_at(m.root, 20, 0);
            cog_entity disabled = box(made, COG_UI_FOCUSABLE | COG_UI_FOCUS_FIRST);
            element_of(disabled)->states = COG_UI_DISABLED;
            box(made, COG_UI_FOCUS_FIRST);
            want = focusable_box(made);
        } else if (c == 4) {
            made = row_at(m.root, 0, 20, 0);
            box(made, COG_UI_FOCUSABLE | COG_UI_FOCUS_FIRST);
            cog_entity dialog = dialog_at(made, 0, 0);
            cog_entity outer = element(dialog, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL});
            cog_entity inner = element(outer, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL});
            want = focusable_box(inner);
        } else if (c == 5) {
            made = dialog_at(m.root, 20, 0);
            want = box(box(made, 0), COG_UI_FLOATING | COG_UI_FOCUSABLE);
        } else if (c == 6) {
            made = dialog_at(m.root, 20, 0);
            cog_entity grid = element(made, (cog_ui_element){.flags = COG_UI_AUTO_SIZE,
                                                             .layout = COG_UI_GRID,
                                                             .columns = 1,
                                                             .rows = 1});
            box(grid, 0);
            focusable_box(grid);
            want = focusable_box(made);
        } else {
            made = dialog_at(m.root, 20, COG_UI_FOCUSABLE | COG_UI_FOCUS_FIRST);
            want = focusable_box(made);
        }
        CHECK(platform_api->test_step());
        test_check(same_entity(want, ui_api->get_focus(ui)), __FILE__, __LINE__, names[c]);
        destroy(made);
        CHECK(platform_api->test_step());
        CHECK(!ui_api->get_focus(ui).index);
    }
}

KEEPER_TEST(ui_has_a_keeper_focus_the_first_marked_inside_or_else_the_first, first_inside_cases)

// ---- navigation stays inside a dialog
// Go's TestNavigationStaysInsideADialog: 1 at the origin, the dialog at 20 of 11, which names 1 above it and 12 below,
// and 12 beside it, 2 at 50 and 3 at 25, 20.

static void staying_inside(void) {
    cog_entity root = make_ui();
    focusable_at(root, 0, 0, 10, 10);
    cog_entity dialog = row_at(root, 20, 0, COG_UI_KEEP_FOCUS_INSIDE);
    cog_entity eleven = focusable_box(dialog), twelve = focusable_box(dialog);
    cog_entity one = scene_api->node_get_first_child(scene_world, root);
    const cog_ui_neighbours named = {.up = one, .down = twelve};
    put(scene_world, eleven, ui_api->neighbours_component(), &named);
    focusable_at(root, 50, 0, 10, 10);
    focusable_at(root, 25, 20, 10, 10);
    CHECK(platform_api->test_step());
    const struct {
        cog_entity from, to;
        cog_key key;
        bool shifted;
    } cases[] = {
        {eleven, eleven, COG_KEY_LEFT, false}, {twelve, twelve, COG_KEY_RIGHT, false},
        {twelve, twelve, COG_KEY_DOWN, false}, {eleven, twelve, COG_KEY_RIGHT, false},
        {eleven, eleven, COG_KEY_UP, false},   {eleven, twelve, COG_KEY_DOWN, false},
        {twelve, eleven, COG_KEY_TAB, false},  {eleven, twelve, COG_KEY_TAB, true},
    };
    for (uint32_t c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        navigate_from(cases[c].from);
        if (cases[c].shifted) tap_shifted(cases[c].key);
        else tap(cases[c].key);
        CHECK(platform_api->test_step());
        char message[64];
        snprintf(message, sizeof message, "case %u", c);
        test_check(same_entity(cases[c].to, ui_api->get_focus(ui)), __FILE__, __LINE__, message);
    }
}

KEEPER_TEST(ui_keeps_navigation_inside_a_keeper, staying_inside)

// ---- an element inside that goes passes focus to what is nearest inside, though something outside is nearer
// Go's TestFocusPassesToTheNearestInsideADialog.

static void passing_inside(void) {
    cog_entity root = make_ui();
    cog_entity dialog = row_at(root, 20, 0, COG_UI_KEEP_FOCUS_INSIDE);
    cog_entity eleven = focusable_box(dialog);
    element(dialog, (cog_ui_element){.width = 50});
    cog_entity twelve = focusable_box(dialog);
    focusable_at(root, 80, 10, 10, 10);
    CHECK(platform_api->test_step());
    navigate_from(twelve);
    CHECK_FOCUS(twelve);
    destroy(twelve);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(eleven);
}

KEEPER_TEST(ui_passes_focus_to_the_nearest_inside_a_keeper, passing_inside)

// ---- a click takes no focus outside a dialog
// Go's TestAClickTakesNoFocusOutsideADialog: the pointer is not kept inside, so what is outside is clicked all the
// same.

static void clicking_outside(void) {
    menu m = make_menu();
    dialog d = first_dialog(m.root);
    CHECK(platform_api->test_step());
    navigate_from(d.boxes[0]);
    click(15, 5);
    STEP_TOLD((want){m.boxes[1], COG_UI_DOWN, COG_MOUSE_LEFT, 15, 5}, (want){m.boxes[1], COG_UI_UP, COG_MOUSE_LEFT, 15, 5},
              (want){m.boxes[1], COG_UI_CLICK, COG_MOUSE_LEFT, 15, 5});
    CHECK_FOCUS(d.boxes[0]);
    click(15, 25);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(d.boxes[1]);
}

KEEPER_TEST(ui_takes_no_focus_outside_a_keeper_by_a_click, clicking_outside)

// ---- dismissing tells the dialog, with where the pointer is
// Go's TestDismissTellsTheDialogWithWhereItIsAndWhereThePointerIs, and the plugin's
// TestWhileTheFocusedLookIsHiddenOKOnlyShowsItAndCancelActsAtOnce and TestAKeyHeldPressesAndDismissesOnce: held, by a
// key the system repeats or by a gamepad's button, cancel acts once.

static void dismissing(void) {
    menu m = make_menu();
    dialog d = first_dialog(m.root);
    CHECK(platform_api->test_step());
    point_to(7, 8);
    CHECK(platform_api->test_step());
    CHECK(!ui_api->is_focus_shown(ui));
    // It acts at once, though the look is hidden, and shows it.
    platform_api->test_key_down(COG_KEY_ESCAPE);
    STEP_TOLD(of(d.entity, COG_UI_DISMISS, 7, 8));
    CHECK(ui_api->is_focus_shown(ui));
    platform_api->test_key_down(COG_KEY_ESCAPE);
    STEP_TOLD_NONE();
    platform_api->test_key_up(COG_KEY_ESCAPE);
    STEP_TOLD_NONE();
    tap(COG_KEY_ENTER);
    STEP_TOLD((want){d.boxes[0], COG_UI_DOWN, COG_MOUSE_LEFT, 5, 25}, (want){d.boxes[0], COG_UI_UP, COG_MOUSE_LEFT, 5, 25},
              (want){d.boxes[0], COG_UI_CLICK, COG_MOUSE_LEFT, 5, 25});
    // The pointer hides the look again; the gamepad's cancel acts at once, and once while held.
    point_to(9, 8);
    CHECK(platform_api->test_step());
    platform_api->test_gamepad_connect(0);
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_EAST);
    STEP_TOLD(of(d.entity, COG_UI_DISMISS, 9, 8));
    for (int i = 0; i < 8; i++) STEP_TOLD_NONE();
    platform_api->test_gamepad_button_up(0, COG_GAMEPAD_EAST);
    STEP_TOLD_NONE();
}

KEEPER_TEST(ui_tells_the_innermost_keeper_of_cancel_at_once_and_once_a_press, dismissing)

// ---- with no dialog dismissing does nothing
// Go's TestWithNoDialogDismissDoesNothing: it is none of ui's, so the look stays hidden.

static void dismissing_nothing(void) {
    menu m = make_menu();
    CHECK(platform_api->test_step());
    ui_api->focus(ui, m.boxes[0]);
    CHECK_NOT_DISMISSED();
    CHECK(!ui_api->is_focus_shown(ui));
    tap(COG_KEY_ENTER);
    STEP_TOLD_NONE();
}

KEEPER_TEST(ui_dismisses_nothing_and_shows_nothing_with_no_keeper, dismissing_nothing)

// ---- a disabled dialog is not dismissed and keeps focus
// Go's TestADisabledDialogIsNotDismissedAndKeepsFocus: what is inside it is disabled too, so it has focus itself.

static void dismissing_disabled(void) {
    menu m = make_menu();
    dialog d = first_dialog(m.root);
    element_of(d.entity)->states = COG_UI_DISABLED;
    CHECK(platform_api->test_step());
    CHECK_FOCUS(d.entity);
    CHECK_NOT_DISMISSED();
}

KEEPER_TEST(ui_neither_dismisses_a_disabled_keeper_nor_takes_its_focus, dismissing_disabled)

// ---- dialogs stack
// Go's TestDialogsStack.

static void stacking(void) {
    menu m = make_menu();
    CHECK(platform_api->test_step());
    navigate_from(m.boxes[1]);
    dialog one = first_dialog(m.root);
    CHECK(platform_api->test_step());
    tap_step(COG_KEY_RIGHT);
    dialog two = second_dialog(m.root);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(two.boxes[0]);
    CHECK_DISMISSED(two.entity);
    tap_step(COG_KEY_UP);
    CHECK_FOCUS(two.boxes[0]);
    destroy(two.entity);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(one.boxes[1]);
    CHECK_DISMISSED(one.entity);
    destroy(one.entity);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(m.boxes[1]);
}

KEEPER_TEST(ui_stacks_keepers, stacking)

// ---- dialogs that go together give focus back to what had it before both
// Go's TestDialogsThatGoTogetherGiveFocusBackToWhatHadItBeforeBoth.

static void going_together(void) {
    menu m = make_menu();
    CHECK(platform_api->test_step());
    navigate_from(m.boxes[1]);
    dialog one = first_dialog(m.root);
    CHECK(platform_api->test_step());
    dialog two = second_dialog(m.root);
    CHECK(platform_api->test_step());
    destroy(one.entity);
    destroy(two.entity);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(m.boxes[1]);
}

KEEPER_TEST(ui_has_keepers_that_go_together_give_focus_back_to_what_had_it_before_both, going_together)

// ---- a dialog that goes before the one after it leaves focus there
// Go's TestADialogThatGoesBeforeTheOneAfterItLeavesFocusThere: the inner one stays, and gives focus back to what the
// outer one would have.

static void going_from_under(void) {
    menu m = make_menu();
    CHECK(platform_api->test_step());
    navigate_from(m.boxes[1]);
    dialog one = first_dialog(m.root);
    CHECK(platform_api->test_step());
    dialog two = second_dialog(m.root);
    CHECK(platform_api->test_step());
    destroy(one.entity);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(two.boxes[0]);
    CHECK_DISMISSED(two.entity);
    destroy(two.entity);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(m.boxes[1]);
}

KEEPER_TEST(ui_has_a_keeper_that_goes_from_under_another_leave_focus_there, going_from_under)

// ---- the dialog that appeared last is the innermost
// Go's TestTheDialogThatAppearedLastIsTheInnermost: the first dialog is made before the second in the tree, after it
// in time.

static void appearing_last(void) {
    menu m = make_menu();
    CHECK(platform_api->test_step());
    navigate_from(m.boxes[1]);
    dialog two = second_dialog(m.root);
    CHECK(platform_api->test_step());
    dialog one = first_dialog(m.root);
    scene_api->node_set_parent_after(scene_world, one.entity, m.root, scene_api->node_get_first_child(scene_world, m.root));
    CHECK(platform_api->test_step());
    CHECK_FOCUS(one.boxes[0]);
    CHECK_DISMISSED(one.entity);
    destroy(one.entity);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(two.boxes[0]);
}

KEEPER_TEST(ui_has_the_keeper_that_appeared_last_innermost, appearing_last)

// ---- of dialogs that appear at once the later is the innermost
// Go's TestOfDialogsThatAppearAtOnceTheLaterIsTheInnermost, across roots too: the later root's.

static void appearing_at_once(void) {
    menu m = make_menu();
    CHECK(platform_api->test_step());
    navigate_from(m.boxes[1]);
    dialog one = first_dialog(m.root);
    dialog two = second_dialog(m.root);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(two.boxes[0]);
    CHECK_DISMISSED(two.entity);
    destroy(two.entity);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(one.boxes[0]);
    destroy(one.entity);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(m.boxes[1]);

    one = first_dialog(m.root);
    two = second_dialog(root_under(scene_camera));
    CHECK(platform_api->test_step());
    CHECK_FOCUS(two.boxes[0]);
}

KEEPER_TEST(ui_has_the_later_of_keepers_that_appear_at_once_innermost, appearing_at_once)

// ---- a dialog inside another is the innermost whenever the outer appeared
// Go's TestADialogInsideAnotherIsTheInnermostWheneverTheOuterAppeared and its placeNested: a row at 20 of box 11 and a
// dialog of box 21, the row keeping focus inside it.

static void nesting(void) {
    menu m = make_menu();
    CHECK(platform_api->test_step());
    navigate_from(m.boxes[1]);
    const char *arrivals[] = {"at once", "the outer first", "the inner first"};
    for (uint32_t a = 0; a < 3; a++) {
        cog_entity outer = row_at(m.root, 0, 20, a == 2 ? 0 : COG_UI_KEEP_FOCUS_INSIDE);
        cog_entity eleven = focusable_box(outer);
        if (a == 1) CHECK(platform_api->test_step());
        cog_entity inner = dialog_at(outer, 0, 0);
        cog_entity twenty_one = focusable_box(inner);
        CHECK(platform_api->test_step());
        if (a == 2) {
            element_of(outer)->flags |= COG_UI_KEEP_FOCUS_INSIDE;
            CHECK(platform_api->test_step());
        }
        test_check(same_entity(twenty_one, ui_api->get_focus(ui)), __FILE__, __LINE__, arrivals[a]);
        CHECK_DISMISSED(inner);
        // What is outside the inner one is not moved to, and is once that goes.
        tap_step(COG_KEY_LEFT);
        CHECK_FOCUS(twenty_one);
        destroy(inner);
        CHECK(platform_api->test_step());
        CHECK_FOCUS(eleven);
        CHECK_DISMISSED(outer);
        destroy(outer);
        CHECK(platform_api->test_step());
        CHECK_FOCUS(m.boxes[1]);
    }
}

KEEPER_TEST(ui_has_a_keeper_inside_another_innermost_whenever_the_outer_appeared, nesting)

// ---- with nothing to focus inside a dialog counts as focused itself
// Go's TestWithNothingToFocusInsideADialogCountsAsFocusedItself: it is pressed as what has focus is, and looks so.

static void having_focus_itself(void) {
    menu m = make_menu();
    CHECK(platform_api->test_step());
    navigate_from(m.boxes[1]);
    cog_entity dialog = empty_dialog(m.root, 20);
    CHECK(platform_api->test_step());
    STEP_TOLD(of(m.boxes[1], COG_UI_FOCUS_OUT, 0, 0), of(dialog, COG_UI_FOCUS_IN, 0, 0));
    CHECK_FOCUS(dialog);
    tap(COG_KEY_UP);
    STEP_TOLD_NONE();
    tap(COG_KEY_TAB);
    STEP_TOLD_NONE();
    tap_shifted(COG_KEY_TAB);
    STEP_TOLD_NONE();
    STEP_TOLD_NONE();
    CHECK_DISMISSED(dialog);
    platform_api->test_key_down(COG_KEY_ENTER);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(COG_UI_PRESSED | COG_UI_FOCUSED, ui_states_of(dialog));
    platform_api->test_key_up(COG_KEY_ENTER);
    destroy(dialog);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(m.boxes[1]);
}

KEEPER_TEST(ui_has_a_keeper_with_nothing_inside_to_focus_have_focus_itself, having_focus_itself)

// ---- a dialog that counts as focused passes focus to what appears inside
// Go's TestADialogThatCountsAsFocusedPassesFocusToWhatAppearsInside, and has it again once there is nothing.

static void filling(void) {
    menu m = make_menu();
    CHECK(platform_api->test_step());
    cog_entity dialog = empty_dialog(m.root, 20);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(dialog);
    cog_entity first = focusable_box(dialog);
    cog_entity marked = box(dialog, COG_UI_FOCUSABLE | COG_UI_FOCUS_FIRST);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(marked);
    destroy(first);
    destroy(marked);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(dialog);
}

KEEPER_TEST(ui_has_a_keeper_with_focus_pass_it_to_what_appears_inside, filling)

// ---- what asks for focus outside a dialog says what has it next
// Go's TestARequestOutsideADialogIsMetOnceTheDialogGoes. Changed: ui_api->focus acts at once, so asking in the update
// the dialog appears in is asking before it: what is outside has focus until it appears, and what is inside keeps it.

static void asking_outside(void) {
    menu m = make_menu();
    CHECK(platform_api->test_step());
    dialog d = first_dialog(m.root);
    ui_api->focus(ui, m.boxes[0]);
    STEP_TOLD(of(m.boxes[0], COG_UI_FOCUS_IN, 0, 0));
    CHECK_FOCUS(d.boxes[0]);
    STEP_TOLD(of(m.boxes[0], COG_UI_FOCUS_OUT, 0, 0), of(d.boxes[0], COG_UI_FOCUS_IN, 0, 0));
    ui_api->focus(ui, m.boxes[1]);
    STEP_TOLD_NONE();
    CHECK_FOCUS(d.boxes[0]);
    CHECK_DISMISSED(d.entity);
    destroy(d.entity);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(m.boxes[1]);

    // Focus cleared is cleared once it goes.
    d = first_dialog(m.root);
    CHECK(platform_api->test_step());
    ui_api->focus(ui, (cog_entity){});
    CHECK(platform_api->test_step());
    CHECK_FOCUS(d.boxes[0]);
    destroy(d.entity);
    CHECK(platform_api->test_step());
    CHECK(!ui_api->get_focus(ui).index);

    // In the update it goes in, it is outside no more.
    d = first_dialog(m.root);
    CHECK(platform_api->test_step());
    destroy(d.entity);
    ui_api->focus(ui, m.boxes[0]);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(m.boxes[0]);
    d = first_dialog(m.root);
    CHECK(platform_api->test_step());
    destroy(d.entity);
    ui_api->focus(ui, (cog_entity){});
    CHECK(platform_api->test_step());
    CHECK(!ui_api->get_focus(ui).index);

    // And in that it appears in, what is inside it keeps focus, giving it back to what had it before.
    ui_api->focus(ui, m.boxes[1]);
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    d = first_dialog(m.root);
    ui_api->focus(ui, d.boxes[1]);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(d.boxes[1]);
    destroy(d.entity);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(m.boxes[1]);
}

KEEPER_TEST(ui_has_focus_asked_for_outside_a_keeper_once_it_goes, asking_outside)

// ---- a request is met by the dialog its element is in
// Go's TestARequestIsMetByTheDialogItsElementIsIn.

static void asking_inside(void) {
    menu m = make_menu();
    CHECK(platform_api->test_step());
    navigate_from(m.boxes[1]);
    dialog one = first_dialog(m.root);
    CHECK(platform_api->test_step());
    dialog two = second_dialog(m.root);
    CHECK(platform_api->test_step());
    ui_api->focus(ui, two.boxes[1]);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(two.boxes[1]);
    ui_api->focus(ui, one.boxes[1]);
    ui_api->focus(ui, m.boxes[0]);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(two.boxes[1]);
    destroy(two.entity);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(one.boxes[1]);
    destroy(one.entity);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(m.boxes[0]);

    // Inside one that is inside another.
    cog_entity outer = row_at(m.root, 0, 20, COG_UI_KEEP_FOCUS_INSIDE);
    cog_entity eleven = focusable_box(outer);
    cog_entity inner = dialog_at(outer, 0, 0);
    cog_entity twenty_one = focusable_box(inner);
    CHECK(platform_api->test_step());
    ui_api->focus(ui, twenty_one);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(twenty_one);
    ui_api->focus(ui, eleven);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(twenty_one);
    destroy(inner);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(eleven);
}

KEEPER_TEST(ui_meets_a_focus_asked_for_by_the_keeper_its_element_is_in, asking_inside)

// ---- a request for a dialog itself leaves focus inside
// Go's TestARequestForADialogItselfLeavesFocusInside. Changed: ui_api->focus fails for a dialog that is not focusable,
// changing nothing.

static void asking_for_the_keeper(void) {
    menu m = make_menu();
    CHECK(platform_api->test_step());
    navigate_from(m.boxes[1]);
    dialog d = first_dialog(m.root);
    element_of(d.entity)->flags |= COG_UI_FOCUSABLE;
    CHECK(platform_api->test_step());
    ui_api->focus(ui, d.entity);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(d.boxes[0]);
    destroy(d.entity);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(m.boxes[1]);

    d = first_dialog(m.root);
    CHECK(platform_api->test_step());
    heard.text = "ui_api->focus: ";
    core_api->on_log(hear, nullptr);
    ui_api->focus(ui, d.entity);
    CHECK_EQ_UINT(1, heard.count);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(d.boxes[0]);
    destroy(d.entity);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(m.boxes[1]);
}

KEEPER_TEST(ui_leaves_focus_inside_a_keeper_asked_for_itself, asking_for_the_keeper)

// ---- an element that leaves a dialog leaves focus inside
// Go's TestAnElementThatLeavesADialogLeavesFocusInside, its elements moved by scene_api->node_set_parent.

static void leaving_the_keeper(void) {
    menu m = make_menu();
    CHECK(platform_api->test_step());
    navigate_from(m.boxes[1]);
    dialog one = first_dialog(m.root);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(one.boxes[0]);
    dialog two = second_dialog(m.root);
    scene_api->node_set_parent(scene_world, one.boxes[0], row_at(m.root, 0, 60, 0));
    CHECK(platform_api->test_step());
    CHECK_FOCUS(two.boxes[0]);
    scene_api->node_set_parent(scene_world, two.boxes[0], row_at(m.root, 0, 80, 0));
    CHECK(platform_api->test_step());
    CHECK_FOCUS(two.boxes[1]);
}

KEEPER_TEST(ui_leaves_focus_inside_a_keeper_an_element_leaves, leaving_the_keeper)

// ---- focus goes back to the nearest where what had it is gone
// Go's TestFocusGoesBackToTheNearestWhereWhatHadItIsGone: boxes 1 to 4 each 20 further right, and the dialog below.

static void giving_back_to_the_nearest(void) {
    cog_entity root = make_ui();
    cog_entity boxes[4];
    for (uint32_t i = 0; i < 4; i++) boxes[i] = focusable_at(root, (float)(i + 1) * 20, 0, 10, 10);
    CHECK(platform_api->test_step());
    navigate_from(boxes[1]);
    dialog d = dialog_of_two(root, 100);
    CHECK(platform_api->test_step());
    destroy(boxes[2]);
    CHECK(platform_api->test_step());
    destroy(boxes[1]);
    destroy(d.entity);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(boxes[0]);
}

KEEPER_TEST(ui_gives_focus_back_to_the_nearest_where_what_had_it_is_gone, giving_back_to_the_nearest)

// ---- an element that keeps focus no longer gives it back
// Go's TestAnElementThatKeepsFocusNoLongerGivesItBack: one that loses its flag has gone.

static void losing_the_flag(void) {
    menu m = make_menu();
    CHECK(platform_api->test_step());
    navigate_from(m.boxes[1]);
    dialog d = first_dialog(m.root);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(d.boxes[0]);
    element_of(d.entity)->flags &= ~(uint32_t)COG_UI_KEEP_FOCUS_INSIDE;
    CHECK(platform_api->test_step());
    CHECK_FOCUS(m.boxes[1]);
}

KEEPER_TEST(ui_has_a_keeper_without_its_flag_give_focus_back, losing_the_flag)

// ---- a dialog that is not there keeps nothing, and one there no more gives focus back
// Go's TestADialogThatIsNotThereKeepsNothing, a dialog in a root drawn into a texture and one its grid has no cell for,
// and TestADialogThatIsThereNoMoreGivesFocusBack, its root's camera turned to drawing into a texture.

static void not_being_there(void) {
    menu m = make_menu();
    cog_gfx_texture texture =
        gfx_api->texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB,
                                                                               .size = {64, 64},
                                                                               .render_target = true});
    cog_entity camera = camera_of((cog_camera){.target = texture, .order = -1});
    dialog unseen = first_dialog(root_under(camera));
    CHECK(platform_api->test_step());
    CHECK(!ui_api->get_focus(ui).index);
    destroy(unseen.entity);
    cog_entity grid =
        element(m.root, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_GRID, .columns = 1, .rows = 1});
    box(grid, 0);
    dialog without_cell = first_dialog(grid);
    CHECK(platform_api->test_step());
    CHECK(!ui_api->get_focus(ui).index);
    destroy(grid);

    navigate_from(m.boxes[1]);
    cog_entity window_camera = camera_of((cog_camera){.order = 1});
    dialog shown = first_dialog(root_under(window_camera));
    CHECK(platform_api->test_step());
    CHECK_FOCUS(shown.boxes[0]);
    cog_camera turned = *(const cog_camera *)ecs_api->entity_read(scene_world, window_camera, scene_api->camera_component());
    turned.target = texture;
    put(scene_world, window_camera, scene_api->camera_component(), &turned);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(m.boxes[1]);
    destroy(window_camera);
    destroy(camera);
    CHECK(platform_api->test_step());
    gfx_api->texture_destroy(texture);
}

KEEPER_TEST(ui_has_no_keeper_out_of_sight, not_being_there)

// ---- hidden through cog_visibility: a keeper keeps nothing, what is inside takes no pointer and no focus
// New in cog: what is hidden is left out of the layout, a keeper inside going as one out of sight does, and focus on
// what is hidden passing on; shown again, it is back.

// Shows or hides entity through its cog_visibility, on layer 1.
static void show(cog_entity entity, bool visible) {
    put(scene_world, entity, scene_api->visibility_component(), &(cog_visibility){.visible = visible, .layers = 1});
}

static void hiding(void) {
    menu m = make_menu();
    CHECK(platform_api->test_step());
    navigate_from(m.boxes[1]);
    // A keeper hidden as it is made never appears.
    cog_entity holder = row_at(m.root, 0, 20, 0);
    show(holder, false);
    dialog d = dialog_of_two(holder, 0);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(m.boxes[1]);
    CHECK(!ui_api->get_target_at(ui, (cog_vec2){25, 25}).index);
    CHECK_EQ_FLOAT(0, ui_api->get_window_rect(ui, d.boxes[0]).w, 0);
    // Shown, it takes focus; hidden again, it gives it back.
    show(holder, true);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(d.boxes[0]);
    CHECK(same_entity(d.boxes[0], ui_api->get_target_at(ui, (cog_vec2){5, 25})));
    show(holder, false);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(m.boxes[1]);
    CHECK_NOT_DISMISSED();
    // Focus on what is hidden passes to the nearest; a box hidden takes no room in its row.
    show(m.boxes[0], false);
    navigate_from(m.boxes[0]);
    CHECK_FOCUS(m.boxes[1]);
    CHECK(same_entity(m.boxes[1], ui_api->get_target_at(ui, (cog_vec2){5, 5})));
    show(m.boxes[1], false);
    CHECK(platform_api->test_step());
    CHECK(!ui_api->get_focus(ui).index);
    show(m.boxes[0], true);
    show(m.boxes[1], true);
    CHECK(platform_api->test_step());
    CHECK(same_entity(m.boxes[1], ui_api->get_target_at(ui, (cog_vec2){15, 5})));
}

KEEPER_TEST(ui_leaves_out_what_is_hidden_keeping_no_keeper_and_taking_no_pointer_or_focus, hiding)

// ---- focus asked for outside a keeper is kept by the keeper that appears around it as the first goes
// New in cog, as wickwalk's settings went back to its title: the game focuses the title's button while the settings
// keeper is up, then hides the settings and shows the title in one update.

static void going_back_to_a_keeper(void) {
    cog_entity root = make_ui();
    dialog title = dialog_of_two(root, 0);
    dialog settings = dialog_of_two(root, 20);
    show(settings.entity, false);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(title.boxes[0]);
    ui_api->focus(ui, title.boxes[1]);
    CHECK(platform_api->test_step());
    show(title.entity, false);
    show(settings.entity, true);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(settings.boxes[0]);
    ui_api->focus(ui, title.boxes[1]);
    show(settings.entity, false);
    show(title.entity, true);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(title.boxes[1]);
    // And with no step between the request and the swap, nor one shown before.
    show(title.entity, false);
    show(settings.entity, true);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(settings.boxes[0]);
    ui_api->focus(ui, title.boxes[0]);
    CHECK_FOCUS(settings.boxes[0]);
    show(settings.entity, false);
    show(title.entity, true);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(title.boxes[0]);
}

KEEPER_TEST(ui_keeps_focus_asked_for_outside_a_keeper_in_the_keeper_appearing_as_it_goes, going_back_to_a_keeper)

// ---- a dismissed dialog is gone in the same update
// The plugin's TestADismissedDialogIsGoneInTheSameUpdate: the game destroys it as it is told, and focus is back by the
// update's end.

static dialog dismissed;

static void closing_on_dismiss(void) {
    for (uint32_t i = 0; i < told_count; i++)
        if (told[i].kind == COG_UI_DISMISS && same_entity(told[i].entity, dismissed.entity)) destroy(dismissed.entity);
}

static void closing_at_once(void) {
    menu m = make_menu();
    CHECK(platform_api->test_step());
    navigate_from(m.boxes[1]);
    dismissed = first_dialog(m.root);
    CHECK(platform_api->test_step());
    CHECK_FOCUS(dismissed.boxes[0]);
    react = closing_on_dismiss;
    tap_step(COG_KEY_ESCAPE);
    CHECK_FOCUS(m.boxes[1]);
}

KEEPER_TEST(ui_gives_focus_back_in_the_update_a_dismissed_keeper_is_destroyed_in, closing_at_once)

// ---- ui_api->dismiss from a close callback
// New in cog, for Android's Back: the close callback dismisses the innermost keeper, told at that update's
// ui_api->input, and quits where there is none; a disabled keeper counts, and is told nothing.

static bool quit_asked;

static void close_requested(void *) {
    if (!ui_api->dismiss(ui)) quit_asked = true;
}

static void dismissing_by_close(void) {
    menu m = make_menu();
    platform_api->on_window_close(close_requested, nullptr);
    dialog d = first_dialog(m.root);
    CHECK(platform_api->test_step());
    point_to(3, 4);
    CHECK(platform_api->test_step());
    platform_api->test_window_close();
    STEP_TOLD(of(d.entity, COG_UI_DISMISS, 3, 4));
    CHECK(!quit_asked);
    CHECK(!ui_api->is_focus_shown(ui));
    element_of(d.entity)->states = COG_UI_DISABLED;
    CHECK(platform_api->test_step());
    platform_api->test_window_close();
    STEP_TOLD_NONE();
    CHECK(!quit_asked);
    // What had focus inside goes with it.
    destroy(d.entity);
    CHECK(platform_api->test_step());
    platform_api->test_window_close();
    STEP_TOLD(of(d.boxes[0], COG_UI_FOCUS_OUT, 3, 4));
    CHECK(quit_asked);
    CHECK(!ui_api->dismiss(ui));
}

KEEPER_TEST(ui_dismisses_by_a_close_callback_returning_false_with_no_keeper, dismissing_by_close)

// ---- a dialog that comes and goes allocates nothing
// Go's TestADialogThatComesAndGoesAllocatesNothing, by ui's own allocations: once the array of keepers has grown, a
// dialog and an empty one appearing, dismissed and going allocate nothing of ui's.

static void coming_and_going(void) {
    menu m = make_menu();
    CHECK(platform_api->test_step());
    navigate_from(m.boxes[1]);
    uint64_t before = 0;
    for (int round = 0; round < 6; round++) {
        if (round == 3) before = ui_allocations();
        dialog d = first_dialog(m.root);
        cog_entity empty = empty_dialog(m.root, 60);
        CHECK(platform_api->test_step());
        tap_step(COG_KEY_ESCAPE);
        destroy(d.entity);
        destroy(empty);
        CHECK(platform_api->test_step());
        CHECK(platform_api->test_step());
    }
    CHECK_EQ_UINT(before, ui_allocations());
    CHECK_FOCUS(m.boxes[1]);
}

KEEPER_TEST(ui_allocates_nothing_for_a_keeper_that_comes_and_goes, coming_and_going)
