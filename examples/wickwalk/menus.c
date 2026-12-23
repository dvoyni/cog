// Wickwalk's menus (game.h): the title screen, the pause menu and the settings, built of ui elements as any game builds
// them through cog.h, each a panel in the middle of a root of its own that dims the yard, under a camera of their own
// drawn over everything, whose unit is an art pixel at the zoom. A menu hides by its root's cog_visibility, so it takes
// no room, no focus and no pointer.

#include "game.h"

#include <stdio.h>
#include <string.h>

static const cog_color dim_color = {8, 6, 16, 170}, panel_color = {28, 22, 48, 240}, label_color = {255, 236, 196, 255},
                       button_color_idle = {64, 52, 104, 255}, button_color_hovered = {96, 80, 150, 255},
                       button_color_focused = {150, 116, 64, 255}, button_color_pressed = {200, 160, 80, 255},
                       track_color = {16, 12, 28, 255};

// The menus' sizes, in art pixels: a button's width, a slider's track and thumb, and the padding and gaps.
// Its title is in the HUD's font at HUD_SIZE, each design pixel two art pixels, and the rest at FONT_PIXELS, one.
enum { BUTTON_WIDTH = 96, TRACK_WIDTH = 80, TRACK_HEIGHT = 8, THUMB_WIDTH = 6, PANEL_PADDING = 6, GAP = 4 };
enum { THUMB_ROOM = TRACK_WIDTH - THUMB_WIDTH };   // how far a thumb moves along its track

static bool same(cog_entity one, cog_entity other) {
    return one.index == other.index && one.generation == other.generation;
}

// Records into buffer an element under parent, shown or hidden: its entity.
static cog_entity element(cog_command_buffer buffer, cog_entity parent, cog_ui_element shape, bool shown) {
    cog_entity entity;
    cog_visibility visibility = {shown, LAYER_MENUS};
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->node_component(), ui_api->element_component(), scene_api->visibility_component()},
        (const void *const[]){&(cog_node){.parent = parent}, &shape, &visibility}, 3, &entity);
    return entity;
}

// Records into buffer a label under parent, as large as its text, in font at size: its text.
static cog_gfx_text label(cog_command_buffer buffer, cog_entity parent, cog_gfx_font font, float size,
                          const char *string) {
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), font, string, &(cog_gfx_text_style){.size = size});
    element(buffer, parent, (cog_ui_element){.text = text, .color = label_color, .flags = COG_UI_AUTO_SIZE}, true);
    return text;
}

// The looks of what is pressed: focused, hovered and pressed, each its own colour.
static void add_looks(cog_command_buffer buffer, cog_entity entity) {
    cog_ui_looks looks = {{{COG_UI_FOCUSED, button_color_focused, {}},
                           {COG_UI_HOVERED, button_color_hovered, {}},
                           {COG_UI_PRESSED, button_color_pressed, {}}}};
    ecs_api->command_buffer_add(buffer, &entity, 1, ui_api->looks_component(), &looks);
}

// Records into buffer a button under a panel, labelled, shown or hidden: its entity. An agent finds it by its name.
static cog_entity button(cog_command_buffer buffer, cog_entity panel, const char *name, const char *string,
                         bool shown) {
    cog_entity entity = element(buffer, panel, (cog_ui_element){
        .color = button_color_idle, .flags = COG_UI_FOCUSABLE | COG_UI_AUTO_HEIGHT, .width = BUTTON_WIDTH,
        .padding = {0, 2, 0, 2}, .align_x = COG_UI_CENTER, .align_y = COG_UI_CENTER}, shown);
    add_looks(buffer, entity);
    ecs_api->command_buffer_add(buffer, &entity, 1, ui_api->name_component(), &(cog_ui_name){name});
    label(buffer, entity, game.hud_font, FONT_PIXELS, string);
    return entity;
}

// Records into buffer a menu, hidden: a root under the menus' camera that dims the yard, and in its middle a panel with
// its title, into which its buttons go. The root is a focus keeper: it takes focus as it shows, keeps navigation
// inside, and is told COG_UI_DISMISS by cancel. Its entity, and the panel's into *panel.
static cog_entity menu_root(cog_command_buffer buffer, const char *title, cog_entity *panel) {
    cog_entity root = element(buffer, game.menus.camera, (cog_ui_element){
        .color = dim_color, .flags = COG_UI_FILL | COG_UI_KEEP_FOCUS_INSIDE, .align_x = COG_UI_CENTER,
        .align_y = COG_UI_CENTER}, false);
    *panel = element(buffer, root, (cog_ui_element){
        .color = panel_color, .flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL, .align_x = COG_UI_CENTER,
        .padding = {PANEL_PADDING, PANEL_PADDING, PANEL_PADDING, PANEL_PADDING}, .gap_y = GAP}, true);
    label(buffer, *panel, game.hud_font, HUD_SIZE, title);
    return root;
}

// The left edge of a slider's thumb along its track, by its value: from the track's start to its end less the thumb.
static cog_ui_element thumb_at(float value) {
    return (cog_ui_element){.color = label_color,
                            .flags = COG_UI_TARGET | COG_UI_DRAGGABLE | COG_UI_LEFT | COG_UI_FILL_Y,
                            .width = THUMB_WIDTH, .edges = {-THUMB_WIDTH * value, 0, 0, 0},
                            .edges_share = {value, 0, 0, 0}};
}

// Records into buffer a slider row under a panel, named, setting bus's volume from value: the row is what takes focus
// and left and right, the track a click, and the thumb a drag.
static slider slider_row(cog_command_buffer buffer, cog_entity panel, const char *name, cog_bus bus, float value) {
    slider control = {.value = value, .bus = bus};
    control.row = element(buffer, panel, (cog_ui_element){
        .color = button_color_idle, .flags = COG_UI_FOCUSABLE | COG_UI_ADJUSTABLE_X | COG_UI_AUTO_SIZE,
        .layout = COG_UI_HORIZONTAL, .align_y = COG_UI_CENTER, .padding = {4, 2, 4, 2}, .gap_x = 6}, true);
    add_looks(buffer, control.row);
    cog_entity name_box =
        element(buffer, control.row, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width = 28}, true);
    label(buffer, name_box, game.hud_font, FONT_PIXELS, name);
    control.track = element(buffer, control.row, (cog_ui_element){
        .color = track_color, .flags = COG_UI_TARGET, .width = TRACK_WIDTH, .height = TRACK_HEIGHT}, true);
    control.thumb = element(buffer, control.track, thumb_at(value), true);
    audio_api->bus_set_volume(bus, value, 0);
    return control;
}

// Sets a slider's value, held between 0 and 1: its thumb moves there, and its bus's volume follows.
static void set_value(slider *control, float value) {
    control->value = cog_clamp(value, 0, 1);
    cog_ui_element *thumb = ecs_api->entity_write(game.world, control->thumb, ui_api->element_component());
    *thumb = thumb_at(control->value);
    audio_api->bus_set_volume(control->bus, control->value, 0);
}

// The value a press at x, in the root's units, gives a slider: its thumb's middle there.
static float value_at(const slider *control, float x) {
    const cog_ui_box *box = ecs_api->entity_read(game.world, control->track, ui_api->box_component());
    return box ? (x - box->rect.x - THUMB_WIDTH / 2.0f) / THUMB_ROOM : control->value;
}

// Answers what ui told a slider of: false for what was no part of it.
static bool slide(slider *control, const cog_ui_interaction *told) {
    bool row = same(told->entity, control->row), track = same(told->entity, control->track),
         thumb = same(told->entity, control->thumb);
    if (row && told->kind == COG_UI_ADJUST) set_value(control, control->value + told->moved.x / VOLUME_STEPS);
    else if (track && told->kind == COG_UI_DOWN) set_value(control, value_at(control, told->position.x));
    else if (thumb && told->kind == COG_UI_DRAG) set_value(control, control->value + told->moved.x / THUMB_ROOM);
    return row || track || thumb;
}

// The settings' list of controls, again whenever the input last used changes.
static void show_controls_list(void) {
    const char *list = controls_list();
    if (!strcmp(list, game.menus.controls_list)) return;
    snprintf(game.menus.controls_list, sizeof game.menus.controls_list, "%s", list);
    gfx_api->text_update(game.menus.controls, list, nullptr);
}

void menus_fit(void) {
    cog_size window = platform_api->get_window_size();
    cog_camera *camera = ecs_api->entity_write(game.world, game.menus.camera, scene_api->camera_component());
    camera->height = (float)window.h / (float)game.zoom;
}

void menus_create(cog_command_buffer buffer) {
    menus *parts = &game.menus;
    cog_transform origin = {{0, 0, 0}, cog_quat_identity(), {1, 1, 1}};
    cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .layers = LAYER_MENUS, .order = 3,
                         .keep_color = true};
    // A node, as the parent of the menus' roots.
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component(), scene_api->node_component()},
        (const void *const[]){&origin, &camera, &(cog_node){}}, 3, &parts->camera);
    // Quit is hidden where a game never quits, on iOS and the web.
    cog_platform platform = platform_api->get_platform_info().platform;
    cog_entity panel;
    parts->title = menu_root(buffer, "Wickwalk", &panel);
    parts->play = button(buffer, panel, "play", "Play", true);
    parts->open_settings = button(buffer, panel, "settings", "Settings", true);
    parts->quit = button(buffer, panel, "quit", "Quit", platform != COG_PLATFORM_IOS && platform != COG_PLATFORM_WEB);

    parts->pause = menu_root(buffer, "Paused", &panel);
    parts->resume = button(buffer, panel, "resume", "Resume", true);
    parts->restart = button(buffer, panel, "restart", "Restart", true);
    parts->quit_to_title = button(buffer, panel, "quit_to_title", "Quit to title", true);

    parts->settings = menu_root(buffer, "Settings", &panel);
    parts->music = slider_row(buffer, panel, "Music", game.music_bus, 1);
    parts->sound = slider_row(buffer, panel, "Sound", game.effects, 1);
    parts->controls = label(buffer, panel, game.font, FONT_PIXELS, "");
    parts->back = button(buffer, panel, "back", "Back", true);

    // Cancel's keys and buttons dismiss a menu, P and start among them, which pause.
    cog_ui_bindings bindings = ui_api->get_bindings(game.ui);
    cog_ui_binding *dismiss = &bindings.actions[COG_UI_ACTION_DISMISS];
    for (size_t i = 0; i < sizeof dismiss->keys / sizeof dismiss->keys[0]; i++) {
        if (dismiss->keys[i] != COG_KEY_UNKNOWN) continue;
        dismiss->keys[i] = COG_KEY_P;
        break;
    }
    dismiss->buttons |= 1u << COG_GAMEPAD_START;
    ui_api->set_bindings(game.ui, &bindings);
}

void menus_show(menu shown) {
    menus *parts = &game.menus;
    game.menu = shown;
    const cog_entity roots[] = {parts->title, parts->pause, parts->settings};
    const menu root_menus[] = {MENU_TITLE, MENU_PAUSE, MENU_SETTINGS};
    for (size_t i = 0; i < sizeof roots / sizeof roots[0]; i++) {
        cog_visibility *visibility = ecs_api->entity_write(game.world, roots[i], scene_api->visibility_component());
        visibility->visible = root_menus[i] == shown && !game.closing;
    }
    bool showing = shown != MENU_NONE && !game.closing;
    // A finger on the touch controls is no click, which would throw a spark at the stick; on a menu it is.
    platform_api->set_touch_drives_mouse(showing);
    audio_api->bus_set_paused(game.effects, shown != MENU_NONE || game.closing);
    if (shown == MENU_SETTINGS) show_controls_list();
}

menu_choice menus_react(void) {
    menus *parts = &game.menus;
    if (game.menu == MENU_SETTINGS) show_controls_list();
    menu_choice choice = CHOICE_NONE;
    uint32_t count;
    const cog_ui_interaction *told = ui_api->get_interactions(game.ui, &count);
    for (uint32_t i = 0; i < count; i++) {
        cog_entity entity = told[i].entity;
        if (slide(&parts->music, &told[i]) || slide(&parts->sound, &told[i])) continue;
        // Dismissed, the pause menu resumes and the settings go back.
        if (told[i].kind == COG_UI_DISMISS) {
            if (same(entity, parts->pause)) entity = parts->resume;
            else if (same(entity, parts->settings)) entity = parts->back;
            else continue;
        } else if (told[i].kind != COG_UI_CLICK) {
            continue;
        }
        if (same(entity, parts->play) || same(entity, parts->resume)) menus_show(MENU_NONE);
        else if (same(entity, parts->restart)) choice = CHOICE_RESTART;
        else if (same(entity, parts->quit_to_title)) choice = CHOICE_QUIT_TO_TITLE;
        else if (same(entity, parts->quit)) choice = CHOICE_QUIT;
        else if (same(entity, parts->open_settings)) menus_show(MENU_SETTINGS);
        else if (same(entity, parts->back)) {
            // Asked for while the settings' keeper is up, Settings keeps focus as the title's keeper appears.
            ui_api->focus(game.ui, parts->open_settings);
            menus_show(MENU_TITLE);
        }
    }
    return choice;
}
