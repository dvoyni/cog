// The ui example's tests (architecture.md, Testing): the example, examples/ui, built with its files but its main.c and
// driven offscreen through cog/test.h as a player drives it, at 1280 by 720, where its screen's unit is a pixel. Each
// runs in a child of its own, since cog_test_run runs once a process. A click on Add adds a row tied to its new item,
// the rows kept for theirs; a click on a row asks in a dialog that takes focus, which Escape, a gamepad's east button
// and the window's close, as Android's Back, dismiss, and which throws the item away; Tab and the arrows move focus and
// Enter presses; a click on a field starts editing it, typing hides its placeholder, its filter keeps what a name
// takes, and Enter submits it; a row dragged onto the bin throws its item away, its stand-in following the pointer, and
// a slider's thumb dragged moves its value; and the screen in a viewport and the panel in 3D take clicks.

#include "cog.h"
#include "example.h"
#include "run.h"
#include "test.h"

#include <stdio.h>

constexpr int32_t width = 1280, height = 720;

static void (*checks_run)(void);

static int body(void *) {
    checks_run();
    return 0;
}

static void run_example(void (*checks)(void)) {
    checks_run = checks;
    example_start();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true, .size = {width, height}}, body,
                                 nullptr));
}

// Steps until the screen's font is ready, read through its handle, since "cog:fonts/default" reads READY by its id
// alone, then twice more, so the screen is laid out with its texts measured.
static void settle(void) {
    while (gfx_api->font_get_state(example.font) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
}

// Whether an element is in sight, as the last layout left it.
static bool in_sight(cog_entity entity) {
    cog_rect rect = ui_api->get_window_rect(example.ui, entity);
    return rect.w > 0 && rect.h > 0;
}

// The middle of an element as the last layout left it, in window pixels.
static cog_vec2 middle_of(cog_entity entity) {
    cog_rect rect = ui_api->get_window_rect(example.ui, entity);
    return (cog_vec2){rect.x + rect.w / 2, rect.y + rect.h / 2};
}

// Clicks an element by ui_api->test_click, taken at the next step.
static void click(cog_entity entity) {
    CHECK(ui_api->test_click(example.ui, entity));
    CHECK(platform_api->test_step());
}

// A key pressed for a step, then let go for one.
static void tap_key(cog_key key) {
    platform_api->test_key_down(key);
    CHECK(platform_api->test_step());
    platform_api->test_key_up(key);
    CHECK(platform_api->test_step());
}

// The string of the text an element shows.
static const char *string_of(cog_entity element) {
    return gfx_api->text_get_info(text_of(example.world, element)).string;
}

static bool shown(cog_entity entity) {
    const cog_visibility *visibility = ecs_api->entity_read(example.world, entity, scene_api->visibility_component());
    return visibility && visibility->visible;
}

// Whether the list's rows are its children in the items' order, each tied to its item.
static bool rows_follow_items(void) {
    if (example.row_count != example.item_count) return false;
    cog_entity child = scene_api->node_get_first_child(example.world, example.list);
    for (uint32_t i = 0; i < example.row_count; i++, child = scene_api->node_get_next_sibling(example.world, child))
        if (example.rows[i].item != example.items[i].id || !same_entity(example.rows[i].entity, child)) return false;
    return !child.index;
}

// The row of an item's id, {0} for none.
static cog_entity row_of_item(uint32_t id) {
    for (uint32_t i = 0; i < example.row_count; i++)
        if (example.rows[i].item == id) return example.rows[i].entity;
    return (cog_entity){};
}

// ---- a click

static void clicked(void) {
    settle();
    CHECK_EQ_INT(5, example.item_count);
    CHECK(rows_follow_items());
    CHECK_EQ_STR("Inventory (5)", string_of(example.title));
    // Add adds an item in the middle; the rows of the others are kept, and take the items' order.
    uint32_t first = example.items[0].id, last = example.items[4].id;
    cog_entity first_row = row_of_item(first), last_row = row_of_item(last);
    click(example.add);
    CHECK_EQ_INT(6, example.item_count);
    CHECK(rows_follow_items());
    CHECK(same_entity(first_row, row_of_item(first)));
    CHECK(same_entity(last_row, row_of_item(last)));
    CHECK_EQ_STR("Inventory (6)", string_of(example.title));
    // Shuffle keeps every row, in the items' new order.
    click(example.shuffle);
    CHECK(rows_follow_items());
    CHECK(same_entity(first_row, row_of_item(first)));
    // A click on a row asks in the dialog, which takes focus.
    uint32_t asked = example.items[0].id;
    click(row_of_item(asked));
    CHECK(in_sight(example.keep));
    CHECK(same_entity(example.throw_away, ui_api->get_focus(example.ui)));
    char question[64];
    snprintf(question, sizeof question, "Throw away the %s?", example.items[0].name);
    CHECK_EQ_STR(question, string_of(example.question));
    // Escape dismisses it, throwing nothing away, and focus goes back to the row the click gave it.
    tap_key(COG_KEY_ESCAPE);
    CHECK(!in_sight(example.keep));
    CHECK_EQ_INT(6, example.item_count);
    CHECK(same_entity(row_of_item(asked), ui_api->get_focus(example.ui)));
    // So do a gamepad's east button and the window's close, as Android's Back, which quits only once no dialog shows.
    click(row_of_item(asked));
    CHECK(in_sight(example.keep));
    platform_api->test_gamepad_connect(0);
    platform_api->test_gamepad_button_down(0, COG_GAMEPAD_EAST);
    CHECK(platform_api->test_step());
    platform_api->test_gamepad_button_up(0, COG_GAMEPAD_EAST);
    CHECK(platform_api->test_step());
    CHECK(!in_sight(example.keep));
    click(row_of_item(asked));
    platform_api->test_window_close();
    CHECK(platform_api->test_step());
    CHECK(!in_sight(example.keep));
    // Throw away throws it away, and its row goes.
    click(row_of_item(asked));
    click(example.throw_away);
    CHECK(!in_sight(example.keep));
    CHECK_EQ_INT(5, example.item_count);
    CHECK(!row_of_item(asked).index);
    CHECK(rows_follow_items());
    // The screen in a viewport and the panel in 3D take clicks.
    click(example.viewport_button);
    CHECK_EQ_INT(1, example.presses);
    CHECK_EQ_STR("Pressed 1 time", string_of(scene_api->node_get_first_child(example.world, example.viewport_button)));
    float turn = example.panel_turn;
    click(example.panel_button);
    CHECK_EQ_FLOAT(-turn, example.panel_turn, 0);
    // A close with no dialog showing quits, but on iOS, whose apps never quit themselves.
#if !TARGET_OS_IOS
    platform_api->test_window_close();
    CHECK(!platform_api->test_step());
#endif
}

TEST_CHILD(ui_example_clicked) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_example(clicked);
}

TEST(the_ui_examples_buttons_rows_dialog_viewport_and_3d_panel_take_clicks_and_its_dialog_is_dismissed_three_ways) {
    struct test_child child;
    SPAWN(ui_example_clicked, &child);
    check_child(&child);
}

// ---- a focus move

static void focus_moved(void) {
    settle();
    // Focus starts on Add, its look hidden until a key is used.
    CHECK(same_entity(example.add, ui_api->get_focus(example.ui)));
    CHECK(!ui_api->is_focus_shown(example.ui));
    // The first key only shows the look.
    tap_key(COG_KEY_TAB);
    CHECK(same_entity(example.add, ui_api->get_focus(example.ui)));
    CHECK(ui_api->is_focus_shown(example.ui));
    tap_key(COG_KEY_TAB);
    CHECK(same_entity(example.loot, ui_api->get_focus(example.ui)));
    tap_key(COG_KEY_RIGHT);
    CHECK(same_entity(example.shuffle, ui_api->get_focus(example.ui)));
    tap_key(COG_KEY_LEFT);
    CHECK(same_entity(example.loot, ui_api->get_focus(example.ui)));
    // Enter presses Loot: one more of an item.
    uint32_t before = 0, after = 0;
    for (uint32_t i = 0; i < example.item_count; i++) before += example.items[i].count;
    tap_key(COG_KEY_ENTER);
    for (uint32_t i = 0; i < example.item_count; i++) after += example.items[i].count;
    CHECK_EQ_INT(before + 1, after);
    // The slider takes left and right while focused.
    ui_api->focus(example.ui, example.volume.row);
    tap_key(COG_KEY_RIGHT);
    CHECK_EQ_FLOAT(0.6f, example.volume.value, 1e-5f);
    CHECK_EQ_STR("60%", string_of(example.volume.label));
}

TEST_CHILD(ui_example_focus_moved) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_example(focus_moved);
}

TEST(tab_and_the_arrows_move_focus_in_the_ui_example_enter_presses_and_left_and_right_adjust_its_slider) {
    struct test_child child;
    SPAWN(ui_example_focus_moved, &child);
    check_child(&child);
}

// ---- a typed field

static void typed(void) {
    settle();
    CHECK(shown(example.name_placeholder));
    // A click starts editing the name; typing hides its placeholder, and digits are no part of a name.
    click(example.name);
    CHECK(same_entity(example.name, ui_api->get_editing(example.ui)));
    platform_api->test_text("Ada 1ce");
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("Ada ce", string_of(example.name));
    CHECK(!shown(example.name_placeholder));
    // Enter submits it.
    tap_key(COG_KEY_ENTER);
    CHECK(!ui_api->get_editing(example.ui).index);
    CHECK_EQ_STR("Hello, Ada ce", string_of(example.last));
    // The password keeps what is typed, shown masked; Backspace empties it, and the placeholder comes back.
    click(example.password);
    CHECK(same_entity(example.password, ui_api->get_editing(example.ui)));
    platform_api->test_text("x");
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("x", string_of(example.password));
    CHECK(!shown(example.password_placeholder));
    CHECK_EQ_INT(0x2022, gfx_api->text_get_info(text_of(example.world, example.password)).style.mask);
    tap_key(COG_KEY_BACKSPACE);
    CHECK_EQ_STR("", string_of(example.password));
    CHECK(shown(example.password_placeholder));
    // The notes take many lines.
    click(example.notes);
    platform_api->test_text("one");
    tap_key(COG_KEY_ENTER);
    platform_api->test_text("two");
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("one\ntwo", string_of(example.notes));
    CHECK(same_entity(example.notes, ui_api->get_editing(example.ui)));
}

TEST_CHILD(ui_example_typed) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_example(typed);
}

TEST(a_click_on_a_ui_example_field_edits_it_its_placeholder_hidden_while_it_holds_text_and_enter_submits_a_name) {
    struct test_child child;
    SPAWN(ui_example_typed, &child);
    check_child(&child);
}

// ---- a drag

// Holds the left button down at from, moves to to over steps, and lets go there, a step each.
static void drag_mouse(cog_vec2 from, cog_vec2 to, int steps, void (*during)(void)) {
    platform_api->test_mouse_move(from);
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
    CHECK(platform_api->test_step());
    for (int i = 1; i <= steps; i++) {
        platform_api->test_mouse_move((cog_vec2){from.x + (to.x - from.x) * (float)i / (float)steps,
                                       from.y + (to.y - from.y) * (float)i / (float)steps});
        CHECK(platform_api->test_step());
    }
    if (during) during();
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
    CHECK(platform_api->test_step());
}

// The name of the item being dragged.
static const char *dragged_name;

// While a row is over the bin: its stand-in shows its item's name, and the bin is lit.
static cog_vec2 pointer;

static void over_the_bin(void) {
    CHECK(in_sight(example.ghost));
    // Held where it was pressed, which grab says, its stand-in's top left follows the pointer.
    cog_rect ghost = ui_api->get_window_rect(example.ui, example.ghost);
    CHECK_EQ_FLOAT(pointer.x - example.grab.x, ghost.x, 0);
    CHECK_EQ_FLOAT(pointer.y - example.grab.y, ghost.y, 0);
    CHECK_EQ_STR(dragged_name, string_of(scene_api->node_get_first_child(example.world, example.ghost)));
    const cog_ui_element *bin = ecs_api->entity_read(example.world, example.bin, ui_api->element_component());
    CHECK_EQ_INT(COG_UI_ACTIVE, bin->states);
}

static void dragged(void) {
    settle();
    uint32_t id = example.items[0].id;
    dragged_name = example.items[0].name;
    cog_rect row = ui_api->get_window_rect(example.ui, row_of_item(id));
    cog_vec2 row_middle = middle_of(row_of_item(id));
    pointer = middle_of(example.bin);
    drag_mouse(row_middle, pointer, 8, over_the_bin);
    CHECK_EQ_FLOAT(row_middle.x - row.x, example.grab.x, 0);
    CHECK_EQ_FLOAT(row_middle.y - row.y, example.grab.y, 0);
    CHECK_EQ_INT(4, example.item_count);
    CHECK(!row_of_item(id).index);
    CHECK(rows_follow_items());
    CHECK(!in_sight(example.ghost));
    CHECK_EQ_STR("Dropped in the bin", string_of(example.last));
    // A row dropped anywhere else comes back.
    id = example.items[0].id;
    cog_vec2 from = middle_of(row_of_item(id));
    drag_mouse(from, (cog_vec2){from.x, from.y + 60}, 4, nullptr);
    CHECK_EQ_INT(4, example.item_count);
    CHECK(rows_follow_items());
    // The slider's thumb dragged a quarter of its track's room to the right moves its value by a quarter.
    from = middle_of(example.volume.thumb);
    drag_mouse(from, (cog_vec2){from.x + (TRACK_WIDTH - THUMB_WIDTH) / 4.0f, from.y}, 4, nullptr);
    CHECK_EQ_FLOAT(0.75f, example.volume.value, 1e-4f);
    CHECK_EQ_STR("75%", string_of(example.volume.label));
}

TEST_CHILD(ui_example_dragged) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_example(dragged);
}

TEST(a_ui_example_row_dragged_onto_the_bin_throws_its_item_away_and_a_dragged_thumb_moves_the_slider) {
    struct test_child child;
    SPAWN(ui_example_dragged, &child);
    check_child(&child);
}
