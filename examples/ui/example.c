// The ui example's screens (example.h), written with the helpers a game copies (helpers.h), through cog.h alone.
//
// The window has three cameras. Its left, under an orthographic camera, is the screen:
// - an inventory whose list keeps a row for each item, tied to it: a new item gets a new row, a row whose item went
//   goes, and the rows take the items' order, so nothing is made anew and nothing blinks. Add, Loot and Shuffle change
//   the items. A click on a row asks in a dialog whether to throw its item away; a row dragged onto the bin throws it
//   away at once, a stand-in following the pointer;
// - the dialog, a focus keeper over the screen: it takes focus as it shows and keeps navigation inside, and Escape,
//   a gamepad's east button and Android's Back dismiss it;
// - a form: a single-line field that takes letters alone, a password and a multi-line field, each with a placeholder
//   the game shows while it is empty, and with its caret, selection and composition children; a volume slider moved
//   by a drag of its thumb, a press on its track, or left and right while focused; and a checkbox;
// - a scroll area of 150 tiles along both axes, moved by the wheel, by its scrollbars and by dragging its content.
// Its top right is a screen in a viewport, under a camera of its own; its bottom right a panel in 3D, under a
// perspective camera, turned towards the player, which takes clicks as the screen does.
// Every element takes the mouse and touch; a click, Tab or the arrows move focus between them, Enter or a gamepad's
// south presses, and the focused look shows once the keys or a gamepad are used. A still screen costs the game no call
// into cog: it writes only when something happened.

#include "example.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

example_state example;

// The units each orthographic camera shows down its viewport: the screen grows with the window.
enum { SCREEN_HEIGHT = 720, VIEWPORT_HEIGHT = 360 };
// The layers of the three cameras, which the elements of each root share.
enum { LAYER_SCREEN = 1, LAYER_VIEWPORT = 2, LAYER_PANEL = 4 };

static constexpr float TITLE_SIZE = 22, LABEL_SIZE = 16;

static constexpr cog_color INK = {236, 236, 244, 255}, DIM_INK = {150, 154, 176, 255}, PANEL = {40, 44, 66, 255},
                           BUTTON = {78, 88, 140, 255}, BUTTON_HOVERED = {104, 118, 184, 255},
                           BUTTON_PRESSED = {140, 156, 226, 255}, FOCUSED = {196, 150, 64, 255},
                           ROW = {54, 59, 88, 255}, FIELD = {24, 26, 40, 255}, CARET = {255, 255, 255, 255},
                           SELECTION = {90, 140, 255, 110}, COMPOSITION = {255, 220, 90, 70}, TRACK = {24, 26, 40, 255},
                           THUMB = {150, 160, 210, 255}, TICK = {120, 220, 140, 255}, BIN = {88, 44, 52, 255},
                           BIN_OVER = {170, 70, 80, 255}, SHADE = {0, 0, 0, 150}, GHOST = {104, 118, 184, 220};

// What a button, a row and a focusable control show when hovered, pressed and focused.
static const cog_ui_looks looks = {{{COG_UI_HOVERED, BUTTON_HOVERED, {}},
                                    {COG_UI_FOCUSED, FOCUSED, {}},
                                    {COG_UI_PRESSED, BUTTON_PRESSED, {}}}};

static const struct { const char *name; cog_color color; } kinds[] = {
    {"Sword", {200, 200, 220, 255}}, {"Shield", {150, 110, 70, 255}},  {"Potion", {220, 60, 90, 255}},
    {"Rope", {190, 160, 110, 255}},  {"Lantern", {250, 200, 80, 255}}, {"Map", {220, 210, 170, 255}},
    {"Key", {240, 210, 60, 255}},    {"Apple", {120, 200, 80, 255}},   {"Gem", {80, 200, 230, 255}},
    {"Scroll", {230, 230, 200, 255}}, {"Arrow", {170, 170, 170, 255}}, {"Torch", {250, 130, 50, 255}},
};
enum { KIND_COUNT = sizeof kinds / sizeof kinds[0] };

// ---- the game's own state, which knows nothing of any screen

// A number below count, from the shuffle's own generator, so a run repeats.
static uint32_t random_below(uint32_t count) {
    example.random = example.random * 1664525u + 1013904223u;
    return (example.random >> 16) % count;
}

// A new item, in the middle of the list.
static void add_item(void) {
    if (example.item_count == MOST_ITEMS) return;
    uint32_t at = example.item_count / 2;
    memmove(&example.items[at + 1], &example.items[at], (example.item_count - at) * sizeof example.items[0]);
    uint32_t kind = example.next_id % KIND_COUNT;
    example.items[at] = (item){example.next_id++, kinds[kind].name, 1, kinds[kind].color};
    example.item_count++;
    example.changed = true;
}

// One more of an item.
static void loot(void) {
    if (!example.item_count) return;
    example.items[random_below(example.item_count)].count++;
    example.changed = true;
}

static void shuffle(void) {
    for (uint32_t i = example.item_count; i > 1; i--) {
        uint32_t j = random_below(i);
        item swapped = example.items[i - 1];
        example.items[i - 1] = example.items[j];
        example.items[j] = swapped;
    }
    example.changed = true;
}

// The index of the item of that id, MOST_ITEMS for none.
static uint32_t find_item(uint32_t id) {
    for (uint32_t i = 0; i < example.item_count; i++)
        if (example.items[i].id == id) return i;
    return MOST_ITEMS;
}

static void throw_away(uint32_t id) {
    uint32_t at = find_item(id);
    if (at == MOST_ITEMS) return;
    memmove(&example.items[at], &example.items[at + 1], (example.item_count - at - 1) * sizeof example.items[0]);
    example.item_count--;
    example.changed = true;
}

// ---- the screen: the inventory

// A panel: a column of its own on the screen, with a title, whose label goes into *title where it is not NULL.
static cog_entity add_panel(screen_builder *builder, cog_entity parent, cog_ui_element shape, const char *title_string,
                            cog_entity *title) {
    shape.color = PANEL;
    shape.layout = COG_UI_VERTICAL;
    shape.align_x = COG_UI_STRETCH;
    shape.padding = (cog_insets){14, 14, 14, 14};
    shape.gap_y = 10;
    cog_entity panel = add_element(builder, parent, shape);
    cog_entity label = add_label(builder, panel, title_string, TITLE_SIZE, INK);
    if (title) *title = label;
    return panel;
}

// A button: a focusable element with a label, and its looks.
static cog_entity add_button(screen_builder *builder, cog_entity parent, const char *string) {
    cog_entity button = add_labelled(
        builder, parent,
        (cog_ui_element){.color = BUTTON, .flags = COG_UI_FOCUSABLE | COG_UI_AUTO_SIZE, .padding = {12, 6, 12, 6}},
        string, LABEL_SIZE, INK);
    add_looks(builder, button, looks);
    return button;
}

// A row for an item, last in the list: a swatch of its colour, its name, and its count at the right. It is clicked,
// and dragged.
static row add_row(screen_builder *builder, const item *of) {
    row made = {.item = of->id};
    made.entity = add_element(builder, example.list, (cog_ui_element){
        .color = ROW, .flags = COG_UI_FOCUSABLE | COG_UI_DRAGGABLE | COG_UI_AUTO_HEIGHT, .width_share = 1,
        .layout = COG_UI_HORIZONTAL,
        .align_y = COG_UI_CENTER, .padding = {8, 5, 12, 5}, .gap_x = 10});
    add_looks(builder, made.entity, looks);
    add_element(builder, made.entity, (cog_ui_element){.color = of->color, .width = 16, .height = 16});
    add_label(builder, made.entity, of->name, LABEL_SIZE, INK);
    add_element(builder, made.entity, (cog_ui_element){.stretch_x = 1});
    made.count = add_label(builder, made.entity, "", LABEL_SIZE, DIM_INK);
    return made;
}

// Brings the rows up to the items, once they changed: a row whose item went goes, a new item gets a row, and the rows
// take the items' order. Each row stays tied to its item, keeping its focus, its looks and its drag.
static void keep_rows(void) {
    if (!example.changed) return;
    example.changed = false;
    screen_builder builder = {example.world, {}, LAYER_SCREEN, example.font};
    row old[MOST_ITEMS];
    uint32_t old_count = example.row_count;
    memcpy(old, example.rows, sizeof old);
    cog_entity order[MOST_ITEMS];
    begin_building(&builder);
    for (example.row_count = 0; example.row_count < example.item_count; example.row_count++) {
        const item *of = &example.items[example.row_count];
        uint32_t at = 0;
        while (at < old_count && old[at].item != of->id) at++;
        row *kept = &example.rows[example.row_count];
        *kept = at < old_count ? old[at] : add_row(&builder, of);
        if (at < old_count) old[at] = old[--old_count];
        order[example.row_count] = kept->entity;
    }
    for (uint32_t i = 0; i < old_count; i++) destroy_tree(&builder, old[i].entity);
    end_building(&builder);
    order_children(example.world, example.list, order, example.row_count);
    for (uint32_t i = 0; i < example.row_count; i++)
        set_label(example.world, example.rows[i].count, "x%u", example.items[i].count);
    set_label(example.world, example.title, "Inventory (%u)", example.item_count);
}

// The row of an entity, NULL for none.
static row *row_of(cog_entity entity) {
    for (uint32_t i = 0; i < example.row_count; i++)
        if (same_entity(example.rows[i].entity, entity)) return &example.rows[i];
    return nullptr;
}

static void add_inventory(screen_builder *builder, cog_entity root) {
    // Its title says how many items there are (keep_rows).
    cog_entity panel = add_panel(builder, root, (cog_ui_element){.width = 280, .height_share = 1}, "", &example.title);
    example.list = add_element(builder, panel, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width_share = 1,
                                                          .layout = COG_UI_VERTICAL, .gap_y = 4});
    cog_entity buttons = add_element(builder, panel,
        (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL, .gap_x = 8});
    example.add = add_button(builder, buttons, "Add");
    example.loot = add_button(builder, buttons, "Loot");
    example.shuffle = add_button(builder, buttons, "Shuffle");
    add_element(builder, panel, (cog_ui_element){.stretch_y = 1});
    example.bin = add_labelled(
        builder, panel, (cog_ui_element){.color = BIN, .flags = COG_UI_TARGET, .width_share = 1, .height = 56},
        "Drop a row in the bin", LABEL_SIZE, INK);
    add_looks(builder, example.bin, (cog_ui_looks){{{COG_UI_ACTIVE, BIN_OVER, {}}}});
}

// ---- the screen: dragging a row onto the bin

// Notes where a row was pressed, from its top left: where its stand-in is held if the press becomes a drag, whose start
// comes once the pointer has moved past the drag threshold.
static void hold(const row *pressed, cog_vec2 pointer) {
    const cog_ui_box *box = ecs_api->entity_read(example.world, pressed->entity, ui_api->box_component());
    example.grab = box ? (cog_vec2){pointer.x - box->rect.x, pointer.y - box->rect.y} : (cog_vec2){};
}

// Starts dragging a row: its stand-in shows its item's name where the pointer holds it, letting the pointer through to
// what lies beneath, and the row fades.
static void start_drag(const row *dragged) {
    example.dragged = dragged->item;
    set_label(example.world, scene_api->node_get_first_child(example.world, example.ghost), "%s",
              example.items[find_item(dragged->item)].name);
    ((cog_ui_element *)ecs_api->entity_write(example.world, dragged->entity, ui_api->element_component()))->tint =
        (cog_color){255, 255, 255, 80};
    show(example.world, example.ghost, true);
}

// Lights the bin, by its active state, or puts it out.
static void light_bin(bool lit) {
    uint32_t states = lit ? COG_UI_ACTIVE : 0;
    const cog_ui_element *bin = ecs_api->entity_read(example.world, example.bin, ui_api->element_component());
    if (bin->states != states)
        ((cog_ui_element *)ecs_api->entity_write(example.world, example.bin, ui_api->element_component()))->states = states;
}

// Moves the stand-in to the pointer, and lights the bin while the pointer is over it.
static void drag(cog_vec2 pointer, cog_entity over) {
    cog_ui_element *ghost = ecs_api->entity_write(example.world, example.ghost, ui_api->element_component());
    ghost->edges.left = pointer.x - example.grab.x;
    ghost->edges.top = pointer.y - example.grab.y;
    light_bin(same_entity(over, example.bin));
}

// Ends a drag, dropped over over, {0} where it was lost: on the bin its item goes, elsewhere its row comes back.
static void end_drag(cog_entity over) {
    light_bin(false);
    show(example.world, example.ghost, false);
    row *dragged = nullptr;
    for (uint32_t i = 0; i < example.row_count; i++)
        if (example.rows[i].item == example.dragged) dragged = &example.rows[i];
    if (dragged)
        ((cog_ui_element *)ecs_api->entity_write(example.world, dragged->entity, ui_api->element_component()))->tint =
            (cog_color){};
    if (same_entity(over, example.bin)) {
        throw_away(example.dragged);
        set_label(example.world, example.last, "Dropped in the bin");
    }
    example.dragged = 0;
}

// ---- the screen: the form

// Letters, spaces and hyphens: what a name takes.
static bool allow_name(void *, uint32_t code_point) {
    return code_point == ' ' || code_point == '-' || (code_point >= 'A' && code_point <= 'Z') ||
           (code_point >= 'a' && code_point <= 'z') || code_point >= 0xC0;
}

// A field under parent, in a box of its own, which draws its background, in the font and the style of text, which other
// fields may share, ui making each the text it draws, with its parts and a placeholder of the game's: a label inside
// it, which gives the field its presses. The field's entity, and the placeholder's into *placeholder.
static cog_entity add_field(screen_builder *builder, cog_entity parent, cog_ui_field field, cog_gfx_text text,
                            const char *placeholder_string, cog_entity *placeholder, float max_height) {
    cog_entity box = add_element(builder, parent, (cog_ui_element){.color = FIELD, .flags = COG_UI_AUTO_HEIGHT,
                                                             .width_share = 1, .padding = {2, 2, 2, 2}});
    bool multiline = field.flags & COG_UI_FIELD_MULTILINE;
    cog_entity entity = add_element(builder, box, (cog_ui_element){
        .text = text, .color = INK, .flags = COG_UI_AUTO_HEIGHT, .width_share = 1,
        .min_height = multiline ? 72 : 30, .max_height = max_height, .padding = {8, 6, 8, 6}});
    ecs_api->command_buffer_add(builder->buffer, &entity, 1, ui_api->field_component(), &field);
    // Its colour is its text's, amber while focused; its background is the box around it.
    add_looks(builder, entity, (cog_ui_looks){{{COG_UI_FOCUSED, FOCUSED, {}}}});
    *placeholder = add_element(builder, entity, (cog_ui_element){
        .text = gfx_api->text_create(core_api->new_resource_id(), builder->font, placeholder_string,
                                     &(cog_gfx_text_style){.size = LABEL_SIZE}),
        .color = DIM_INK, .flags = COG_UI_FILL | (multiline ? COG_UI_WRAP : 0u),
        .align_y = multiline ? COG_UI_START : COG_UI_CENTER});
    add_field_parts(builder, entity, 2, CARET, SELECTION, COMPOSITION);
    return entity;
}

// Shows a field's placeholder while its string is empty: false for an entity that is no field of the form.
static bool show_placeholder(cog_entity field) {
    const cog_entity fields[] = {example.name, example.password, example.notes},
                     placeholders[] = {example.name_placeholder, example.password_placeholder,
                                       example.notes_placeholder};
    for (size_t i = 0; i < sizeof fields / sizeof fields[0]; i++)
        if (same_entity(field, fields[i])) {
            show(example.world, placeholders[i], !get_typed_string(example.world, field)[0]);
            return true;
        }
    return false;
}

// The left edge of a slider's thumb along its track, by its value, from the track's start to its end less the thumb.
static cog_ui_element thumb_at(float value) {
    return (cog_ui_element){.color = THUMB, .flags = COG_UI_DRAGGABLE | COG_UI_LEFT | COG_UI_FILL_Y,
                            .width = THUMB_WIDTH, .edges = {-THUMB_WIDTH * value, 0, 0, 0},
                            .edges_share = {value, 0, 0, 0}};
}

static void set_slider(slider *control, float value) {
    control->value = cog_clamp(value, 0, 1);
    *(cog_ui_element *)ecs_api->entity_write(example.world, control->thumb, ui_api->element_component()) =
        thumb_at(control->value);
    set_label(example.world, control->label, "%d%%", (int)roundf(control->value * 100));
}

// The value a press at x, in the root's units, gives a slider: its thumb's middle there.
static float slider_value_at(const slider *control, float x) {
    const cog_ui_box *box = ecs_api->entity_read(example.world, control->track, ui_api->box_component());
    return box ? (x - box->rect.x - THUMB_WIDTH / 2.0f) / (TRACK_WIDTH - THUMB_WIDTH) : control->value;
}

// A slider under parent, named: a focusable row, adjusted by left and right, with a track and its thumb.
static slider add_slider(screen_builder *builder, cog_entity parent, const char *name, float value) {
    slider control = {.value = value};
    control.row = add_element(builder, parent, (cog_ui_element){
        .flags = COG_UI_FOCUSABLE | COG_UI_ADJUSTABLE_X | COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL,
        .align_y = COG_UI_CENTER, .padding = {4, 4, 4, 4}, .gap_x = 10});
    add_looks(builder, control.row, (cog_ui_looks){{{COG_UI_FOCUSED, FOCUSED, {}}}});
    cog_entity name_box = add_element(builder, control.row, (cog_ui_element){.width = 70, .flags = COG_UI_AUTO_HEIGHT});
    add_label(builder, name_box, name, LABEL_SIZE, INK);
    control.track = add_element(builder, control.row, (cog_ui_element){.color = TRACK, .flags = COG_UI_TARGET,
                                                                 .width = TRACK_WIDTH, .height = 14});
    control.thumb = add_element(builder, control.track, thumb_at(value));
    control.label = add_label(builder, control.row, "", LABEL_SIZE, DIM_INK);
    return control;
}

// Answers what ui told a slider of: false for what was no part of it.
static bool slide(slider *control, const cog_ui_interaction *told) {
    bool row = same_entity(told->entity, control->row), track = same_entity(told->entity, control->track),
         thumb = same_entity(told->entity, control->thumb);
    if (row && told->kind == COG_UI_ADJUST) set_slider(control, control->value + told->moved.x / SLIDER_STEPS);
    else if (track && told->kind == COG_UI_DOWN) set_slider(control, slider_value_at(control, told->position.x));
    else if (thumb && told->kind == COG_UI_DRAG)
        set_slider(control, control->value + told->moved.x / (TRACK_WIDTH - THUMB_WIDTH));
    return row || track || thumb;
}

// A checkbox: a focusable row clicked to switch, its box lit by the active state, which its parent's states give it.
static cog_entity add_checkbox(screen_builder *builder, cog_entity parent, const char *name, bool checked) {
    cog_entity checkbox = add_element(builder, parent, (cog_ui_element){
        .flags = COG_UI_FOCUSABLE | COG_UI_AUTO_SIZE, .states = checked ? COG_UI_ACTIVE : 0,
        .layout = COG_UI_HORIZONTAL, .align_y = COG_UI_CENTER, .padding = {4, 4, 4, 4}, .gap_x = 10});
    add_looks(builder, checkbox, (cog_ui_looks){{{COG_UI_HOVERED, ROW, {}}, {COG_UI_FOCUSED, FOCUSED, {}}}});
    cog_entity box = add_element(builder, checkbox, (cog_ui_element){.color = TRACK, .width = 20, .height = 20});
    add_looks(builder, box, (cog_ui_looks){{{COG_UI_ACTIVE, TICK, {}}}});
    add_label(builder, checkbox, name, LABEL_SIZE, INK);
    return checkbox;
}

static void add_form(screen_builder *builder, cog_entity root) {
    cog_entity panel = add_panel(builder, root, (cog_ui_element){.stretch_x = 1, .height_share = 1}, "Form", nullptr);
    cog_gfx_text plain = gfx_api->text_create(core_api->new_resource_id(), builder->font, "",
                                              &(cog_gfx_text_style){.size = LABEL_SIZE}),
                 masked = gfx_api->text_create(core_api->new_resource_id(), builder->font, "",
                                               &(cog_gfx_text_style){.size = LABEL_SIZE, .mask = 0x2022});
    example.name = add_field(builder, panel, (cog_ui_field){.max_length = 20, .allow = allow_name}, plain,
                                   "Your name, letters alone", &example.name_placeholder, 0);
    example.password = add_field(builder, panel, (cog_ui_field){.max_length = 32}, masked, "Password",
                                       &example.password_placeholder, 0);
    example.notes = add_field(builder, panel, (cog_ui_field){.flags = COG_UI_FIELD_MULTILINE}, plain,
                                    "Notes, as many lines as you like", &example.notes_placeholder, 120);
    example.volume = add_slider(builder, panel, "Volume", 0.5f);
    example.checkbox = add_checkbox(builder, panel, "Music", true);
    add_element(builder, panel, (cog_ui_element){.stretch_y = 1});
    example.last = add_label(builder, panel, "Nothing happened yet", LABEL_SIZE, DIM_INK);
}

// ---- the screen: the scroll area

enum { TILE_COLUMNS = 10, TILE_COUNT = 150 };

static void add_tiles(screen_builder *builder, cog_entity root) {
    cog_entity panel = add_panel(builder, root, (cog_ui_element){.width = 260, .height_share = 1}, "Tiles", nullptr);
    example.tiles = add_element(builder, panel, (cog_ui_element){
        .color = FIELD, .flags = COG_UI_SCROLL_X | COG_UI_SCROLL_Y | COG_UI_DRAG_SCROLL, .width_share = 1,
        .stretch_y = 1});
    cog_entity grid = add_element(builder, example.tiles, (cog_ui_element){
        .flags = COG_UI_AUTO_SIZE, .layout = COG_UI_GRID, .columns = TILE_COLUMNS, .padding = {6, 6, 14, 14},
        .gap_x = 4, .gap_y = 4});
    for (uint32_t i = 0; i < TILE_COUNT; i++) {
        char number[8];
        snprintf(number, sizeof number, "%u", i + 1);
        cog_color color = {(uint8_t)(50 + i % TILE_COLUMNS * 12), (uint8_t)(60 + i / TILE_COLUMNS * 10), 110, 255};
        cog_entity tile = add_labelled(builder, grid, (cog_ui_element){.color = color, .flags = COG_UI_TARGET,
                                                                 .width = 52, .height = 44},
                                       number, LABEL_SIZE, INK);
        add_looks(builder, tile,
                  (cog_ui_looks){{{COG_UI_HOVERED, BUTTON_HOVERED, {}}, {COG_UI_PRESSED, BUTTON_PRESSED, {}}}});
    }
    add_scrollbars(builder, example.tiles, COG_UI_TRACK_X | COG_UI_TRACK_Y, 8, TRACK, THUMB);
}

// The number a tile shows, 0 for an entity that is no tile.
static uint32_t tile_number(cog_entity entity) {
    if (!same_entity(scene_api->node_get_parent(example.world, scene_api->node_get_parent(example.world, entity)), example.tiles))
        return 0;
    uint32_t number = 0;
    sscanf(gfx_api->text_get_info(text_of(example.world, scene_api->node_get_first_child(example.world, entity))).string, "%u",
           &number);
    return number;
}

// ---- the dialog

static void add_dialog(screen_builder *builder) {
    builder->layers = LAYER_SCREEN;
    example.dialog = add_element(builder, example.screen_camera, (cog_ui_element){
        .color = SHADE, .flags = COG_UI_FILL | COG_UI_TARGET | COG_UI_KEEP_FOCUS_INSIDE, .align_x = COG_UI_CENTER,
        .align_y = COG_UI_CENTER});
    cog_entity box = add_element(builder, example.dialog, (cog_ui_element){
        .color = PANEL, .flags = COG_UI_TARGET | COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL,
        .align_x = COG_UI_CENTER, .padding = {24, 24, 24, 24}, .gap_y = 18});
    example.question = add_label(builder, box, "", LABEL_SIZE, INK);
    cog_entity answers = add_element(builder, box,
        (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL, .gap_x = 10});
    example.throw_away = add_button(builder, answers, "Throw away");
    example.keep = add_button(builder, answers, "Keep");
}

static void open_dialog(uint32_t id) {
    example.asked = id;
    set_label(example.world, example.question, "Throw away the %s?", example.items[find_item(id)].name);
    show(example.world, example.dialog, true);
}

static void close_dialog(void) {
    show(example.world, example.dialog, false);
}

// ---- the screen in a viewport, and the panel in 3D

static void add_viewport_screen(screen_builder *builder) {
    builder->layers = LAYER_VIEWPORT;
    cog_entity root = add_element(builder, example.viewport_camera, (cog_ui_element){
        .flags = COG_UI_FILL, .layout = COG_UI_VERTICAL, .align_x = COG_UI_CENTER, .align_y = COG_UI_CENTER,
        .gap_y = 16});
    add_label(builder, root, "A screen in a viewport", TITLE_SIZE, INK);
    example.viewport_button = add_button(builder, root, "Pressed 0 times");
}

static cog_transform panel_transform(void) {
    return (cog_transform){{0, 0, 0}, cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, example.panel_turn),
                           {0.01f, 0.01f, 0.01f}};
}

static void add_panel_in_3d(screen_builder *builder) {
    builder->layers = LAYER_PANEL;
    example.panel_turn = 0.5f;
    example.panel = add_element(builder, (cog_entity){}, (cog_ui_element){
        .color = PANEL, .width = 320, .height = 200, .pivot = {0.5f, 0.5f}, .layout = COG_UI_VERTICAL,
        .align_x = COG_UI_CENTER, .align_y = COG_UI_CENTER, .gap_y = 16});
    const cog_transform at = panel_transform();
    ecs_api->command_buffer_add(builder->buffer, &example.panel, 1, scene_api->transform_component(), &at);
    add_label(builder, example.panel, "A panel in 3D", TITLE_SIZE, INK);
    example.panel_button = add_button(builder, example.panel, "Turn it");
}

static void turn_panel(void) {
    example.panel_turn = example.panel_turn > 0 ? -0.5f : 0.5f;
    *(cog_transform *)ecs_api->entity_write(example.world, example.panel, scene_api->transform_component()) = panel_transform();
}

// ---- reacting

static void react(void) {
    uint32_t count;
    const cog_ui_interaction *interactions = ui_api->get_interactions(example.ui, &count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_ui_interaction *told = &interactions[i];
        cog_entity entity = told->entity;
        uint32_t tile;
        if (slide(&example.volume, told)) continue;
        row *of = row_of(entity);
        if (of && told->kind == COG_UI_DOWN) hold(of, told->position);
        else if (of && told->kind == COG_UI_DRAG_START) start_drag(of);
        else if (of && told->kind == COG_UI_DRAG) drag(told->position, told->over);
        else if (of && told->kind == COG_UI_DRAG_END) end_drag(told->over);
        else if (of && told->kind == COG_UI_CANCEL && example.dragged) end_drag((cog_entity){});
        else if (told->kind == COG_UI_DISMISS && same_entity(entity, example.dialog)) close_dialog();
        else if (told->kind == COG_UI_EDIT) show_placeholder(entity);
        else if (told->kind == COG_UI_SUBMIT && same_entity(entity, example.name))
            set_label(example.world, example.last, "Hello, %s", get_typed_string(example.world, entity));
        else if (told->kind != COG_UI_CLICK) continue;
        else if (of) open_dialog(of->item);
        else if (same_entity(entity, example.add)) add_item();
        else if (same_entity(entity, example.loot)) loot();
        else if (same_entity(entity, example.shuffle)) shuffle();
        else if (same_entity(entity, example.throw_away)) throw_away(example.asked), close_dialog();
        else if (same_entity(entity, example.keep) || same_entity(entity, example.dialog)) close_dialog();
        else if (same_entity(entity, example.checkbox)) {
            example.music = !example.music;
            cog_ui_element *checkbox = ecs_api->entity_write(example.world, entity, ui_api->element_component());
            checkbox->states = example.music ? COG_UI_ACTIVE : 0;
            set_label(example.world, example.last, "Music %s", example.music ? "on" : "off");
        } else if (same_entity(entity, example.viewport_button)) {
            example.presses++;
            set_label(example.world, scene_api->node_get_first_child(example.world, entity), "Pressed %u time%s",
                      example.presses, example.presses == 1 ? "" : "s");
        } else if (same_entity(entity, example.panel_button)) {
            turn_panel();
        } else if ((tile = tile_number(entity))) {
            set_label(example.world, example.last, "Tile %u", tile);
        }
    }
}

static void update(void *) {
    ui_api->input(example.ui);
    react();
    keep_rows();
    ui_api->update(example.ui);
    scene_api->update(example.scene);
}

static void render(void *, cog_gfx_texture target) {
    scene_api->render_forward(example.scene, target);
}

// Closing the window, or Android's Back, dismisses the dialog where it shows, and quits where it does not.
static void on_close(void *) {
    if (!ui_api->dismiss(example.ui)) platform_api->quit();
}

// A camera, with a node, so that roots go under it.
static cog_entity add_camera(screen_builder *builder, cog_transform at, cog_camera camera) {
    cog_entity entity;
    ecs_api->command_buffer_create_entities(
        builder->buffer, 1,
        (const cog_component[]){scene_api->transform_component(), scene_api->camera_component(), scene_api->node_component()},
        (const void *const[]){&at, &camera, &(cog_node){}}, 3, &entity);
    return entity;
}

void example_start(void) {
    platform_api->set_window_title("cog: ui");
    platform_api->set_window_size((cog_size){1280, 720});
    example = (example_state){.next_id = 1, .random = 1, .music = true};
    example.world = ecs_api->world_create();
    example.scene = scene_api->create(example.world);
    example.ui = ui_api->create(example.scene);
    example.font = gfx_api->font_get("cog:fonts/default");

    screen_builder builder = {example.world, {}, LAYER_SCREEN, example.font};
    begin_building(&builder);
    const cog_transform origin = {{0, 0, 0}, cog_quat_identity(), {1, 1, 1}};
    example.screen_camera = add_camera(&builder, origin, (cog_camera){
        .projection = COG_CAMERA_ORTHOGRAPHIC, .height = SCREEN_HEIGHT, .viewport = {0, 0, 0.7f, 1},
        .layers = LAYER_SCREEN, .clear_color = {24, 26, 40, 255}});
    example.viewport_camera = add_camera(&builder, origin, (cog_camera){
        .projection = COG_CAMERA_ORTHOGRAPHIC, .height = VIEWPORT_HEIGHT, .viewport = {0.7f, 0, 0.3f, 0.5f},
        .layers = LAYER_VIEWPORT, .order = 1, .clear_color = {48, 36, 64, 255}});
    const cog_transform before_panel = {{0, 0, 4}, cog_quat_identity(), {1, 1, 1}};
    example.panel_camera = add_camera(&builder, before_panel, (cog_camera){
        .projection = COG_CAMERA_PERSPECTIVE, .viewport = {0.7f, 0.5f, 0.3f, 0.5f}, .layers = LAYER_PANEL,
        .order = 2, .clear_color = {16, 22, 30, 255}});

    cog_entity root = add_element(&builder, example.screen_camera, (cog_ui_element){
        .flags = COG_UI_FILL, .layout = COG_UI_HORIZONTAL, .padding = {16, 16, 16, 16}, .gap_x = 16});
    add_inventory(&builder, root);
    add_form(&builder, root);
    add_tiles(&builder, root);
    // A root of its own over the screen, for a dragged row's stand-in: a bare container, which the pointer passes.
    cog_entity drag_root = add_element(&builder, example.screen_camera, (cog_ui_element){.flags = COG_UI_FILL});
    example.ghost = add_element(&builder, drag_root, (cog_ui_element){
        .color = GHOST, .flags = COG_UI_LEFT | COG_UI_TOP | COG_UI_AUTO_SIZE | COG_UI_PASS_POINTER,
        .padding = {12, 6, 12, 6}});
    add_label(&builder, example.ghost, "", LABEL_SIZE, INK);
    add_dialog(&builder);
    add_viewport_screen(&builder);
    add_panel_in_3d(&builder);
    end_building(&builder);

    show(example.world, example.ghost, false);
    show(example.world, example.dialog, false);
    set_slider(&example.volume, example.volume.value);
    for (int i = 0; i < 5; i++) add_item();
    keep_rows();
    // Focus starts on Add, its look hidden until the keys or a gamepad are used.
    ui_api->focus(example.ui, example.add);

    platform_api->on_update(update, nullptr);
    platform_api->on_render(render, nullptr);
    platform_api->on_window_close(on_close, nullptr);
}
