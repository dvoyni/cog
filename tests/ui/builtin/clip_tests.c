// What every element cuts what is inside it to (architecture.md, UI, Drawing, Clips). At ui's private seam, ui_clip
// over a root ui_layout laid out: a clip only where a box sticks out of what those around it leave, their boxes'
// intersection, found anew by each layout, a floating element escaping them all, a grid and a line cutting nothing of
// their own, and what fits to a hair past its parent's end not cut. Those are Go's tests at 6986f91c (libs/ui/
// clip_test.go, gridpixel_test.go, wrapping_test.go, pixelscale_test.go and floating_test.go), each named where it is,
// with where cog's rules changed: the screen cuts nothing in cog, since the camera's viewport shows nothing past itself
// anyway, and a floating element is cog's COG_UI_FLOATING, placed in its parent's whole box. Through cog.h, each in a
// child stepping a cog_test_run of a 640 by 200 target under an orthographic camera of one unit a pixel, its clips read
// on headless and its target, at probe pixels, on builtin gfx: a long label cut at its box, a floating child drawing
// past its parent's, an element wholly clipped away culled with an empty clip, a still screen writing no clip, an
// element brought back inside losing its own, and one whose look replaces its sprite still cut.

#include "ui/builtin/ui.h"
#include "cog.h"
#include "run.h"
#include "test.h"
#include "ui/stand_ins.h"

#include "scene/builtin/scene_run.h"

enum { NONE = UINT32_MAX, MOST = 16 };

// A tree of elements built depth first, each added after its parent and after the whole subtree of the sibling before
// it, as the flat array has them.
typedef struct tree {
    ui_item items[MOST];
    cog_ui_element elements[MOST];
    uint32_t parents[MOST];
    uint32_t count;
} tree;

// Adds element under the item at parent, NONE for a root, giving its index.
static uint32_t add(tree *t, uint32_t parent, cog_ui_element element) {
    uint32_t i = t->count++;
    t->elements[i] = element;
    t->items[i] = (ui_item){.entity = {i + 1, 1}, .element = &t->elements[i], .length = 1, .baseline = -1};
    t->parents[i] = parent;
    if (parent != NONE) t->items[parent].children++;
    for (uint32_t p = parent; p != NONE; p = t->parents[p]) t->items[p].length++;
    return i;
}

// Lays out the root at root in area, at pixels to a unit, and gives its subtree its clips.
static void lay_out_at(tree *t, uint32_t root, cog_rect area, float pixels) {
    bool logged = false;
    ui_layout(&t->items[root], area, pixels, &logged);
    ui_clip(&t->items[root]);
}

// lay_out_at at a pixel a unit.
static void lay_out(tree *t, uint32_t root, cog_rect area) {
    lay_out_at(t, root, area, 1);
}

static void check_rect(cog_rect expected, cog_rect actual) {
    CHECK_EQ_FLOAT(expected.x, actual.x, 0);
    CHECK_EQ_FLOAT(expected.y, actual.y, 0);
    CHECK_EQ_FLOAT(expected.w, actual.w, 0);
    CHECK_EQ_FLOAT(expected.h, actual.h, 0);
}

// Go's expectClip: the item at i is cut to expected.
static void check_clip(const tree *t, uint32_t i, cog_rect expected) {
    CHECK(t->items[i].clipped);
    check_rect(expected, t->items[i].clip);
}

// Go's expectNoClip.
static void check_no_clip(const tree *t, uint32_t i) {
    CHECK(!t->items[i].clipped);
}

// An element of width by height placed by its left and top edges at x, y.
static cog_ui_element placed(float x, float y, float width, float height) {
    return (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP, .edges = {x, y, 0, 0}, .width = width, .height = height};
}

// An element of width by height, one edge set at value, as flag says.
static cog_ui_element edged(uint32_t flag, float value, float width, float height) {
    cog_ui_element element = {.flags = flag, .width = width, .height = height};
    if (flag == COG_UI_LEFT) element.edges.left = value;
    if (flag == COG_UI_TOP) element.edges.top = value;
    if (flag == COG_UI_RIGHT) element.edges.right = value;
    if (flag == COG_UI_BOTTOM) element.edges.bottom = value;
    return element;
}

static const cog_rect screen = {0, 0, 800, 600};

// Go's TestAClipIsSetOnlyWhereSomethingSticksOut. Changed: cog's pivot is in shares of the element's size, so Go's
// PivotLeft(10) and PivotTop(5) of a 100 by 80 root are 0.1 and 0.0625.
TEST(ui_clip_is_set_only_where_something_sticks_out) {
    tree t = {};
    cog_ui_element shape = placed(20, 30, 100, 80);
    shape.pivot = (cog_vec2){0.1f, 0.0625f};
    uint32_t root = add(&t, NONE, shape);
    uint32_t past_right = add(&t, root, edged(COG_UI_LEFT, 90, 20, 10));
    uint32_t inside = add(&t, root, edged(COG_UI_LEFT, 80, 20, 10));
    uint32_t fill = add(&t, root, (cog_ui_element){.flags = COG_UI_FILL});
    uint32_t past_top = add(&t, root, edged(COG_UI_TOP, -1, 20, 10));
    uint32_t past_left = add(&t, root, edged(COG_UI_LEFT, -1, 20, 10));
    uint32_t past_bottom = add(&t, root, edged(COG_UI_BOTTOM, -1, 20, 10));
    lay_out(&t, root, screen);
    const cog_rect parent = {10, 25, 100, 80};
    check_rect((cog_rect){100, 25, 20, 10}, t.items[past_right].box.rect);
    check_no_clip(&t, root);
    check_clip(&t, past_right, parent);
    check_no_clip(&t, inside);
    check_no_clip(&t, fill);
    check_clip(&t, past_top, parent);
    check_clip(&t, past_left, parent);
    check_clip(&t, past_bottom, parent);
}

// Go's TestAClipIsWhatEveryElementAroundLeaves: the third and fourth fit their parent and stick out of theirs.
// Changed: the fifth lies wholly outside what is left to be seen, so cog empties its clip where Go kept it.
TEST(ui_clip_is_what_every_element_around_leaves) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.width = 100, .height = 100});
    uint32_t outer = add(&t, root, edged(COG_UI_LEFT, 50, 100, 100));
    uint32_t fits = add(&t, outer, (cog_ui_element){.width = 20, .height = 20});
    uint32_t past = add(&t, outer, edged(COG_UI_LEFT, 40, 20, 20));
    uint32_t row = add(&t, outer, (cog_ui_element){.width = 100, .height = 20});
    uint32_t inner = add(&t, row, edged(COG_UI_LEFT, 70, 20, 20));
    lay_out(&t, root, screen);
    const cog_rect visible = {50, 0, 50, 100};
    check_clip(&t, outer, (cog_rect){0, 0, 100, 100});
    check_no_clip(&t, fits);
    check_clip(&t, past, visible);
    check_clip(&t, row, visible);
    check_clip(&t, inner, (cog_rect){0, 0, 0, 0});
}

// Go's TestWhatOnlyTheScreenCutsHasNoClip. Changed: Go cut the one sticking out of the root to what of the root is on
// the screen too, and cog to the root alone, the viewport showing nothing past itself anyway.
TEST(ui_clip_leaves_what_only_the_screen_cuts) {
    tree t = {};
    uint32_t root = add(&t, NONE, edged(COG_UI_LEFT, -30, 40, 20));
    uint32_t fits = add(&t, root, (cog_ui_element){.width = 20, .height = 10});
    uint32_t past = add(&t, root, (cog_ui_element){.flags = COG_UI_KEEP_WIDTH, .width = 60, .height = 10});
    lay_out(&t, root, screen);
    check_no_clip(&t, root);
    check_no_clip(&t, fits);
    check_clip(&t, past, (cog_rect){-30, 0, 40, 20});
}

// Go's TestAClipLiesWhereTheScreenDoes: in the space the area is in, as a box is.
TEST(ui_clip_lies_where_the_area_does) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.width = 40, .height = 20});
    uint32_t past = add(&t, root, (cog_ui_element){.flags = COG_UI_KEEP_WIDTH, .width = 60, .height = 10});
    lay_out(&t, root, (cog_rect){10, 20, 800, 600});
    check_clip(&t, past, (cog_rect){10, 20, 40, 20});
}

// Go's TestAClipIsFoundAnewByEachLayout: what sticks out in one area need not in the next. Changed: zero is zero, so
// the root is as high as its content by its flag.
TEST(ui_clip_is_found_anew_by_each_layout) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width_share = 1});
    uint32_t wide = add(&t, root, (cog_ui_element){.flags = COG_UI_KEEP_WIDTH, .width = 100, .height = 10});
    lay_out(&t, root, (cog_rect){0, 0, 50, 50});
    check_clip(&t, wide, (cog_rect){0, 0, 50, 10});
    lay_out(&t, root, (cog_rect){0, 0, 200, 50});
    check_no_clip(&t, wide);
}

// Go's TestIgnoreClipLetsAPopupEscapeItsParent. Changed: Go's IgnoreClip is cog's COG_UI_FLOATING, out of the line
// too and placed in its parent's whole box, so the root's padding of 1 moves the one that sticks out and not the popup.
TEST(ui_clip_lets_a_floating_element_escape_its_parent) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.width = 10, .height = 10, .padding = {1, 1, 1, 1}});
    cog_ui_element kept = edged(COG_UI_LEFT, 7, 10, 8);
    kept.flags |= COG_UI_KEEP_WIDTH;
    uint32_t past = add(&t, root, kept);
    cog_ui_element popup = edged(COG_UI_LEFT, 8, 10, 10);
    popup.flags |= COG_UI_FLOATING;
    uint32_t floating = add(&t, root, popup);
    uint32_t fits = add(&t, floating, (cog_ui_element){.width = 10, .height = 10});
    uint32_t inside = add(&t, floating, edged(COG_UI_LEFT, 5, 10, 10));
    lay_out(&t, root, screen);
    check_rect((cog_rect){8, 1, 10, 8}, t.items[past].box.rect);
    check_rect((cog_rect){8, 0, 10, 10}, t.items[floating].box.rect);
    check_clip(&t, past, (cog_rect){0, 0, 10, 10});
    check_no_clip(&t, floating);
    // What is inside the popup is cut by the popup again, and by nothing around it.
    check_no_clip(&t, fits);
    check_clip(&t, inside, (cog_rect){8, 0, 10, 10});
}

// Go's TestAFloatingElementLeavesItsAnchorAsItWasAndIsNotClipped, for the clip: a floating element hung below its
// anchor, by a top edge of a share of 1 of the anchor's whole box, is not cut by it.
TEST(ui_clip_leaves_a_floating_element_below_its_anchor) {
    tree t = {};
    uint32_t root = add(&t, NONE,
                        (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP,
                                         .layout = COG_UI_HORIZONTAL,
                                         .align_y = COG_UI_STRETCH,
                                         .width = 100,
                                         .height = 50});
    uint32_t anchor = add(&t, root, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width = 30});
    uint32_t floating = add(&t, anchor, (cog_ui_element){.flags = COG_UI_FLOATING | COG_UI_TOP,
                                                         .edges_share = {.top = 1},
                                                         .width = 60,
                                                         .height = 40});
    lay_out(&t, root, (cog_rect){0, 0, 200, 200});
    check_rect((cog_rect){0, 0, 30, 50}, t.items[anchor].box.rect);
    check_rect((cog_rect){0, 50, 60, 40}, t.items[floating].box.rect);
    check_no_clip(&t, floating);
}

// Not Go's: COG_UI_STAY_ON_SCREEN alone is no COG_UI_FLOATING, and is still cut.
TEST(ui_clip_still_cuts_an_element_staying_on_screen) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.width = 10, .height = 10});
    cog_ui_element staying = edged(COG_UI_LEFT, 8, 10, 10);
    staying.flags |= COG_UI_STAY_ON_SCREEN;
    uint32_t stays = add(&t, root, staying);
    lay_out(&t, root, screen);
    check_clip(&t, stays, (cog_rect){0, 0, 10, 10});
}

// Go's TestAGridClipsWhatSticksOutOfItAndNotOfItsCell: a cell cuts nothing, being no element.
TEST(ui_clip_cuts_to_a_grid_and_not_to_its_cell) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.width = 800, .height = 600});
    uint32_t grid = add(&t, root, (cog_ui_element){.layout = COG_UI_GRID, .columns = 2, .width = 40, .height = 10});
    uint32_t first = add(&t, grid, (cog_ui_element){.flags = COG_UI_KEEP_WIDTH, .width = 30, .height = 10});
    uint32_t second = add(&t, grid, (cog_ui_element){.flags = COG_UI_KEEP_WIDTH, .width = 30, .height = 10});
    uint32_t inner = add(&t, second, (cog_ui_element){.flags = COG_UI_KEEP_WIDTH, .width = 40, .height = 10});
    lay_out_at(&t, root, screen, 1.5f);
    check_rect((cog_rect){0, 0, 30, 10}, t.items[first].box.rect);
    check_rect((cog_rect){20, 0, 30, 10}, t.items[second].box.rect);
    check_no_clip(&t, first);
    check_clip(&t, second, (cog_rect){0, 0, 40, 10});
    // Inside the part of the second the grid shows.
    check_clip(&t, inner, (cog_rect){20, 0, 20, 10});
}

// Go's TestALineClipsNothingAndItsElementDoes, for its wrapping horizontal: a line is no element and cuts nothing, and
// what a line too many puts outside the element is cut to it.
TEST(ui_clip_cuts_a_line_too_many_and_nothing_to_a_line) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.width = 800, .height = 600});
    uint32_t row = add(&t, root, (cog_ui_element){.flags = COG_UI_WRAP | COG_UI_TOP,
                                                  .layout = COG_UI_HORIZONTAL,
                                                  .edges = {.top = 100},
                                                  .width = 40,
                                                  .height = 10});
    uint32_t first = add(&t, row, (cog_ui_element){.width = 40, .height = 10});
    uint32_t second = add(&t, row, (cog_ui_element){.width = 40, .height = 10});
    lay_out(&t, root, screen);
    check_rect((cog_rect){0, 110, 40, 10}, t.items[second].box.rect);
    check_no_clip(&t, first);
    check_clip(&t, second, (cog_rect){0, 100, 40, 10});
}

// Go's TestWhatFitsToTheLastPixelHasNoClip: three thirds of a row fill it to its end, and sums of shares of pixels
// that are not whole can come out a hair past it. Changed: Go's switch to positions that are not whole is a free root
// in cog, laid out at no pixels, rounding nothing.
TEST(ui_clip_leaves_what_fits_to_a_hair) {
    const float pixels[] = {1.1f, 0};
    for (int p = 0; p < 2; p++) {
        tree t = {};
        uint32_t root = add(&t, NONE, (cog_ui_element){.width = 200, .height = 20});
        uint32_t row = add(&t, root, (cog_ui_element){.flags = COG_UI_LEFT,
                                                      .layout = COG_UI_HORIZONTAL,
                                                      .edges = {.left = 0.7f},
                                                      .width = 100,
                                                      .height = 10.3f});
        uint32_t thirds[3];
        for (int i = 0; i < 3; i++) thirds[i] = add(&t, row, (cog_ui_element){.stretch_x = 1, .stretch_y = 1});
        lay_out_at(&t, root, screen, pixels[p]);
        for (int i = 0; i < 3; i++) check_no_clip(&t, thirds[i]);
    }
}

// Go's TestAnElementOutOfSightIsNotDrawnNotEvenPastItsBoxAndInspectSaysSo and
// TestDrawTellsTheClipOfWhatSticksOutAndDrawsNothingCutToNothing, for the clip: one wholly outside what those around it
// leave, or cut to nothing, gets an empty clip, and one only touching it does not.
TEST(ui_clip_empties_what_is_wholly_clipped_away) {
    tree t = {};
    uint32_t root = add(&t, NONE, (cog_ui_element){.width = 20, .height = 20});
    uint32_t partly = add(&t, root, edged(COG_UI_LEFT, 15, 10, 10));
    uint32_t touching = add(&t, root, edged(COG_UI_LEFT, 20, 10, 10));
    uint32_t out = add(&t, root, edged(COG_UI_LEFT, 21, 10, 10));
    uint32_t below = add(&t, root, edged(COG_UI_TOP, 30, 10, 10));
    uint32_t inside_below = add(&t, below, (cog_ui_element){.width = 10, .height = 10});
    lay_out(&t, root, screen);
    check_clip(&t, partly, (cog_rect){0, 0, 20, 20});
    check_clip(&t, touching, (cog_rect){0, 0, 20, 20});
    check_clip(&t, out, (cog_rect){0, 0, 0, 0});
    check_clip(&t, below, (cog_rect){0, 0, 0, 0});
    check_clip(&t, inside_below, (cog_rect){0, 0, 0, 0});
}

// ---- through cog.h, on headless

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

// An element under parent.
static cog_entity element(cog_entity parent, cog_ui_element e) {
    return node_with(parent, (const cog_component[]){ui_api->element_component()}, (const void *const[]){&e}, 1);
}

// The scene and its ui, under an orthographic camera at the origin of one unit a pixel, clearing to black, with a root
// over the whole target, given: a root's space is the target's.
static cog_entity make_ui(void) {
    scene_world = ecs_api->world_create();
    scene = scene_api->create(scene_world);
    ui = ui_api->create(scene);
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

static const cog_clip *clip_of(cog_entity entity) {
    return ecs_api->entity_read(scene_world, entity, scene_api->clip_component());
}

// The version of component in entity's chunk, read through ecs's readers, the world's pending stamps landed.
static uint64_t version_of(cog_entity entity, cog_component component) {
    const cog_record *record = cog_world_record(ecs_api->world_head(scene_world, "test"), entity);
    return cog_table_find(record->table, component) == UINT32_MAX ? UINT64_MAX : cog_record_version(record, component);
}

static const cog_color red = {255, 0, 0, 255}, green = {0, 255, 0, 255};

// ---- a long label in a small box is clipped to the box

static cog_gfx_text label_text;

static void cutting_a_label(void) {
    cog_entity root = make_ui();
    cog_ui_element shape = {.flags = COG_UI_LEFT | COG_UI_TOP, .edges = {40, 50, 0, 0}, .width = 60, .height = 60};
    cog_entity box = element(root, shape);
    label_text =
        gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), "WWWWWWWWWWWWWWWW",
                             &(cog_gfx_text_style){.size = 40});
    cog_entity label = element(box, (cog_ui_element){.text = label_text, .color = green, .flags = COG_UI_AUTO_SIZE});
    while (gfx_api->text_get_info(label_text).unwrapped_size.x == 0) CHECK(platform_api->test_step());
    CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/text")));
    CHECK(settle_embedded("cog:fonts/default", &cog_gfx_font_resource));
    const cog_ui_box *label_box = ecs_api->entity_read(scene_world, label, ui_api->box_component());
    CHECK(label_box && label_box->rect.w > 100);
    // Cut to the box, in the label's own space around its text's pivot, +Y up.
    const cog_transform *at = ecs_api->entity_read(scene_world, label, scene_api->transform_component());
    const cog_clip *clip = clip_of(label);
    CHECK(clip);
    cog_vec2 anchor = {40 + at->position.x, 50 - at->position.y};
    check_rect((cog_rect){40 - anchor.x, anchor.y - 110, 60, 60}, clip->rect);
}

BODY(cutting_a_label)

TEST_CHILD(ui_cuts_a_label) {
    test_compose_headless();
    run_offscreen(body_cutting_a_label);
}

TEST(ui_clips_a_long_label_in_a_small_box_to_the_box) {
    struct test_child child;
    SPAWN(ui_cuts_a_label, &child);
    check_child(&child);
}

// ---- a floating child is not clipped to its parent's box, and one that does not float is

static void floating_past(void) {
    cog_entity root = make_ui();
    cog_entity parent = element(root, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP,
                                                       .edges = {40, 40, 0, 0},
                                                       .width = 40,
                                                       .height = 40,
                                                       .padding = {5, 5, 5, 5}});
    cog_ui_element shape = {
        .flags = COG_UI_LEFT | COG_UI_FLOATING, .edges = {.left = 30}, .width = 40, .height = 20, .color = green};
    cog_entity floating = element(parent, shape);
    shape.flags = COG_UI_LEFT | COG_UI_TOP;
    shape.edges.top = 20;
    shape.color = red;
    cog_entity cut = element(parent, shape);
    CHECK(step_until_sprite_ready(gfx_api->sprite_get("cog:sprites/white")));
    CHECK(!clip_of(floating));
    CHECK(clip_of(cut));
}

BODY(floating_past)

TEST_CHILD(ui_floats_past) {
    test_compose_headless();
    run_offscreen(body_floating_past);
}

TEST(ui_clips_a_child_to_its_parents_box_and_a_floating_one_to_nothing) {
    struct test_child child;
    SPAWN(ui_floats_past, &child);
    check_child(&child);
}

// ---- an element wholly clipped away is culled with an empty clip, which stays as it moves: its transform's rewrite
// stamps its chunk still, which scroll areas' cost takes away

static cog_entity away;

static void make_clipped_away(void) {
    cog_entity root = make_ui();
    cog_entity parent = element(root, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP,
                                                       .edges = {40, 40, 0, 0},
                                                       .width = 40,
                                                       .height = 40});
    cog_ui_element shape = {.flags = COG_UI_LEFT, .edges = {.left = 50}, .width = 20, .height = 20, .color = red};
    away = element(parent, shape);
    CHECK(step_until_sprite_ready(gfx_api->sprite_get("cog:sprites/white")));
}

static void clipping_away(void) {
    scene_inspect(true);
    make_clipped_away();
    const cog_clip *clip = clip_of(away);
    CHECK(clip);
    check_rect((cog_rect){0, 0, 0, 0}, clip->rect);
    CHECK(platform_api->test_step());
    CHECK(!was_drawn(away));
    element_of(away)->edges.left = 60;
    CHECK(platform_api->test_step());
    check_rect((cog_rect){0, 0, 0, 0}, clip_of(away)->rect);
    CHECK(!was_drawn(away));
    // Back in sight, it draws.
    element_of(away)->edges.left = 10;
    CHECK(platform_api->test_step());
    CHECK(was_drawn(away));
}

BODY(clipping_away)

TEST_CHILD(ui_clips_away) {
    test_compose_headless();
    run_offscreen(body_clipping_away);
}

TEST(ui_culls_an_element_wholly_clipped_away_by_an_empty_clip_that_stays_as_it_moves) {
    struct test_child child;
    SPAWN(ui_clips_away, &child);
    check_child(&child);
}

// ---- a still screen writes no clip, and an element brought back inside loses its clip

static cog_entity past;

static void make_past(void) {
    cog_entity root = make_ui();
    cog_entity parent = element(root, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP,
                                                       .edges = {40, 40, 0, 0},
                                                       .width = 40,
                                                       .height = 40});
    cog_ui_element shape = {.flags = COG_UI_LEFT, .edges = {.left = 30}, .width = 20, .height = 20, .color = red};
    past = element(parent, shape);
    CHECK(step_until_sprite_ready(gfx_api->sprite_get("cog:sprites/white")));
}

static void bringing_back(void) {
    make_past();
    // Cut to its parent, in its own space around its centre, where the white sprite's pivot puts it: (80, 50).
    const cog_clip *clip = clip_of(past);
    CHECK(clip);
    check_rect((cog_rect){-40, -30, 40, 40}, clip->rect);
    // A still screen writes no clip.
    uint64_t version = version_of(past, scene_api->clip_component());
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(version, version_of(past, scene_api->clip_component()));
    // Brought back inside, it loses its clip.
    element_of(past)->edges.left = 10;
    CHECK(platform_api->test_step());
    CHECK(!clip_of(past));
}

BODY(bringing_back)

TEST_CHILD(ui_brings_back) {
    test_compose_headless();
    run_offscreen(body_bringing_back);
}

TEST(ui_writes_no_clip_on_a_still_screen_and_takes_it_from_an_element_brought_back_inside) {
    struct test_child child;
    SPAWN(ui_brings_back, &child);
    check_child(&child);
}

// ---- an element whose look replaces its sprite and its colour is still clipped

static void looking_past(void) {
    cog_entity root = make_ui();
    cog_entity parent = element(root, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP,
                                                       .edges = {40, 40, 0, 0},
                                                       .width = 40,
                                                       .height = 40});
    // A blue sprite of 4 by 4 pixels, in an atlas of its own.
    cog_gfx_atlas atlas = gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){
                                                                           .format = COG_GFX_FORMAT_RGBA8_SRGB,
                                                                           .filter = COG_GFX_FILTER_NEAREST,
                                                                           .page_size = 64,
                                                                       });
    uint8_t pixels[16][4];
    for (int i = 0; i < 16; i++) memcpy(pixels[i], (uint8_t[4]){0, 0, 255, 255}, 4);
    cog_gfx_sprite blue = gfx_api->atlas_insert(core_api->new_resource_id(), atlas, (cog_bytes){pixels, sizeof pixels},
                                                (cog_size){4, 4}, &(cog_gfx_sprite_desc){});
    const cog_ui_element shape = {.flags = COG_UI_LEFT,
                                  .edges = {.left = 30},
                                  .width = 20,
                                  .height = 20,
                                  .color = red,
                                  .states = COG_UI_ACTIVE};
    const cog_ui_looks looks = {{{.states = COG_UI_ACTIVE, .color = {255, 255, 255, 255}, .sprite = blue}}};
    past = node_with(parent, (const cog_component[]){ui_api->element_component(), ui_api->looks_component()},
                     (const void *const[]){&shape, &looks}, 2);
    CHECK(step_until_sprite_ready(blue));
    const cog_sprite *derived = ecs_api->entity_read(scene_world, past, scene_api->sprite_component());
    CHECK(derived && derived->sprite.id == blue.id);
    const cog_clip *clip = clip_of(past);
    CHECK(clip);
    check_rect((cog_rect){-40, -30, 40, 40}, clip->rect);
}

BODY(looking_past)

TEST_CHILD(ui_looks_past) {
    test_compose_headless();
    run_offscreen(body_looking_past);
}

TEST(ui_clips_an_element_whose_look_replaces_its_sprite) {
    struct test_child child;
    SPAWN(ui_looks_past, &child);
    check_child(&child);
}

// ---- the same drawn, on builtin gfx's device

#include "scene/builtin/offscreen.h"

static void reading_a_label(void) {
    cutting_a_label();
    CHECK(start_probing());
    static uint8_t target[target_width * target_height * 4];
    // Until the glyphs have rasterized and the text draws: green within the box alone.
    bool greens = false;
    while (!greens) {
        CHECK(read_whole_target(target));
        for (int32_t y = 0; y < target_height; y++)
            for (int32_t x = 0; x < target_width; x++) {
                const uint8_t *pixel = pixel_in(target, x, y);
                if (pixel[1] < 60) continue;
                CHECK(x >= 40 && x < 100 && y >= 50 && y < 110);
                greens = true;
            }
    }
    gfx_api->text_destroy(label_text);
}

BODY(reading_a_label)

TEST_CHILD(ui_reads_a_label) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_reading_a_label);
}

TEST(ui_cuts_a_long_label_in_a_small_box_at_the_box) {
    struct test_child child;
    SPAWN_DRAWN(ui_reads_a_label, &child);
    check_child(&child);
}

static void reading_a_floating_child(void) {
    floating_past();
    CHECK(start_probing());
    // The floating one in the parent's whole box, from (70, 40), and the other in its content box, from (75, 65), cut
    // at the parent's box's right, 80.
    PROBE({71, 41, GREEN}, {105, 45, GREEN}, {115, 45, BLACK}, {71, 70, BLACK}, {77, 70, RED}, {85, 70, BLACK},
          {105, 70, BLACK});
}

BODY(reading_a_floating_child)

TEST_CHILD(ui_reads_a_floating_child) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_reading_a_floating_child);
}

TEST(ui_draws_a_floating_child_past_its_parents_box) {
    struct test_child child;
    SPAWN_DRAWN(ui_reads_a_floating_child, &child);
    check_child(&child);
}

static void reading_what_is_clipped_away(void) {
    make_clipped_away();
    CHECK(start_probing());
    PROBE({95, 45, BLACK});
    element_of(away)->edges.left = 60;
    PROBE({95, 45, BLACK}, {105, 45, BLACK});
}

BODY(reading_what_is_clipped_away)

TEST_CHILD(ui_reads_what_is_clipped_away) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_reading_what_is_clipped_away);
}

TEST(ui_draws_nothing_of_an_element_wholly_clipped_away_as_it_moves) {
    struct test_child child;
    SPAWN_DRAWN(ui_reads_what_is_clipped_away, &child);
    check_child(&child);
}

static void reading_what_is_brought_back(void) {
    make_past();
    CHECK(start_probing());
    PROBE({75, 45, RED}, {85, 45, BLACK});
    element_of(past)->edges.left = 10;
    PROBE({55, 45, RED}, {75, 45, BLACK});
}

BODY(reading_what_is_brought_back)

TEST_CHILD(ui_reads_what_is_brought_back) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_reading_what_is_brought_back);
}

TEST(ui_cuts_an_element_at_its_parents_box_and_draws_it_whole_brought_back_inside) {
    struct test_child child;
    SPAWN_DRAWN(ui_reads_what_is_brought_back, &child);
    check_child(&child);
}

static void reading_a_look(void) {
    looking_past();
    CHECK(start_probing());
    PROBE({75, 45, BLUE}, {85, 45, BLACK});
}

BODY(reading_a_look)

TEST_CHILD(ui_reads_a_look) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(body_reading_a_look);
}

TEST(ui_cuts_an_element_whose_look_replaces_its_sprite) {
    struct test_child child;
    SPAWN_DRAWN(ui_reads_a_look, &child);
    check_child(&child);
}
