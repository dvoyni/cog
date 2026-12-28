// States, looks and materials over a subtree (api.md, ui; architecture.md, UI, Drawing), each in a child stepping a
// cog_test_run of a 640 by 200 target under an orthographic camera of one unit a pixel, on headless but for those that
// read the target, on builtin gfx: an element in its own states, ui's and its parent's, a floating one in none of its
// anchor's; the look of the highest state with an entry replacing the sprite and colour ui derives, and never a size; a
// disabled parent's children drawing their disabled looks; a material on a window drawing every sprite inside, the
// value set on the window reaching them, a text material its texts, and both taken away again; an element removed
// losing what ui derived; and a still screen stamping nothing. Each Go test ported from the Go engine's
// libs/ui/visualstate_test.go at 6986f91c is named where it is, with where cog changed. Nothing in cog sets ui's own
// states yet, so the tests write cog_ui_state as the pointer would.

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
// orthographic camera at the origin of one unit a pixel, clearing to black: a root's space is the target's.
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

static cog_entity element(cog_entity parent, cog_ui_element e) {
    return node_with(parent, (const cog_component[]){ui_api->element_component()}, (const void *const[]){&e}, 1);
}

// An element with looks beside it.
static cog_entity element_with_looks(cog_entity parent, cog_ui_element e, cog_ui_looks looks) {
    return node_with(parent, (const cog_component[]){ui_api->element_component(), ui_api->looks_component()},
                     (const void *const[]){&e, &looks}, 2);
}

static cog_entity make_root(void) {
    return element(scene_camera, (cog_ui_element){.width = target_width, .height = target_height});
}

static cog_ui_element *element_of(cog_entity entity) {
    return ecs_api->entity_write(scene_world, entity, ui_api->element_component());
}

// Gives entity ui's states, as the pointer would.
static void set_ui_states(cog_entity entity, uint32_t states) {
    put(scene_world, entity, ui_api->state_component(), &(cog_ui_state){states});
}

// An element placed by its left and top edges at x, y, of width by height, showing color: a colour panel.
static cog_ui_element panel(float x, float y, float width, float height, cog_color color) {
    return (cog_ui_element){
        .flags = COG_UI_LEFT | COG_UI_TOP, .edges = {x, y, 0, 0}, .width = width, .height = height, .color = color};
}

// A sprite of width by height pixels, at most 16 by 16, in an atlas of its own, red.
static cog_gfx_sprite test_sprite(uint32_t width, uint32_t height) {
    cog_gfx_atlas atlas = gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){
                                                                           .format = COG_GFX_FORMAT_RGBA8_SRGB,
                                                                           .filter = COG_GFX_FILTER_NEAREST,
                                                                           .page_size = 64,
                                                                       });
    uint8_t pixels[16 * 16][4];
    for (uint32_t i = 0; i < width * height; i++) memcpy(pixels[i], (uint8_t[4]){255, 0, 0, 255}, 4);
    return gfx_api->atlas_insert(core_api->new_resource_id(), atlas, (cog_bytes){pixels, width * height * 4},
                                 (cog_size){width, height}, &(cog_gfx_sprite_desc){});
}

static void check_color(cog_color expected, cog_color actual) {
    CHECK_EQ_UINT(expected.r, actual.r);
    CHECK_EQ_UINT(expected.g, actual.g);
    CHECK_EQ_UINT(expected.b, actual.b);
    CHECK_EQ_UINT(expected.a, actual.a);
}

// The colour of entity's derived cog_sprite, {1, 2, 3, 4}, which no test expects, where it has none.
static cog_color shown_color(cog_entity entity) {
    const cog_sprite *derived = ecs_api->entity_read(scene_world, entity, scene_api->sprite_component());
    return derived ? derived->color : (cog_color){1, 2, 3, 4};
}

// Steps until cog:sprites/white and the sprite shader are ready, so the panels draw.
static bool settle_white(void) {
    return step_until_sprite_ready(gfx_api->sprite_get("cog:sprites/white"));
}

// The version of component in entity's chunk, read through ecs's readers, the world's pending stamps landed.
static uint64_t version_of(cog_entity entity, cog_component component) {
    const cog_record *record = cog_world_record(ecs_api->world_head(scene_world, "test"), entity);
    return cog_table_find(record->table, component) == UINT32_MAX ? UINT64_MAX : cog_record_version(record, component);
}

// One colour for each state a test gives a look, and the elements' own.
static const cog_color own = {200, 200, 200, 255}, disabled_color = {10, 0, 0, 255}, active_color = {20, 0, 0, 255},
                       focused_color = {30, 0, 0, 255}, hovered_color = {40, 0, 0, 255},
                       pressed_color = {50, 0, 0, 255}, editing_color = {60, 0, 0, 255},
                       selected_color = {70, 0, 0, 255}, poisoned_color = {80, 0, 0, 255};

// The game's own states the tests stand for, Go's stateFlagSelected and stateFlagPoisoned.
enum { SELECTED = COG_UI_GAME_STATE, POISONED = COG_UI_GAME_STATE << 1 };

// Looks for active, hovered, the game's selected and disabled.
static const cog_ui_looks some_looks = {{{COG_UI_ACTIVE, active_color},
                                         {COG_UI_HOVERED, hovered_color},
                                         {SELECTED, selected_color},
                                         {COG_UI_DISABLED, disabled_color}}};

// ---- an element is in its own states, ui's and its parent's, through an element showing nothing, and a root in none
// of another's
// Go's TestStateChangesThoseTheParentIsInForEverythingInside, TestAnInheritedStateChoosesAChildsParams and
// TestARootOfAnotherAddInheritsNothing: cog's states are only added, never taken away from what the parent is in, so
// Go's elements that removed states are left out, and its hovered is ui's cog_ui_state.

static void inheriting_states(void) {
    make_ui();
    cog_entity root = make_root();
    cog_ui_element shape = panel(0, 0, 100, 100, own);
    shape.states = COG_UI_ACTIVE;
    cog_entity parent = element_with_looks(root, shape, some_looks);
    set_ui_states(parent, COG_UI_HOVERED);
    cog_entity as_parent = element_with_looks(parent, panel(0, 0, 10, 10, own), some_looks);
    shape = panel(20, 0, 10, 10, own);
    shape.states = SELECTED;
    cog_entity changed = element_with_looks(parent, shape, some_looks);
    // With nothing to show, an element hands its states on.
    cog_entity bare = element(changed, (cog_ui_element){.width = 10, .height = 10});
    cog_entity deep = element_with_looks(bare, panel(0, 0, 5, 5, own), some_looks);
    // A second root, whose states are none of the first's.
    shape = panel(0, 0, 10, 10, own);
    shape.states = ~0u;
    cog_entity first = element_with_looks(scene_camera, shape, some_looks);
    cog_entity second = element_with_looks(scene_camera, panel(0, 0, 10, 10, own), some_looks);
    CHECK(settle_white());
    check_color(hovered_color, shown_color(parent));
    check_color(hovered_color, shown_color(as_parent));
    check_color(selected_color, shown_color(changed));
    check_color(selected_color, shown_color(deep));
    check_color(selected_color, shown_color(first));
    check_color(own, shown_color(second));
}

BODY(inheriting_states)

TEST_CHILD(ui_inherits_states) {
    test_compose_headless();
    run_offscreen(body_inheriting_states);
}

TEST(ui_puts_an_element_in_its_own_states_ui_states_and_its_parents) {
    struct test_child child;
    SPAWN(ui_inherits_states, &child);
    check_child(&child);
}

// ---- states found anew at each update, and a floating element in none of its anchor's
// Go's TestLayingOutAgainFindsTheStatesAnew, with ui's hovered added to the parent where Go added pressed, and
// TestAFloatingElementTakesNoneOfItsAnchorsStates.

static void finding_states_anew(void) {
    make_ui();
    cog_entity root = make_root();
    cog_ui_element shape = panel(0, 0, 100, 100, own);
    shape.states = COG_UI_ACTIVE;
    cog_entity parent = element_with_looks(root, shape, some_looks);
    cog_entity child = element_with_looks(parent, panel(0, 0, 10, 10, own), some_looks);
    CHECK(settle_white());
    check_color(active_color, shown_color(parent));
    check_color(active_color, shown_color(child));
    set_ui_states(parent, COG_UI_HOVERED);
    CHECK(platform_api->test_step());
    check_color(hovered_color, shown_color(parent));
    check_color(hovered_color, shown_color(child));
    // Its own states gone, the parent's go from the child too.
    set_ui_states(parent, 0);
    element_of(parent)->states = 0;
    CHECK(platform_api->test_step());
    check_color(own, shown_color(child));

    // The anchor in disabled, hovered and selected; the floating element in its own active, and what is inside it too.
    shape = panel(200, 0, 50, 50, own);
    shape.states = COG_UI_DISABLED | SELECTED;
    cog_entity anchor = element_with_looks(root, shape, some_looks);
    set_ui_states(anchor, COG_UI_HOVERED);
    shape = panel(0, 0, 20, 20, own);
    shape.flags |= COG_UI_FLOATING;
    shape.states = COG_UI_ACTIVE;
    cog_entity floating = element_with_looks(anchor, shape, some_looks);
    cog_entity inside = element_with_looks(floating, panel(0, 0, 5, 5, own), some_looks);
    CHECK(platform_api->test_step());
    check_color(selected_color, shown_color(anchor));
    check_color(active_color, shown_color(floating));
    check_color(active_color, shown_color(inside));
}

BODY(finding_states_anew)

TEST_CHILD(ui_finds_states_anew) {
    test_compose_headless();
    run_offscreen(body_finding_states_anew);
}

TEST(ui_finds_states_anew_each_update_and_a_floating_element_takes_none_of_its_anchors) {
    struct test_child child;
    SPAWN(ui_finds_states_anew, &child);
    check_child(&child);
}

// ---- the highest state with a look wins, of several looks for one the last, one look serving several, and a state
// with none passed over
// Go's TestTheHighestStateWithParamsIsDrawn, in two rounds of four since cog_ui_looks holds four entries,
// TestAStateWithNoParamsIsPassedOver, TestParamsGivenForSeveralStatesAreForEachOfThem and
// TestOfTheParamsGivenForOneStateTheLastAreDrawn.

typedef struct rising {
    uint32_t state;
    cog_color color;
} rising;

static const rising risings[] = {
    {COG_UI_DISABLED, disabled_color}, {COG_UI_ACTIVE, active_color}, {COG_UI_FOCUSED, focused_color},
    {COG_UI_HOVERED, hovered_color},   {COG_UI_PRESSED, pressed_color}, {COG_UI_EDITING, editing_color},
    {SELECTED, selected_color},        {POISONED, poisoned_color},
};

// An element in states, the game's in its element and ui's in cog_ui_state, with looks, at x.
static cog_entity in_states(cog_entity root, float x, uint32_t states, cog_ui_looks looks) {
    const uint32_t of_ui = COG_UI_FOCUSED | COG_UI_HOVERED | COG_UI_PRESSED | COG_UI_EDITING;
    cog_ui_element shape = panel(x, 0, 10, 10, own);
    shape.states = states & ~of_ui;
    cog_entity entity = element_with_looks(root, shape, looks);
    if (states & of_ui) set_ui_states(entity, states & of_ui);
    return entity;
}

static void choosing_looks(void) {
    make_ui();
    cog_entity root = make_root();
    CHECK(settle_white());
    for (uint32_t round = 0; round < 2; round++) {
        cog_ui_looks looks = {};
        for (uint32_t i = 0; i < 4; i++)
            looks.looks[i] = (cog_ui_look){risings[round * 4 + i].state, risings[round * 4 + i].color};
        // In every state up to each, which is the highest, and so wins.
        cog_entity entities[4];
        uint32_t states = 0;
        for (uint32_t i = 0; i < round * 4; i++) states |= risings[i].state;
        for (uint32_t i = 0; i < 4; i++) {
            states |= risings[round * 4 + i].state;
            entities[i] = in_states(root, (float)(round * 4 + i) * 12, states, looks);
        }
        CHECK(platform_api->test_step());
        for (uint32_t i = 0; i < 4; i++) check_color(risings[round * 4 + i].color, shown_color(entities[i]));
    }

    // With a look for hovered alone, pressed is passed over.
    const cog_ui_looks hovered = {{{COG_UI_HOVERED, hovered_color}}};
    cog_entity pressed = in_states(root, 100, COG_UI_PRESSED, hovered);
    cog_entity pressed_hovered = in_states(root, 112, COG_UI_PRESSED | COG_UI_HOVERED | COG_UI_DISABLED, hovered);
    // One look for disabled and hovered serves each.
    const cog_ui_looks shared = {{{SELECTED, selected_color},
                                  {COG_UI_DISABLED | COG_UI_HOVERED, hovered_color},
                                  {COG_UI_PRESSED, pressed_color}}};
    cog_entity shared_disabled = in_states(root, 124, COG_UI_DISABLED, shared);
    cog_entity shared_hovered = in_states(root, 136, COG_UI_HOVERED, shared);
    cog_entity shared_pressed = in_states(root, 148, COG_UI_DISABLED | COG_UI_HOVERED | COG_UI_PRESSED, shared);
    cog_entity shared_selected = in_states(root, 160, COG_UI_PRESSED | SELECTED, shared);
    // Only a state it is in counts, not the highest a look was given for.
    const cog_ui_looks lower_higher = {
        {{COG_UI_DISABLED | COG_UI_EDITING, disabled_color}, {COG_UI_ACTIVE, active_color}}};
    cog_entity higher = in_states(root, 172, COG_UI_DISABLED | COG_UI_ACTIVE, lower_higher);
    // Of two looks for one state, the last.
    const cog_ui_looks twice = {{{COG_UI_HOVERED, hovered_color}, {COG_UI_HOVERED, pressed_color}}};
    cog_entity last = in_states(root, 184, COG_UI_HOVERED, twice);
    CHECK(platform_api->test_step());
    check_color(own, shown_color(pressed));
    check_color(hovered_color, shown_color(pressed_hovered));
    check_color(hovered_color, shown_color(shared_disabled));
    check_color(hovered_color, shown_color(shared_hovered));
    check_color(pressed_color, shown_color(shared_pressed));
    check_color(selected_color, shown_color(shared_selected));
    check_color(active_color, shown_color(higher));
    check_color(pressed_color, shown_color(last));
}

BODY(choosing_looks)

TEST_CHILD(ui_chooses_looks) {
    test_compose_headless();
    run_offscreen(body_choosing_looks);
}

TEST(ui_draws_the_look_of_the_highest_state_an_element_is_in_with_one) {
    struct test_child child;
    SPAWN(ui_chooses_looks, &child);
    check_child(&child);
}

// ---- a look replaces the sprite and the colour ui derives, 0 keeping the element's own, and changes no size
// Go's TestAStatesParamsReplaceAllOfTheVisualsOwn and TestNoStateChangesASize, with an element sized by its sprite and
// one keeping its sprite's ratio in place of Go's nine-slice and glyph: in cog a look is a sprite and a colour, each 0
// keeping the element's own, and a look's sprite on a text does nothing while its colour applies.

static void replacing_with_looks(void) {
    make_ui();
    cog_entity root = make_root();
    cog_gfx_sprite small = test_sprite(4, 4), large = test_sprite(8, 8), wide = test_sprite(8, 4);
    cog_ui_element shape = {.sprite = small, .color = own, .width = 4, .height = 4, .states = COG_UI_ACTIVE};
    const cog_ui_looks whole = {{{COG_UI_ACTIVE, active_color, large}}};
    cog_entity replaced = element_with_looks(root, shape, whole);
    const cog_ui_looks sprite_alone = {{{COG_UI_ACTIVE, {}, large}}};
    cog_entity sprite_only = element_with_looks(root, shape, sprite_alone);
    const cog_ui_looks color_alone = {{{COG_UI_ACTIVE, active_color}}};
    cog_entity color_only = element_with_looks(root, shape, color_alone);
    // Sized by its sprite, an element is as large as its own, and keeps its own sprite's ratio.
    cog_entity sized = element_with_looks(
        root, (cog_ui_element){.sprite = small, .flags = COG_UI_AUTO_SIZE, .states = COG_UI_ACTIVE}, whole);
    const cog_ui_looks wider = {{{COG_UI_ACTIVE, {}, wide}}};
    cog_entity ratio = element_with_looks(
        root, (cog_ui_element){.sprite = small, .height = 12, .flags = COG_UI_AUTO_WIDTH, .states = COG_UI_ACTIVE},
        wider);
    // A colour panel's white sprite is replaced too.
    cog_ui_element colored = panel(100, 0, 20, 20, own);
    colored.states = COG_UI_ACTIVE;
    cog_entity panel_replaced = element_with_looks(root, colored, whole);
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), "Text",
                                             &(cog_gfx_text_style){.size = 20});
    cog_entity label = element_with_looks(
        root, (cog_ui_element){.text = text, .flags = COG_UI_AUTO_SIZE, .states = COG_UI_ACTIVE}, whole);
    CHECK(step_until_sprite_ready(large));
    CHECK(step_until_sprite_ready(wide));
    CHECK(step_until_sprite_ready(small));
    const cog_sprite *derived = ecs_api->entity_read(scene_world, replaced, scene_api->sprite_component());
    CHECK(derived);
    CHECK_EQ_UINT(large.id, derived->sprite.id);
    check_color(active_color, derived->color);
    // The size is the element's own, stretched over its box, never the look's sprite's 8 by 8.
    const cog_ui_box *box = ecs_api->entity_read(scene_world, replaced, ui_api->box_component());
    CHECK_EQ_FLOAT(4, box->rect.w, 0);
    CHECK_EQ_FLOAT(4, box->rect.h, 0);
    CHECK_EQ_FLOAT(4, derived->size.x, 0);
    box = ecs_api->entity_read(scene_world, sized, ui_api->box_component());
    CHECK_EQ_FLOAT(4, box->rect.w, 0);
    CHECK_EQ_FLOAT(4, box->rect.h, 0);
    derived = ecs_api->entity_read(scene_world, sized, scene_api->sprite_component());
    CHECK_EQ_UINT(large.id, derived->sprite.id);
    box = ecs_api->entity_read(scene_world, ratio, ui_api->box_component());
    CHECK_EQ_FLOAT(12, box->rect.w, 0);
    CHECK_EQ_FLOAT(12, box->rect.h, 0);
    derived = ecs_api->entity_read(scene_world, ratio, scene_api->sprite_component());
    CHECK_EQ_UINT(wide.id, derived->sprite.id);
    derived = ecs_api->entity_read(scene_world, sprite_only, scene_api->sprite_component());
    CHECK_EQ_UINT(large.id, derived->sprite.id);
    check_color(own, derived->color);
    derived = ecs_api->entity_read(scene_world, color_only, scene_api->sprite_component());
    CHECK_EQ_UINT(small.id, derived->sprite.id);
    check_color(active_color, derived->color);
    derived = ecs_api->entity_read(scene_world, panel_replaced, scene_api->sprite_component());
    CHECK_EQ_UINT(large.id, derived->sprite.id);
    CHECK_EQ_FLOAT(20, derived->size.x, 0);
    const cog_text *shown_text = ecs_api->entity_read(scene_world, label, scene_api->text_component());
    CHECK(shown_text);
    CHECK_EQ_UINT(text.id, shown_text->text.id);
    check_color(active_color, shown_text->color);
    CHECK(!ecs_api->entity_read(scene_world, label, scene_api->sprite_component()));
    gfx_api->text_destroy(text);
}

BODY(replacing_with_looks)

TEST_CHILD(ui_replaces_with_looks) {
    test_compose_headless();
    run_offscreen(body_replacing_with_looks);
}

TEST(ui_replaces_the_sprite_and_colour_it_derives_with_a_looks_and_keeps_the_size) {
    struct test_child child;
    SPAWN(ui_replaces_with_looks, &child);
    check_child(&child);
}

// ---- a material on a window is every sprite's inside, the value set on the window reaching them; a text material
// its texts alone; both taken away again, and from an element removed

// A fade, a custom sprite material whose instance component darkens what it draws by amount.
typedef struct fade_fields {
    float amount;
} fade_fields;

static const char fade_wgsl[] =
    "#include cog:wgsl/scene\n"
    "#include cog:wgsl/sprite\n"
    "struct Fade { amount: f32 }\n"
    "@group(0) @binding(2) var<storage> instances: array<Fade>;\n"
    "struct Fragment {\n"
    "    @builtin(position) position: vec4f,\n"
    "    @location(0) uv: vec2f,\n"
    "    @location(1) @interpolate(flat) instance: u32,\n"
    "}\n"
    "@vertex fn vs_color(@builtin(instance_index) instance: u32, @location(0) position: vec3f,\n"
    "                    @location(2) uv: vec2f) -> Fragment {\n"
    "    let at = cog_sprite_position(instance, position);\n"
    "    return Fragment(scene.projection * scene.view * cog_world(instance) * vec4f(at, 1.0), uv, instance);\n"
    "}\n"
    "@fragment fn fs_color(in: Fragment) -> @location(0) vec4f {\n"
    "    let color = cog_sprite_sample(in.instance, in.uv) * cog_sprite_color(cog_sprite(in.instance));\n"
    "    return vec4f(color.rgb * instances[cog_slot(in.instance)].amount, color.a);\n"
    "}\n";

static cog_component fade_component;
static cog_material fade, text_fade;
static cog_entity window, inner, row, deep, label;
static const fade_fields half = {0.5f};

static void make_faded_window(void) {
    make_ui();
    cog_entity root = make_root();
    fade_component = ecs_api->component_register("fade", sizeof(fade_fields));
    cog_gfx_shader fade_shader = gfx_api->shader_create(core_api->new_resource_id(), fade_wgsl, nullptr, 0);
    fade = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){
        .shader = fade_shader,
        .blend = COG_GFX_BLEND_ALPHA, .no_depth_write = true, .instance_component = fade_component});
    text_fade = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){
        .shader = gfx_api->shader_get("cog:shaders/text"), .blend = COG_GFX_BLEND_ALPHA, .no_depth_write = true});
    const cog_color red = {255, 0, 0, 255};
    cog_ui_element shape = panel(10, 10, 300, 100, red);
    shape.material = fade;
    window = node_with(root, (const cog_component[]){ui_api->element_component(), fade_component},
                       (const void *const[]){&shape, &half}, 2);
    inner = element(window, panel(20, 20, 50, 50, red));
    row = element(window, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP,
                                           .edges = {100, 0, 0, 0},
                                           .width = 100,
                                           .height = 100});
    deep = element(row, panel(20, 20, 50, 50, red));
    shape = panel(200, 20, 0, 0, (cog_color){});
    shape.flags |= COG_UI_AUTO_SIZE;
    shape.text = gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), "Label",
                                      &(cog_gfx_text_style){.size = 20});
    label = element(window, shape);
    CHECK(step_until_sprite_ready(gfx_api->sprite_get("cog:sprites/white")));
    CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/text")));
    CHECK(step_until_shader_ready(fade_shader));
}

// Both the window's materials set to 0, and its value back to a half.
static void take_materials_away(void) {
    put(scene_world, window, fade_component, &half);
    element_of(window)->material = (cog_material){};
    element_of(window)->text_material = (cog_material){};
}

static void fading_a_window(void) {
    make_faded_window();
    // Each sprite inside draws with the window's material and its value; the row shows nothing and gets none.
    const cog_entity sprites[] = {window, inner, deep};
    for (int i = 0; i < 3; i++) {
        const cog_material *material = ecs_api->entity_read(scene_world, sprites[i], scene_api->material_component());
        CHECK(material);
        CHECK_EQ_UINT(fade.id, material->id);
        const fade_fields *fields = ecs_api->entity_read(scene_world, sprites[i], fade_component);
        CHECK(fields);
        CHECK_EQ_FLOAT(0.5f, fields->amount, 0);
    }
    CHECK(!ecs_api->entity_read(scene_world, row, scene_api->material_component()));
    CHECK(!ecs_api->entity_read(scene_world, row, fade_component));
    // A material for sprites is none of a text's.
    const cog_material *label_material = ecs_api->entity_read(scene_world, label, scene_api->material_component());
    CHECK(!label_material || label_material->id != fade.id);
    CHECK(!ecs_api->entity_read(scene_world, label, fade_component));

    // ui tells what it gave: the materials and the copies of the window's value, and not that value, the game's.
    for (int i = 0; i < 3; i++) {
        CHECK(ecs_api->component_is_derived(scene_world, sprites[i], scene_api->material_component()));
        CHECK_EQ_INT(i > 0, ecs_api->component_is_derived(scene_world, sprites[i], fade_component));
    }
    CHECK(ecs_api->component_is_derived(scene_world, label, scene_api->text_component()));

    // The value set on the window reaches them all.
    put(scene_world, window, fade_component, &(fade_fields){1});
    CHECK(platform_api->test_step());
    for (int i = 0; i < 3; i++)
        CHECK_EQ_FLOAT(1, ((const fade_fields *)ecs_api->entity_read(scene_world, sprites[i], fade_component))->amount, 0);

    // A text material reaches the texts inside alone.
    element_of(window)->text_material = text_fade;
    CHECK(platform_api->test_step());
    label_material = ecs_api->entity_read(scene_world, label, scene_api->material_component());
    CHECK(label_material);
    CHECK_EQ_UINT(text_fade.id, label_material->id);
    CHECK_EQ_UINT(fade.id, ((const cog_material *)ecs_api->entity_read(scene_world, inner, scene_api->material_component()))->id);

    // Removing the element takes away what ui derived on it.
    put(scene_world, deep, ui_api->state_component(), &(cog_ui_state){COG_UI_HOVERED});
    put(scene_world, deep, ui_api->element_component(), nullptr);
    CHECK(platform_api->test_step());
    CHECK(!ecs_api->entity_read(scene_world, deep, fade_component));
    CHECK(!ecs_api->entity_read(scene_world, deep, ui_api->state_component()));
    const cog_material *deep_material = ecs_api->entity_read(scene_world, deep, scene_api->material_component());
    CHECK(!deep_material || deep_material->id != fade.id);

    // Both taken away, the sprites have scene's own material again, and their copies are gone.
    take_materials_away();
    CHECK(platform_api->test_step());
    CHECK(!ecs_api->entity_read(scene_world, inner, fade_component));
    const cog_material *inner_material = ecs_api->entity_read(scene_world, inner, scene_api->material_component());
    CHECK(inner_material && inner_material->id != fade.id);
    label_material = ecs_api->entity_read(scene_world, label, scene_api->material_component());
    CHECK(label_material && label_material->id != text_fade.id);
    gfx_api->text_destroy(element_of(label)->text);
}

BODY(fading_a_window)

TEST_CHILD(ui_fades_a_window) {
    test_compose_headless();
    run_offscreen(body_fading_a_window);
}

TEST(ui_gives_every_sprite_inside_a_window_its_material_and_the_value_set_on_it) {
    struct test_child child;
    SPAWN(ui_fades_a_window, &child);
    check_child(&child);
}

// ---- a still screen with states, looks and materials stamps nothing and allocates nothing

static void staying_still(void) {
    make_ui();
    cog_entity root = make_root();
    fade_component = ecs_api->component_register("still_fade", sizeof(fade_fields));
    fade = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){
        .shader = gfx_api->shader_get("cog:shaders/sprite"), .blend = COG_GFX_BLEND_ALPHA, .no_depth_write = true,
        .instance_component = fade_component});
    cog_ui_element shape = panel(0, 0, 100, 100, own);
    shape.states = COG_UI_DISABLED;
    shape.material = fade;
    window = node_with(root, (const cog_component[]){ui_api->element_component(), fade_component},
                       (const void *const[]){&shape, &half}, 2);
    cog_entity child = element_with_looks(window, panel(0, 0, 10, 10, own), some_looks);
    set_ui_states(child, COG_UI_HOVERED);
    CHECK(step_until_sprite_ready(gfx_api->sprite_get("cog:sprites/white")));
    CHECK(platform_api->test_step());
    check_color(hovered_color, shown_color(child));
    const cog_component components[] = {scene_api->sprite_component(), scene_api->material_component(), fade_component,
                                        ui_api->state_component()};
    uint64_t versions[4];
    for (int i = 0; i < 4; i++) versions[i] = version_of(child, components[i]);
    uint64_t allocated = ui_allocations();
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    for (int i = 0; i < 4; i++) CHECK_EQ_UINT(versions[i], version_of(child, components[i]));
    CHECK_EQ_UINT(allocated, ui_allocations());
}

BODY(staying_still)

TEST_CHILD(ui_stays_still_in_states) {
    test_compose_headless();
    run_offscreen(body_staying_still);
}

TEST(ui_update_of_a_still_screen_in_states_and_under_a_material_stamps_nothing) {
    struct test_child child;
    SPAWN(ui_stays_still_in_states, &child);
    check_child(&child);
}

// ---- the same drawn, on builtin gfx's device

#include "scene/builtin/offscreen.h"

// ---- a disabled parent's children draw their disabled looks

static void disabling_a_parent(void) {
    make_ui();
    cog_entity root = make_root();
    cog_entity window = element(root, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP,
                                                       .edges = {10, 10, 0, 0},
                                                       .width = 300,
                                                       .height = 100,
                                                       .states = COG_UI_DISABLED});
    const cog_color red = {255, 0, 0, 255}, green = {0, 255, 0, 255};
    const cog_ui_looks disabled = {{{COG_UI_DISABLED, green}}};
    element_with_looks(window, panel(0, 0, 50, 50, red), disabled);
    cog_entity row = element(window, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP,
                                                      .edges = {100, 0, 0, 0},
                                                      .width = 100,
                                                      .height = 100});
    element_with_looks(row, panel(0, 0, 50, 50, red), disabled);
    CHECK(settle_white());
    CHECK(start_probing());
    PROBE({30, 30, GREEN}, {130, 30, GREEN}, {5, 5, BLACK});
    element_of(window)->states = 0;
    PROBE({30, 30, RED}, {130, 30, RED}, {5, 5, BLACK});
}

BODY(disabling_a_parent)

TEST_CHILD(ui_disables_a_parent) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_disabling_a_parent);
}

TEST(ui_draws_a_disabled_parents_children_in_their_disabled_looks) {
    struct test_child child;
    SPAWN_DRAWN(ui_disables_a_parent, &child);
    check_child(&child);
}

// ---- a window's material and its value draw every sprite inside

static void reading_a_faded_window(void) {
    make_faded_window();
    CHECK(start_probing());
    uint8_t half_red = srgb_byte(0.5);
    PROBE({15, 15, {0, 0, half_red, 255}, 2}, {50, 50, {0, 0, half_red, 255}, 2},
          {150, 50, {0, 0, half_red, 255}, 2}, {5, 5, BLACK});
    put(scene_world, window, fade_component, &(fade_fields){1});
    PROBE({15, 15, RED}, {50, 50, RED}, {150, 50, RED});
    // With scene's own material again, at full red.
    take_materials_away();
    PROBE({15, 15, RED}, {50, 50, RED}, {5, 5, BLACK});
    gfx_api->text_destroy(element_of(label)->text);
}

BODY(reading_a_faded_window)

TEST_CHILD(ui_reads_a_faded_window) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_reading_a_faded_window);
}

TEST(ui_draws_every_sprite_inside_a_window_with_its_material_and_the_value_set_on_it) {
    struct test_child child;
    SPAWN_DRAWN(ui_reads_a_faded_window, &child);
    check_child(&child);
}
