// What ui_api->update derives for drawing (api.md, ui; architecture.md, UI, Drawing), each in a child stepping a
// cog_test_run of a 640 by 200 target under an orthographic camera of one unit a pixel, so a root's space is the
// target's pixels, what it derives read on headless and the target, at probe pixels, on builtin gfx: a button's sprite
// and its label drawn at their boxes, a colour panel over its box giving no size, a sprite stretched, contained and
// covered, cut to its box, and placed by its pivot, a tint multiplied down, an element changed to show nothing losing
// what ui derived while a game's own sprite stays, and a sprite and a text on one element, logged. Each ported from the
// Go engine's plugins/ui tests at 6986f91c, named where it is, with where cog's rules changed.

#include "ui/builtin/ui.h"
#include "cog.h"
#include "run.h"
#include "test.h"
#include "ui/stand_ins.h"

#include "scene/builtin/scene_run.h"

#include <string.h>

static cog_ui ui;

static void update_ui(void *) {
    ui_api->update(ui);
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

// The scene and its ui, which each update lays out before draw_scene updates and draws the scene, under an
// orthographic camera at the origin of one unit a pixel, clearing to black, a node: a root's space is the target's.
static void make_ui(void) {
    scene_world = ecs_api->world_create();
    scene = scene_api->create(scene_world);
    ui = ui_api->create(scene);
    platform_api->on_update(update_ui, nullptr);
    platform_api->on_render(draw_scene, nullptr);
    const cog_transform transform = {{0, 0, 0}, cog_quat_identity(), {1, 1, 1}};
    const cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = {0, 0, 0, 255}};
    scene_camera = node_with((cog_entity){}, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                             (const void *const[]){&transform, &camera}, 2);
}

// An element under parent, without a transform.
static cog_entity element(cog_entity parent, cog_ui_element e) {
    return node_with(parent, (const cog_component[]){ui_api->element_component()}, (const void *const[]){&e}, 1);
}

// The root every test's elements are under: the whole target, an overlay.
static cog_entity make_root(void) {
    return element(scene_camera, (cog_ui_element){.width = target_width, .height = target_height});
}

// entity's element, to write in place.
static cog_ui_element *element_of(cog_entity entity) {
    return ecs_api->entity_write(scene_world, entity, ui_api->element_component());
}

// An element placed by its left and top edges at x, y, of width by height.
static cog_ui_element placed(float x, float y, float width, float height) {
    return (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP, .edges = {x, y, 0, 0}, .width = width, .height = height};
}

// A sprite of width by height pixels, at most 16 by 16, in an atlas of its own, sampled nearest, pivoted as pivot says:
// red, or with halves set, its left half red and its right half blue.
static cog_gfx_sprite test_sprite(uint32_t width, uint32_t height, bool halves, cog_vec2 pivot) {
    cog_gfx_atlas atlas = gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){
                                                                           .format = COG_GFX_FORMAT_RGBA8_SRGB,
                                                                           .filter = COG_GFX_FILTER_NEAREST,
                                                                           .page_size = 64,
                                                                       });
    uint8_t pixels[16 * 16][4];
    for (uint32_t i = 0; i < width * height; i++) {
        bool left = !halves || i % width < width / 2;
        memcpy(pixels[i], (uint8_t[4]){left ? 255 : 0, 0, left ? 0 : 255, 255}, 4);
    }
    return gfx_api->atlas_insert(core_api->new_resource_id(), atlas, (cog_bytes){pixels, width * height * 4},
                                 (cog_size){width, height}, &(cog_gfx_sprite_desc){.pivot = pivot});
}

static cog_ui_box box_of(cog_entity entity) {
    const cog_ui_box *box = ecs_api->entity_read(scene_world, entity, ui_api->box_component());
    return box ? *box : (cog_ui_box){{-1, -1, -1, -1}, {-1, -1, -1, -1}};
}

static void check_rect(cog_rect expected, cog_rect actual) {
    CHECK_EQ_FLOAT(expected.x, actual.x, 0);
    CHECK_EQ_FLOAT(expected.y, actual.y, 0);
    CHECK_EQ_FLOAT(expected.w, actual.w, 0);
    CHECK_EQ_FLOAT(expected.h, actual.h, 0);
}

static void check_color(cog_color expected, cog_color actual) {
    CHECK_EQ_UINT(expected.r, actual.r);
    CHECK_EQ_UINT(expected.g, actual.g);
    CHECK_EQ_UINT(expected.b, actual.b);
    CHECK_EQ_UINT(expected.a, actual.a);
}

// entity's derived cog_sprite, which it must have: its sprite, its size and its colour.
static void check_sprite(cog_gfx_sprite sprite, cog_vec2 size, cog_color color, cog_entity entity) {
    const cog_sprite *derived = ecs_api->entity_read(scene_world, entity, scene_api->sprite_component());
    CHECK(derived);
    CHECK_EQ_UINT(sprite.id, derived->sprite.id);
    CHECK_EQ_FLOAT(size.x, derived->size.x, 0);
    CHECK_EQ_FLOAT(size.y, derived->size.y, 0);
    check_color(color, derived->color);
}

// Where entity lies in the world once the scene has updated, turned into the target's pixels, +Y down from its top
// left: where its sprite's or text's pivot is.
static void check_at(cog_vec2 pixel, cog_entity entity) {
    cog_mat4 m = scene_api->entity_world_transform(scene_world, entity);
    CHECK_EQ_FLOAT(pixel.x, m.m[12] + target_width / 2.0f, 0);
    CHECK_EQ_FLOAT(pixel.y, target_height / 2.0f - m.m[13], 0);
}

// The version of component in entity's chunk, read through ecs's readers, the world's pending stamps landed.
static uint64_t version_of(cog_entity entity, cog_component component) {
    const cog_record *record = cog_world_record(ecs_api->world_head(scene_world, "test"), entity);
    return cog_table_find(record->table, component) == UINT32_MAX ? UINT64_MAX : cog_record_version(record, component);
}

static const cog_color red = {255, 0, 0, 255}, green = {0, 255, 0, 255};

// ---- a button with a sprite and a child label derives both at their boxes, and a still screen writes neither again

static cog_entity button, label;
static cog_gfx_text label_text;

static void drawing_a_button(void) {
    make_ui();
    cog_entity root = make_root();
    cog_gfx_sprite sprite = test_sprite(4, 4, false, (cog_vec2){0, 0});
    cog_ui_element shape = placed(40, 50, 240, 100);
    shape.sprite = sprite;
    shape.align_x = shape.align_y = COG_UI_CENTER;
    button = element(root, shape);
    label_text = gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), "Play",
                                      &(cog_gfx_text_style){.size = 40});
    label = element(button, (cog_ui_element){.text = label_text, .color = green, .flags = COG_UI_AUTO_SIZE});
    CHECK(step_until_sprite_ready(sprite));
    while (gfx_api->text_get_info(label_text).unwrapped_size.x == 0) CHECK(platform_api->test_step());
    CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/text")));
    CHECK(settle_embedded("cog:fonts/default", &cog_gfx_font_resource));
    cog_rect button_box = box_of(button).rect, label_box = box_of(label).rect;
    check_rect((cog_rect){40, 50, 240, 100}, button_box);
    CHECK(label_box.w > 0 && label_box.h > 0);
    check_sprite(sprite, (cog_vec2){240, 100}, (cog_color){255, 255, 255, 255}, button);
    const cog_text *derived = ecs_api->entity_read(scene_world, label, scene_api->text_component());
    CHECK(derived);
    CHECK_EQ_UINT(label_text.id, derived->text.id);
    check_color(green, derived->color);
    // The sprite's pivot is its centre, and the text's its block's, which fills the label's box.
    check_at((cog_vec2){160, 100}, button);
    check_at((cog_vec2){label_box.x + label_box.w / 2, label_box.y + label_box.h / 2}, label);
    // A still screen writes neither again.
    const cog_entity entities[] = {button, label};
    const cog_component components[] = {scene_api->sprite_component(), scene_api->text_component()};
    uint64_t versions[2] = {version_of(button, components[0]), version_of(label, components[1])};
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    for (int i = 0; i < 2; i++) CHECK_EQ_UINT(versions[i], version_of(entities[i], components[i]));
}

BODY(drawing_a_button)

TEST_CHILD(ui_draws_a_button) {
    test_compose_headless();
    run_offscreen(body_drawing_a_button);
}

TEST(ui_derives_a_buttons_sprite_and_its_label_at_their_boxes_and_writes_neither_again_while_still) {
    struct test_child child;
    SPAWN(ui_draws_a_button, &child);
    check_child(&child);
}

// ---- a colour panel covers its whole box and gives no size
// Go's TestAColorPanelCoversTheWholeBoxAndGivesNoSize: in cog a panel is an element with a colour and neither a sprite
// nor a text, and its colour of 0 shows nothing where Go's meant white.

static void drawing_a_panel(void) {
    make_ui();
    cog_entity root = make_root();
    cog_ui_element shape = placed(100, 50, 0, 0);
    shape.flags |= COG_UI_AUTO_SIZE;
    shape.layout = COG_UI_VERTICAL;
    shape.padding = (cog_insets){5, 5, 5, 5};
    shape.color = green;
    cog_entity panel = element(root, shape);
    element(panel, (cog_ui_element){.width = 20, .height = 10});
    cog_entity empty = element(root, (cog_ui_element){.color = red, .flags = COG_UI_AUTO_SIZE});
    cog_gfx_sprite white_sprite = gfx_api->sprite_get("cog:sprites/white");
    CHECK(step_until_sprite_ready(white_sprite));
    check_rect((cog_rect){100, 50, 30, 20}, box_of(panel).rect);
    check_rect((cog_rect){0, 0, 0, 0}, box_of(empty).rect);
    // Over its whole box, its padding too.
    check_sprite(white_sprite, (cog_vec2){30, 20}, green, panel);
    // A panel of no area shows nothing.
    check_sprite(white_sprite, (cog_vec2){0, 0}, (cog_color){}, empty);
}

BODY(drawing_a_panel)

TEST_CHILD(ui_draws_a_panel) {
    test_compose_headless();
    run_offscreen(body_drawing_a_panel);
}

TEST(ui_derives_a_colour_panel_over_its_whole_box_and_it_gives_no_size) {
    struct test_child child;
    SPAWN(ui_draws_a_panel, &child);
    check_child(&child);
}

// ---- a sprite fits its content box as asked to, a cover cut to it
// Go's TestAnImageFitsItsContentBoxAsAskedTo, with an image of 8 by 4 pixels in place of its 20 by 10, the box at the
// same place, (10, 20): where Go cut a cover by the shares of the image it cropped, cog draws it whole and clips it to
// the content box, in the entity's own space around its pivot, the sprite's centre.

typedef struct fit_case {
    const char *name; // Go's
    uint8_t fit;
    float width, height;
    cog_vec2 size, centre;
    bool clipped;
} fit_case;

static const fit_case fit_cases[] = {
    {"stretched", COG_UI_FIT_STRETCH, 40, 40, {40, 40}, {30, 40}, false},
    {"contained in a taller box", COG_UI_FIT_CONTAIN, 40, 40, {40, 20}, {30, 40}, false},
    {"contained in a wider box", COG_UI_FIT_CONTAIN, 80, 20, {40, 20}, {50, 30}, false},
    {"covering a taller box", COG_UI_FIT_COVER, 40, 40, {80, 40}, {30, 40}, true},
    {"covering a wider box", COG_UI_FIT_COVER, 80, 20, {80, 40}, {50, 30}, true},
    {"covering a box of its shape", COG_UI_FIT_COVER, 40, 20, {40, 20}, {30, 30}, true},
};

static cog_gfx_sprite fitted_sprite;
static cog_entity image;

static void make_image(void) {
    make_ui();
    cog_entity root = make_root();
    fitted_sprite = test_sprite(8, 4, true, (cog_vec2){0, 0});
    cog_ui_element shape = placed(10, 20, 0, 0);
    shape.sprite = fitted_sprite;
    image = element(root, shape);
    CHECK(step_until_sprite_ready(fitted_sprite));
}

static void fitting_a_sprite(void) {
    make_image();
    for (size_t i = 0; i < sizeof fit_cases / sizeof *fit_cases; i++) {
        const fit_case *c = &fit_cases[i];
        cog_ui_element *e = element_of(image);
        e->fit = c->fit;
        e->width = c->width;
        e->height = c->height;
        CHECK(platform_api->test_step());
        check_sprite(fitted_sprite, c->size, (cog_color){255, 255, 255, 255}, image);
        check_at(c->centre, image);
        const cog_clip *clip = ecs_api->entity_read(scene_world, image, scene_api->clip_component());
        CHECK_EQ_INT(c->clipped, clip != nullptr);
        if (clip) check_rect((cog_rect){-c->width / 2, -c->height / 2, c->width, c->height}, clip->rect);
    }
}

BODY(fitting_a_sprite)

TEST_CHILD(ui_fits_a_sprite) {
    test_compose_headless();
    run_offscreen(body_fitting_a_sprite);
}

TEST(ui_fits_a_sprite_stretched_contained_or_covered_and_clips_a_cover_to_its_box) {
    struct test_child child;
    SPAWN(ui_fits_a_sprite, &child);
    check_child(&child);
}

// ---- a sprite lies inside its padding, at the same box whatever its pivot, and its children keep their boxes
// Go's TestAnImageDrawsInsideItsPadding and TestAnImagesOwnPivotMovesNothing: where Go turned the pivot away, cog
// places the entity at the point the pivot names, so its children are placed around that point.

static void pivoting_a_sprite(void) {
    make_ui();
    cog_entity root = make_root();
    // Pivoted at its bottom left.
    cog_gfx_sprite sprite = test_sprite(8, 4, true, (cog_vec2){-0.5f, -0.5f});
    cog_ui_element shape = placed(10, 20, 12, 10);
    shape.sprite = sprite;
    shape.padding = (cog_insets){1, 2, 3, 4};
    cog_entity image = element(root, shape);
    cog_entity child = element(image, placed(0, 0, 2, 2));
    CHECK(step_until_sprite_ready(sprite));
    check_rect((cog_rect){10, 20, 12, 10}, box_of(image).rect);
    check_sprite(sprite, (cog_vec2){8, 4}, (cog_color){255, 255, 255, 255}, image);
    // Its content box's bottom left.
    check_at((cog_vec2){11, 26}, image);
    check_rect((cog_rect){11, 22, 2, 2}, box_of(child).rect);
    check_at((cog_vec2){11, 22}, child);
}

BODY(pivoting_a_sprite)

TEST_CHILD(ui_pivots_a_sprite) {
    test_compose_headless();
    run_offscreen(body_pivoting_a_sprite);
}

TEST(ui_places_a_sprite_inside_its_padding_at_its_box_whatever_its_pivot) {
    struct test_child child;
    SPAWN(ui_pivots_a_sprite, &child);
    check_child(&child);
}

// ---- a tint multiplies down: half alpha on a parent halves its children's alpha, and a tint of 0 leaves them be
// Go's TestAnImagesTintAndFilterReachItAsGivenAndNoTintLeavesItAsPainted, for the tint: in cog it is the element's, and
// multiplies into everything inside it.

static void tinting_a_subtree(void) {
    make_ui();
    cog_entity root = make_root();
    cog_ui_element faded = placed(0, 0, 200, 100);
    faded.tint = (cog_color){255, 255, 255, 128};
    cog_entity parent = element(root, faded);
    cog_ui_element shape = placed(10, 10, 50, 50);
    shape.color = red;
    cog_entity child = element(parent, shape);
    shape.edges.left = 100;
    shape.tint = (cog_color){255, 255, 255, 128};
    cog_entity twice = element(parent, shape);
    shape = placed(300, 10, 50, 50);
    shape.color = red;
    cog_entity untinted = element(root, shape);
    CHECK(step_until_sprite_ready(gfx_api->sprite_get("cog:sprites/white")));
    cog_gfx_sprite white_sprite = gfx_api->sprite_get("cog:sprites/white");
    check_sprite(white_sprite, (cog_vec2){50, 50}, (cog_color){255, 0, 0, 128}, child);
    check_sprite(white_sprite, (cog_vec2){50, 50}, (cog_color){255, 0, 0, 64}, twice);
    check_sprite(white_sprite, (cog_vec2){50, 50}, red, untinted);
    // The parent shows nothing, so it has no sprite of ui's.
    CHECK(!ecs_api->entity_read(scene_world, parent, scene_api->sprite_component()));
}

BODY(tinting_a_subtree)

TEST_CHILD(ui_tints_a_subtree) {
    test_compose_headless();
    run_offscreen(body_tinting_a_subtree);
}

TEST(ui_multiplies_a_tint_of_half_alpha_into_its_childrens_alpha) {
    struct test_child child;
    SPAWN(ui_tints_a_subtree, &child);
    check_child(&child);
}

// ---- an element changed to show nothing loses what ui derived, and a game's own sprite on one that never showed
// anything stays; removing the element takes away what ui derived

static cog_entity cleared, removed, game;
static cog_gfx_sprite shown_sprite;
static const cog_vec2 own_size = {20, 20};

static void make_shown(void) {
    make_ui();
    cog_entity root = make_root();
    shown_sprite = test_sprite(4, 4, false, (cog_vec2){0, 0});
    cog_ui_element shape = placed(10, 10, 40, 40);
    shape.sprite = shown_sprite;
    shape.fit = COG_UI_FIT_COVER;
    cleared = element(root, shape);
    shape.edges.left = 100;
    removed = element(root, shape);
    // The game's own sprite, on an element that shows nothing.
    const cog_ui_element bare = placed(200, 10, 40, 40);
    const cog_sprite own = {shown_sprite, own_size, {255, 255, 255, 255}};
    game = node_with(root, (const cog_component[]){ui_api->element_component(), scene_api->sprite_component()},
                     (const void *const[]){&bare, &own}, 2);
    CHECK(step_until_sprite_ready(shown_sprite));
}

static void show_nothing(void) {
    element_of(cleared)->sprite = (cog_gfx_sprite){};
    put(scene_world, removed, ui_api->element_component(), nullptr);
    CHECK(platform_api->test_step());
}

static void showing_nothing(void) {
    make_shown();
    CHECK(ecs_api->entity_read(scene_world, cleared, scene_api->clip_component()));
    // ui tells what it gave from the game's own.
    CHECK(ecs_api->component_is_derived(scene_world, cleared, scene_api->sprite_component()));
    CHECK(ecs_api->component_is_derived(scene_world, cleared, scene_api->clip_component()));
    CHECK(!ecs_api->component_is_derived(scene_world, cleared, ui_api->element_component()));
    CHECK(!ecs_api->component_is_derived(scene_world, game, scene_api->sprite_component()));
    show_nothing();
    CHECK(!ecs_api->entity_read(scene_world, cleared, scene_api->sprite_component()));
    CHECK(!ecs_api->entity_read(scene_world, cleared, scene_api->clip_component()));
    CHECK(!ecs_api->entity_read(scene_world, removed, scene_api->sprite_component()));
    CHECK(!ecs_api->entity_read(scene_world, removed, scene_api->clip_component()));
    check_sprite(shown_sprite, own_size, (cog_color){255, 255, 255, 255}, game);
}

BODY(showing_nothing)

TEST_CHILD(ui_shows_nothing) {
    test_compose_headless();
    run_offscreen(body_showing_nothing);
}

TEST(ui_takes_away_what_it_derived_from_an_element_changed_to_show_nothing_and_leaves_a_games_own) {
    struct test_child child;
    SPAWN(ui_shows_nothing, &child);
    check_child(&child);
}

// ---- a sprite and a text on one element: the sprite draws, logged once

static uint32_t errors_heard;
static char error_heard[256];

static void hear(void *, cog_log_level level, const char *message) {
    if (level < COG_LOG_ERROR) return;
    errors_heard++;
    snprintf(error_heard, sizeof error_heard, "%s", message);
}

static void showing_both(void) {
    make_ui();
    cog_entity root = make_root();
    cog_gfx_sprite sprite = test_sprite(4, 4, false, (cog_vec2){0, 0});
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), "Both",
                                             &(cog_gfx_text_style){.size = 20});
    cog_ui_element shape = placed(10, 10, 40, 40);
    shape.sprite = sprite;
    shape.text = text;
    cog_entity both = element(root, shape);
    core_api->on_log(hear, nullptr);
    CHECK(step_until_sprite_ready(sprite));
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    core_api->on_log(nullptr, nullptr);
    CHECK_EQ_UINT(1, errors_heard);
    CHECK(strstr(error_heard, "shows a sprite and a text: the sprite draws"));
    check_sprite(sprite, (cog_vec2){40, 40}, (cog_color){255, 255, 255, 255}, both);
    CHECK(!ecs_api->entity_read(scene_world, both, scene_api->text_component()));
    gfx_api->text_destroy(text);
}

BODY(showing_both)

TEST_CHILD(ui_shows_both) {
    test_compose_headless();
    run_offscreen(body_showing_both);
}

TEST(ui_draws_the_sprite_of_an_element_showing_a_sprite_and_a_text_and_logs_it) {
    struct test_child child;
    SPAWN(ui_shows_both, &child);
    check_child(&child);
}

// ---- the same drawn, on builtin gfx's device

#include "scene/builtin/offscreen.h"

// Whether pixel x, y of target lies within margin of rect.
static bool near_rect(int32_t x, int32_t y, cog_rect rect, float margin) {
    return x + 1 > rect.x - margin && x < rect.x + rect.w + margin && y + 1 > rect.y - margin &&
           y < rect.y + rect.h + margin;
}

static void reading_a_button(void) {
    drawing_a_button();
    CHECK(start_probing());
    static uint8_t target[target_width * target_height * 4];
    cog_rect button_box = box_of(button).rect, label_box = box_of(label).rect;
    // Until the glyphs have rasterized and the text draws.
    bool greens = false;
    while (!greens) {
        CHECK(read_whole_target(target));
        for (int32_t y = 0; y < target_height; y++)
            for (int32_t x = 0; x < target_width; x++) {
                const uint8_t *pixel = pixel_in(target, x, y);
                if (pixel[1] >= 200 && pixel[2] <= 60) {
                    // Green lies only in the label's box, its glyphs' edges allowed a pixel's blur past it.
                    CHECK(near_rect(x, y, label_box, 1));
                    greens = true;
                }
            }
    }
    // Red fills the button's box but where the label draws, and black is all outside it.
    for (int32_t y = 0; y < target_height; y++)
        for (int32_t x = 0; x < target_width; x++) {
            const uint8_t *pixel = pixel_in(target, x, y);
            bool in_button = near_rect(x, y, button_box, 0), in_label = near_rect(x, y, label_box, 1);
            if (!in_button) CHECK(probe_near(pixel, (const uint8_t[4])BLACK, 0));
            else if (!in_label) CHECK(probe_near(pixel, (const uint8_t[4])RED, 0));
        }
    gfx_api->text_destroy(label_text);
}

BODY(reading_a_button)

TEST_CHILD(ui_reads_a_button) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_reading_a_button);
}

TEST(ui_draws_a_buttons_sprite_and_its_label_at_their_boxes) {
    struct test_child child;
    SPAWN_DRAWN(ui_reads_a_button, &child);
    check_child(&child);
}

static void reading_a_panel(void) {
    drawing_a_panel();
    CHECK(start_probing());
    PROBE({100, 50, GREEN}, {129, 69, GREEN}, {115, 60, GREEN}, {99, 60, BLACK}, {130, 60, BLACK}, {115, 49, BLACK},
          {115, 70, BLACK}, {0, 0, BLACK});
}

BODY(reading_a_panel)

TEST_CHILD(ui_reads_a_panel) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_reading_a_panel);
}

TEST(ui_draws_a_colour_panel_over_its_whole_box) {
    struct test_child child;
    SPAWN_DRAWN(ui_reads_a_panel, &child);
    check_child(&child);
}

static void reading_a_fitted_sprite(void) {
    make_image();
    CHECK(start_probing());
    // Covering a 40 by 40 box, the sprite is 80 wide, cut at the box: red on its left and blue on its right.
    cog_ui_element *covering = element_of(image);
    covering->fit = COG_UI_FIT_COVER;
    covering->width = covering->height = 40;
    PROBE({8, 40, BLACK}, {11, 40, RED}, {29, 40, RED}, {30, 40, BLUE}, {48, 40, BLUE}, {51, 40, BLACK},
          {25, 21, RED}, {25, 58, RED}, {25, 61, BLACK});
    // Contained, it is 20 high in the box's middle.
    element_of(image)->fit = COG_UI_FIT_CONTAIN;
    PROBE({20, 28, BLACK}, {20, 31, RED}, {40, 48, BLUE}, {40, 51, BLACK}, {11, 40, RED}, {48, 40, BLUE});
}

BODY(reading_a_fitted_sprite)

TEST_CHILD(ui_reads_a_fitted_sprite) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_reading_a_fitted_sprite);
}

TEST(ui_draws_a_cover_cut_at_its_box_and_a_contained_sprite_in_its_boxs_middle) {
    struct test_child child;
    SPAWN_DRAWN(ui_reads_a_fitted_sprite, &child);
    check_child(&child);
}

static void reading_a_pivoted_sprite(void) {
    pivoting_a_sprite();
    CHECK(start_probing());
    PROBE({10, 23, BLACK}, {11, 22, RED}, {14, 25, RED}, {15, 22, BLUE}, {18, 25, BLUE}, {19, 23, BLACK},
          {13, 26, BLACK});
}

BODY(reading_a_pivoted_sprite)

TEST_CHILD(ui_reads_a_pivoted_sprite) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_reading_a_pivoted_sprite);
}

TEST(ui_draws_a_sprite_inside_its_padding_at_its_box_whatever_its_pivot) {
    struct test_child child;
    SPAWN_DRAWN(ui_reads_a_pivoted_sprite, &child);
    check_child(&child);
}

static void reading_a_tinted_subtree(void) {
    tinting_a_subtree();
    CHECK(start_probing());
    // Half of red over black: half of its linear value, sRGB-encoded.
    uint8_t half = srgb_byte(128 / 255.0), quarter = srgb_byte(64 / 255.0);
    PROBE({30, 30, {0, 0, half, 255}, 2}, {130, 30, {0, 0, quarter, 255}, 2}, {320, 30, RED}, {5, 5, BLACK});
}

BODY(reading_a_tinted_subtree)

TEST_CHILD(ui_reads_a_tinted_subtree) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_reading_a_tinted_subtree);
}

TEST(ui_draws_the_children_of_a_tint_of_half_alpha_at_half_their_alpha) {
    struct test_child child;
    SPAWN_DRAWN(ui_reads_a_tinted_subtree, &child);
    check_child(&child);
}

static void reading_nothing_shown(void) {
    make_shown();
    CHECK(start_probing());
    // The game's own sprite is centred on its element's top left, which shows nothing.
    PROBE({30, 30, RED}, {130, 30, RED}, {205, 15, RED});
    show_nothing();
    PROBE({30, 30, BLACK}, {130, 30, BLACK}, {205, 15, RED});
}

BODY(reading_nothing_shown)

TEST_CHILD(ui_reads_nothing_shown) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_reading_nothing_shown);
}

TEST(ui_draws_nothing_of_an_element_changed_to_show_nothing_and_a_games_own_sprite_still) {
    struct test_child child;
    SPAWN_DRAWN(ui_reads_nothing_shown, &child);
    check_child(&child);
}
