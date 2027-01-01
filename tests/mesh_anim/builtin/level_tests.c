// Characters and faces at the level of detail each view shows (architecture.md, Scene, Levels of detail, and Morph
// targets, How the vertices are moved), each test in a child: on headless, what the rows of two views are given, each
// mesh of an entity its own moved vertices once a frame and all of them the same joints' matrices, with the targets and
// the box of the full mesh alone; and by pixels, a skinned mesh with targets in the midst of a fade, bent and moved
// alike on both levels, beside a level with neither.

#include "mesh_anim/characters.h"
#include "mesh_anim/builtin/moving.h"
#include "scene/builtin/offscreen.h"
#include "gfx_calls.h"
#include "metrics.h"
#include "run.h"
#include "test.h"

#include "cog.h"

// An entity below parent that draws the levels of meshes, with skin where that is not 0.
static cog_entity put_listed(cog_entity parent, const cog_mesh_lod levels[2], cog_material_lods materials,
                             cog_skin skin) {
    const cog_mesh_lods list = scene_api->mesh_lods_create(core_api->new_resource_id(), levels, 2);
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->node_component(),
                                               scene_api->mesh_lods_component(), scene_api->material_lods_component(),
                                               mesh_anim_api->skin_component()},
                       (const void *const[]){&(cog_transform){{}, unturned, unscaled}, &(cog_node){.parent = parent},
                                             &list, &materials, &skin}, skin.id ? 5 : 4);
}

// A list of two materials on shader, the first red and the second green.
static cog_material_lods make_materials(cog_gfx_shader shader) {
    cog_material materials[2];
    for (int i = 0; i < 2; i++) {
        materials[i] = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader});
        scene_api->material_set_var(materials[i], "base_color", (const float[]){!i, i, 0, 1}, 4);
    }
    return scene_api->material_lods_create(core_api->new_resource_id(), materials, 2);
}

// ---- what each row is given

static struct told_row {
    cog_entity entity;
    uint32_t first_joint, first_vertex;
} told[2][8];
static uint32_t told_counts[2], view_count;

static void keep_told(void *, void *data) {
    const cog_scene_draw_data *draw = data;
    const uint32_t view = view_count++;
    CHECK(view < 2);
    CHECK(draw->entity_count <= 8);
    told_counts[view] = draw->entity_count;
    for (uint32_t i = 0; i < draw->entity_count; i++)
        told[view][i] = (struct told_row){draw->entities[i], draw->first_joints[i], draw->first_vertices[i]};
}

// The first of entity's count rows in view, NULL where it has another number of them.
static const struct told_row *find_rows(uint32_t view, cog_entity entity, uint32_t count) {
    const struct told_row *first = nullptr;
    uint32_t found = 0;
    for (uint32_t i = 0; i < told_counts[view]; i++)
        if (cog_entity_equal(told[view][i].entity, entity) && !found++) first = &told[view][i];
    return found == count ? first : nullptr;
}

static float view_sizes[2]; // of a mesh from create_morph_mesh in each view, in pixels

static void render_sizes(void *, cog_gfx_texture target) {
    view_count = 0;
    scene_api->update(scene);
    for (int i = 0; i < 2; i++) {
        const cog_scene_pass pass = {.name = "color", .view = cog_mat4_identity(),
                                     .projection = cog_mat4_ortho(-100, 100, -100, 100, -100, 100),
                                     .detail = {.pixels = view_sizes[i] / 141.42136f, .is_orthographic = true},
                                     .targets.color[0] = {.texture = target, .keep = true}};
        scene_api->draw(scene, &pass);
    }
}

// Steps one frame of views that show the meshes at those sizes, and checks how many dispatches that made.
static void step_sizes(float first, float second, int64_t dispatch_count) {
    view_sizes[0] = first;
    view_sizes[1] = second;
    const int64_t before = TEST_GFX_CALLS(dispatch);
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(dispatch_count, TEST_GFX_CALLS(dispatch) - before);
}

static void check_rows(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    static const cog_vec3 up[3] = {{0, 10, 0}, {0, 10, 0}, {0, 10, 0}};
    const cog_morph_target targets[] = {{"Up", .positions = COG_BYTES(up)}, {"Extra", .positions = COG_BYTES(up)}};
    const cog_mesh full = create_morph_mesh(core_api->new_resource_id(), targets, 1),
                   simpler = create_morph_mesh(core_api->new_resource_id(), targets, 2),
                   plain = create_morph_mesh(core_api->new_resource_id(), nullptr, 0);
    const cog_joint root = {"root", nullptr, {{}, unturned, unscaled}};
    const cog_skeleton skeleton = create_skeleton(&root, 1);
    const cog_skin_joint bound = {"root", cog_mat4_identity(), {{-50, -50, 0}, {50, 50, 0}}};
    const cog_skin skin =
        mesh_anim_api->skin_create(core_api->new_resource_id(), &(cog_skin_desc){skeleton, &bound, 1});
    const cog_entity hero =
        create_character(scene_world, (cog_entity){}, (cog_transform){{}, unturned, unscaled}, skeleton);
    const cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit");
    const cog_material_lods materials = make_materials(unlit);
    // Each begins to fade at 100 pixels and has faded at 80; the last from one material to another alone.
    const cog_entity body = put_listed(hero, (cog_mesh_lod[]){{full}, {simpler, 100}}, materials, skin),
                     face = put_listed(hero, (cog_mesh_lod[]){{full}, {plain, 100}}, materials, (cog_skin){}),
                     painted = put_listed(hero, (cog_mesh_lod[]){{full}, {full, 100}}, materials, (cog_skin){});
    CHECK(mesh_anim_api->morph_set_weight(scene, hero, "Up", 1));
    view_sizes[0] = 91; // two views of one size would be one
    view_sizes[1] = 90;
    platform_api->on_render(render_sizes, nullptr);
    CHECK(step_until_mesh_ready(full) && step_until_mesh_ready(simpler) && step_until_mesh_ready(plain));
    CHECK(step_until_shader_ready(unlit) && step_until_dispatch_ready());
    CHECK(platform_api->test_step()); // the buffer that holds all of it is made

    // The full mesh in the first view, and both in the second, which moves the simpler one alone.
    step_sizes(150, 90, 2);
    CHECK_EQ_FLOAT(3 + 1, find_metric("cog.mesh_anim.morphed_meshes").value, 0);
    const struct told_row *near = find_rows(0, body, 1), *fading = find_rows(1, body, 2);
    CHECK(near && fading);
    CHECK(near->first_joint && near->first_vertex && fading[1].first_vertex);
    CHECK_EQ_UINT(near->first_vertex, fading[0].first_vertex);
    CHECK(fading[1].first_vertex != near->first_vertex);
    for (int i = 0; i < 2; i++) CHECK_EQ_UINT(near->first_joint, fading[i].first_joint);
    near = find_rows(0, face, 1);
    fading = find_rows(1, face, 2);
    CHECK(near && fading && near->first_vertex);
    CHECK_EQ_UINT(near->first_vertex, fading[0].first_vertex);
    CHECK_EQ_UINT(0, fading[1].first_vertex);

    // Both in the first view, and the simpler one in the second.
    step_sizes(90, 50, 2);
    CHECK_EQ_FLOAT(3 + 1, find_metric("cog.mesh_anim.morphed_meshes").value, 0);
    fading = find_rows(0, body, 2);
    const struct told_row *far = find_rows(1, body, 1);
    CHECK(fading && far && far->first_vertex);
    CHECK_EQ_UINT(fading[1].first_vertex, far->first_vertex);
    for (int i = 0; i < 2; i++) CHECK_EQ_UINT(far->first_joint, fading[i].first_joint);
    fading = find_rows(0, painted, 2);
    CHECK(fading && fading[0].first_vertex);
    CHECK_EQ_UINT(fading[0].first_vertex, fading[1].first_vertex);

    // Far away too the full mesh says which targets there are and how large the box is.
    const char *name = nullptr;
    step_sizes(50, 49, 2);
    CHECK_EQ_UINT(1, mesh_anim_api->morph_get_targets(scene, body, &name, 1));
    CHECK_EQ_STR("Up", name);
    const cog_component bounds = scene_api->bounds_component();
    CHECK_EQ_FLOAT(60, ((const cog_bounds *)ecs_api->entity_read(scene_world, face, bounds))->box.max.y, 1e-3f);
    CHECK_EQ_FLOAT(60, ((const cog_bounds *)ecs_api->entity_read(scene_world, body, bounds))->box.max.y, 1e-3f);
    CHECK_EQ_UINT(0, warning_count);

    // One that the simpler mesh alone has moves that one, and no box.
    CHECK(mesh_anim_api->morph_clear_weight(scene, hero, nullptr));
    CHECK(mesh_anim_api->morph_set_weight(scene, body, "Extra", 1));
    step_sizes(90, 50, 1);
    fading = find_rows(0, body, 2);
    CHECK(fading && !fading[0].first_vertex && fading[1].first_vertex);
    CHECK_EQ_FLOAT(50, ((const cog_bounds *)ecs_api->entity_read(scene_world, body, bounds))->box.max.y, 1e-3f);
}

BODY(check_rows)

TEST_CHILD(gives_rows) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    cog_core_metrics_register();
    cog_api_register(COG_GFX_API, test_gfx_calls_gfx, nullptr);
    test_get_apis();
    core_api->on_log(count_warnings, nullptr);
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, keep_told, nullptr);
    run_offscreen(body_check_rows);
}

TEST(each_mesh_a_frame_shows_of_an_entity_is_moved_once_and_all_have_its_joints_its_targets_and_box_the_full_ones) {
    struct test_child child;
    SPAWN(gives_rows, &child);
    check_child(&child);
}

// ---- by pixels

// A square from -1 to 1 facing the camera that follows its first joint alone, and whose target Size moves its right
// side 2 further right. Its first vertices, unused_count of them, are of no triangle.
static cog_mesh make_bending_square(uint32_t unused_count) {
    static const float x[4] = {-1, 1, 1, -1}, y[4] = {-1, -1, 1, 1};
    struct {
        cog_vec3 position;
        uint8_t joints[4];
        float weights[4];
    } vertices[8] = {};
    cog_vec3 moved[8] = {};
    for (uint32_t i = 0; i < 4; i++) {
        vertices[unused_count + i] = (typeof(vertices[0])){{x[i], y[i], 0}, {0}, {1}};
        moved[unused_count + i].x = x[i] > 0 ? 2 : 0;
    }
    uint32_t indices[] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; i++) indices[i] += unused_count;
    const size_t count = unused_count + 4;
    const cog_morph_target size = {"Size", .positions = {moved, count * sizeof *moved}};
    return mesh_anim_api->morph_mesh_create(
        core_api->new_resource_id(),
        (cog_mesh_layout){{[0] = COG_GFX_VERTEX_FLOAT32X3, [5] = COG_GFX_VERTEX_UINT8X4,
                           [6] = COG_GFX_VERTEX_FLOAT32X4}},
        (cog_bytes){vertices, count * sizeof *vertices}, COG_BYTES(indices), &size, 1);
}

// Checks that every pixel of target within right and up of x, y is red or green and gives how much of them is green.
static float measure_green(const uint8_t *target, int32_t x, int32_t y, int32_t right, int32_t up) {
    uint32_t greens = 0;
    for (int32_t i = 0; i < right * up; i++) {
        const uint8_t *pixel = pixel_in(target, AT(x + i % right, y + up - i / right));
        const bool is_green = pixel[1] == 255;
        greens += is_green;
        if (!probe_near(pixel, is_green ? (const uint8_t[])GREEN : (const uint8_t[])RED, 0)) return -1;
    }
    return (float)greens / (float)(right * up);
}

static uint32_t count_lit(const uint8_t *target) {
    uint32_t count = 0;
    for (int32_t i = 0; i < target_width * target_height; i++) count += target[i * 4 + 1] || target[i * 4 + 2];
    return count;
}

static void check_fade(void) {
    core_api->on_log(count_warnings, nullptr);
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    // The arm 3 to the right of the hips and turned to the left.
    static const cog_joint bones[] = {{"hips", nullptr, {{}, {0, 0, 0, 1}, {1, 1, 1}}},
                                      {"arm", "hips", {{3, 0, 0}, QUARTER_TURN, {1, 1, 1}}}};
    const cog_skeleton skeleton = create_skeleton(bones, 2);
    const cog_skin_joint bound = {"arm", cog_mat4_identity(), {{-1, -1, 0}, {1, 1, 0}}};
    const cog_skin skin =
        mesh_anim_api->skin_create(core_api->new_resource_id(), &(cog_skin_desc){skeleton, &bound, 1});
    const cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit");
    const cog_material_lods materials = make_materials(unlit);
    // 56.6 pixels large, of 20 for each unit: half way through its fade, and past it.
    const cog_mesh full = make_bending_square(0);
    const cog_vec3 scale = {20, 20, 20};
    const float size = 56.568542f;
    const cog_entity left =
                         create_character(scene_world, (cog_entity){}, (cog_transform){{-200, 0, 0}, unturned, scale},
                                          skeleton),
                     right = create_character(scene_world, (cog_entity){},
                                              (cog_transform){{100, 0, 0}, unturned, scale}, skeleton);
    put_listed(left, (cog_mesh_lod[]){{full}, {make_bending_square(3), size / 0.9f}}, materials, skin);
    static const cog_vec3 corners[3] = {{-1, -1, 0}, {3, -1, 0}, {-1, 3, 0}};
    const cog_mesh stiff = scene_api->mesh_create(core_api->new_resource_id(),
                                                  (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}}, COG_BYTES(corners),
                                                  (cog_bytes){});
    put_listed(right, (cog_mesh_lod[]){{full}, {stiff, size * 2}}, materials, skin);
    CHECK(mesh_anim_api->morph_set_weight(scene, left, "Size", 1));
    CHECK(mesh_anim_api->morph_set_weight(scene, right, "Size", 1));
    CHECK(step_until_dispatch_ready() && settle_shader(unlit));
    static uint8_t target[target_width * target_height * 4];
    CHECK(read_whole_target(target));
    // Moved to twice its width and then bent upward, 60 to the right of the character: 40 wide and 80 high, by both.
    CHECK_EQ_FLOAT(0.5f, measure_green(target, -200 + 40, -20, 40, 80), 0.02f);
    // The triangle that stands at the character itself, with nothing beside it, nor beside the first.
    CHECK_EQ_FLOAT(1, measure_green(target, 100 - 20, -20, 40, 40), 0);
    CHECK_EQ_FLOAT(40 * 80 + 80 * 80 / 2, (float)count_lit(target), 80);
    CHECK_EQ_UINT(0, warning_count);
}

BODY(check_fade)

TEST_CHILD(fades_bent) {
    compose_moving();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_check_fade);
}

TEST(a_skinned_mesh_is_moved_and_bent_alike_on_both_levels_as_it_fades_and_a_level_with_neither_stands_stiff) {
    struct test_child child;
    SPAWN(fades_bent, &child);
    check_child(&child);
}
