// What the pointer drags to scroll (api.md, ui; architecture.md, UI, Scroll areas), each in a child stepping an
// offscreen cog_test_run of a 640 by 200 target under an orthographic camera of one unit a pixel, 32 steps a second,
// one update each, whose update takes the input, keeps its interactions, gives the game its turn and lays the tree out:
// content of COG_UI_DRAG_SCROLL taken over past the threshold from what was pressed, which a draggable element keeps,
// the innermost area that can move that way, coasts after the release that stop at the ends and that a press stops
// without clicking; and scrollbars' thumbs dragged in proportion with no threshold, tracks that bring the thumb there,
// what they are told of and the states they are in.
//
// Go's tests at 6986f91c (libs/ui/contentdrag_test.go and scrollbar_test.go, and plugins/ui/contentdrag_test.go and
// scrollbar_test.go) are each named where they are ported, with where cog changed. Throughout: cog has no IDs or parts,
// so an area is its entity, which keeps its position in its cog_ui_scroll, a bar's track and thumb are the game's own
// entities, and what Go told of a part with its area's ID and the part cog tells of the part's own entity; its rows
// are targets, as Go's rows had IDs; it has one window and no lock; and its updates each pass a step of 1/32 s, where
// Go's could pass none, so Go's drags of 10 ms are steps here, and a coast set off by a pointer moving d pixels a step
// goes 8 d in its default 0.5 s, where Go's moving d in 10 ms went 25 d.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "test.h"

#include "scene/builtin/offscreen.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static cog_ui ui;

// The interactions the last update's ui_api->input found.
static cog_ui_interaction told[64];
static uint32_t told_count;

// The game's turn in each update, between ui_api->input and ui_api->update; none where NULL.
static void (*game)(void);

static void update_ui(void *) {
    ui_api->input(ui);
    uint32_t count;
    const cog_ui_interaction *interactions = ui_api->get_interactions(ui, &count);
    told_count = count < 64 ? count : 64;
    if (told_count) memcpy(told, interactions, told_count * sizeof *told);
    if (game) game();
    ui_api->update(ui);
}

static const float step_time = 1.0f / 32, glide_time = 0.125f;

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

// Sets the settings, but for scroll_glide, which is glide_time but where settings says otherwise.
static void set_settings(cog_ui_settings settings) {
    if (!settings.scroll_glide) settings.scroll_glide = glide_time;
    ui_api->set_settings(ui, &settings);
}

// The scene and its ui, glides of glide_time, under an orthographic camera at the origin of one unit a pixel, with a
// root as large as the target, which shows nothing.
static cog_entity make_ui(void) {
    scene_world = ecs_api->world_create();
    scene = scene_api->create(scene_world);
    ui = ui_api->create(scene);
    game = nullptr;
    set_settings((cog_ui_settings){});
    platform_api->set_update_rate(1 / step_time, 0);
    platform_api->on_update(update_ui, nullptr);
    platform_api->on_render(render_scene, nullptr);
    const cog_transform transform = {{0, 0, 0}, cog_quat_identity(), {1, 1, 1}};
    const cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = {0, 0, 0, 255}};
    scene_camera = node_with((cog_entity){}, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                             (const void *const[]){&transform, &camera}, 2);
    return element(scene_camera, (cog_ui_element){.width = target_width, .height = target_height});
}

static cog_ui_element *element_of(cog_entity entity) {
    return ecs_api->entity_write(scene_world, entity, ui_api->element_component());
}

static void step(void) {
    CHECK(platform_api->test_step());
}

// Steps until whatever glides or coasts is where it is headed, and more.
static void finish(void) {
    for (int i = 0; i < 40; i++) step();
}

// ---- what the tests lay out, as Go's

static const cog_color grey = {100, 100, 100, 255};

// Go's declareBox: a grey panel width by height, a target, with flags.
static cog_entity box(cog_entity parent, float width, float height, uint32_t flags) {
    return element(parent, (cog_ui_element){
                               .flags = COG_UI_TARGET | flags, .width = width, .height = height, .color = grey});
}

// Go's declareList: count rows of 20 by 20, targets, into rows where it is not NULL, in a vertical up to most high that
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

// Go's declareDraggedCanvas: an area 100 by 100, size by size inside, dragged both ways.
static cog_entity canvas_of(cog_entity parent, float size) {
    const uint32_t flags = COG_UI_SCROLL_X | COG_UI_SCROLL_Y | COG_UI_DRAG_SCROLL;
    cog_entity canvas = element(parent, (cog_ui_element){.flags = flags, .width = 100, .height = 100});
    box(canvas, size, size, 0);
    return canvas;
}

// Go's declareWheelPage: a page 100 by 100 that scrolls along Y, 400 high inside, that starts with the list, 200 high
// inside, of which 50 show, then has the strip, two boxes of 100 by 30 in a horizontal 100 wide that scrolls along X,
// and a box of 20 by 320; the content of all three dragged.
static cog_entity page_of(cog_entity parent, cog_entity *list, cog_entity *strip, cog_entity *last) {
    cog_entity page = element(parent, (cog_ui_element){.flags = COG_UI_SCROLL_Y | COG_UI_DRAG_SCROLL,
                                                       .layout = COG_UI_VERTICAL,
                                                       .width = 100,
                                                       .height = 100});
    *list = list_of(page, 10, 50, COG_UI_KEEP_HEIGHT | COG_UI_DRAG_SCROLL, nullptr);
    *strip = element(page, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT | COG_UI_SCROLL_X | COG_UI_DRAG_SCROLL,
                                            .layout = COG_UI_HORIZONTAL,
                                            .width = 100});
    box(*strip, 100, 30, 0);
    box(*strip, 100, 30, 0);
    *last = box(page, 20, 320, 0);
    return page;
}

// Go's declareBarredList: ten rows of a list 50 wide, half of which show, with a track 10 wide at its right, into
// *track and *thumb, so that the thumb is 50 long and a pixel of it is 2 of the list's.
static cog_entity barred_list(cog_entity parent, uint32_t count, uint32_t flags, cog_entity *track, cog_entity *thumb) {
    cog_entity list = element(parent, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT | COG_UI_SCROLL_Y | flags,
                                                       .layout = COG_UI_VERTICAL,
                                                       .width = 50,
                                                       .max_height = 100});
    for (uint32_t i = 0; i < count; i++) box(list, 20, 20, 0);
    *track = element(list, (cog_ui_element){.flags = COG_UI_TRACK_Y, .width = 10, .color = grey});
    *thumb = element(*track, (cog_ui_element){.flags = COG_UI_THUMB, .color = grey});
    return list;
}

// ---- the player and the game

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

// Lets go of both buttons where nothing is, and destroys the ui, its scene and its world, for the next make_ui.
static void end_ui(void) {
    release(COG_MOUSE_LEFT, 500, 150);
    platform_api->test_mouse_button_up(COG_MOUSE_RIGHT);
    ui_api->destroy(ui);
    scene_api->destroy(scene);
    ecs_api->world_destroy(scene_world);
}

// Go's drag: the left button pressed at x, y, and a step later the pointer moved by dx, dy, and a step more.
static void drag(float x, float y, float dx, float dy) {
    press(COG_MOUSE_LEFT, x, y);
    step();
    point_to(x + dx, y + dy);
    step();
}

// Go's flick: the left button pressed at x, y, and a step later moved by dx, dy and released there in that step, so
// the content coasts on at dx, dy a step, 8 times as far as that.
static void flick(float x, float y, float dx, float dy) {
    press(COG_MOUSE_LEFT, x, y);
    step();
    release(COG_MOUSE_LEFT, x + dx, y + dy);
    step();
}

// Go's swipe: points of a touchpad, as cog's fractions of a notch of 60, which none here is whole.
static void swipe(float x, float y, float points_y) {
    point_to(x, y);
    platform_api->test_mouse_wheel((cog_vec2){0, -points_y / 60});
}

// A text of string in the default font at 20 units an em, the game's own.
static cog_gfx_text text_of(const char *string) {
    return gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), string,
                                &(cog_gfx_text_style){.size = 20});
}

static cog_ui_scroll scroll_of(cog_entity area) {
    const cog_ui_scroll *scroll = ecs_api->entity_read(scene_world, area, ui_api->scroll_component());
    test_check(scroll, __FILE__, __LINE__, "the area has a cog_ui_scroll");
    return scroll ? *scroll : (cog_ui_scroll){{NAN, NAN}, {NAN, NAN}};
}

static float y_of(cog_entity area) {
    return scroll_of(area).position.y;
}

// The game's jump: the area's position written.
static void scroll_to(cog_entity area, float x, float y) {
    cog_ui_scroll scroll = scroll_of(area);
    scroll.position = (cog_vec2){x, y};
    put(scene_world, area, ui_api->scroll_component(), &scroll);
}

static bool check_at(cog_entity area, float x, float y, const char *file, int line) {
    cog_vec2 at = scroll_of(area).position;
    char message[160];
    snprintf(message, sizeof message, "at {%g, %g}, want {%g, %g}", (double)at.x, (double)at.y, (double)x, (double)y);
    return test_check(fabsf(at.x - x) <= 0.001f && fabsf(at.y - y) <= 0.001f, file, line, message);
}

// Fails the test unless area is at x, y.
#define CHECK_AT(area, x, y)                                                                                           \
    do {                                                                                                               \
        if (!check_at((area), (x), (y), __FILE__, __LINE__)) return;                                                   \
    } while (0)

static cog_rect rect_of(cog_entity entity) {
    const cog_ui_box *box = ecs_api->entity_read(scene_world, entity, ui_api->box_component());
    test_check(box, __FILE__, __LINE__, "the element has a box");
    return box ? box->rect : (cog_rect){};
}

static uint32_t ui_states_of(cog_entity entity) {
    const cog_ui_state *state = ecs_api->entity_read(scene_world, entity, ui_api->state_component());
    return state ? state->states : 0;
}

// ---- what was told

// An interaction a test expects: Go's expectTold's, of an entity, a kind and a button.
typedef struct want {
    cog_entity entity;
    cog_ui_interaction_kind kind;
    uint8_t button;
} want;

static want of_left(cog_entity entity, cog_ui_interaction_kind kind) {
    return (want){entity, kind, COG_MOUSE_LEFT};
}

static want of_right(cog_entity entity, cog_ui_interaction_kind kind) {
    return (want){entity, kind, COG_MOUSE_RIGHT};
}

// Whether the last update told of wants, count of them, and nothing else, but for the pointer's arriving, leaving and
// dwelling, and focus. Prints both lists where it did not.
static bool told_of(const want *wants, uint32_t count, const char *file, int line) {
    uint32_t matched = 0;
    bool same = true;
    for (uint32_t i = 0; i < told_count; i++) {
        const cog_ui_interaction *t = &told[i];
        if (t->kind == COG_UI_IN || t->kind == COG_UI_OUT || t->kind == COG_UI_DWELL || t->kind == COG_UI_FOCUS_IN ||
            t->kind == COG_UI_FOCUS_OUT)
            continue;
        const want *w = matched < count ? &wants[matched] : nullptr;
        matched++;
        if (!w || !same_entity(w->entity, t->entity) || w->kind != t->kind || w->button != t->button) same = false;
    }
    if (same && matched == count) return true;
    char message[2048];
    int at = snprintf(message, sizeof message, "told of:");
    for (uint32_t i = 0; i < told_count && at < (int)sizeof message; i++)
        at += snprintf(message + at, sizeof message - (size_t)at, " %u kind %u button %u;", told[i].entity.index,
                       told[i].kind, told[i].button);
    at += snprintf(message + at, sizeof message - (size_t)at, " want:");
    for (uint32_t i = 0; i < count && at < (int)sizeof message; i++)
        at += snprintf(message + at, sizeof message - (size_t)at, " %u kind %u button %u;", wants[i].entity.index,
                       wants[i].kind, wants[i].button);
    return test_check(false, file, line, message);
}

// Steps once, then checks the update told of what follows.
#define STEP_TOLD(...)                                                                                                 \
    do {                                                                                                               \
        step();                                                                                                        \
        const want wants_[] = {__VA_ARGS__};                                                                           \
        if (!told_of(wants_, sizeof wants_ / sizeof wants_[0], __FILE__, __LINE__)) return;                            \
    } while (0)

// Steps once, then checks the update told of nothing.
#define STEP_TOLD_NONE()                                                                                               \
    do {                                                                                                               \
        step();                                                                                                        \
        if (!told_of(nullptr, 0, __FILE__, __LINE__)) return;                                                          \
    } while (0)

// Steps once, then checks the update told of a click of entity by the left button, and nothing else.
#define STEP_CLICKED(entity)                                                                                           \
    STEP_TOLD(of_left((entity), COG_UI_DOWN), of_left((entity), COG_UI_UP), of_left((entity), COG_UI_CLICK))

// Runs a TEST_CHILD of fn in a child of its own, as test name.
#define DRAG_TEST(name, fn)                                                                                            \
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

// ==== dragged content

// ---- content is dragged once the pointer is past the threshold
// Go's TestContentIsDraggedOnceThePointerIsPastTheThreshold, and plugins' TestADragOfContentCancelsThePressAndCoasts
// OnItsRelease: cog's one window has no leaving it, so the pointer goes past its edge alone.

static void dragging_past_the_threshold(void) {
    cog_entity rows[10];
    cog_entity list = list_of(make_ui(), 10, 100, COG_UI_DRAG_SCROLL, rows);
    step();
    press(COG_MOUSE_LEFT, 5, 85);
    STEP_TOLD(of_left(rows[4], COG_UI_DOWN));
    // Across it, and up to the threshold along it, it is none.
    point_to(50, 81);
    STEP_TOLD_NONE();
    CHECK_AT(list, 0, 0);
    // What held the button lets go of it, and the content is where the pointer took it.
    point_to(5, 80);
    STEP_TOLD(of_left(rows[4], COG_UI_CANCEL));
    CHECK_EQ_FLOAT(5, told[0].position.x, 0);
    CHECK_EQ_FLOAT(80, told[0].position.y, 0);
    CHECK_AT(list, 0, 5);
    CHECK(ui_api->is_pointer_taken(ui));
    CHECK_EQ_UINT(0, ui_states_of(rows[4]) & COG_UI_PRESSED);
    // Moves are taken together, and past the window's edge too.
    point_to(5, 70);
    point_to(5, 60);
    STEP_TOLD_NONE();
    CHECK_AT(list, 0, 25);
    point_to(-5, 40);
    STEP_TOLD_NONE();
    CHECK_AT(list, 0, 45);
    // Past an end it stays there, and comes back as soon as the pointer does.
    point_to(5, -200);
    step();
    CHECK_AT(list, 0, 100);
    point_to(5, -190);
    step();
    CHECK_AT(list, 0, 90);
    // Its release is no click, though it is where it was pressed.
    release(COG_MOUSE_LEFT, 5, 85);
    STEP_TOLD_NONE();
    CHECK_AT(list, 0, 0);
    point_to(300, 150);
    step();
    CHECK_AT(list, 0, 0);
    CHECK(!ui_api->is_pointer_taken(ui));
}

DRAG_TEST(ui_drags_content_once_the_pointer_is_past_the_threshold_cancelling_what_held_it, dragging_past_the_threshold)

// ---- its threshold is a drag's, and within it a press clicks
// Go's TestTheThresholdOfContentIsThatOfADrag and TestAnElementInContentIsClickedWithinTheThreshold.

static void within_the_threshold(void) {
    cog_entity rows[10];
    cog_entity list = list_of(make_ui(), 10, 100, COG_UI_DRAG_SCROLL, rows);
    step();
    press(COG_MOUSE_LEFT, 5, 85);
    release(COG_MOUSE_LEFT, 5, 81);
    STEP_CLICKED(rows[4]);
    point_to(5, 20);
    step();
    CHECK_AT(list, 0, 0);

    set_settings((cog_ui_settings){.drag_threshold = 20});
    drag(5, 85, 0, -20);
    CHECK_AT(list, 0, 0);
    point_to(5, 64);
    step();
    CHECK_AT(list, 0, 21);
}

DRAG_TEST(ui_drags_content_past_the_drag_threshold_and_clicks_within_it, within_the_threshold)

// ---- only the left button drags content, and only where it is asked for
// Go's TestOnlyTheLeftButtonDragsContentAndOnlyWhereItIsAskedFor.

static void left_button_alone(void) {
    cog_entity root = make_ui(), rows[10];
    cog_entity list = list_of(root, 10, 100, COG_UI_DRAG_SCROLL, rows);
    step();
    press(COG_MOUSE_RIGHT, 5, 85);
    point_to(5, 25);
    step();
    release(COG_MOUSE_RIGHT, 5, 25);
    STEP_TOLD(of_right(rows[4], COG_UI_UP));
    CHECK_AT(list, 0, 0);

    // Another button's press and release leave the left one's drag, and it leaves theirs.
    press(COG_MOUSE_RIGHT, 5, 85);
    drag(5, 85, 0, -20);
    release(COG_MOUSE_RIGHT, 5, 65);
    STEP_TOLD(of_right(rows[4], COG_UI_UP), of_right(rows[4], COG_UI_CLICK));
    point_to(5, 60);
    step();
    CHECK_AT(list, 0, 25);
    release(COG_MOUSE_LEFT, 5, 60);
    finish();

    // Without the flag, nothing is dragged.
    cog_entity other_rows[10];
    element_of(list)->flags |= COG_UI_LEFT;
    element_of(list)->edges.left = 400;
    cog_entity plain = list_of(root, 10, 100, 0, other_rows);
    step();
    press(COG_MOUSE_LEFT, 5, 85);
    point_to(5, 25);
    step();
    release(COG_MOUSE_LEFT, 5, 25);
    STEP_TOLD(of_left(other_rows[4], COG_UI_UP));
    CHECK_AT(plain, 0, 0);
}

DRAG_TEST(ui_drags_content_by_the_left_button_alone_and_only_with_the_flag, left_button_alone)

// ---- what content is dragged from
// Go's TestWhatContentIsDraggedFrom, and the acceptance's draggable element inside a drag-scroll area keeping its hold:
// it drags, and the content stays; and a text field keeps its hold too, as in Go.

static void dragged_from(void) {
    for (uint32_t c = 0; c < 7; c++) {
        cog_entity root = make_ui();
        cog_entity area = element(root, (cog_ui_element){.flags = COG_UI_SCROLL_Y | COG_UI_DRAG_SCROLL,
                                                         .layout = COG_UI_VERTICAL,
                                                         .width = 50,
                                                         .height = 100});
        cog_entity held = {0};
        want wants[4];
        uint32_t count = 0;
        bool dragged = true;
        switch (c) {
        case 0: // an element
            held = box(area, 20, 300, 0);
            wants[count++] = of_left(held, COG_UI_DOWN), wants[count++] = of_left(held, COG_UI_CANCEL);
            break;
        case 1: // the area itself
            element_of(area)->flags |= COG_UI_TARGET;
            element(area, (cog_ui_element){.width = 20, .height = 300});
            wants[count++] = of_left(area, COG_UI_DOWN), wants[count++] = of_left(area, COG_UI_CANCEL);
            break;
        case 2: // a disabled element
            element_of(box(area, 20, 300, 0))->states = COG_UI_DISABLED;
            break;
        case 3: // a disabled draggable element
            element_of(box(area, 20, 300, COG_UI_DRAGGABLE))->states = COG_UI_DISABLED;
            break;
        case 4: // a draggable element
            held = box(area, 20, 300, COG_UI_DRAGGABLE);
            wants[count++] = of_left(held, COG_UI_DOWN), wants[count++] = of_left(held, COG_UI_DRAG_START);
            wants[count++] = of_left(held, COG_UI_DRAG_END), wants[count++] = of_left(held, COG_UI_UP);
            dragged = false;
            break;
        case 5: // what holds the button in a draggable element
            held = box(box(area, 20, 300, COG_UI_DRAGGABLE), 20, 300, 0);
            wants[count++] = of_left(held, COG_UI_DOWN), wants[count++] = of_left(held, COG_UI_CANCEL);
            break;
        default: { // a text field, which selects what it is dragged over
            const cog_ui_element e = {.width = 50, .height = 300, .text = text_of("a field")};
            const cog_ui_field field = {0};
            held = node_with(area, (const cog_component[]){ui_api->element_component(), ui_api->field_component()},
                             (const void *const[]){&e, &field}, 2);
            wants[count++] = of_left(held, COG_UI_DOWN), wants[count++] = of_left(held, COG_UI_EDIT_START);
            wants[count++] = of_left(held, COG_UI_UP), wants[count++] = of_left(held, COG_UI_CLICK);
            dragged = false;
            break;
        }
        }
        step();
        press(COG_MOUSE_LEFT, 5, 25);
        release(COG_MOUSE_LEFT, 5, 5);
        step();
        if (!told_of(wants, count, __FILE__, __LINE__)) return;
        CHECK_AT(area, 0, dragged ? 20 : 0);
        end_ui();
    }
}

DRAG_TEST(ui_drags_content_from_what_was_pressed_but_a_draggable_target_or_a_text_field, dragged_from)

// ---- a draggable area keeps the presses of its own
// Go's TestADraggableAreaKeepsThePressesOfItsOwn: the area is a target too, as Go's with an ID was.

static void draggable_area(void) {
    const uint32_t flags = COG_UI_SCROLL_Y | COG_UI_DRAG_SCROLL | COG_UI_DRAGGABLE | COG_UI_TARGET;
    cog_entity area = element(make_ui(), (cog_ui_element){.flags = flags, .width = 50, .height = 100});
    box(area, 20, 300, 0);
    step();
    drag(30, 50, 0, -20);
    CHECK_AT(area, 0, 0);
    CHECK_EQ_UINT(COG_UI_DRAG, told[told_count - 1].kind);
    release(COG_MOUSE_LEFT, 30, 30);
    step();
    drag(5, 50, 0, -20);
    CHECK_AT(area, 0, 20);
}

DRAG_TEST(ui_leaves_a_draggable_area_the_presses_of_its_own, draggable_area)

// ---- the innermost area that can still move that way is dragged
// Go's TestTheInnermostAreaThatCanStillMoveThatWayIsDragged.

typedef struct innermost_case {
    const char *name;
    float list_position, x, y, dx, dy;
    float list, strip, page;
} innermost_case;

static void innermost(void) {
    const innermost_case cases[] = {
        {"the list", 0, 5, 45, 0, -10, 10, 0, 0},
        {"the list, back", 50, 5, 5, 0, 10, 40, 0, 0},
        {"the page, the list being at its end", 150, 5, 45, 0, -10, 150, 0, 10},
        {"the list, back from its end", 150, 5, 5, 0, 10, 140, 0, 0},
        {"neither, both being at their start", 0, 5, 5, 0, 10, 0, 0, 0},
        {"the strip", 0, 5, 60, -10, 0, 0, 10, 0},
        {"the page, the strip being at its start", 0, 5, 60, 10, -5, 0, 0, 5},
        {"the strip, dragged along it the most", 0, 5, 60, -7, -6, 0, 7, 0},
        {"the page, dragged along it the most", 0, 5, 60, -6, -7, 0, 0, 7},
        {"the strip, the page being at its start", 0, 5, 60, -6, 7, 0, 6, 0},
        {"what lies in the page alone", 0, 5, 90, -20, -10, 0, 0, 10},
    };
    for (uint32_t c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        const innermost_case *test = &cases[c];
        cog_entity list, strip, last;
        cog_entity page = page_of(make_ui(), &list, &strip, &last);
        step();
        swipe(5, 5, test->list_position);
        step();
        drag(test->x, test->y, test->dx, test->dy);
        char message[160];
        snprintf(message, sizeof message, "%s: the list at %g, the strip at %g, the page at %g", test->name,
                 (double)y_of(list), (double)scroll_of(strip).position.x, (double)y_of(page));
        test_check(y_of(list) == test->list && scroll_of(strip).position.x == test->strip && y_of(page) == test->page,
                   __FILE__, __LINE__, message);
        end_ui();
    }
}

DRAG_TEST(ui_drags_the_innermost_area_that_can_still_move_that_way, innermost)

// ---- a drag of content is one area's till the release
// Go's TestADragOfContentIsOneAreasTillTheRelease, and TestADisabledAreaLeavesTheDragToThatAround.

static void one_areas(void) {
    cog_entity root = make_ui(), list, strip, last;
    cog_entity page = page_of(root, &list, &strip, &last);
    step();
    drag(5, 45, 0, -140);
    CHECK_AT(list, 0, 140);
    CHECK_AT(page, 0, 0);
    point_to(5, -200);
    step();
    CHECK_AT(list, 0, 150);
    CHECK_AT(page, 0, 0);
    point_to(-100, -190);
    step();
    CHECK_AT(list, 0, 140);
    CHECK_AT(page, 0, 0);
    CHECK_AT(strip, 0, 0);
    release(COG_MOUSE_LEFT, -100, -190);
    finish();

    // A disabled area leaves it to the one around.
    scroll_to(list, 0, 0);
    element_of(list)->states = COG_UI_DISABLED;
    step();
    drag(5, 45, 0, -10);
    CHECK_AT(list, 0, 0);
    CHECK_AT(page, 0, 10);
}

DRAG_TEST(ui_keeps_a_drag_of_content_one_areas_till_the_release, one_areas)

// ---- content is dragged along both axes whichever it began along
// Go's TestContentIsDraggedAlongBothAxesWhicheverItBeganAlong.

static void both_axes(void) {
    cog_entity canvas = canvas_of(make_ui(), 400);
    step();
    drag(50, 50, -3, -10);
    CHECK_AT(canvas, 3, 10);
    point_to(30, 60);
    step();
    CHECK_AT(canvas, 20, 0);
}

DRAG_TEST(ui_drags_content_along_both_axes_whichever_it_began_along, both_axes)

// ---- content gliding is dragged from where it is, which ends the glide
// Go's TestContentHeadedForItsEndIsDraggedThere and TestADragEndsTheGlidesOfItsArea: a step passes as the drag begins,
// which Go's update did not, so it begins where the glide has got to; and the game's ui_api->scroll_into_view and a
// notch glide nothing while it is dragged, though the game's write moves it.

static void ending_glides(void) {
    cog_entity root = make_ui();
    cog_entity canvas = canvas_of(root, 400);
    cog_entity inside = box(canvas, 5, 5, COG_UI_LEFT | COG_UI_TOP);
    element_of(inside)->edges = (cog_insets){300, 300, 0, 0};
    step();
    point_to(5, 5);
    platform_api->test_mouse_wheel((cog_vec2){1, -1});
    step();
    // The press alone ends none.
    press(COG_MOUSE_LEFT, 50, 50);
    step();
    step();
    CHECK_AT(canvas, 60 - 60 * 0.5f * 0.5f, 60 - 60 * 0.5f * 0.5f);
    point_to(50, 40);
    step();
    float at = 60 - 60 * 0.25f * 0.25f;
    CHECK_AT(canvas, at, at + 10);
    finish();
    CHECK_AT(canvas, at, at + 10);
    platform_api->test_mouse_wheel((cog_vec2){0, -1});
    ui_api->scroll_into_view(ui, inside);
    finish();
    CHECK_AT(canvas, at, at + 10);
    scroll_to(canvas, 200, 200);
    step();
    point_to(50, 35);
    step();
    CHECK_AT(canvas, 200, 205);
}

DRAG_TEST(ui_drags_content_from_where_it_is_ending_its_glides, ending_glides)

// ---- a press on content has the pointer until its release
// Go's TestAPressOnContentHasThePointerUntilItsRelease: the disabled row holds no button.

static void taking_the_pointer(void) {
    cog_entity area = element(make_ui(), (cog_ui_element){.flags = COG_UI_SCROLL_Y | COG_UI_DRAG_SCROLL,
                                                          .layout = COG_UI_VERTICAL,
                                                          .width = 50,
                                                          .height = 100});
    element_of(box(area, 20, 300, 0))->states = COG_UI_DISABLED;
    step();
    press(COG_MOUSE_LEFT, 5, 5);
    point_to(500, 5);
    step();
    CHECK(ui_api->is_pointer_taken(ui));
    release(COG_MOUSE_LEFT, 500, 5);
    step();
    CHECK(!ui_api->is_pointer_taken(ui));
}

DRAG_TEST(ui_takes_the_pointer_from_a_press_on_content_until_its_release, taking_the_pointer)

// ---- a lost drag of content ends where it is
// Go's TestALostDragOfContentEndsWhereItIs: the window's focus lost for its release made up and its window closed,
// and the area disabled; cog has no lock, and its platform presses no button held.

static void lose(uint32_t how, cog_entity list) {
    if (how == 0) platform_api->test_window_focus(false);
    else element_of(list)->states = COG_UI_DISABLED;
}

static void losing_the_drag(void) {
    for (uint32_t how = 0; how < 2; how++) {
        for (uint32_t dragged = 0; dragged < 2; dragged++) {
            cog_entity list = list_of(make_ui(), 10, 100, COG_UI_DRAG_SCROLL, nullptr);
            step();
            press(COG_MOUSE_LEFT, 5, 85);
            step();
            if (dragged) {
                point_to(5, 65);
                step();
            }
            lose(how, list);
            step();
            if (how == 0) platform_api->test_window_focus(true);
            point_to(500, 150);
            step();
            // A press of an area that is then disabled goes on until its release.
            if (dragged || how != 1) {
                char taken[80];
                snprintf(taken, sizeof taken, "lost by %u, dragged %u: the pointer is taken", how, dragged);
                test_check(!ui_api->is_pointer_taken(ui), __FILE__, __LINE__, taken);
            }
            point_to(5, 40);
            step();
            release(COG_MOUSE_LEFT, 5, 35);
            step();
            finish();
            char message[80];
            snprintf(message, sizeof message, "lost by %u, dragged %u: at %g", how, dragged, (double)y_of(list));
            test_check(y_of(list) == (dragged ? 20 : 0), __FILE__, __LINE__, message);
            end_ui();
        }
    }
}

DRAG_TEST(ui_ends_a_lost_drag_of_content_where_it_is_with_no_coast, losing_the_drag)

// ==== coasts

// ---- content released as it moves coasts
// Go's TestContentReleasedAsItMovesCoasts: the pointer moves 5 pixels a step, 160 a second, so it goes half of the 80
// it would in the default coast's 0.5 s, 40, slowing evenly.

static void coasting(void) {
    cog_entity list = list_of(make_ui(), 100, 100, COG_UI_DRAG_SCROLL, nullptr);
    step();
    press(COG_MOUSE_LEFT, 5, 85);
    step();
    for (float y = 80; y >= 35; y -= 5) {
        point_to(5, y);
        step();
    }
    CHECK_AT(list, 0, 50);
    release(COG_MOUSE_LEFT, 5, 30);
    STEP_TOLD_NONE();
    // It has no part in the update that sets it off.
    CHECK_AT(list, 0, 55);
    for (int k = 1; k <= 18; k++) {
        step();
        float left = fmaxf(1 - (float)k / 16, 0);
        CHECK_AT(list, 0, 55 + 40 - 40 * left * left);
    }
}

DRAG_TEST(ui_coasts_content_released_as_it_moves_slowing_evenly, coasting)

// ---- the latest movement counts the most for a coast
// Go's TestTheLatestMovementCountsTheMostForACoast, its movements each a step's.

static float coasted(const float *movements, uint32_t count) {
    cog_entity list = list_of(make_ui(), 400, 100, COG_UI_DRAG_SCROLL, nullptr);
    step();
    press(COG_MOUSE_LEFT, 5, 90);
    step();
    float y = 90;
    for (uint32_t i = 0; i < count; i++) {
        y -= movements[i];
        point_to(5, y);
        if (i + 1 < count) step();
    }
    release(COG_MOUSE_LEFT, 5, y);
    step();
    float before = y_of(list);
    finish();
    float after = y_of(list);
    end_ui();
    return after - before;
}

static void latest_counting_most(void) {
    float steady = coasted((const float[]){10, 10, 10, 10}, 4);
    CHECK_EQ_FLOAT(80, steady, 0.01);
    // How long the pointer lay still before it moved is none of it.
    CHECK_EQ_FLOAT(steady, coasted((const float[]){0, 0, 0, 0, 0, 10, 10, 10, 10}, 9), 0.01);
    float faster = coasted((const float[]){5, 5, 20, 20}, 4), slower = coasted((const float[]){20, 20, 5, 5}, 4);
    CHECK(faster > steady && slower < steady && slower > 0 && faster - slower > 30);
    // Back, it goes the way it went last.
    float back[34] = {50};
    back[31] = back[32] = back[33] = -10;
    CHECK(coasted(back, 34) < 0);
    // Lying still before the release leaves it little, and then nothing.
    float stopped[14] = {10, 10, 10, 10};
    float little = coasted(stopped, 7);
    CHECK(little > 0 && little < steady / 4);
    float none[44] = {10, 10, 10, 10};
    CHECK_EQ_FLOAT(0, coasted(none, 44), 0);
}

DRAG_TEST(ui_coasts_by_the_latest_movement_the_most, latest_counting_most)

// ---- a flick in no update ends in a coast
// Go's TestAFlickNoUpdateEndsInCoasts: within the update of its press, or the next, it took no longer than the update.

static void flicking_at_once(void) {
    for (int at_once = 1; at_once >= 0; at_once--) {
        cog_entity rows[100];
        cog_entity list = list_of(make_ui(), 100, 100, COG_UI_DRAG_SCROLL, rows);
        step();
        press(COG_MOUSE_LEFT, 5, 85);
        if (!at_once) STEP_TOLD(of_left(rows[4], COG_UI_DOWN));
        point_to(5, 80);
        release(COG_MOUSE_LEFT, 5, 75);
        if (at_once) STEP_TOLD(of_left(rows[4], COG_UI_DOWN), of_left(rows[4], COG_UI_CANCEL));
        else STEP_TOLD(of_left(rows[4], COG_UI_CANCEL));
        finish();
        CHECK_AT(list, 0, 10 + 80);
        end_ui();
    }
}

DRAG_TEST(ui_coasts_a_flick_within_one_update, flicking_at_once)

// ---- the coast is set
// Go's TestTheCoastIsSet, and plugins' TestAConfigSetsTheCoast: refused and logged as cog's other settings are, rather
// than panicking.

static struct {
    const char *text;
    uint32_t count;
} heard;

static void hear(void *, cog_log_level, const char *message) {
    if (strstr(message, heard.text)) __atomic_add_fetch(&heard.count, 1, __ATOMIC_RELAXED);
}

static void setting_the_coast(void) {
    heard.text = "ui_api->set_settings: a setting of";
    core_api->on_log(hear, nullptr);
    cog_entity list = list_of(make_ui(), 100, 100, COG_UI_DRAG_SCROLL, nullptr);
    step();
    set_settings((cog_ui_settings){.scroll_coast = 0.25f});
    flick(5, 85, 0, -10);
    for (int k = 0; k < 4; k++) step();
    CHECK_AT(list, 0, 10 + 40 * 0.75f);
    for (int k = 0; k < 4; k++) step();
    CHECK_AT(list, 0, 50);

    set_settings((cog_ui_settings){.scroll_coast = 0.25f, .instant = true});
    flick(5, 85, 0, -10);
    finish();
    CHECK_AT(list, 0, 60);

    set_settings((cog_ui_settings){});
    flick(5, 85, 0, -10);
    for (int k = 0; k < 8; k++) step();
    CHECK_AT(list, 0, 70 + 80 * 0.75f);

    ui_api->set_settings(ui, &(cog_ui_settings){.scroll_coast = -1});
    ui_api->set_settings(ui, &(cog_ui_settings){.scroll_coast = NAN});
    CHECK_EQ_UINT(2, heard.count);
    CHECK_EQ_FLOAT(glide_time, ui_api->get_settings(ui).scroll_glide, 0);
}

DRAG_TEST(ui_coasts_for_its_setting_and_not_at_all_with_instant, setting_the_coast)

// ---- a coast stops at the ends
// Go's TestACoastStopsAtTheEnds.

static void stopping_at_the_ends(void) {
    cog_entity rows[100];
    cog_entity list = list_of(make_ui(), 10, 100, COG_UI_DRAG_SCROLL, rows);
    step();
    // At full speed it gets there within two steps.
    flick(5, 85, 0, -50);
    step();
    CHECK(y_of(list) > 50 && y_of(list) < 100);
    step();
    CHECK_AT(list, 0, 100);
    // It has stopped there, so a press is as any other, and what grows stays where it is.
    click(5, 85);
    STEP_CLICKED(rows[9]);
    for (uint32_t i = 10; i < 100; i++) rows[i] = box(list, 20, 20, 0);
    finish();
    CHECK_AT(list, 0, 100);

    // At its start, the same.
    flick(5, 35, 0, 50);
    finish();
    CHECK_AT(list, 0, 0);
    click(5, 85);
    STEP_CLICKED(rows[4]);
}

DRAG_TEST(ui_stops_a_coast_at_an_end, stopping_at_the_ends)

// ---- a coast along one axis goes on as the other stops
// Go's TestACoastAlongOneAxisGoesOnAsTheOtherStops.

static void one_axis_on(void) {
    const uint32_t flags = COG_UI_SCROLL_X | COG_UI_SCROLL_Y | COG_UI_DRAG_SCROLL;
    cog_entity area = element(make_ui(), (cog_ui_element){.flags = flags, .width = 100, .height = 100});
    box(area, 110, 4000, 0);
    step();
    flick(80, 80, -5, -10);
    for (int k = 0; k < 8; k++) step();
    CHECK_AT(area, 10, 10 + 80 * 0.75f);
    finish();
    CHECK_AT(area, 10, 90);
}

DRAG_TEST(ui_coasts_on_along_one_axis_as_the_other_stops, one_axis_on)

// ---- a press on content that coasts stops it and tells of nothing
// Go's TestAPressOnContentThatCoastsStopsItAndTellsOfNothing, and the acceptance's press stopping a coast without
// clicking: by either button, on a row and on the area beside the rows.

static void pressing_a_coast(void) {
    const cog_mouse_button buttons[] = {COG_MOUSE_LEFT, COG_MOUSE_RIGHT};
    const float xs[] = {5, 25};
    for (uint32_t b = 0; b < 2; b++) {
        for (uint32_t x = 0; x < 2; x++) {
            cog_entity rows[100];
            cog_entity list = element(make_ui(), (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT | COG_UI_SCROLL_Y |
                                                                           COG_UI_DRAG_SCROLL,
                                                                  .layout = COG_UI_VERTICAL,
                                                                  .width = 50,
                                                                  .max_height = 100});
            for (uint32_t i = 0; i < 100; i++) rows[i] = box(list, 20, 20, 0);
            step();
            flick(5, 85, 0, -10);
            for (int k = 0; k < 8; k++) step();
            press(buttons[b], xs[x], 50);
            STEP_TOLD_NONE();
            float at = y_of(list);
            CHECK(at > 10 && at < 90);
            release(buttons[b], xs[x], 50);
            STEP_TOLD_NONE();
            finish();
            CHECK_AT(list, 0, at);
            // The next is as any other.
            click(5, 50);
            STEP_CLICKED(rows[(uint32_t)((50 + at) / 20)]);
            end_ui();
        }
    }
}

DRAG_TEST(ui_stops_a_coast_at_a_press_on_its_content_telling_of_nothing, pressing_a_coast)

// ---- a press that stops a coast drags the content again
// Go's TestAPressThatStopsACoastDragsTheContentAgain: as on a touch screen, even from what is draggable.

static void dragging_again(void) {
    cog_entity area = element(make_ui(), (cog_ui_element){.flags = COG_UI_SCROLL_Y | COG_UI_DRAG_SCROLL,
                                                          .layout = COG_UI_VERTICAL,
                                                          .width = 50,
                                                          .height = 100});
    box(area, 20, 2000, COG_UI_DRAGGABLE);
    step();
    flick(30, 85, 0, -10);
    press(COG_MOUSE_LEFT, 5, 50);
    STEP_TOLD_NONE();
    float at = y_of(area);
    point_to(5, 40);
    STEP_TOLD_NONE();
    CHECK_AT(area, 0, at + 10);
    release(COG_MOUSE_LEFT, 5, 40);
    STEP_TOLD_NONE();
}

DRAG_TEST(ui_drags_content_again_from_a_press_that_stopped_its_coast, dragging_again)

// ---- a press elsewhere lets content coast on
// Go's TestAPressElsewhereLetsContentCoastOn: neither on what lies beside it nor on what lies over it, a later root.

static void coasting_on(void) {
    cog_entity root = make_ui();
    cog_entity list = list_of(root, 100, 100, COG_UI_DRAG_SCROLL, nullptr);
    cog_entity beside = box(root, 20, 20, COG_UI_LEFT);
    element_of(beside)->edges.left = 200;
    cog_entity over = box(scene_camera, 20, 20, 0);
    step();
    flick(5, 85, 0, -10);
    click(205, 5);
    STEP_CLICKED(beside);
    click(5, 5);
    STEP_CLICKED(over);
    finish();
    CHECK_AT(list, 0, 90);
}

DRAG_TEST(ui_lets_content_coast_on_at_a_press_elsewhere, coasting_on)

// ---- a press stops the coasts of the areas around what it is on
// Go's TestAPressStopsTheCoastsOfTheAreasAroundWhatItIsOn.

static void around_what_it_is_on(void) {
    cog_entity root = make_ui(), list, strip, last;
    cog_entity page = page_of(root, &list, &strip, &last);
    step();
    flick(5, 90, 0, -10);
    click(5, 5);
    STEP_TOLD_NONE();
    float page_at = y_of(page);
    finish();
    CHECK_AT(page, 0, page_at);

    // The list coasts on, as it is not around what is pressed.
    flick(5, 10, 0, -10);
    click(5, 90);
    STEP_CLICKED(last);
    finish();
    CHECK_AT(list, 0, 90);
    CHECK_AT(page, 0, page_at);
}

DRAG_TEST(ui_stops_the_coasts_of_the_areas_around_what_a_press_is_on, around_what_it_is_on)

// ---- a press on content that glides is as any other
// Go's TestAPressOnContentThatGlidesIsAsAnyOther.

static void pressing_a_glide(void) {
    cog_entity rows[10];
    cog_entity list = list_of(make_ui(), 10, 100, COG_UI_DRAG_SCROLL, rows);
    step();
    point_to(5, 5);
    platform_api->test_mouse_wheel((cog_vec2){0, -1});
    step();
    click(5, 5);
    STEP_CLICKED(rows[0]);
    finish();
    CHECK_AT(list, 0, 60);
}

DRAG_TEST(ui_takes_a_press_on_content_that_glides_as_any_other, pressing_a_glide)

// ---- the wheel stops a coast
// Go's TestTheWheelStopsACoast: along its own axis, notches going on from where it was.

static void wheel_stopping(void) {
    for (int c = 0; c < 3; c++) {
        cog_entity canvas = canvas_of(make_ui(), 4000);
        step();
        flick(80, 80, -10, -10);
        for (int k = 0; k < 8; k++) step();
        point_to(5, 5);
        if (c == 0) platform_api->test_mouse_wheel((cog_vec2){0, -1});
        else if (c == 1) platform_api->test_mouse_wheel((cog_vec2){-1, 0});
        else platform_api->test_mouse_wheel((cog_vec2){0, 5.0f / 60});
        step();
        // The step passed before the wheel came.
        float k9 = 1 - 9.0f / 16, now = 10 + 80 - 80 * k9 * k9;
        finish();
        if (c == 0) CHECK_AT(canvas, 90, now + 60);
        else if (c == 1) CHECK_AT(canvas, now - 60, 90);
        else CHECK_AT(canvas, 90, now - 5);
        end_ui();
    }
}

DRAG_TEST(ui_stops_a_coast_at_the_wheel_along_its_axis, wheel_stopping)

// ---- the game stops a coast
// Go's TestTheGameStopsACoast: a write of the position ends it, and ui_api->scroll_into_view takes it to be where it
// would stop, leaving it where that shows the element and gliding in its place where it does not.

static cog_entity asked_list, asked_row;
static uint32_t asking; // 1 to jump to 7, 2 to bring asked_row into view

static void ask(void) {
    if (asking == 1) scroll_to(asked_list, 0, 7);
    if (asking == 2) ui_api->scroll_into_view(ui, asked_row);
    asking = 0;
}

static void game_stopping(void) {
    cog_entity rows[100];
    asked_list = list_of(make_ui(), 100, 100, COG_UI_DRAG_SCROLL, rows);
    game = ask;
    step();
    flick(5, 85, 0, -10);
    asking = 1;
    finish();
    CHECK_AT(asked_list, 0, 7);
    // What it comes to rest on is shown by leaving it, and what it would pass is glided to.
    flick(5, 85, 0, -10);
    asked_row = rows[5];
    asking = 2;
    finish();
    CHECK_AT(asked_list, 0, 97);
    flick(5, 5, 0, 10);
    asked_row = rows[0];
    asking = 2;
    finish();
    CHECK_AT(asked_list, 0, 0);
}

DRAG_TEST(ui_stops_a_coast_at_the_games_write_and_takes_it_into_view, game_stopping)

// ---- a disabled area stops coasting
// Go's TestADisabledAreaStopsCoasting.

static void disabled_stopping(void) {
    cog_entity list = list_of(make_ui(), 100, 100, COG_UI_DRAG_SCROLL, nullptr);
    step();
    flick(5, 85, 0, -10);
    for (int k = 0; k < 7; k++) step();
    element_of(list)->states = COG_UI_DISABLED;
    step();
    float at = y_of(list);
    step();
    element_of(list)->states = 0;
    finish();
    CHECK_AT(list, 0, at);
    CHECK(at > 10 && at < 90);
}

DRAG_TEST(ui_stops_the_coast_of_an_area_disabled, disabled_stopping)

// ---- the flag does nothing for what scrolls nothing
// Go's TestDragScrollDoesNothingForWhatScrollsNothing: cog's area without an ID is an element without a scroll flag.

static void scrolling_nothing(void) {
    cog_entity root = make_ui();
    cog_entity area = element(root, (cog_ui_element){.flags = COG_UI_DRAG_SCROLL, .width = 50, .height = 100});
    cog_entity inside = box(area, 20, 200, 0);
    step();
    press(COG_MOUSE_LEFT, 5, 85);
    point_to(5, 25);
    step();
    release(COG_MOUSE_LEFT, 5, 85);
    STEP_TOLD(of_left(inside, COG_UI_UP), of_left(inside, COG_UI_CLICK));
}

DRAG_TEST(ui_drags_nothing_of_what_scrolls_nothing, scrolling_nothing)

// ---- a drag of content is no part of a double click
// Go's TestADragOfContentIsNoPartOfADoubleClick.

static void no_double_click(void) {
    cog_entity rows[10];
    list_of(make_ui(), 10, 100, COG_UI_DRAG_SCROLL, rows);
    set_settings((cog_ui_settings){.instant = true});
    step();
    click(5, 50);
    step();
    press(COG_MOUSE_LEFT, 5, 50);
    release(COG_MOUSE_LEFT, 5, 45);
    step();
    click(5, 45);
    STEP_CLICKED(rows[2]);
}

DRAG_TEST(ui_counts_no_drag_of_content_into_a_double_click, no_double_click)

// ---- a press of the action is held while content is dragged
// Go's TestAPressOfTheActionIsHeldWhileContentIsDragged: what the press action holds is no press of the pointer's.

static void action_held(void) {
    cog_entity area = element(make_ui(), (cog_ui_element){.flags = COG_UI_SCROLL_Y | COG_UI_DRAG_SCROLL,
                                                          .layout = COG_UI_VERTICAL,
                                                          .width = 50,
                                                          .height = 100});
    cog_entity row = box(area, 20, 300, COG_UI_FOCUSABLE);
    set_settings((cog_ui_settings){.always_show_focus = true});
    step();
    ui_api->focus(ui, row);
    platform_api->test_key_down(COG_KEY_ENTER);
    step();
    press(COG_MOUSE_LEFT, 5, 85);
    step();
    point_to(5, 45);
    STEP_TOLD(of_left(row, COG_UI_CANCEL));
    platform_api->test_key_up(COG_KEY_ENTER);
    STEP_TOLD(of_left(row, COG_UI_UP), of_left(row, COG_UI_CLICK));
}

DRAG_TEST(ui_keeps_the_press_actions_hold_while_content_is_dragged, action_held)

// ==== scrollbars

// ---- a thumb is dragged in proportion, with no threshold
// Go's TestAThumbIsDraggedInProportionWithNoThreshold, and plugins' TestAThumbAndATrackScrollTheirList.

static void thumb_in_proportion(void) {
    cog_entity track, thumb;
    cog_entity list = barred_list(make_ui(), 10, 0, &track, &thumb);
    step();
    check_at(list, 0, 0, __FILE__, __LINE__);
    press(COG_MOUSE_LEFT, 45, 10);
    STEP_TOLD(of_left(thumb, COG_UI_DOWN));
    CHECK_AT(list, 0, 0);
    const float moves[][3] = {{45, 11, 2}, {300, 31, 42}, {45, 400, 100}, {45, 70, 100}, {45, 40, 60}, {45, 0, 0}};
    for (uint32_t i = 0; i < 6; i++) {
        point_to(moves[i][0], moves[i][1]);
        step();
        CHECK_AT(list, 0, moves[i][2]);
    }
    CHECK(ui_api->is_pointer_taken(ui));
    release(COG_MOUSE_LEFT, 500, 0);
    STEP_TOLD(of_left(thumb, COG_UI_UP));
    CHECK(!ui_api->is_pointer_taken(ui));
}

DRAG_TEST(ui_drags_a_thumb_in_proportion_with_no_threshold, thumb_in_proportion)

// ---- a thumb along X is dragged
// Go's TestAThumbAlongXIsDragged.

static void thumb_along_x(void) {
    cog_entity canvas = element(make_ui(), (cog_ui_element){.flags = COG_UI_SCROLL_X | COG_UI_SCROLL_Y,
                                                            .width = 100,
                                                            .height = 100});
    box(canvas, 1000, 1000, 0);
    cog_entity track_x = element(canvas, (cog_ui_element){.flags = COG_UI_TRACK_X, .height = 10});
    element(track_x, (cog_ui_element){.flags = COG_UI_THUMB, .color = grey});
    cog_entity track_y = element(canvas, (cog_ui_element){.flags = COG_UI_TRACK_Y, .width = 10});
    element(track_y, (cog_ui_element){.flags = COG_UI_THUMB, .color = grey});
    step();
    // The thumb is as short as its track is thick, and has 80 to go.
    drag(85, 95, 0, 0);
    CHECK_AT(canvas, 900, 0);
    point_to(45, 20);
    step();
    CHECK_AT(canvas, 450, 0);
    release(COG_MOUSE_LEFT, 43, 20);
    step();
    CHECK_AT(canvas, 427.5f, 0);
    point_to(5, 95);
    step();
    CHECK_AT(canvas, 427.5f, 0);
}

DRAG_TEST(ui_drags_a_thumb_along_x, thumb_along_x)

// ---- a press on a track brings the thumb's middle there and drags it
// Go's TestAPressOnATrackBringsTheThumbsMiddleThereAndDragsIt, and TestAThumbIsDraggedWithinOneUpdate.

static void pressing_the_track(void) {
    cog_entity track, thumb;
    cog_entity list = barred_list(make_ui(), 10, 0, &track, &thumb);
    step();
    press(COG_MOUSE_LEFT, 45, 60);
    STEP_TOLD(of_left(track, COG_UI_DOWN));
    CHECK_EQ_FLOAT(60, told[0].position.y, 0);
    // The thumb, 50 long, then lies from 35.
    CHECK_AT(list, 0, 70);
    CHECK_EQ_FLOAT(35, rect_of(thumb).y, 0);
    point_to(45, 50);
    step();
    CHECK_AT(list, 0, 50);
    release(COG_MOUSE_LEFT, 45, 40);
    STEP_TOLD(of_left(track, COG_UI_UP));
    CHECK_AT(list, 0, 30);

    // Near an end it goes as far as it can, and its middle is still where the pointer holds it.
    press(COG_MOUSE_LEFT, 45, 95);
    step();
    CHECK_AT(list, 0, 100);
    point_to(45, 80);
    step();
    CHECK_AT(list, 0, 100);
    point_to(45, 70);
    step();
    CHECK_AT(list, 0, 90);
    // Nor is it past the end for what comes after in the update.
    release(COG_MOUSE_LEFT, 45, 500);
    swipe(5, 5, -10);
    step();
    CHECK_AT(list, 0, 90);

    // A press, a move and its release in one update.
    scroll_to(list, 0, 0);
    step();
    press(COG_MOUSE_LEFT, 45, 10);
    point_to(45, 20);
    release(COG_MOUSE_LEFT, 45, 30);
    step();
    CHECK_AT(list, 0, 40);
}

DRAG_TEST(ui_brings_the_thumbs_middle_to_a_press_on_its_track_and_drags_it, pressing_the_track)

// ---- what parts are told of
// Go's TestAPartIsToldOfByItsAreasIDAndItsPart and TestOtherButtonsDragNoThumb: cog tells of the part's own entity.

static void telling_of_parts(void) {
    cog_entity track, thumb;
    cog_entity list = barred_list(make_ui(), 10, COG_UI_TARGET, &track, &thumb);
    step();
    point_to(45, 10);
    step();
    CHECK(told_count == 1 && same_entity(told[0].entity, thumb) && told[0].kind == COG_UI_IN);
    point_to(45, 60);
    step();
    CHECK(told_count == 2 && same_entity(told[0].entity, thumb) && told[0].kind == COG_UI_OUT &&
          same_entity(told[1].entity, track) && told[1].kind == COG_UI_IN);
    // A click is on the part that was pressed.
    click(45, 12);
    platform_api->test_mouse_button_down(COG_MOUSE_RIGHT);
    platform_api->test_mouse_button_up(COG_MOUSE_RIGHT);
    STEP_TOLD(of_left(thumb, COG_UI_DOWN), of_left(thumb, COG_UI_UP), of_left(thumb, COG_UI_CLICK),
              of_right(thumb, COG_UI_DOWN), of_right(thumb, COG_UI_UP), of_right(thumb, COG_UI_CLICK));
    press(COG_MOUSE_RIGHT, 45, 12);
    release(COG_MOUSE_RIGHT, 45, 60);
    STEP_TOLD(of_right(thumb, COG_UI_DOWN), of_right(thumb, COG_UI_UP));
    // Other buttons drag no thumb.
    press(COG_MOUSE_RIGHT, 45, 10);
    step();
    point_to(45, 20);
    step();
    CHECK_AT(list, 0, 0);
    release(COG_MOUSE_RIGHT, 45, 20);
    press(COG_MOUSE_RIGHT, 45, 80);
    step();
    point_to(45, 90);
    step();
    CHECK_AT(list, 0, 0);
}

DRAG_TEST(ui_tells_of_a_bars_parts_by_their_own_entities, telling_of_parts)

// ---- a part looks hovered and pressed by the pointer on it alone
// Go's TestAPartLooksHoveredAndPressedByThePointerOnItAlone and TestAPartTakesItsAreasOtherStates: ui's own states of
// each, and the look each shows, of the highest state it is in, its parent's taken: the thumb's its track's, as what
// is inside an element does, and the track's its area's, but for hovered and pressed. The area is active, the game's.

// The red of a part's look in states: of its highest among pressed, hovered and active, grey's where none.
static uint8_t look_in(uint32_t states) {
    return states & COG_UI_PRESSED ? 16 : states & COG_UI_HOVERED ? 8 : states & COG_UI_ACTIVE ? 2 : grey.r;
}

static void part_states(void) {
    const uint32_t hovered = COG_UI_HOVERED, pressed = COG_UI_PRESSED;
    const cog_ui_looks looks = {{{COG_UI_ACTIVE, {2, 0, 0, 255}},
                                 {COG_UI_HOVERED, {8, 0, 0, 255}},
                                 {COG_UI_PRESSED, {16, 0, 0, 255}}}};
    struct {
        const char *name;
        cog_mouse_button button;
        float x, y;
        bool held, moved_off;
        uint32_t area, track, thumb;
    } cases[] = {
        {"on nothing", 0, 500, 150, false, false, 0, 0, 0},
        {"on the area", COG_MOUSE_LEFT, 35, 10, true, false, hovered | pressed, 0, 0},
        {"over the thumb", 0, 45, 10, false, false, 0, 0, hovered},
        {"on the thumb", COG_MOUSE_LEFT, 45, 10, true, false, 0, 0, hovered | pressed},
        {"on the thumb, dragged off it", COG_MOUSE_LEFT, 45, 10, true, true, 0, 0, pressed},
        {"over the track", 0, 45, 80, false, false, 0, hovered, 0},
        {"on the track", COG_MOUSE_RIGHT, 45, 80, true, false, 0, hovered | pressed, 0},
        // The thumb comes to the pointer.
        {"on the track, scrolling", COG_MOUSE_LEFT, 45, 60, true, false, 0, pressed, hovered},
    };
    for (uint32_t c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        cog_entity track, thumb;
        cog_entity list = barred_list(make_ui(), 10, COG_UI_TARGET, &track, &thumb);
        element_of(list)->states = COG_UI_ACTIVE;
        put(scene_world, track, ui_api->looks_component(), &looks);
        put(scene_world, thumb, ui_api->looks_component(), &looks);
        CHECK(settle_sprite(gfx_api->sprite_get("cog:sprites/white")));
        if (cases[c].held) press(cases[c].button, cases[c].x, cases[c].y);
        else point_to(cases[c].x, cases[c].y);
        if (cases[c].moved_off) point_to(500, 10);
        step();
        uint32_t area = ui_states_of(list), on_track = ui_states_of(track), on_thumb = ui_states_of(thumb);
        const cog_sprite *track_sprite = ecs_api->entity_read(scene_world, track, scene_api->sprite_component());
        const cog_sprite *thumb_sprite = ecs_api->entity_read(scene_world, thumb, scene_api->sprite_component());
        uint32_t track_look = cases[c].track | COG_UI_ACTIVE, thumb_look = track_look | cases[c].thumb;
        char message[200];
        snprintf(message, sizeof message, "%s: area %x, track %x, thumb %x, the track looks %u, the thumb %u",
                 cases[c].name, area, on_track, on_thumb, track_sprite ? track_sprite->color.r : 0,
                 thumb_sprite ? thumb_sprite->color.r : 0);
        test_check(area == cases[c].area && on_track == cases[c].track && on_thumb == cases[c].thumb && track_sprite &&
                       thumb_sprite && track_sprite->color.r == look_in(track_look) &&
                       thumb_sprite->color.r == look_in(thumb_look),
                   __FILE__, __LINE__, message);
        end_ui();
    }
}

DRAG_TEST(ui_gives_a_bars_parts_hovered_and_pressed_by_the_pointer_on_them_alone, part_states)

// ---- a disabled area's bar takes the pointer and does nothing
// Go's TestADisabledAreasScrollbarTakesThePointerAndDoesNothing.

static void disabled_bar(void) {
    for (int track_alone = 0; track_alone < 2; track_alone++) {
        cog_entity track, thumb;
        cog_entity list = barred_list(make_ui(), 10, 0, &track, &thumb);
        element_of(track_alone ? track : list)->states = COG_UI_DISABLED;
        step();
        press(COG_MOUSE_LEFT, 45, 80);
        STEP_TOLD_NONE();
        release(COG_MOUSE_LEFT, 45, 80);
        step();
        drag(45, 10, 0, 20);
        CHECK_AT(list, 0, 0);
        CHECK(ui_api->is_pointer_taken(ui));
        release(COG_MOUSE_LEFT, 45, 30);
        step();
        end_ui();
    }
}

DRAG_TEST(ui_lets_a_disabled_bar_take_the_pointer_and_do_nothing, disabled_bar)

// ---- a drag of a thumb is lost as a hold is
// Go's TestADragOfAThumbIsLostAsAHoldIs, and plugins' TestADragOfAThumbIsLostWithTheFocus: the window's focus lost,
// the area or the bar disabled; cog's platform presses no button held.

// How many times the last update told of entity's hold cancelled.
static uint32_t cancels_of(cog_entity entity) {
    uint32_t cancels = 0;
    for (uint32_t i = 0; i < told_count; i++)
        cancels += told[i].kind == COG_UI_CANCEL && same_entity(told[i].entity, entity);
    return cancels;
}

static void losing_a_thumb(void) {
    for (uint32_t how = 0; how < 3; how++) {
        cog_entity track, thumb;
        cog_entity list = barred_list(make_ui(), 10, 0, &track, &thumb);
        step();
        drag(45, 10, 0, 10);
        CHECK_AT(list, 0, 20);
        if (how == 0) platform_api->test_window_focus(false);
        else if (how == 1) element_of(list)->states = COG_UI_DISABLED;
        else element_of(track)->states = COG_UI_DISABLED;
        step();
        uint32_t cancels = cancels_of(thumb);
        // A disabled one is found by the update after it is laid out so.
        point_to(45, 20);
        step();
        cancels += cancels_of(thumb);
        char message[80];
        snprintf(message, sizeof message, "lost by %u: %u cancels", how, cancels);
        test_check(cancels == 1, __FILE__, __LINE__, message);
        if (how == 0) platform_api->test_window_focus(true);
        element_of(list)->states = element_of(track)->states = 0;
        point_to(45, 50);
        step();
        release(COG_MOUSE_LEFT, 45, 60);
        step();
        CHECK_AT(list, 0, 20);
        end_ui();
    }
}

DRAG_TEST(ui_loses_a_drag_of_a_thumb_as_a_hold_with_one_cancel, losing_a_thumb)

// ---- a thumb held still moves nothing
// Go's TestAThumbHeldStillMovesNothing: what moves or grows the content under it is not undone.

static void held_still(void) {
    cog_entity track, thumb;
    cog_entity list = barred_list(make_ui(), 10, 0, &track, &thumb);
    step();
    drag(45, 10, 0, 10);
    for (uint32_t i = 0; i < 10; i++) box(list, 20, 20, 0);
    step();
    step();
    CHECK_AT(list, 0, 20);
    // The wheel over the bar too.
    swipe(45, 20, 7);
    step();
    step();
    CHECK_AT(list, 0, 27);
}

DRAG_TEST(ui_moves_nothing_by_a_thumb_held_still, held_still)

// ---- a bar stops a glide and a coast
// Go's TestAScrollbarStopsAGlideAndACoast, TestAClickOnAThumbStopsAGlide and TestAThumbHeldStopsTheGlidesOfItsAxis
// Alone: the press on the track at 80 brings the thumb there, to the end; and a notch while it is held glides nothing
// along its axis.

static void stopping_glides(void) {
    const float ys[] = {30, 80};
    for (uint32_t c = 0; c < 2; c++) {
        cog_entity track, thumb;
        cog_entity list = barred_list(make_ui(), 10, COG_UI_DRAG_SCROLL, &track, &thumb);
        set_settings((cog_ui_settings){.scroll_step = 30});
        step();
        point_to(5, 5);
        platform_api->test_mouse_wheel((cog_vec2){0, -1});
        step();
        step();
        float glidden = y_of(list);
        CHECK(glidden > 0 && glidden < 30);
        press(COG_MOUSE_LEFT, 45, ys[c]);
        step();
        // On the thumb it stays where the glide got to, and on the track goes where the press brings it.
        float want = y_of(list);
        if (c) CHECK_AT(list, 0, 100);
        finish();
        CHECK_AT(list, 0, want);
        point_to(45, ys[c]);
        platform_api->test_mouse_wheel((cog_vec2){0, 1});
        finish();
        CHECK_AT(list, 0, want);
        release(COG_MOUSE_LEFT, 45, ys[c]);
        finish();
        CHECK_AT(list, 0, want);
        end_ui();
    }

    // A click on the thumb.
    cog_entity track, thumb;
    cog_entity list = barred_list(make_ui(), 10, 0, &track, &thumb);
    step();
    point_to(5, 5);
    platform_api->test_mouse_wheel((cog_vec2){0, -1});
    step();
    step();
    click(45, 10);
    step();
    float glidden = y_of(list);
    finish();
    CHECK_AT(list, 0, glidden);
    end_ui();

    // Its own axis alone.
    cog_entity root = make_ui();
    cog_entity canvas = element(root, (cog_ui_element){.flags = COG_UI_SCROLL_X | COG_UI_SCROLL_Y,
                                                       .width = 100,
                                                       .height = 100});
    box(canvas, 1000, 1000, 0);
    cog_entity track_x = element(canvas, (cog_ui_element){.flags = COG_UI_TRACK_X, .height = 10});
    element(track_x, (cog_ui_element){.flags = COG_UI_THUMB, .color = grey});
    cog_entity track_y = element(canvas, (cog_ui_element){.flags = COG_UI_TRACK_Y, .width = 10});
    element(track_y, (cog_ui_element){.flags = COG_UI_THUMB, .color = grey});
    cog_entity page = element(root, (cog_ui_element){.flags = COG_UI_SCROLL_Y | COG_UI_LEFT, .edges = {.left = 200},
                                                     .width = 20, .height = 100});
    box(page, 20, 500, 0);
    step();
    press(COG_MOUSE_LEFT, 95, 5);
    step();
    point_to(5, 5);
    platform_api->test_mouse_wheel((cog_vec2){1, -1});
    point_to(205, 5);
    platform_api->test_mouse_wheel((cog_vec2){0, -1});
    finish();
    CHECK_AT(canvas, 60, 0);
    CHECK_AT(page, 0, 60);
}

DRAG_TEST(ui_stops_the_glides_and_coasts_of_a_bars_axis_while_its_thumb_is_held, stopping_glides)

// ---- a press on a bar ends a coast and holds, and drags no content
// Go's TestAPressOnAScrollbarEndsACoastAndHolds and TestAPressOnAScrollbarDragsNoContent.

static void pressing_a_bar(void) {
    cog_entity root = make_ui(), track, thumb;
    cog_entity page = element(root, (cog_ui_element){.flags = COG_UI_SCROLL_Y | COG_UI_DRAG_SCROLL,
                                                     .layout = COG_UI_VERTICAL,
                                                     .width = 100,
                                                     .height = 300});
    cog_entity list = barred_list(page, 100, COG_UI_DRAG_SCROLL | COG_UI_KEEP_HEIGHT, &track, &thumb);
    box(page, 20, 5000, 0);
    step();
    flick(5, 90, 0, -10);
    for (int k = 0; k < 3; k++) step();
    float coasted = y_of(list);
    CHECK(coasted > 10);
    press(COG_MOUSE_LEFT, 45, 2);
    STEP_TOLD(of_left(thumb, COG_UI_DOWN));
    float held = y_of(list);
    finish();
    CHECK_AT(list, 0, held);
    release(COG_MOUSE_LEFT, 500, 150);
    step();

    // The button held on a bar drags no content, its area's or that of one around it.
    scroll_to(list, 0, 0);
    step();
    drag(45, 5, 0, -20);
    CHECK_AT(list, 0, 0);
    CHECK_AT(page, 0, 0);
    release(COG_MOUSE_LEFT, 45, -15);
    finish();
    CHECK_AT(page, 0, 0);
}

DRAG_TEST(ui_holds_a_press_on_a_bar_ending_a_coast_and_dragging_no_content, pressing_a_bar)

// ---- the wheel over a bar scrolls its area
// Go's TestTheWheelOverAScrollbarScrollsItsArea, TestAThumbAsLongAsItsTrackMovesNothing and TestAThumbScrolledIn
// TheUpdateOfItsPressIsGrabbedWhereItComesToLie.

static void wheel_over_a_bar(void) {
    cog_entity track, thumb;
    cog_entity list = barred_list(make_ui(), 10, 0, &track, &thumb);
    step();
    swipe(45, 80, 15);
    step();
    CHECK_AT(list, 0, 15);

    // Scrolled in the update of its press.
    swipe(5, 5, 500);
    press(COG_MOUSE_LEFT, 45, 10);
    step();
    point_to(45, 9);
    step();
    CHECK_AT(list, 0, 98);
    release(COG_MOUSE_LEFT, 45, 9);
    step();

    // As long as its track, it has nowhere to go.
    element_of(thumb)->min_height = 100;
    swipe(5, 5, -68);
    step();
    CHECK_AT(list, 0, 30);
    drag(45, 40, 0, 20);
    CHECK_AT(list, 0, 30);
}

DRAG_TEST(ui_scrolls_the_area_of_a_bar_the_wheel_is_turned_over, wheel_over_a_bar)

// ---- a click on a bar moves no focus, and its cursor is its own
// Go's TestAClickOnAScrollbarMovesNoFocus and TestTheCursorOverAPartIsItsOwnAndStaysWhileItIsHeld.

static void focus_and_cursor(void) {
    cog_entity root = make_ui(), track, thumb;
    barred_list(root, 10, COG_UI_FOCUSABLE | COG_UI_OWN_CURSOR, &track, &thumb);
    cog_entity other = box(root, 20, 20, COG_UI_FOCUSABLE | COG_UI_LEFT);
    element_of(other)->edges.left = 200;
    element_of(track)->flags |= COG_UI_OWN_CURSOR;
    element_of(track)->cursor = COG_CURSOR_MOVE;
    step();
    ui_api->focus(ui, other);
    click(45, 10);
    step();
    CHECK(same_entity(other, ui_api->get_focus(ui)));
    click(45, 99);
    step();
    CHECK(same_entity(other, ui_api->get_focus(ui)));
    press(COG_MOUSE_LEFT, 45, 10);
    point_to(500, 150);
    step();
    CHECK_EQ_INT(COG_CURSOR_MOVE, platform_api->get_cursor());
    release(COG_MOUSE_LEFT, 500, 150);
    step();
}

DRAG_TEST(ui_moves_no_focus_at_a_click_on_a_bar_whose_cursor_is_its_own, focus_and_cursor)

// ---- bringing into view moves the thumb too
// Go's TestScrollIntoViewMovesTheThumbToo and TestWhatIsInsideAScrollbarIsShownByWhatIsAroundItsArea, with instant.

static void into_view(void) {
    cog_entity root = make_ui(), track, thumb;
    set_settings((cog_ui_settings){.instant = true});
    cog_entity page = element(root, (cog_ui_element){.flags = COG_UI_SCROLL_Y,
                                                     .layout = COG_UI_VERTICAL,
                                                     .width = 60,
                                                     .height = 80});
    cog_entity list = barred_list(page, 10, COG_UI_KEEP_HEIGHT, &track, &thumb);
    cog_entity in_thumb = element(thumb, (cog_ui_element){.width = 4, .height = 4, .color = grey});
    box(page, 20, 300, 0);
    step();
    cog_entity rows_end = {0};
    const cog_node *node = ecs_api->entity_read(scene_world, list, scene_api->node_component());
    for (cog_entity child = node->first_child; child.index;) {
        const cog_node *child_node = ecs_api->entity_read(scene_world, child, scene_api->node_component());
        if (!same_entity(child, track)) rows_end = child;
        child = child_node->next_sibling;
    }
    ui_api->scroll_into_view(ui, rows_end);
    step();
    // The page shows the list's end, 20 down.
    CHECK_AT(list, 0, 100);
    CHECK_AT(page, 0, 20);
    CHECK_EQ_FLOAT(-20, rect_of(track).y, 0);
    CHECK_EQ_FLOAT(30, rect_of(thumb).y, 0);
    CHECK_EQ_FLOAT(30, rect_of(in_thumb).y, 0);

    // What is inside a bar moves no area it is on.
    scroll_to(list, 0, 30);
    scroll_to(page, 0, 0);
    step();
    ui_api->scroll_into_view(ui, in_thumb);
    step();
    CHECK_AT(list, 0, 30);
}

DRAG_TEST(ui_moves_a_thumb_with_what_brings_its_area_into_view, into_view)
