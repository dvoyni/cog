// An entity drawn several times in a view (api.md, scene; architecture.md, Scene, scene's hooks), by a subscriber of
// COG_SCENE_DRAW_HOOK of the test's own, each in a child stepping an offscreen cog_test_run: by pixels, in two cameras'
// views, each drawing where its number says, in one draw for one mesh and one material, with an entity's tint, layers,
// order and visibility, or not at all, beside a bent mesh and a sprite; with bindings and flags of its own, in as many
// draws as those take, between sprites and texts, and left out where its shader takes none; and on headless, an entity
// of a box alone, which only a subscriber has drawn and no ray hits, what counts as drawn, and what
// scene_api->drawing_add refuses.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "metrics.h"
#include "scene/entities.h"
#include "run.h"
#include "test.h"

#include "offscreen.h"

#include <stdlib.h>

// What the subscriber gives an entity in the frame's view numbered view, counted from 0.
typedef struct given {
    cog_entity entity;
    uint32_t view, count;
    uint32_t numbers[3];
    cog_mesh mesh;
} given;

static given givens[16];
static uint32_t given_count, view_count;

static void give(given g) {
    givens[given_count++] = g;
}

// The entity whose mesh the subscriber bends, 20 pixels right.
static cog_entity bent;

static void draw_givens(void *, void *data) {
    const cog_scene_draw_data *draw = data;
    for (uint32_t i = 0; i < draw->entity_count; i++) {
        if (cog_entity_equal(draw->entities[i], bent) && !draw->first_joints[i]) {
            cog_joint_matrix *joint = scene_api->joint_matrices_add(draw->scene, 1, &draw->first_joints[i]);
            *joint = (cog_joint_matrix){{{1, 0, 0, 1}, {0, 1, 0, 0}, {0, 0, 1, 0}}};
        }
        for (const given *g = givens; g < givens + given_count; g++) {
            if (g->view != view_count || !cog_entity_equal(draw->entities[i], g->entity)) continue;
            uint32_t *numbers = scene_api->drawing_add(draw->scene, &(cog_scene_drawing){i, g->mesh, g->count});
            CHECK(!numbers == !g->count);
            if (numbers) memcpy(numbers, g->numbers, g->count * sizeof *numbers);
        }
    }
    view_count++;
}

static uint32_t find_place(const cog_scene_draw_data *draw, cog_entity entity) {
    uint32_t i = 0;
    while (i < draw->entity_count && !cog_entity_equal(draw->entities[i], entity)) i++;
    return i;
}

// ---- by pixels

// A 20 by 20 square as far right of its entity as its number says, less 160, in its entity's tint.
static const char numbered_wgsl[] =
    "#include cog:wgsl/scene\n"
    "struct Out { @builtin(position) position: vec4f, @location(0) color: vec4f }\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> Out {\n"
    "    let at = cog_world(i) * vec4f(p, 1.0) + vec4f(f32(cog_number_get(i)) - 160.0, 0.0, 0.0, 0.0);\n"
    "    return Out(scene.projection * scene.view * at, cog_tint_get(i));\n"
    "}\n"
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f { return in.color; }\n";

// The number that draws at x.
#define NUMBER(x) ((x) + 160)

// The target pixels of world position x, y in the left camera's view and in the right one's.
#define LEFT(x, y) AT((x) - 160, y)
#define RIGHT(x, y) AT((x) + 160, y)

// A square of one joint, 1 across.
static cog_mesh make_jointed_square(void) {
    struct {
        float position[3];
        uint8_t joints[4], weights[4];
    } vertices[4];
    for (int i = 0; i < 4; i++)
        vertices[i] = (typeof(vertices[0])){{i % 3 ? 0.5f : -0.5f, i < 2 ? -0.5f : 0.5f, 0}, {}, {255}};
    static const uint32_t indices[6] = {0, 1, 2, 0, 2, 3};
    return scene_api->mesh_create(core_api->new_resource_id(),
                                  (cog_mesh_layout){{[0] = COG_GFX_VERTEX_FLOAT32X3, [5] = COG_GFX_VERTEX_UINT8X4,
                                                     [6] = COG_GFX_VERTEX_UNORM8X4}},
                                  COG_BYTES(vertices), COG_BYTES(indices));
}

// An entity 20 across at x, y drawing mesh, or for {0} of a box alone as wide as a view, with material.
static cog_entity draw_at(cog_mesh mesh, float x, float y, cog_material material) {
    const cog_transform transform = {{x, y, 0}, cog_quat_identity(), {20, 20, 1}};
    const cog_local_bounds box = {{{-8, -0.5f, 0}, {8, 0.5f, 0}}};
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->material_component(),
                                               mesh.id ? scene_api->mesh_component()
                                                       : scene_api->local_bounds_component()},
                       (const void *const[]){&transform, &material, mesh.id ? (const void *)&mesh : &box}, 3);
}

static void set_tint(cog_entity entity, cog_color color) {
    put(scene_world, entity, scene_api->tint_component(), &(cog_tint){color});
}

static void render_views(void *, cog_gfx_texture target) {
    view_count = 0;
    render_scene(nullptr, target);
}

// Checks that the frame's camera numbered view made so many draws of material, of so many instances in all.
static void check_draws(uint32_t view, cog_material material, uint32_t draws, uint32_t instances) {
    const scene_inspected_pass *passes = passes_drawn(view_count);
    CHECK(passes);
    uint32_t made = 0, drawn = 0;
    for (uint32_t i = 0; i < passes[view].draw_count; i++) {
        if (passes[view].draws[i].material.id != material.id) continue;
        made++;
        drawn += passes[view].draws[i].instance_count;
    }
    CHECK_EQ_UINT(draws, made);
    CHECK_EQ_UINT(instances, drawn);
}

// One blended writes no depth, so that what is drawn after it at its depth lies over it.
static cog_material make_material(cog_gfx_shader shader, cog_gfx_blend blend) {
    return scene_api->material_create(core_api->new_resource_id(),
                                      &(cog_material_desc){.shader = shader, .blend = blend,
                                                           .no_depth_write = blend != COG_GFX_BLEND_NONE});
}

static void drawing(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    // Two cameras side by side, the right one's showing layer 2 too.
    cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .viewport = {0, 0, 0.5f, 1},
                         .clear_color = {0, 0, 0, 255}};
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
    camera.viewport.x = 0.5f, camera.layers = 3, camera.order = 1;
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                (const void *const[]){&(cog_transform){{0, 0, 0}, cog_quat_identity(), {1, 1, 1}}, &camera}, 2);

    const cog_color red = {255, 0, 0, 255}, green = {0, 255, 0, 255}, blue = {0, 0, 255, 255};
    cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit"),
                   shader = gfx_api->shader_create(core_api->new_resource_id(), numbered_wgsl, nullptr, 0);
    cog_mesh quad = scene_api->mesh_get("cog:meshes/quad"), jointed = make_jointed_square();
    cog_material numbered = make_material(shader, COG_GFX_BLEND_NONE),
                 numbered_blended = make_material(shader, COG_GFX_BLEND_ALPHA),
                 plain = make_material(unlit, COG_GFX_BLEND_NONE), blended = make_material(unlit, COG_GFX_BLEND_ALPHA);

    // A mesh, red, three times on the left and once on the right; an entity of a box alone, of layer 2, twice there, in
    // the same draw; and one hidden.
    cog_entity mesh = draw_at(quad, 0, 80, numbered), box = draw_at((cog_mesh){}, 0, 40, numbered),
               hidden = draw_at((cog_mesh){}, 0, 0, numbered);
    set_tint(mesh, red);
    put(scene_world, box, scene_api->visibility_component(), &(cog_visibility){true, 2});
    put(scene_world, hidden, scene_api->visibility_component(), &(cog_visibility){false, 1});
    give((given){mesh, 0, 3, {NUMBER(-100), NUMBER(0), NUMBER(100)}});
    give((given){mesh, 1, 1, {NUMBER(50)}});
    give((given){box, 0, 1, {NUMBER(0)}, quad});
    // The second given takes the place of the first.
    give((given){box, 1, 1, {NUMBER(0)}, quad});
    give((given){box, 1, 2, {NUMBER(-100), NUMBER(100)}, quad});
    give((given){hidden, 0, 1, {NUMBER(0)}, quad});
    // One the left leaves out and the right draws as it is.
    give((given){draw_at(quad, 100, 0, plain), 0, 0});
    // A bent mesh, one of its look drawn by a number, which bends nothing, and a sprite.
    bent = draw_at(jointed, -100, -40, plain);
    cog_entity unbent = draw_at(jointed, 0, -40, plain);
    give((given){unbent, 0, 1, {1}});
    write_sprite_color(scene_world,
                       sprite_entity(scene_world, gfx_api->sprite_get("cog:sprites/white"), (cog_vec2){20, 20},
                                     100, -40),
                       blue);
    // Blended, by order: over the first of two others, and under the second.
    cog_entity under = draw_at(quad, -100, -80, blended), over = draw_at(quad, 100, -80, blended),
               between = draw_at(quad, 0, -80, numbered_blended);
    set_tint(under, red);
    set_draw_order(under, 1);
    set_tint(between, green);
    set_draw_order(between, 2);
    set_tint(over, blue);
    set_draw_order(over, 3);
    give((given){between, 0, 2, {NUMBER(-100), NUMBER(100)}});

    CHECK(settle_shader(shader) && settle_shader(unlit) && settle_shader(gfx_api->shader_get("cog:shaders/sprite")));
    scene_inspect(true);
#define DRAWN_IN_TWO_VIEWS                                                                                             \
    {LEFT(-100, 80), RED}, {LEFT(0, 80), RED}, {LEFT(100, 80), RED}, {LEFT(50, 80), BLACK}, {RIGHT(50, 80), RED},      \
        {RIGHT(0, 80), BLACK}, {LEFT(0, 40), BLACK}, {RIGHT(0, 40), BLACK}, {RIGHT(-100, 40), WHITE},                  \
        {RIGHT(100, 40), WHITE}, {LEFT(0, 0), BLACK}, {LEFT(100, 0), BLACK}, {RIGHT(100, 0), WHITE},                   \
        {LEFT(-100, -40), BLACK}, {LEFT(-80, -40), WHITE}, {RIGHT(-80, -40), WHITE}, {LEFT(0, -40), WHITE},            \
        {RIGHT(0, -40), WHITE}, {LEFT(100, -40), BLUE}, {RIGHT(100, -40), BLUE}, {LEFT(-100, -80), GREEN},             \
        {LEFT(100, -80), BLUE}, {RIGHT(-100, -80), RED}
    PROBE(DRAWN_IN_TWO_VIEWS);
    check_draws(0, numbered, 1, 3);
    check_draws(1, numbered, 1, 3);
}

BODY(drawing)

TEST_CHILD(draws_by_number) {
    test_register_builtins();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, draw_givens, nullptr);
    test_get_apis();
    platform_api->on_render(render_views, nullptr);
    run_offscreen(body_drawing);
}

TEST(an_entity_is_drawn_in_each_view_as_often_as_a_subscriber_says_each_by_its_number_beside_bent_meshes_and_sprites) {
    struct test_child child;
    SPAWN(draws_by_number, &child);
    check_child(&child);
}

// ---- bindings and flags of an entity's own

// Its texture times its scale, plus what its buffer adds, and blue where it has holes.
static const char given_wgsl[] =
    "#include cog:wgsl/scene\n"
    "@group(3) @binding(0) var paint: texture_2d<f32>;\n"
    "@group(3) @binding(1) var<storage> added: array<vec4f>;\n"
    "@group(3) @binding(2) var<uniform> scale: vec4f;\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> @builtin(position) vec4f {\n"
    "    return scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0);\n"
    "}\n"
    "@fragment fn fs_color() -> @location(0) vec4f {\n"
    "    var color = textureLoad(paint, vec2u(0), 0) * scale + added[0];\n"
    "//#if HAS_HOLES\n"
    "    color.b = 1.0;\n"
    "//#endif\n"
    "    return color;\n"
    "}\n";

// An entity drawn once with what is its own.
typedef struct owning {
    cog_entity entity;
    cog_gfx_texture paint;
    cog_gfx_buffer added;
    cog_vec4 scale;
    const char *flags[3];
    uint32_t flag_count;
} owning;

static owning ownings[16];
static uint32_t owning_count;

static void own(owning o) {
    ownings[owning_count++] = o;
}

static void draw_ownings(void *, void *data) {
    const cog_scene_draw_data *draw = data;
    for (const owning *o = ownings; o < ownings + owning_count; o++) {
        const uint32_t place = find_place(draw, o->entity);
        if (place == draw->entity_count) continue; // before its material is ready
        // Copies, whose place is another entity's next, so that what is given is told apart by what it holds.
        const cog_vec4 scale = o->scale;
        const char *flags[3];
        memcpy(flags, o->flags, sizeof flags);
        const cog_gfx_bind bindings[] = {{.texture = o->paint}, {.buffer = o->added}, {.data = COG_BYTES(scale)}};
        const cog_scene_drawing drawing = {.entity = place, .count = 1, .bindings = bindings, .binding_count = 3,
                                           .flags = flags, .flag_count = o->flag_count};
        uint32_t *number = scene_api->drawing_add(draw->scene, &drawing);
        CHECK(number);
        *number = 0;
    }
    view_count++;
}

static cog_gfx_texture make_paint(cog_color color) {
    return gfx_api->texture_create(core_api->new_resource_id(),
                                   &(cog_gfx_texture_desc){.size = {1, 1}, .format = COG_GFX_FORMAT_RGBA8,
                                                           .data = COG_BYTES(color)});
}

static cog_gfx_buffer make_added(cog_vec4 color) {
    return gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_STORAGE, COG_BYTES(color));
}

static void owning_bindings(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    const cog_gfx_texture red = make_paint((cog_color){255, 0, 0, 255}), blue = make_paint((cog_color){0, 0, 255, 255});
    const cog_gfx_buffer nothing = make_added((cog_vec4){}), green = make_added((cog_vec4){0, 1, 0, 0});
    const cog_vec4 whole = {1, 1, 1, 1}, none = {0, 0, 0, 1};
    const cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), given_wgsl, nullptr, 0),
                         unlit = gfx_api->shader_get("cog:shaders/unlit");
    const cog_mesh quad = scene_api->mesh_get("cog:meshes/quad");
    const cog_material opaque = make_material(shader, COG_GFX_BLEND_NONE),
                       blended = make_material(shader, COG_GFX_BLEND_ALPHA),
                       plain = make_material(unlit, COG_GFX_BLEND_NONE);

    // Five draws: the three that are the same but for a flag their shader does not test, one for each of another
    // texture, buffer and data, and the two with holes.
    own((owning){draw_at(quad, -100, 80, opaque), red, nothing, whole});
    own((owning){draw_at(quad, -50, 80, opaque), blue, nothing, whole});
    own((owning){draw_at(quad, 0, 80, opaque), red, nothing, whole});
    own((owning){draw_at(quad, 50, 80, opaque), red, green, whole});
    own((owning){draw_at(quad, 100, 80, opaque), red, green, none});
    own((owning){draw_at(quad, -100, 40, opaque), red, nothing, whole, {"UNTESTED"}, 1});
    own((owning){draw_at(quad, -50, 40, opaque), red, nothing, whole, {"HAS_HOLES"}, 1});
    own((owning){draw_at(quad, 0, 40, opaque), red, nothing, whole, {"UNTESTED", "HAS_HOLES", "HAS_HOLES"}, 3});
    // Two whose shader declares nothing in group 3.
    own((owning){draw_at(quad, 50, 40, plain), red, nothing, whole});
    own((owning){draw_at(quad, 100, 40, plain), blue, nothing, whole});

    // Drawn by turns, by order: a text, one with its own, a sprite, another with its own, a text and a sprite.
    const cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    const cog_gfx_text_style style = {.size = 64};
    const cog_gfx_text dash = gfx_api->text_create(core_api->new_resource_id(), font, "-", &style);
    const cog_gfx_sprite white = gfx_api->sprite_get("cog:sprites/white");
    const cog_entity texts[] = {text_entity(scene_world, dash, (cog_color){0, 255, 0, 255}, -100, -40),
                                text_entity(scene_world, dash, (cog_color){0, 255, 0, 255}, 60, -40)};
    const cog_entity ordered[] = {texts[0],
                                  draw_at(quad, -60, -40, blended),
                                  sprite_entity(scene_world, white, (cog_vec2){20, 20}, -20, -40),
                                  draw_at(quad, 20, -40, blended),
                                  texts[1],
                                  sprite_entity(scene_world, white, (cog_vec2){20, 20}, 100, -40)};
    for (int32_t i = 0; i < 6; i++) set_draw_order(ordered[i], i + 1);
    own((owning){ordered[1], red, nothing, whole});
    own((owning){ordered[3], blue, nothing, whole});

    CHECK(settle_shader(shader) && settle_shader(unlit) && settle_shader(gfx_api->shader_get("cog:shaders/text")) &&
          settle_sprite(white));
    for (int i = 0; i < 2; i++)
        while (!mesh_of(scene_world, texts[i]).id) CHECK(platform_api->test_step());
    CHECK(platform_api->test_step() && settle_variants());
    cog_gfx_text_glyph glyph;
    CHECK_EQ_UINT(1, gfx_api->font_layout_text(font, "-", &style, &glyph, 1));
    const int32_t dash_x = (int32_t)(glyph.rect.x + glyph.rect.w / 2),
                  dash_y = (int32_t)(glyph.rect.y + glyph.rect.h / 2);
    scene_inspect(true);
#define DRAWN_WITH_ITS_OWN(first)                                                                                      \
    {AT(-100, 80), first}, {AT(-50, 80), BLUE}, {AT(0, 80), RED}, {AT(50, 80), YELLOW}, {AT(100, 80), GREEN},          \
        {AT(-100, 40), RED}, {AT(-50, 40), MAGENTA}, {AT(0, 40), MAGENTA}, {AT(50, 40), BLACK}, {AT(100, 40), BLACK},  \
        {AT(-100 + dash_x, -40 + dash_y), GREEN, 8}, {AT(-60, -40), RED}, {AT(-20, -40), WHITE}, {AT(20, -40), BLUE},  \
        {AT(60 + dash_x, -40 + dash_y), GREEN, 8}, {AT(100, -40), WHITE}
    PROBE(DRAWN_WITH_ITS_OWN(RED));
    check_draws(0, opaque, 5, 8);
    // What another frame gives is that frame's.
    ownings[0].paint = blue;
    PROBE(DRAWN_WITH_ITS_OWN(BLUE));
}

BODY(owning_bindings)

TEST_CHILD(draws_with_its_own) {
    test_register_builtins();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, draw_ownings, nullptr);
    test_get_apis();
    platform_api->on_render(render_views, nullptr);
    run_offscreen(body_owning_bindings);
}

TEST(an_entity_is_drawn_with_the_bindings_and_flags_a_subscriber_gives_it_in_no_more_draws_than_those_take) {
    struct test_child child;
    SPAWN(draws_with_its_own, &child);
    CHECK_EQ_INT(0, child.exit_code);
    // One warning alone, of an entity and the shader that takes none.
    static const char start[] = "WARN: scene_api->drawing_add: entity ";
    char *line = strstr(after_version(&child), start);
    CHECK(line);
    char *rest;
    CHECK(strtoul(line + strlen(start), &rest, 10));
    CHECK_EQ_STR(" is not drawn: it is given bindings, and its shader, cog:shaders/unlit, declares nothing in "
                 "group 3\n", rest);
}

// ---- a box alone, and what is refused

static cog_entity boxed, sprite, meshed;
static cog_mesh stale;

// Whether boxed was among the last view's, and whether the next view tries what is refused.
static bool was_told, is_refusing;

// Checks that drawing is refused with why.
static void check_refused(const cog_scene_drawing *drawing, const char *why) {
    static const char call[] = "scene_api->drawing_add: ";
    CHECK(!scene_api->drawing_add(scene, drawing));
    const char *error = core_api->get_last_error();
    CHECK(strstr(error, call) == error);
    CHECK_EQ_STR(why, error + strlen(call));
}

static void refuse(const cog_scene_draw_data *draw) {
    CHECK_EQ_UINT(3, draw->entity_count);
    const uint32_t place = find_place(draw, boxed), bent_place = find_place(draw, meshed);
    check_refused(nullptr, "drawing is NULL");
    check_refused(&(cog_scene_drawing){3, {}, 1}, "drawing->entity is 3, past the view's 3 entities");
    check_refused(&(cog_scene_drawing){place, {}, 1}, "drawing->mesh is 0, and its entity has no cog_mesh");
    check_refused(&(cog_scene_drawing){find_place(draw, sprite), {}, 1}, "its entity shows a sprite or a text");
    const cog_gfx_bind bindings[9] = {{.data = COG_BYTES("four")}, {.data = {.size = 4}}};
    cog_scene_drawing wrong = {.entity = bent_place, .count = 1, .binding_count = 9, .bindings = bindings};
    check_refused(&wrong, "drawing->binding_count is 9, more than its 8 bindings");
    wrong.binding_count = 3;
    check_refused(&wrong, "drawing->bindings[1].data.ptr is NULL with a size");
    wrong.bindings = nullptr;
    check_refused(&wrong, "drawing->bindings is NULL with a count of 3");
    wrong = (cog_scene_drawing){.entity = bent_place, .count = 1, .flag_count = 2};
    check_refused(&wrong, "drawing->flags is NULL with a count of 2");
    wrong.flags = (const char *const[]){"HAS_HOLES", nullptr};
    check_refused(&wrong, "drawing->flags[1] is NULL");
    CHECK(!scene_api->drawing_add(scene, &(cog_scene_drawing){place, stale, 1}));
    CHECK(strstr(core_api->get_last_error(), "scene_api->drawing_add: "));
    CHECK(scene_api->joint_matrices_add(scene, 1, &draw->first_joints[bent_place]));
    check_refused(&(cog_scene_drawing){bent_place, {}, 1}, "its entity has joints' matrices or moved vertices");
    draw->first_joints[bent_place] = 0;
    draw->first_vertices[bent_place] = scene_api->moved_vertices_add(scene, 4);
    check_refused(&(cog_scene_drawing){bent_place, {}, 1}, "its entity has joints' matrices or moved vertices");
}

static void draw_boxed(void *, void *data) {
    const cog_scene_draw_data *draw = data;
    const uint32_t place = find_place(draw, boxed);
    was_told = place < draw->entity_count;
    if (is_refusing) refuse(draw);
    is_refusing = false;
    if (was_told)
        CHECK(scene_api->drawing_add(scene, &(cog_scene_drawing){place, scene_api->mesh_get("cog:meshes/quad"), 3}));
}

// Checks that boxed has the bounds of box and is told of, or neither for NULL, once another frame is drawn, and that no
// ray hits it.
static void check_boxed(const cog_box *box) {
    CHECK(platform_api->test_step());
    CHECK(was_told == !!box);
    const cog_bounds *bounds = ecs_api->entity_read(scene_world, boxed, scene_api->bounds_component());
    CHECK(!bounds == !box);
    if (box) CHECK(!memcmp(&bounds->box, box, sizeof *box));
    cog_scene_hit hit;
    CHECK(!scene_api->raycast(scene, (cog_ray){{0, 0, 500}, {0, 0, -1}}, 1, &hit));
}

static void telling(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    const cog_box box = {{-10, -10, 0}, {10, 10, 0}}, wide = {{-20, -10, 0}, {20, 10, 0}};
    const cog_component box_component = scene_api->local_bounds_component();
    boxed = make_entity((const cog_component[]){scene_api->transform_component(), box_component},
                        (const void *const[]){&(cog_transform){{0, 0, 0}, cog_quat_identity(), {1, 1, 1}},
                                              &(cog_local_bounds){box}}, 2);
    sprite = sprite_entity(scene_world, gfx_api->sprite_get("cog:sprites/white"), (cog_vec2){10, 10}, 100, 0);
    meshed = square((cog_entity){}, -100, 0, (cog_material){});
    const cog_mesh quad = scene_api->mesh_get("cog:meshes/quad");
    stale = scene_api->mesh_create(core_api->new_resource_id(), (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}},
                                   COG_BYTES(((float[9]){})), (cog_bytes){});
    scene_api->mesh_destroy(stale);
    CHECK(step_until_sprite_ready(gfx_api->sprite_get("cog:sprites/white")));
    CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/unlit")));

    check_boxed(&box);
    // Each counts once, however often it is drawn.
    CHECK_EQ_FLOAT(3, find_metric("cog.scene.drawn").value, 0);
    ((cog_local_bounds *)ecs_api->entity_write(scene_world, boxed, box_component))->box = wide;
    check_boxed(&wide);
    put(scene_world, boxed, box_component, nullptr);
    check_boxed(nullptr);
    put(scene_world, boxed, box_component, &(cog_local_bounds){box});
    check_boxed(&box);
    // A mesh got and lost again leaves its box.
    put(scene_world, boxed, scene_api->mesh_component(), &quad);
    CHECK(platform_api->test_step());
    CHECK(was_told);
    put(scene_world, boxed, scene_api->mesh_component(), nullptr);
    check_boxed(&box);

    is_refusing = true;
    CHECK(platform_api->test_step());
    CHECK(!is_refusing);
    check_refused(&(cog_scene_drawing){.count = 1},
                  "called outside a subscriber of COG_SCENE_DRAW_HOOK for this scene");
}

BODY(telling)

TEST_CHILD(tells_of_a_box) {
    test_register_headless();
    cog_core_metrics_register();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, draw_boxed, nullptr);
    test_get_apis();
    platform_api->on_render(draw_scene, nullptr);
    run_offscreen(body_telling);
}

TEST(an_entity_of_a_box_alone_is_a_subscribers_to_draw_and_a_wrong_drawing_is_refused) {
    struct test_child child;
    SPAWN(tells_of_a_box, &child);
    CHECK_EQ_INT(0, child.exit_code);
    // Nothing logged but what was refused.
    for (char *line = strtok(after_version(&child), "\n"); line; line = strtok(nullptr, "\n"))
        CHECK(strstr(line, "ERROR: scene_api->drawing_add: "));
}
