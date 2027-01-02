// Meshes drawn in the shape their morph targets give them (architecture.md, Morph targets, How the vertices are moved),
// each test in a child stepping an offscreen cog_test_run: the moved vertices read back from the GPU beside the sum
// worked out here, with all of a mesh's targets on; by pixels, through lit and in a pass of depth alone, after a lost
// device too; and on headless which entities are moved and by how many dispatches, once a frame for two views, and all
// of them again as their buffer grows, what the profiler counts of them, which are moved less than a pixel, or than the
// game's smallest_morph, and so left as they are, and what else is once a frame has no room for more.

#include "mesh_anim/builtin/mesh_anim.h"
#include "mesh_anim/characters.h"
#include "mesh_anim/builtin/moving.h"
#include "mesh_anim/builtin/packed_numbers.h"
#include "scene/builtin/offscreen.h"
#include "gfx_calls.h"
#include "metrics.h"
#include "run.h"
#include "test.h"

#include "cog.h"

#include <stdio.h>
#include <string.h>

static bool set(cog_entity entity, const char *target, float weight) {
    return mesh_anim_api->morph_set_weight(scene, entity, target, weight);
}

// ---- each vertex

enum { VERTEX_COUNT = 100, TARGET_COUNT = COG_MORPH_MAX_TARGETS, CANCELLED = VERTEX_COUNT - 1 };

typedef struct shape {
    struct {
        cog_vec3 position, normal;
    } vertices[VERTEX_COUNT];
    cog_vec3 positions[TARGET_COUNT][VERTEX_COUNT], normals[TARGET_COUNT][VERTEX_COUNT];
    char names[TARGET_COUNT][8];
    cog_morph_target targets[TARGET_COUNT];
} shape;

// Each target moves a sixth of the vertices, one in 16 of them their normals too, and is on by its default. The last
// vertex's normal is cancelled by the last target alone.
static void make_shape(shape *made) {
    cog_rng rng = core_api->rng_seed(5);
    for (int i = 0; i < VERTEX_COUNT; i++) {
        made->vertices[i].position = pick_vector(&rng, 0.5f);
        made->vertices[i].normal = cog_vec3_normalize(pick_vector(&rng, 1));
    }
    for (int target = 0; target < TARGET_COUNT; target++) {
        for (int i = 0; i < VERTEX_COUNT; i++) {
            if ((i * 7 + target) % 6) continue;
            made->positions[target][i] = pick_vector(&rng, 0.03f);
            if (target % 16 == 0 && i != CANCELLED) made->normals[target][i] = pick_vector(&rng, 0.5f);
        }
        snprintf(made->names[target], sizeof made->names[target], "%d", target);
        made->targets[target] = (cog_morph_target){made->names[target], COG_BYTES(made->positions[target]),
                                                   COG_BYTES(made->normals[target]),
                                                   core_api->rng_float(&rng) * 3 - 1.5f};
    }
    made->normals[TARGET_COUNT - 1][CANCELLED] = cog_vec3_scale(made->vertices[CANCELLED].normal, -1);
    made->targets[TARGET_COUNT - 1].weight = 1;
}

static cog_entity moved_entities[2];

static struct {
    uint32_t firsts[2]; // of moved_entities
    cog_gfx_readback readback;
} vertices_read;

static void keep_firsts(void *, void *data) {
    const cog_scene_draw_data *draw = data;
    for (uint32_t i = 0; i < draw->entity_count; i++)
        for (int e = 0; e < 2; e++)
            if (cog_entity_equal(draw->entities[i], moved_entities[e]))
                vertices_read.firsts[e] = draw->first_vertices[i];
}

static void read_vertices(void *, void *data) {
    const uint32_t *firsts = vertices_read.firsts;
    if (vertices_read.readback.id || !firsts[0] || !firsts[1]) return;
    const uint32_t end = (firsts[0] > firsts[1] ? firsts[0] : firsts[1]) + VERTEX_COUNT;
    vertices_read.readback =
        gfx_api->read_buffer(((const cog_scene_move_vertices_data *)data)->buffer, 0, end * sizeof(cog_moved_vertex));
}

// Checks that moved are made's vertices with weights, each off by no more than the form of its records allows.
static void check_vertices(const shape *made, const float weights[TARGET_COUNT], const cog_moved_vertex *moved) {
    for (int i = 0; i < VERTEX_COUNT; i++) {
        cog_vec3 position = made->vertices[i].position, normal = made->vertices[i].normal;
        float weight_sum = 0;
        for (int target = 0; target < TARGET_COUNT; target++) {
            position = cog_vec3_add(position, cog_vec3_scale(made->positions[target][i], weights[target]));
            normal = cog_vec3_add(normal, cog_vec3_scale(made->normals[target][i], weights[target]));
            if (cog_vec3_length(made->positions[target][i]) > 0) weight_sum += fabsf(weights[target]);
        }
        CHECK(cog_vec3_length(cog_vec3_sub(position, moved[i].position)) < weight_sum * 1e-6f + 1e-6f);
        const cog_vec3 actual = unpack_normal(moved[i].normal);
        if (i == CANCELLED && weights[TARGET_COUNT - 1] == 1) {
            CHECK(cog_vec3_length(cog_vec3_sub(made->vertices[i].normal, actual)) < 1e-3f);
            continue;
        }
        const float length = cog_vec3_length(normal);
        const cog_vec3 turned = cog_vec3_sub(cog_vec3_scale(normal, 1 / length), actual);
        CHECK(cog_vec3_length(turned) * length < weight_sum * 0.014f + 1e-3f);
    }
}

static void check_sums(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    platform_api->on_render(draw_scene, nullptr);
    static shape made;
    make_shape(&made);
    const cog_mesh mesh = mesh_anim_api->morph_mesh_create(
        core_api->new_resource_id(), (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3}},
        COG_BYTES(made.vertices), (cog_bytes){}, made.targets, TARGET_COUNT);
    float weights[2][TARGET_COUNT];
    for (int target = 0; target < TARGET_COUNT; target++) weights[0][target] = made.targets[target].weight;
    memcpy(weights[1], weights[0], sizeof weights[1]);
    for (int e = 0; e < 2; e++)
        moved_entities[e] = put_shape((cog_transform){{}, unturned, unscaled}, mesh, (cog_material){});
    // The other has some of them off, the one that cancels a normal among them.
    for (int target = 3; target < TARGET_COUNT; target += 4) {
        weights[1][target] = target % 8 == 3 ? 1.9f : 0;
        CHECK(set(moved_entities[1], made.names[target], weights[1][target]));
    }
    CHECK(probe_step_until_landed(&vertices_read.readback, __FILE__, __LINE__));
    const cog_bytes read = gfx_api->readback_get_data(vertices_read.readback);
    for (int e = 0; e < 2; e++)
        check_vertices(&made, weights[e], (const cog_moved_vertex *)read.ptr + vertices_read.firsts[e]);
}

BODY(check_sums)

TEST_CHILD(moves_every_vertex) {
    compose_moving();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, keep_firsts, nullptr);
    cog_hook_subscribe(COG_SCENE_MOVE_VERTICES_HOOK, read_vertices, nullptr);
    run_offscreen(body_check_sums);
}

TEST(every_vertex_is_moved_by_the_sum_of_a_meshs_256_targets_and_a_cancelled_normal_stays_the_meshs_own) {
    struct test_child child;
    SPAWN(moves_every_vertex, &child);
    check_child(&child);
}

// ---- by pixels

// A square from -1 to 1 facing the camera, whose right side Right moves 1 to the right and Near half of that, and whose
// top Up moves 1 up.
static cog_mesh make_square(void) {
    static const struct {
        cog_vec3 position, normal;
    } vertices[4] = {
        {{-1, -1, 0}, {0, 0, 1}}, {{1, -1, 0}, {0, 0, 1}}, {{1, 1, 0}, {0, 0, 1}}, {{-1, 1, 0}, {0, 0, 1}}};
    static const uint32_t indices[] = {0, 1, 2, 0, 2, 3};
    static const cog_vec3 right[4] = {{}, {1, 0, 0}, {1, 0, 0}, {}}, near[4] = {{}, {0.5f, 0, 0}, {0.5f, 0, 0}, {}},
                          up[4] = {{}, {}, {0, 1, 0}, {0, 1, 0}};
    const cog_morph_target targets[] = {{"Right", .positions = COG_BYTES(right)},
                                        {"Near", .positions = COG_BYTES(near)},
                                        {"Up", .positions = COG_BYTES(up)}};
    return mesh_anim_api->morph_mesh_create(
        core_api->new_resource_id(), (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3}},
        COG_BYTES(vertices), COG_BYTES(indices), targets, 3);
}

// Depth alone.
static const char shadow_wgsl[] =
    "#include cog:wgsl/scene\n"
    "#include cog:wgsl/morph\n"
    "@vertex fn vs_depth(@builtin(instance_index) i: u32, @builtin(vertex_index) v: u32,\n"
    "                    @location(0) position: vec3f) -> @builtin(position) vec4f {\n"
    "    let shape = cog_morph(i, v, CogShape(position, vec3f(0.0), vec4f(0.0)));\n"
    "    return scene.projection * scene.view * cog_world(i) * vec4f(shape.position, 1.0);\n"
    "}\n";

static cog_gfx_texture depth;
static cog_entity rows[2][3]; // lit's, and those of depth alone

static void make_depth(void) {
    depth = gfx_api->texture_create(core_api->new_resource_id(),
                                    &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_DEPTH32F,
                                                            .size = {target_width, target_height},
                                                            .render_target = true});
}

// Gives the first of each row its weight once the scene is updated, having taken it away before. Then a pass of depth
// alone, a little deeper, and the color pass over it.
static void render_after_depth(void *, cog_gfx_texture target) {
    for (int row = 0; row < 2; row++) set(rows[row][0], "Right", 0);
    scene_api->update(scene);
    for (int row = 0; row < 2; row++) set(rows[row][0], "Right", 2);
    cog_scene_pass pass = {.name = "depth", .camera = scene_camera, .depth_bias = 16,
                           .targets.depth = {.texture = depth, .clear = {1}}};
    scene_api->draw(scene, &pass);
    pass.name = "color";
    pass.depth_bias = 0;
    pass.targets = (cog_gfx_pass){.color[0] = {.texture = target, .clear = {0, 0, 0, 1}},
                                  .depth = {.texture = depth, .keep = true}};
    scene_api->draw(scene, &pass);
    probe_read(target);
}

static void check_pixels(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){1, 1, 1});
    const cog_gfx_shader lit = gfx_api->shader_get("cog:shaders/lit"), unlit = gfx_api->shader_get("cog:shaders/unlit"),
                         shadow = gfx_api->shader_create(core_api->new_resource_id(), shadow_wgsl, nullptr, 0);
    const cog_material red =
        scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = lit});
    scene_api->material_set_var(red, "base_color", (const float[]){1, 0, 0, 1}, 4);
    const cog_material shadowed =
        scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shadow});
    const cog_material white = scene_api->material_create(
        core_api->new_resource_id(), &(cog_material_desc){.shader = unlit, .no_depth_write = true});
    // A white floor behind them, which shows but where the pass of depth drew, without it.
    put_shape((cog_transform){{0, 0, -5}, unturned, {target_width, target_height, 1}},
              scene_api->mesh_get("cog:meshes/quad"), white);
    cog_mesh mesh = make_square();
    for (int row = 0; row < 2; row++)
        for (int i = 0; i < 3; i++)
            rows[row][i] = put_shape((cog_transform){{(float)i * 160 - 200, row ? -60 : 30, 0}, unturned, {20, 20, 20}},
                                     mesh, row ? shadowed : red);
    for (int row = 0; row < 2; row++) {
        CHECK(set(rows[row][0], "Near", -1));
        CHECK(set(rows[row][0], "Up", 0.5f));
        CHECK(set(rows[row][1], "Up", 0));
        CHECK(set(rows[row][2], "Right", -1));
    }
    make_depth();
    platform_api->on_render(render_after_depth, nullptr);
    CHECK(step_until_dispatch_ready() && settle_shader(lit) && settle_shader(unlit));
    scene_inspect(true);
    // The first is 2.5 squares' halves out to the right and 1.5 up, the second its mesh's own, and the third its left
    // half.
#define ROW(y, color)                                                                                                  \
    {AT(-215, y), color}, {AT(-155, y), color}, {AT(-145, y), WHITE}, {AT(-155, (y) + 25), color},                     \
        {AT(-155, (y) + 35), WHITE}, {AT(-25, y), color}, {AT(-55, y), color}, {AT(-15, y), WHITE},                    \
        {AT(-40, (y) + 25), WHITE}, {AT(105, y), color}, {AT(115, y), color}, {AT(125, y), WHITE}
    PROBE(ROW(30, RED), ROW(-60, BLACK));
    const scene_inspected_pass *passes = passes_drawn(2);
    CHECK(passes);
    // Moved or not, the three are one draw, in each pass; the floor is the other.
    CHECK_EQ_UINT(2, passes[0].draw_count);
    CHECK_EQ_UINT(2, passes[1].draw_count);

    // What the game made without an id is the game's to make again; the dispatch comes back by itself.
    platform_api->test_lose_device();
    while (gfx_api->shader_get_state(lit) == COG_RESOURCE_READY) CHECK(platform_api->test_step());
    mesh = make_square();
    make_depth();
    const cog_gfx_shader made_again = gfx_api->shader_create(core_api->new_resource_id(), shadow_wgsl, nullptr, 0);
    const cog_material shadowed_again =
        scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = made_again});
    for (int row = 0; row < 2; row++)
        for (int i = 0; i < 3; i++) put(scene_world, rows[row][i], scene_api->mesh_component(), &mesh);
    for (int i = 0; i < 3; i++) put(scene_world, rows[1][i], scene_api->material_component(), &shadowed_again);
    CHECK(settle_shader(lit) && settle_shader(unlit) && settle_shader(made_again) && step_until_dispatch_ready());
    PROBE(ROW(30, RED), ROW(-60, BLACK));
#undef ROW
}

BODY(check_pixels)

TEST_CHILD(draws_shapes) {
    compose_moving();
    run_offscreen(body_check_pixels);
}

TEST(a_mesh_stands_where_the_sum_of_its_targets_puts_it_in_lit_and_in_a_pass_of_depth_and_after_a_device_loss) {
    struct test_child child;
    SPAWN(draws_shapes, &child);
    check_child(&child);
}

// ---- which are moved, and how often

// Where each entity's moved vertices began in the frame's views, by its index.
static uint32_t given[2][128];
static uint32_t view_count;
static uint32_t joint_count; // asked for in the second view, for nobody

static void keep_given(void *, void *data) {
    const cog_scene_draw_data *draw = data;
    if (view_count == 2) view_count = 0;
    memset(given[view_count], 0, sizeof given[view_count]);
    for (uint32_t i = 0; i < draw->entity_count; i++)
        given[view_count][draw->entities[i].index] = draw->first_vertices[i];
    uint32_t first;
    if (++view_count == 2 && joint_count) scene_api->joint_matrices_add(draw->scene, joint_count, &first);
}

// The camera's view, then the same one that shows layer 2 too.
static void render_two_views(void *, cog_gfx_texture target) {
    draw_scene(nullptr, target);
    const cog_scene_pass pass = {
        .name = "color",
        .view = cog_mat4_identity(),
        .projection = cog_mat4_ortho(-target_width / 2, target_width / 2, -target_height / 2, target_height / 2,
                                     -1000, 1000),
        .layers = 3,
        .targets.color[0] = {.texture = target, .keep = true},
    };
    scene_api->draw(scene, &pass);
}

static bool is_dispatch_held;

static cog_resource_state get_held_state(cog_gfx_pipeline pipeline) {
    return is_dispatch_held ? COG_RESOURCE_PENDING : test_gfx_calls_wrapped->pipeline_get_state(pipeline);
}

// Steps once, and checks how many dispatches that made.
#define CHECK_DISPATCHES(count)                                                                                        \
    do {                                                                                                               \
        const int64_t before = TEST_GFX_CALLS(dispatch);                                                               \
        CHECK(platform_api->test_step());                                                                              \
        CHECK_EQ_INT(count, TEST_GFX_CALLS(dispatch) - before);                                                        \
    } while (0)

// Checks what the profiler counted of the last frame.
static void check_morphed(uint32_t meshes, uint32_t vertices) {
    CHECK_EQ_FLOAT(meshes, find_metric("cog.mesh_anim.morphed_meshes").value, 0);
    CHECK_EQ_FLOAT(vertices, find_metric("cog.mesh_anim.morphed_vertices").value, 0);
}

static void check_dispatches(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    static cog_vec3 all_up[1000], corners[1000];
    for (int i = 0; i < 1000; i++) all_up[i] = (cog_vec3){0, 1, 0};
    const cog_mesh_layout layout = {{COG_GFX_VERTEX_FLOAT32X3}};
    const cog_morph_target up[] = {{"Up", {all_up, 3 * sizeof *all_up}, {}, 1}, {"Still", {}, {}, 1}};
    const cog_mesh small = create_morph_mesh(core_api->new_resource_id(), up, 2),
                   other = create_morph_mesh(core_api->new_resource_id(), up, 1);
    const cog_mesh large = mesh_anim_api->morph_mesh_create(
        core_api->new_resource_id(), layout, COG_BYTES(corners), (cog_bytes){},
        &(cog_morph_target){"Up", COG_BYTES(all_up)}, 1);
    const cog_transform still = {{}, unturned, unscaled};
    const cog_material none = {};
    const cog_entity first = put_shape(still, small, none), third = put_shape(still, other, none),
                     second = put_shape(still, small, none), off = put_shape(still, small, none),
                     in_second = put_shape(still, large, none);
    put_shape((cog_transform){{5000, 0, 0}, unturned, unscaled}, small, none); // in no view
    put(scene_world, in_second, scene_api->visibility_component(), &(cog_visibility){true, 2});
    CHECK(set(second, "Up", 2));
    CHECK(set(off, "Up", 0)); // Still, which moves nothing, is on
    platform_api->on_render(render_two_views, nullptr);
    CHECK(step_until_mesh_ready(small) && step_until_mesh_ready(other) && step_until_mesh_ready(large));
    CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/lit")) && step_until_dispatch_ready());
    scene_inspect(true);

    is_dispatch_held = true;
    CHECK_DISPATCHES(0);
    CHECK(was_drawn(first) && !given[0][first.index] && !given[1][first.index]);
    is_dispatch_held = false;

    // One for each mesh, by the first view.
    for (int frame = 0; frame < 2; frame++) CHECK_DISPATCHES(2);
    check_morphed(3, 3 * 3);
    CHECK(given[0][first.index] && given[0][second.index] && given[0][third.index]);
    CHECK(given[0][first.index] != given[0][second.index] && given[0][first.index] != given[0][third.index]);
    CHECK_EQ_UINT(0, given[0][off.index]);
    CHECK_EQ_INT(0, memcmp(given[0], given[1], sizeof given[0]));

    // The second view's buffer is a larger one, so what the first moved is moved into it too, once.
    CHECK(set(in_second, "Up", 1));
    CHECK_DISPATCHES(2 + 3);
    check_morphed(4, 3 * 3 + 1000); // each once, though some were moved into both buffers
    CHECK(!given[0][in_second.index] && given[1][in_second.index]);
    CHECK_DISPATCHES(3);
    CHECK(set(in_second, "Up", 0));
    joint_count = 5000;
    CHECK_DISPATCHES(2 + 2);
    CHECK_DISPATCHES(2);

    for (int i = 0; i < 3; i++) CHECK(set((const cog_entity[]){first, second, third}[i], "Up", 0));
    CHECK_DISPATCHES(0);
    check_morphed(0, 0);
}

BODY(check_dispatches)

static void compose_counting(void) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    cog_core_metrics_register();
    cog_api_register(COG_GFX_API, test_gfx_calls_gfx, nullptr);
    test_get_apis();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, keep_given, nullptr);
}

TEST_CHILD(dispatches_once) {
    compose_counting();
    test_gfx_calls_api.pipeline_get_state = get_held_state;
    run_offscreen(body_check_dispatches);
}

TEST(what_a_view_shows_with_a_weight_on_is_moved_once_a_frame_by_a_dispatch_a_mesh_and_again_as_its_buffer_grows) {
    struct test_child child;
    SPAWN(dispatches_once, &child);
    check_child(&child);
}

// ---- what moves less than a pixel

// The frame's two views, each of all that stands there but for what its projection leaves out.
static cog_scene_pass measured_views[2];

// What the game sets as the frame begins, and between its views.
static float smallest_morph = 1, smallest_between = 1;

static void set_smallest_morph(float pixels) {
    cog_mesh_anim_settings settings = mesh_anim_api->get_settings();
    settings.smallest_morph = pixels;
    mesh_anim_api->set_settings(&settings);
}

static void render_measured(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    for (int i = 0; i < 2; i++) {
        set_smallest_morph(i ? smallest_between : smallest_morph);
        cog_scene_pass *pass = &measured_views[i];
        pass->targets.color[0].texture = target;
        pass->targets.color[0].keep = true;
        scene_api->draw(scene, pass);
    }
}

// A view of zoom pixels for each unit, with that measure of detail, its own for zeros.
static cog_scene_pass make_view(float zoom, cog_scene_detail detail) {
    const float right = (float)target_width / 2 / zoom, top = (float)target_height / 2 / zoom;
    return (cog_scene_pass){.name = "color", .view = cog_mat4_identity(),
                            .projection = cog_mat4_ortho(-right, right, -top, top, -1000, 1000), .detail = detail};
}

// A hundredth of create_morph_mesh's triangle, on one joint, whose target Up moves it by a hundredth and whose Turn
// changes its normals alone.
static cog_mesh create_small_mesh(void) {
    static const struct {
        cog_vec3 position, normal;
        uint8_t joints[4];
        float weights[4];
    } vertices[3] = {{{-0.5f, -0.5f, 0}, {0, 0, 1}, {}, {1}},
                     {{0.5f, -0.5f, 0}, {0, 0, 1}, {}, {1}},
                     {{0, 0.5f, 0}, {0, 0, 1}, {}, {1}}};
    static const cog_vec3 up[3] = {{0, 0.01f, 0}, {0, 0.01f, 0}, {0, 0.01f, 0}}, turn[3] = {{1, 0, 0}};
    const cog_morph_target targets[] = {{"Up", .positions = COG_BYTES(up)}, {"Turn", .normals = COG_BYTES(turn)}};
    return mesh_anim_api->morph_mesh_create(
        core_api->new_resource_id(),
        (cog_mesh_layout){{[0] = COG_GFX_VERTEX_FLOAT32X3, [1] = COG_GFX_VERTEX_FLOAT32X3,
                           [5] = COG_GFX_VERTEX_UINT8X4, [6] = COG_GFX_VERTEX_FLOAT32X4}},
        COG_BYTES(vertices), (cog_bytes){}, targets, 2);
}

// An entity that draws mesh as its skeleton's one joint, a hundred times as large as the mesh, has it.
static cog_entity put_enlarged(cog_mesh mesh) {
    const cog_joint root = {"root", nullptr, {{}, unturned, {100, 100, 100}}};
    const cog_skeleton skeleton = create_skeleton(&root, 1);
    const cog_skin_joint bound = {"root", cog_mat4_identity(), {{-0.5f, -0.5f, 0}, {0.5f, 0.5f, 0}}};
    const cog_skin skin =
        mesh_anim_api->skin_create(core_api->new_resource_id(), &(cog_skin_desc){skeleton, &bound, 1});
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                               mesh_anim_api->skeleton_component(), mesh_anim_api->skin_component()},
                       (const void *const[]){&(cog_transform){{}, unturned, unscaled}, &mesh, &skeleton, &skin}, 4);
}

static void check_pixel_measure(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    static const cog_vec3 up[3] = {{0, 1, 0}, {0, 1, 0}, {0, 1, 0}}, left[3] = {{-1, 0, 0}, {-1, 0, 0}, {-1, 0, 0}};
    const cog_morph_target targets[] = {{"Up", .positions = COG_BYTES(up)}, {"Left", .positions = COG_BYTES(left)}};
    const cog_mesh mesh = create_morph_mesh(core_api->new_resource_id(), targets, 2), small = create_small_mesh();
    const cog_transform still = {{}, unturned, unscaled};
    const struct {
        cog_entity entity;
        float up, left, turn;
        bool is_moved[2];
    } shown[] = {
        // The first view has 2 pixels for a unit at the nearest point of what stands in the middle, and 3 the second.
        {put_shape(still, mesh, (cog_material){}), .up = 0.3f, .is_moved = {false, false}},
        {put_shape(still, mesh, (cog_material){}), .up = 0.4f, .is_moved = {false, true}},
        {put_shape(still, mesh, (cog_material){}), .up = 0.6f, .is_moved = {true, true}},
        {put_shape(still, mesh, (cog_material){}), .up = 0.3f, .left = -0.3f, .is_moved = {true, true}},
        // Farther off, 0.67 pixels in the first.
        {put_shape((cog_transform){{100, 0, 0}, unturned, unscaled}, mesh, (cog_material){}), .up = 0.6f,
         .is_moved = {false, true}},
        {put_shape((cog_transform){{}, unturned, {1, 4, 1}}, mesh, (cog_material){}), .up = 0.2f,
         .is_moved = {true, true}},
        {put_enlarged(small), .up = 0.6f, .is_moved = {true, true}},
        {put_shape(still, small, (cog_material){}), .up = 0.6f, .is_moved = {false, false}},
        {put_shape(still, small, (cog_material){}), .turn = 0.01f, .is_moved = {true, true}},
    };
    constexpr int shown_count = sizeof shown / sizeof *shown;
    for (int i = 0; i < shown_count; i++) {
        if (shown[i].up != 0) CHECK(set(shown[i].entity, "Up", shown[i].up));
        if (shown[i].left != 0) CHECK(set(shown[i].entity, "Left", shown[i].left));
        if (shown[i].turn != 0) CHECK(set(shown[i].entity, "Turn", shown[i].turn));
    }
    measured_views[0] = make_view(1, (cog_scene_detail){{-100, 0, 0}, 100, false});
    measured_views[1] = make_view(1, (cog_scene_detail){{}, 3, true});
    platform_api->on_render(render_measured, nullptr);
    CHECK(step_until_mesh_ready(mesh) && step_until_mesh_ready(small));
    CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/lit")) && step_until_dispatch_ready());
    CHECK_DISPATCHES(2 + 1); // both meshes for the first view, and one again for what the second is closer to
    for (int i = 0; i < shown_count; i++)
        for (int view = 0; view < 2; view++)
            CHECK_EQ_INT(shown[i].is_moved[view], given[view][shown[i].entity.index] != 0);

    // The camera's view, of a pixel for each unit, and a light's, which has ten and goes by the camera's.
    const cog_entity entity = shown[2].entity;
    measured_views[0] = (cog_scene_pass){.name = "color", .camera = scene_camera};
    for (int scale = 1; scale <= 2; scale++) {
        scene_api->set_detail((float)scale);
        measured_views[1] = make_view(
            10, scene_api->camera_get_detail(scene, scene_camera, (cog_size){target_width, target_height}));
        CHECK(platform_api->test_step());
        for (int view = 0; view < 2; view++) CHECK_EQ_INT(scale == 2, given[view][entity.index] != 0);
    }

    // At the detail of 2 a weight of 0.6 moves it by 1.2 pixels in both views, and one of 0.001 by 0.002. What is set
    // between the views counts for neither.
    static const struct {
        float weight, smallest, between;
        bool is_moved;
    } steps[] = {{0.6f, 1.5f, 1.5f, false}, {0.6f, 1.5f, 0, false}, {0.6f, 1.1f, 1.1f, true},
                 {0.001f, 0.01f, 0.01f, false}, {0.001f, 0, 0, true}};
    for (size_t i = 0; i < sizeof steps / sizeof *steps; i++) {
        CHECK(set(entity, "Up", steps[i].weight));
        smallest_morph = steps[i].smallest;
        smallest_between = steps[i].between;
        CHECK(platform_api->test_step());
        for (int view = 0; view < 2; view++) CHECK_EQ_INT(steps[i].is_moved, given[view][entity.index] != 0);
    }
}

BODY(check_pixel_measure)

TEST_CHILD(measures_pixels) {
    compose_counting();
    run_offscreen(body_check_pixel_measure);
}

TEST(a_mesh_is_moved_in_the_first_view_where_its_targets_together_take_a_vertex_as_far_as_is_set_or_turn_normals_alone) {
    struct test_child child;
    SPAWN(measures_pixels, &child);
    check_child(&child);
}

// ---- more than a frame takes

static void check_limit(void) {
    enum { SHAPE_COUNT = 80, SHAPE_VERTEX_COUNT = 100000, FITTING_COUNT = 78 }; // 120 MiB are 7 864 320 vertices
    core_api->on_log(count_warnings, nullptr);
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    static cog_vec3 corners[SHAPE_VERTEX_COUNT];
    static const cog_vec3 up[3] = {{0, 1, 0}};
    const cog_mesh small = create_morph_mesh(core_api->new_resource_id(), &(cog_morph_target){"Up", COG_BYTES(up)}, 1);
    corners[0].y = 1;
    const cog_mesh large = mesh_anim_api->morph_mesh_create(
        core_api->new_resource_id(), (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}}, COG_BYTES(corners), (cog_bytes){},
        &(cog_morph_target){"Up", COG_BYTES(corners)}, 1);
    const cog_transform still = {{}, unturned, unscaled};
    cog_entity shapes[SHAPE_COUNT];
    for (int i = 0; i < SHAPE_COUNT; i++) {
        shapes[i] = put_shape(still, large, (cog_material){});
        CHECK(set(shapes[i], "Up", 1));
    }
    const cog_entity other = put_shape(still, small, (cog_material){});
    CHECK(set(other, "Up", 1));
    platform_api->on_render(render_two_views, nullptr);
    CHECK(step_until_mesh_ready(small) && step_until_mesh_ready(large));
    CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/lit")) && step_until_dispatch_ready());
    scene_inspect(true);

    for (int frame = 0; frame < 2; frame++) {
        CHECK_DISPATCHES(2);
        check_morphed(FITTING_COUNT + 1, FITTING_COUNT * SHAPE_VERTEX_COUNT + 3);
        CHECK(given[0][other.index]);
        for (int i = 0; i < SHAPE_COUNT; i++) CHECK(was_drawn(shapes[i]));
        CHECK_EQ_INT(0, memcmp(given[0], given[1], sizeof given[0]));
    }
    CHECK_EQ_UINT(1, warning_count);
    CHECK(strstr(logged, "is drawn in its mesh's own shape"));

    // Those left find room once others need none.
    for (int i = 0; i < SHAPE_COUNT - FITTING_COUNT; i++) CHECK(set(shapes[i], "Up", 0));
    CHECK_DISPATCHES(2);
    for (int i = 0; i < SHAPE_COUNT; i++) CHECK(!given[0][shapes[i].index] == (i < SHAPE_COUNT - FITTING_COUNT));
}

BODY(check_limit)

TEST_CHILD(passes_the_limit) {
    compose_counting();
    run_offscreen(body_check_limit);
}

TEST(what_a_frame_has_no_room_to_move_is_drawn_in_its_own_shape_with_one_warning) {
    struct test_child child;
    SPAWN(passes_the_limit, &child);
    check_child(&child);
}
