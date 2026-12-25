// The localization example: a small shop's screen in English, Russian and Japanese, started in the closest of the three
// to the player's language, English where none is close. Every text comes from files/strings/, a file for each language
// and one of all three laid over them. The buttons take a click, a tap, or the arrows and Enter. What to look for:
//
// - "English", "Русский" and "日本語" switch the language: every text changes at once, with no key shown in between.
// - "-1", "+1" and "+1,000" change the count of coins, from 1. English has "1 coin" and "2 coins", and "no coins" at 0;
//   Russian "1 монета", "2 монеты" and "5 монет", with "21 монета" and "1 001 монета" as 1 has it; Japanese has one
//   wording.
// - The number, on the last button too, is grouped the language's way: "1,001" in English and Japanese, "1 001" in
//   Russian.
// - "Winter sale" loads a second file over the first, whose greeting takes the first's place. Pressed again it unloads
//   the file, and the first greeting is back. Switching the language keeps the sale.
// - The last line shows a key no file has, "shop.forgotten", as it is.
// - The greeting ends in "…", which the Russian font and the Japanese one both have, and cog's own lacks: low on the
//   line in English and Russian, and in the middle of it in Japanese, whose font is then the first asked.
// - One error in the log for each language shown, and no other: `"shop.forgotten": no translation in "en"`.
//
// The fonts are cut down to the characters shown; files/fonts/VERSION says how. Closing the window ends it.

#include <cog.h>

#include <stdio.h>
#include <string.h>

static const cog_core_api *core_api;                   // got right after the composition
static const cog_platform_api *platform_api;           // got right after the composition
static const cog_locale_api *locale_api;               // got right after the composition
static const cog_gfx_api *gfx_api;                     // got right after the composition
static const cog_ecs_api *ecs_api;                     // got right after the composition
static const cog_scene_api *scene_api;                 // got right after the composition
static const cog_ui_api *ui_api;                       // got right after the composition
static const cog_localization_api *localization_api;   // got right after the composition

// The languages the game has, by their tags, and the menu's name for each, its own, which no file holds.
enum { LANGUAGE_COUNT = 3 };
static const char *const languages[LANGUAGE_COUNT] = {"en", "ru", "ja"};
static const char *const language_names[LANGUAGE_COUNT] = {"English", "Русский", "日本語"};

static const char *const SALE_FILE = "strings/sale.strings.json";

// ---- the screen's elements, made once, and the texts they show, set again as the language or the count changes

// The units the camera shows down the window: the screen grows with it.
enum { SCREEN_HEIGHT = 480, COLUMN_WIDTH = 520 };

static constexpr float LABEL_SIZE = 18;
static constexpr cog_color INK = {236, 236, 244, 255}, BACKGROUND = {24, 26, 40, 255}, BUTTON = {78, 88, 140, 255},
                           BUTTON_HOVERED = {104, 118, 184, 255}, BUTTON_PRESSED = {140, 156, 226, 255},
                           FOCUSED = {196, 150, 64, 255};

// A button, and the text on it.
typedef struct button { cog_entity entity; cog_gfx_text label; } button;

static cog_world world;
static cog_scene scene;
static cog_ui ui;
static cog_command_buffer buffer;   // what the screen is recorded into
static button language_buttons[LANGUAGE_COUNT], less_button, more_button, thousand_button, sale_button;
static cog_gfx_text greeting_line, coins_line, missing_line;

static int coins = 1;

static void show(cog_gfx_text text, const char *string) {
    gfx_api->text_update(text, string, nullptr);
}

// Sets every text in the chosen language: each got by its key, and formatted where it takes a value. A button pressed
// before the first language is there sets none.
static void set_texts(void) {
    if (!*localization_api->get_language()) return;
    for (int i = 0; i < LANGUAGE_COUNT; i++) show(language_buttons[i].label, language_names[i]);
    show(greeting_line, localization_api->get("shop.greeting"));

    char count[16];
    snprintf(count, sizeof count, "%d", coins);
    show(coins_line, localization_api->format(localization_api->get("shop.coins"), (const char *[]){count}, 1));
    show(less_button.label, "-1");
    show(more_button.label, "+1");
    show(thousand_button.label, localization_api->format("+{0, number}", (const char *[]){"1000"}, 1));

    show(sale_button.label, localization_api->get("shop.sale"));
    const char *forgotten = localization_api->get("shop.forgotten");   // in no file, so it is the key itself
    show(missing_line, localization_api->format(localization_api->get("shop.missing"), &forgotten, 1));
}

// ---- the fonts: cog's own for Latin letters, then one with Cyrillic and one for Japanese, the chosen language's first

static cog_gfx_font font, cyrillic_font, japanese_font;

static void load_fonts(void) {
    font = gfx_api->font_get("cog:fonts/default");
    cyrillic_font = gfx_api->font_get("fonts/JetBrainsMono-Subset.ttf");
    japanese_font = gfx_api->font_get("fonts/NotoSansJP-Subset.otf");
}

// A font still loading gives no glyphs, so no text is set before all are there.
static bool has_pending_font(void) {
    return gfx_api->font_get_state(cyrillic_font) == COG_RESOURCE_PENDING ||
           gfx_api->font_get_state(japanese_font) == COG_RESOURCE_PENDING;
}

// The language's font is the first asked for what cog's own lacks, and the other one after it, for the menu's names.
static void order_fonts(const char *language) {
    bool is_japanese = strcmp(language, "ja") == 0;
    cog_gfx_font first = is_japanese ? japanese_font : cyrillic_font;
    cog_gfx_font second = is_japanese ? cyrillic_font : japanese_font;
    gfx_api->font_set_fallback(second, (cog_gfx_font){});   // it may lead to the first, which would close a cycle
    gfx_api->font_set_fallback(first, second);
    gfx_api->font_set_fallback(font, first);
}

// ---- the language: its file is loaded, and it is chosen once the file is there, so that no key shows

static const char *wanted_language;   // chosen once its file is there; NULL when none waits

// The language's file, valid until the next call.
static const char *find_strings_file(const char *language) {
    static char path[32];
    snprintf(path, sizeof path, "strings/%s.strings.json", language);
    return path;
}

static void load_language(const char *language) {
    localization_api->load_translations(find_strings_file(language));   // loads nothing again once it is there
    wanted_language = language;
}

// A game that saves what the player picked starts in that first.
static void start_language(void) {
    const char *closest = localization_api->find_closest(locale_api->get_language(), languages, LANGUAGE_COUNT);
    load_language(closest ? closest : "en");
}

static void update_language(void) {
    if (!wanted_language || has_pending_font()) return;
    if (core_api->get_resource_state(find_strings_file(wanted_language)) == COG_RESOURCE_PENDING) return;
    localization_api->set_language(wanted_language);
    order_fonts(wanted_language);   // before the texts: a text already made keeps the glyphs it has
    set_texts();
    wanted_language = nullptr;
}

// ---- the sale: a second file over the first, while it is on

static bool is_sale_on;
static bool is_sale_loading;   // the texts are set again once its file is there

static void toggle_sale(void) {
    is_sale_on = !is_sale_on;
    is_sale_loading = is_sale_on;
    if (is_sale_on) {
        localization_api->load_translations(SALE_FILE);
    } else {
        core_api->resources_unload(&SALE_FILE, 1);
        set_texts();
    }
}

static void update_sale(void) {
    if (!is_sale_loading || core_api->get_resource_state(SALE_FILE) == COG_RESOURCE_PENDING) return;
    set_texts();
    is_sale_loading = false;
}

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

// Adds an element showing a text made here, empty until set_texts.
static cog_gfx_text add_text(cog_entity parent, cog_ui_element element) {
    element.text = gfx_api->text_create(core_api->new_resource_id(), font, "",
                                        &(cog_gfx_text_style){.size = LABEL_SIZE});
    element.color = INK;
    add_element(parent, element);
    return element.text;
}

static cog_gfx_text add_line(cog_entity parent) {
    return add_text(parent, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT | COG_UI_WRAP, .width_share = 1});
}

static cog_entity add_row(cog_entity parent) {
    return add_element(parent, (cog_ui_element){
        .flags = COG_UI_AUTO_HEIGHT, .width_share = 1, .layout = COG_UI_HORIZONTAL, .gap_x = 12});
}

// Adds a button to a row, as wide as the others in it.
static button add_button(cog_entity row) {
    button added = {.entity = add_element(row, (cog_ui_element){
        .color = BUTTON, .flags = COG_UI_FOCUSABLE | COG_UI_AUTO_HEIGHT, .stretch_x = 1, .align_x = COG_UI_CENTER,
        .align_y = COG_UI_CENTER, .min_height = 40, .padding = {8, 8, 8, 8}})};
    ecs_api->command_buffer_add(buffer, &added.entity, 1, ui_api->looks_component(),
                                &(cog_ui_looks){{{COG_UI_HOVERED, BUTTON_HOVERED, {}},
                                                 {COG_UI_FOCUSED, FOCUSED, {}},
                                                 {COG_UI_PRESSED, BUTTON_PRESSED, {}}}});
    added.label = add_text(added.entity, (cog_ui_element){.flags = COG_UI_AUTO_SIZE});
    return added;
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
        .flags = COG_UI_AUTO_HEIGHT, .width_share = 1, .max_width = COLUMN_WIDTH, .layout = COG_UI_VERTICAL,
        .gap_y = 20});

    cog_entity language_row = add_row(column);
    for (int i = 0; i < LANGUAGE_COUNT; i++) language_buttons[i] = add_button(language_row);
    greeting_line = add_line(column);
    sale_button = add_button(add_row(column));
    coins_line = add_line(column);
    cog_entity count_row = add_row(column);
    less_button = add_button(count_row);
    more_button = add_button(count_row);
    thousand_button = add_button(count_row);
    missing_line = add_line(column);
}

static bool is_same(cog_entity one, cog_entity other) {
    return one.index == other.index && one.generation == other.generation;
}

static void add_coins(int added) {
    if (coins + added < 0) return;
    coins += added;
    set_texts();
}

static void press(cog_entity pressed) {
    for (int i = 0; i < LANGUAGE_COUNT; i++)
        if (is_same(pressed, language_buttons[i].entity)) load_language(languages[i]);
    if (is_same(pressed, less_button.entity)) add_coins(-1);
    if (is_same(pressed, more_button.entity)) add_coins(1);
    if (is_same(pressed, thousand_button.entity)) add_coins(1000);
    if (is_same(pressed, sale_button.entity)) toggle_sale();
}

static void update(void *) {
    ui_api->input(ui);
    uint32_t count;
    const cog_ui_interaction *interactions = ui_api->get_interactions(ui, &count);
    for (uint32_t i = 0; i < count; i++)
        if (interactions[i].kind == COG_UI_CLICK) press(interactions[i].entity);
    update_language();
    update_sale();
    ui_api->update(ui);
    scene_api->update(scene);
}

static void render(void *, cog_gfx_texture target) {
    scene_api->render_forward(scene, target);
}

int main(void) {
    cog_plugin_register_builtins();
    cog_decoder_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    locale_api = cog_locale_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    ui_api = cog_ui_api_get();
    localization_api = cog_localization_api_get();

    platform_api->set_window_title("cog: localization");
    platform_api->set_window_size((cog_size){800, 600});
    load_fonts();
    start_language();

    world = ecs_api->world_create();
    scene = scene_api->create(world);
    ui = ui_api->create(scene);
    buffer = ecs_api->world_get_command_buffer(world);
    add_screen();
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    ui_api->focus(ui, language_buttons[0].entity);

    platform_api->on_update(update, nullptr);
    platform_api->on_render(render, nullptr);
    cog_run();
    return 0;
}
