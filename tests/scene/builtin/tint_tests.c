// An entity's own colour, cog_tint (api.md, scene; architecture.md, Scene, Materials and Instancing), each in a child
// stepping an offscreen cog_test_run and read back at probe pixels: multiplied into the base colour by lit and unlit
// and read by a custom shader, white without one, its entity's alone and not of the node below; added, changed and
// taken away, each reaching its own entity as rows move between chunks and uploading its chunk's entity rows alone; and
// a thousand of different tints in one draw.

#include "gfx/builtin/gfx.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "scene/entities.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include "offscreen.h"

// Gives entity a cog_tint of color, or takes it away for NULL, drained at once.
static void tint(cog_entity entity, const cog_color *color) {
    put(scene_world, entity, scene_api->tint_component(), color ? &(cog_tint){*color} : nullptr);
}

// A colour none of whose channels is what it would be were it not made linear, and as the target reads it.
static const cog_color violet = {128, 64, 255, 255};
#define VIOLET {255, 64, 128, 255}

static cog_material material_on(cog_gfx_shader shader) {
    return scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader});
}

// ---- lit, unlit and a custom shader

static const char tint_wgsl[] =
    "#include cog:wgsl/scene\n"
    "struct Out { @builtin(position) position: vec4f, @location(0) @interpolate(flat) i: u32 }\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> Out {\n"
    "    return Out(scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0), i);\n"
    "}\n"
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f { return cog_tint_get(in.i); }\n";

static void tinting(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    // Under a white ambient light alone, lit draws the base colour.
    scene_api->set_ambient_light(scene, (cog_vec3){1, 1, 1});
    cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit"),
                   custom = gfx_api->shader_create(core_api->new_resource_id(), tint_wgsl, nullptr, 0);
    cog_material orange = material_on(unlit), custom_material = material_on(custom);
    scene_api->material_set_binding(orange, "material", (cog_gfx_bind){.data = COG_BYTES(((float[4]){1, 0.5f, 0, 1}))});
    // Tinted above, and below it the same without a tint, the first a child of the tinted one.
    cog_entity lit_square = square((cog_entity){}, -200, 45, (cog_material){});
    tint(lit_square, &violet);
    const cog_transform below = {{0, -0.9f, 0}, cog_quat_identity(), {1, 1, 1}};
    const cog_node node = {.parent = lit_square};
    const cog_mesh quad = scene_api->mesh_get("cog:meshes/quad");
    make_entity((const cog_component[]){scene_api->node_component(), scene_api->transform_component(),
                                        scene_api->mesh_component()},
                (const void *const[]){&node, &below, &quad}, 3);
    tint(square((cog_entity){}, 0, 45, orange), &(cog_color){255, 0, 255, 255});
    square((cog_entity){}, 0, -45, orange);
    tint(square((cog_entity){}, 200, 45, custom_material), &violet);
    square((cog_entity){}, 200, -45, custom_material);
    CHECK(settle_shader(custom));
    CHECK(settle_shader(unlit));
    PROBE({AT(-200, 60), VIOLET, 1}, {AT(-200, -60), WHITE}, {AT(0, 60), RED}, {AT(0, -60), {0, 188, 255, 255}, 1},
          {AT(200, 60), VIOLET, 1}, {AT(200, -60), WHITE});
}

BODY(tinting)

TEST_CHILD(tints) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_tinting);
}

TEST(a_tint_multiplies_the_base_color_of_lit_and_unlit_and_reaches_a_custom_shader_white_without_one_or_below_it) {
    struct test_child child;
    SPAWN(tints, &child);
    check_child(&child);
}

// ---- added, changed and taken away

// What every render uploaded to the entity rows since the last reset, and to the other columns.
static scene_upload rows_uploaded, others_uploaded;

static void render_counting(void *payload, cog_gfx_texture target) {
    render_scene(payload, target);
    const scene_upload *uploads = scene_uploads(scene);
    for (int i = 0; i < SCENE_COLUMN_COUNT; i++) {
        scene_upload *sum = i == SCENE_COLUMN_ENTITY ? &rows_uploaded : &others_uploaded;
        sum->entities += uploads[i].entities;
        sum->bytes += uploads[i].bytes;
    }
}

static void coming_and_going(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_shader shader = gfx_api->shader_get("cog:shaders/unlit");
    cog_material material = material_on(shader);
    cog_entity squares[3];
    for (int i = 0; i < 3; i++) squares[i] = square((cog_entity){}, -200 + 200 * i, 0, material);
    CHECK(settle_shader(shader));
    PROBE({AT(-200, 0), WHITE}, {AT(0, 0), WHITE}, {AT(200, 0), WHITE});

    // Added, each moving its row to another chunk.
    tint(squares[0], &(cog_color){255, 0, 0, 255});
    tint(squares[1], &(cog_color){0, 255, 0, 255});
    tint(squares[2], &(cog_color){0, 0, 255, 255});
    PROBE({AT(-200, 0), RED}, {AT(0, 0), GREEN}, {AT(200, 0), BLUE});

    // Written in place: its chunk's entity rows alone, once.
    rows_uploaded = others_uploaded = (scene_upload){};
    ((cog_tint *)ecs_api->entity_write(scene_world, squares[1], scene_api->tint_component()))->color = violet;
    PROBE({AT(-200, 0), RED}, {AT(0, 0), VIOLET, 1}, {AT(200, 0), BLUE});
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(3, rows_uploaded.entities);
    CHECK_EQ_UINT(3 * 80, rows_uploaded.bytes);
    CHECK_EQ_UINT(0, others_uploaded.entities);

    // Taken from the first, whose place in the chunk another then has: white again, the others as they were.
    tint(squares[0], nullptr);
    PROBE({AT(-200, 0), WHITE}, {AT(0, 0), VIOLET, 1}, {AT(200, 0), BLUE});
}

BODY(coming_and_going)

TEST_CHILD(tints_come_and_go) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_counting, nullptr);
    run_offscreen(body_coming_and_going);
}

TEST(a_tint_added_changed_or_taken_away_changes_its_entity_alone_uploading_only_its_chunks_entity_rows) {
    struct test_child child;
    SPAWN(tints_come_and_go, &child);
    check_child(&child);
}

// ---- a thousand tints in one draw

static void drawing_a_thousand(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    constexpr int columns = 40, count = 1000;
    static cog_transform transforms[count];
    static cog_mesh meshes[count];
    static cog_material materials[count];
    static cog_tint tints[count];
    static cog_entity entities[count];
    cog_gfx_shader shader = gfx_api->shader_get("cog:shaders/unlit");
    cog_material material = material_on(shader);
    for (int i = 0; i < count; i++) {
        transforms[i] = (cog_transform){{-312 + 16 * (i % columns), 96 - 8 * (i / columns), 0}, cog_quat_identity(),
                                        {16, 8, 1}};
        meshes[i] = scene_api->mesh_get("cog:meshes/quad");
        materials[i] = material;
        tints[i].color = (cog_color){(uint8_t)(i % 256), (uint8_t)(i / 256 * 80), 255, 255};
    }
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_create_entities(
        buffer, count,
        (const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                scene_api->material_component(), scene_api->tint_component()},
        (const void *const[]){transforms, meshes, materials, tints}, 4, entities);
    drain(scene_world, buffer);
    scene_inspect(true);
    CHECK(settle_shader(shader));
    PROBE({AT(-312, 96), {255, 0, 0, 255}, 1}, {AT(-312 + 16 * 39, 96), {255, 0, 39, 255}, 1},
          {AT(-312, 96 - 8 * 10), {255, 80, 400 % 256, 255}, 1},
          {AT(-312 + 16 * 39, 96 - 8 * 24), {255, 240, 999 % 256, 255}, 1});
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK_EQ_UINT(count, pass->draws[0].instance_count);
}

BODY(drawing_a_thousand)

TEST_CHILD(tints_a_thousand) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_a_thousand);
}

TEST(a_thousand_entities_of_different_tints_on_one_mesh_and_material_are_one_draw) {
    struct test_child child;
    SPAWN(tints_a_thousand, &child);
    check_child(&child);
}
