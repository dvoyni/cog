// The storefront example: a game sold on Steam, as Valve's public test app, 480, Spacewar. It registers the folder that
// holds Steam's library, then Steam's plugin, and from then on calls cog's apis alone, so it runs the same with no
// Steam. README.md, beside this file, says how to add the library and what to see with Steam. What to look for:
//
// - At the top, the player's name in the store, `none` without Steam, and the language: Steam's for the game, or the
//   system's.
// - "Unlock an achievement" unlocks ACH_WIN_ONE_GAME, and Steam shows its popup, once for each player.
// - "Set a stat" sets NumGames to the times it was pressed in this run.
// - "Open a link" opens cog's page in Steam's overlay, or in the system's browser.
// - "Open a store page" opens Portal 2's page, since Spacewar has none. On no store, as on the web and phones, the
//   button is not there.
// - A text field, which brings Steam's keyboard on a Steam Deck and in Big Picture. Enter ends editing.
// - At the bottom, what was last done.
// - Without Steam one warning in the log says why, and there is no error.
//
// Closing the window ends it.

#include <cog.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// Spacewar's id on Steam, and the names of its achievement and its stat in Steam's configuration of it.
enum { APP_ID = 480 };
#define ACHIEVEMENT "ACH_WIN_ONE_GAME"
#define STAT        "NumGames"

#define STORE_PAGE_ID "620"   // Portal 2's
#define LINK          "https://github.com/dvoyni/cog"

static const cog_core_api *core_api;               // got right after the composition
static const cog_platform_api *platform_api;       // got right after the composition
static const cog_locale_api *locale_api;           // got right after the composition
static const cog_browser_api *browser_api;         // got right after the composition
static const cog_gfx_api *gfx_api;                 // got right after the composition
static const cog_ecs_api *ecs_api;                 // got right after the composition
static const cog_scene_api *scene_api;             // got right after the composition
static const cog_ui_api *ui_api;                   // got right after the composition
static const cog_storefront_api *storefront_api;   // got right after the composition

// The units the camera shows down the window: the screen grows with it.
enum { SCREEN_HEIGHT = 480, COLUMN_WIDTH = 320 };

static constexpr float LABEL_SIZE = 16;
static constexpr cog_color INK = {236, 236, 244, 255}, DIM_INK = {150, 154, 176, 255}, BACKGROUND = {24, 26, 40, 255},
                           BUTTON = {78, 88, 140, 255}, BUTTON_HOVERED = {104, 118, 184, 255},
                           BUTTON_PRESSED = {140, 156, 226, 255}, FOCUSED = {196, 150, 64, 255},
                           FIELD = {48, 54, 84, 255}, CARET = {255, 255, 255, 255}, SELECTION = {90, 140, 255, 110},
                           COMPOSITION = {255, 220, 90, 70};

static cog_world world;
static cog_scene scene;
static cog_ui ui;
static cog_command_buffer buffer;   // what the screen is recorded into
static cog_entity unlock_button, stat_button, link_button, store_page_button, field, field_hint, last_action;
static int32_t game_count;          // the stat's value, the game's own, which the store is only told

// ---- the screen

// Records an element under parent, last among its children.
static cog_entity add_element(cog_entity parent, cog_ui_element element) {
    cog_entity entity;
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->node_component(), ui_api->element_component(),
                                scene_api->visibility_component()},
        (const void *const[]){&(cog_node){.parent = parent}, &element,
                              &(cog_visibility){.visible = true, .layers = 1}},
        3, &entity);
    return entity;
}

static cog_gfx_text create_text(const char *string) {
    return gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), string,
                                &(cog_gfx_text_style){.size = LABEL_SIZE});
}

static cog_entity add_label(cog_entity parent, const char *string, cog_color color) {
    return add_element(parent,
                       (cog_ui_element){.text = create_text(string), .color = color, .flags = COG_UI_AUTO_SIZE});
}

static cog_entity add_button(cog_entity parent, const char *string) {
    cog_entity button = add_element(parent, (cog_ui_element){
        .color = BUTTON, .flags = COG_UI_FOCUSABLE | COG_UI_AUTO_HEIGHT, .width_share = 1, .align_x = COG_UI_CENTER,
        .align_y = COG_UI_CENTER, .padding = {12, 8, 12, 8}});
    ecs_api->command_buffer_add(buffer, &button, 1, ui_api->looks_component(),
                                &(cog_ui_looks){{{COG_UI_HOVERED, BUTTON_HOVERED, {}},
                                                 {COG_UI_FOCUSED, FOCUSED, {}},
                                                 {COG_UI_PRESSED, BUTTON_PRESSED, {}}}});
    add_label(button, string, INK);
    return button;
}

// The text field, in a box that draws its background, with its hint, its caret, its selection and its composition.
static void add_field(cog_entity parent) {
    cog_entity box = add_element(parent, (cog_ui_element){
        .color = FIELD, .flags = COG_UI_AUTO_HEIGHT, .width_share = 1, .padding = {2, 2, 2, 2}});
    field = add_element(box, (cog_ui_element){
        .text = create_text(""), .color = INK, .flags = COG_UI_AUTO_HEIGHT, .width_share = 1, .min_height = 32,
        .padding = {8, 6, 8, 6}});
    ecs_api->command_buffer_add(buffer, &field, 1, ui_api->field_component(), &(cog_ui_field){.max_length = 30});
    field_hint = add_element(field, (cog_ui_element){
        .text = create_text("Type here"), .color = DIM_INK, .flags = COG_UI_FILL, .align_y = COG_UI_CENTER});
    add_element(field, (cog_ui_element){.flags = COG_UI_CARET, .width = 2, .color = CARET});
    for (int i = 0; i < 3; i++) {
        add_element(field, (cog_ui_element){.flags = COG_UI_SELECTION, .color = SELECTION});
        add_element(field, (cog_ui_element){.flags = COG_UI_COMPOSITION, .color = COMPOSITION});
    }
}

static void add_screen(void) {
    cog_entity camera;
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->transform_component(), scene_api->camera_component(),
                                scene_api->node_component()},
        (const void *const[]){&(cog_transform){{0, 0, 0}, cog_quat_identity(), {1, 1, 1}},
                              &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .height = SCREEN_HEIGHT,
                                            .layers = 1, .clear_color = BACKGROUND},
                              &(cog_node){}},
        3, &camera);
    cog_entity root = add_element(camera, (cog_ui_element){
        .flags = COG_UI_FILL, .layout = COG_UI_VERTICAL, .align_x = COG_UI_CENTER, .align_y = COG_UI_CENTER});
    cog_entity column = add_element(root, (cog_ui_element){
        .flags = COG_UI_AUTO_HEIGHT, .width = COLUMN_WIDTH, .layout = COG_UI_VERTICAL, .gap_y = 12});

    char line[160];
    const char *name = storefront_api->get_player_name(), *language = locale_api->get_language();
    snprintf(line, sizeof line, "Player: %s", *name ? name : "none");
    add_label(column, line, INK);
    snprintf(line, sizeof line, "Language: %s", *language ? language : "none");
    add_label(column, line, INK);

    unlock_button = add_button(column, "Unlock an achievement");
    stat_button = add_button(column, "Set a stat");
    link_button = add_button(column, "Open a link");
    if (storefront_api->has_store_page()) store_page_button = add_button(column, "Open a store page");
    add_field(column);
    last_action = add_label(column, "Nothing done yet", DIM_INK);
}

// ---- what the game does

static cog_gfx_text get_text(cog_entity element) {
    return ((const cog_ui_element *)ecs_api->entity_read(world, element, ui_api->element_component()))->text;
}

// What the player has typed into the field, "" for nothing.
static const char *get_typed_string(void) {
    const cog_ui_field *typed = ecs_api->entity_read(world, field, ui_api->field_component());
    return typed && typed->string ? typed->string : "";
}

[[gnu::format(printf, 1, 2)]] static void show_action(const char *format, ...) {
    char string[160];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(string, sizeof string, format, arguments);
    va_end(arguments);
    gfx_api->text_update(get_text(last_action), string, nullptr);
}

static bool is_same(cog_entity one, cog_entity other) {
    return one.index == other.index && one.generation == other.generation;
}

static void press_button(cog_entity button) {
    if (is_same(button, unlock_button)) {
        storefront_api->unlock_achievement(ACHIEVEMENT);
        show_action("Unlocked " ACHIEVEMENT);
    } else if (is_same(button, stat_button)) {
        storefront_api->set_stat(STAT, ++game_count);
        show_action("Set " STAT " to %d", (int)game_count);
    } else if (is_same(button, link_button)) {
        browser_api->open_url(LINK, 0);
        show_action("Opened a link");
    } else if (is_same(button, store_page_button)) {
        storefront_api->open_store_page(STORE_PAGE_ID);
        show_action("Opened Portal 2's store page");
    }
}

static void update(void *) {
    ui_api->input(ui);
    uint32_t count;
    const cog_ui_interaction *interactions = ui_api->get_interactions(ui, &count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_ui_interaction *told = &interactions[i];
        if (told->kind == COG_UI_CLICK) press_button(told->entity);
        if (told->kind == COG_UI_EDIT) {
            cog_visibility *hint = ecs_api->entity_write(world, field_hint, scene_api->visibility_component());
            hint->visible = !get_typed_string()[0];
        }
        if (told->kind == COG_UI_SUBMIT) show_action("Entered \"%s\"", get_typed_string());
    }
    ui_api->update(ui);
    scene_api->update(scene);
}

static void render(void *, cog_gfx_texture target) {
    scene_api->render_forward(scene, target);
}

int main(void) {
    cog_plugin_register_builtins();
    cog_decoder_register_builtins();
    // The folder with Steam's library first, since Steam opens inside its plugin's call.
    cog_plugin_register_files("plugin-files");
    cog_storefront_steam_register(APP_ID);
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    locale_api = cog_locale_api_get();
    browser_api = cog_browser_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    ui_api = cog_ui_api_get();
    storefront_api = cog_storefront_api_get();

    platform_api->set_window_title("cog: storefront");
    platform_api->set_window_size((cog_size){800, 600});
    world = ecs_api->world_create();
    scene = scene_api->create(world);
    ui = ui_api->create(scene);
    buffer = ecs_api->world_get_command_buffer(world);
    add_screen();
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    ui_api->focus(ui, unlock_button);

    platform_api->on_update(update, nullptr);
    platform_api->on_render(render, nullptr);
    cog_run();
    return 0;
}
