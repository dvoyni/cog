// Meshes over one pair of buffers, and a list that owns its meshes (scene/shared_mesh.h; architecture.md, Scene,
// Levels of detail), each in a child: on builtin gfx, parts drawn and counted each by its own triangles, one by a list;
// then on headless, the buffers there until the last mesh goes, in any order, from a job and with an id unloaded;
// what is refused, with no mesh left and its extras let go of; and a device loss, after which a loader and a list's
// maker bring all back into the same handles.

#include "scene/builtin/scene.h"
#include "scene/shared_mesh.h"
#include "cog.h"
#include "metrics.h"
#include "offscreen.h"
#include "run.h"
#include "test.h"

#include <string.h>

enum { PART_COUNT = 3 };

// Squares one after the other, the first 1 wide about 0 and each next one 1 further right.
static float vertices[PART_COUNT * 4][3];
static uint32_t indices[PART_COUNT * 6];

static const cog_mesh_layout position_only = {{COG_GFX_VERTEX_FLOAT32X3}};
static const char loaded[] = "shared/loaded.mesh", loaded_second[] = "shared/loaded.mesh#1",
                  loaded_third[] = "shared/loaded.mesh#2";

// Makes the squares' meshes into resources.
static bool make_shared(const cog_resource resources[PART_COUNT], cog_mesh meshes[PART_COUNT]) {
    static const float corners[4][2] = {{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}};
    static const uint32_t triangles[6] = {0, 1, 2, 0, 2, 3};
    scene_shared_mesh parts[PART_COUNT];
    for (uint32_t p = 0; p < PART_COUNT; p++) {
        for (int i = 0; i < 4; i++) {
            vertices[p * 4 + i][0] = corners[i][0] + (float)p;
            vertices[p * 4 + i][1] = corners[i][1];
        }
        for (int i = 0; i < 6; i++) indices[p * 6 + i] = p * 4 + triangles[i];
        parts[p] = (scene_shared_mesh){resources[p], p * 4, 4, p * 6, 6, nullptr};
    }
    return scene_mesh_create_shared(position_only, COG_BYTES(vertices), COG_BYTES(indices), parts, PART_COUNT, meshes);
}

static void make_new(cog_mesh meshes[PART_COUNT]) {
    cog_resource resources[PART_COUNT];
    for (int i = 0; i < PART_COUNT; i++) resources[i] = core_api->new_resource_id();
    CHECK(make_shared(resources, meshes));
}

// The buffers mesh draws from, once it is ready.
typedef struct buffer_pair {
    uint64_t vertices, indices;
} buffer_pair;

static buffer_pair wait_for_buffers(cog_mesh mesh) {
    if (!step_until_mesh_ready(mesh)) return (buffer_pair){};
    const scene_mesh *drawn = scene_mesh_ready(mesh, "test");
    return (buffer_pair){drawn->vertices.id, drawn->indices.id};
}

// How many of the pair are there still, lost or not.
static int count_buffers(buffer_pair pair) {
    const cog_resource_type *type = gfx_resource_type_get(COG_GFX_RESOURCE_BUFFER);
    return !!core_api->resource_object(pair.vertices, type, nullptr, nullptr, nullptr) +
           !!core_api->resource_object(pair.indices, type, nullptr, nullptr, nullptr);
}

// Steps until what was destroyed has gone.
static void step_until_gone(void) {
    CHECK(platform_api->test_step() && platform_api->test_step());
}

// ---- drawn

static void drawing(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    const cog_gfx_shader shader = gfx_api->shader_get("cog:shaders/unlit");
    const cog_material unlit =
        scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader});
    cog_mesh meshes[PART_COUNT];
    make_new(meshes);
    const cog_mesh_lods lods = scene_api->mesh_lods_create(
        core_api->new_resource_id(), (cog_mesh_lod[]){{meshes[2]}, {meshes[1], .pixels = 1}}, 2);
    const cog_component components[] = {scene_api->transform_component(), scene_api->material_component(),
                                        scene_api->mesh_component()},
                        listed[] = {components[0], components[1], scene_api->mesh_lods_component()};
    // The first at -200, and the last, by its list, at 200: 2 squares right of its entity.
    const cog_transform left = {{-200, 0, 0}, cog_quat_identity(), {100, 100, 1}},
                        middle = {{0, 0, 0}, cog_quat_identity(), {100, 100, 1}};
    make_entity(components, (const void *const[]){&left, &unlit, &meshes[0]}, 3);
    make_entity(listed, (const void *const[]){&middle, &unlit, &lods}, 3);
    CHECK(settle_shader(shader));
    for (int i = 0; i < PART_COUNT; i++) {
        CHECK(step_until_mesh_ready(meshes[i]));
        const cog_box box = scene_api->mesh_get_bounds(meshes[i]);
        CHECK_EQ_FLOAT((float)i - 0.5f, box.min.x, 0);
        CHECK_EQ_FLOAT((float)i + 0.5f, box.max.x, 0);
    }
    PROBE({AT(-200, 0), WHITE}, {AT(-240, -40), WHITE}, {AT(-100, 0), BLUE}, {AT(0, 0), BLUE}, {AT(100, 0), BLUE},
          {AT(200, 0), WHITE}, {AT(240, 40), WHITE}, {AT(300, 0), BLUE});
    CHECK_EQ_FLOAT(4, find_metric("cog.gfx.triangles").value, 0);
}

BODY(drawing)

TEST_CHILD(draws_shared) {
    test_register_builtins();
    cog_core_metrics_register();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing);
}

TEST(meshes_that_share_buffers_draw_and_bound_and_count_each_its_own_triangles) {
    struct test_child child;
    SPAWN(draws_shared, &child);
    check_child(&child);
}

// ---- the buffers go with the last

static cog_mesh loaded_meshes[PART_COUNT];

static void load_shared(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    CHECK(make_shared((cog_resource[]){res, core_api->resource_id(loaded_second), core_api->resource_id(loaded_third)},
                      loaded_meshes));
}

static bool destroy_one(void *mesh, uint32_t) {
    scene_api->mesh_destroy(*(const cog_mesh *)mesh);
    return true;
}

static void letting_go(void) {
    static const int orders[][PART_COUNT] = {{0, 1, 2}, {2, 1, 0}, {1, 2, 0}};
    for (int order = 0; order < 3; order++) {
        cog_mesh meshes[PART_COUNT];
        make_new(meshes);
        const buffer_pair pair = wait_for_buffers(meshes[0]);
        for (int i = 0; i < PART_COUNT; i++) {
            CHECK_EQ_INT(2, count_buffers(pair));
            run_job(destroy_one, &meshes[orders[order][i]], 1);
            step_until_gone();
        }
        CHECK_EQ_INT(0, count_buffers(pair));
    }

    // One destroyed before it was ever ready, the others still come.
    cog_mesh meshes[PART_COUNT];
    make_new(meshes);
    scene_api->mesh_destroy(meshes[0]);
    const buffer_pair pair = wait_for_buffers(meshes[1]);
    step_until_gone();
    CHECK_EQ_INT(2, count_buffers(pair));
    CHECK(scene_mesh_ready(meshes[2], "test"));
    scene_api->mesh_destroy(meshes[1]);
    scene_api->mesh_destroy(meshes[2]);
    step_until_gone();
    CHECK_EQ_INT(0, count_buffers(pair));

    // All unloaded with their id.
    core_api->resources_load((const char *const[]){loaded}, 1);
    CHECK(settle_id(loaded) && loaded_meshes[0].id);
    const buffer_pair own = wait_for_buffers(loaded_meshes[2]);
    CHECK_EQ_INT(2, count_buffers(own));
    core_api->resources_unload((const char *const[]){loaded}, 1);
    step_until_gone();
    CHECK_EQ_INT(0, count_buffers(own));
}

BODY(letting_go)

TEST_CHILD(lets_go_of_shared) {
    test_register_headless();
    test_get_apis();
    core_api->loader_register(loaded, 0, load_shared, nullptr);
    run_offscreen(body_letting_go);
}

TEST(shared_buffers_go_with_the_last_mesh_destroyed_or_unloaded_in_any_order) {
    struct test_child child;
    SPAWN(lets_go_of_shared, &child);
    check_child(&child);
}

// ---- refused

static uint32_t release_count;

static void count_release(void *) {
    release_count++;
}

// Checks that two parts of a square, the second one second, are refused with error, and their extras let go of.
static void check_refused(const char *error, scene_shared_mesh second) {
    const cog_mesh_extra extra = {.release = count_release};
    scene_shared_mesh parts[] = {{core_api->new_resource_id(), 0, 4, 0, 6, &extra}, second};
    parts[1].extra = &extra;
    cog_mesh meshes[2];
    release_count = 0;
    CHECK(!scene_mesh_create_shared(position_only, COG_BYTES(vertices), COG_BYTES(indices), parts, 2, meshes));
    CHECK(strstr(core_api->get_last_error(), error));
    step_until_gone();
    CHECK_EQ_UINT(2, release_count);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, state_of(parts[0].res.id, &scene_mesh_resource));
}

static void refusing(void) {
    cog_mesh meshes[PART_COUNT];
    make_new(meshes);
    const cog_resource res = core_api->new_resource_id();
    check_refused("parts[1] has 4 vertices from 9, of 12", (scene_shared_mesh){res, 9, 4, 6, 6});
    check_refused("parts[1] has 6 indices from 15, no whole number of triangles of the 18",
                  (scene_shared_mesh){res, 4, 4, 15, 6});
    check_refused("parts[1] has 0 indices from 6", (scene_shared_mesh){res, 4, 4, 6, 0});
    check_refused("parts[1]'s index 0 is 4, none of its own vertices", (scene_shared_mesh){res, 5, 4, 6, 6});
    // Into the handle of a mesh that is there, which stays.
    check_refused("holds a mesh already", (scene_shared_mesh){{meshes[0].id}, 4, 4, 6, 6});
    CHECK(step_until_mesh_ready(meshes[0]));

    scene_api->mesh_update(meshes[0], COG_BYTES(vertices), COG_BYTES(indices));
    CHECK_EQ_STR("scene_api->mesh_update: its buffers are shared: make a new one",
                 core_api->get_last_error());

    // A list refused has its meshes go too.
    const buffer_pair pair = wait_for_buffers(meshes[2]);
    const cog_mesh_lod levels[] = {{meshes[0]}, {meshes[1], .pixels = -1}, {meshes[2]}};
    CHECK_EQ_UINT(0, scene_mesh_lods_create_owning(core_api->new_resource_id(), levels, PART_COUNT).id);
    step_until_gone();
    CHECK_EQ_INT(0, count_buffers(pair));
}

BODY(refusing)

TEST_CHILD(refuses_shared) {
    test_register_headless();
    test_get_apis();
    run_offscreen(body_refusing);
}

TEST(what_is_no_part_of_shared_buffers_is_refused_with_no_mesh_made_and_an_update_of_one_that_shares_is_too) {
    struct test_child child;
    SPAWN(refuses_shared, &child);
    CHECK_EQ_INT(0, child.exit_code);
}

// ---- a list that owns its meshes, and a lost device

static cog_mesh_lods make_owning(cog_resource res, cog_mesh meshes[PART_COUNT]) {
    make_new(meshes);
    return scene_mesh_lods_create_owning(
        res, (cog_mesh_lod[]){{meshes[0]}, {meshes[1], .pixels = 200}, {meshes[2], .pixels = 50}}, PART_COUNT);
}

static cog_mesh_lods made_rendering;
static cog_mesh rendering_meshes[PART_COUNT];

static void make_while_rendering(void *, cog_gfx_texture) {
    if (!made_rendering.id) made_rendering = make_owning(core_api->new_resource_id(), rendering_meshes);
}

static void losing(void) {
    core_api->resources_load((const char *const[]){loaded}, 1);
    CHECK(settle_id(loaded) && loaded_meshes[0].id);
    const buffer_pair loaded_pair = wait_for_buffers(loaded_meshes[0]);
    cog_mesh meshes[PART_COUNT], remade[PART_COUNT], late[PART_COUNT];
    const cog_mesh_lods lods = make_owning(core_api->new_resource_id(), meshes);
    const buffer_pair pair = wait_for_buffers(meshes[0]);
    CHECK_EQ_UINT(PART_COUNT, scene_api->mesh_lods_get_count(lods));
    make_new(late);
    wait_for_buffers(late[0]);

    platform_api->test_lose_device();
    while (scene_api->mesh_lods_get_count(lods)) CHECK(platform_api->test_step());
    // A list made of meshes that went already goes the way of one that was there.
    const cog_mesh_lods lost = scene_mesh_lods_create_owning(core_api->new_resource_id(), &(cog_mesh_lod){late[0]}, 1);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(0, scene_api->mesh_lods_get_count(lost));

    // The id's come back by their loader, over new buffers, in their handles.
    CHECK(settle_id(loaded));
    const buffer_pair reloaded_pair = wait_for_buffers(loaded_meshes[0]);
    CHECK_EQ_UINT(reloaded_pair.vertices, wait_for_buffers(loaded_meshes[2]).vertices);
    CHECK_EQ_INT(2, count_buffers(reloaded_pair));
    CHECK_EQ_INT(0, count_buffers(loaded_pair));

    // The list made again into its handle, whose meshes of before go.
    CHECK_EQ_UINT(lods.id, make_owning((cog_resource){lods.id}, remade).id);
    CHECK_EQ_UINT(PART_COUNT, scene_api->mesh_lods_get_count(lods));
    const buffer_pair remade_pair = wait_for_buffers(remade[0]);
    CHECK_EQ_INT(0, count_buffers(pair));
    CHECK_EQ_INT(2, count_buffers(remade_pair));
    scene_api->mesh_lods_destroy(lods);
    step_until_gone();
    CHECK_EQ_INT(0, count_buffers(remade_pair));

    // Made in the render callback, where all is ready at once, and there still as the game quits.
    platform_api->on_render(make_while_rendering, nullptr);
    CHECK(platform_api->test_step());
    CHECK(made_rendering.id && scene_mesh_ready(rendering_meshes[2], "test"));
}

BODY(losing)

TEST_CHILD(loses_shared) {
    test_register_headless();
    test_get_apis();
    core_api->loader_register(loaded, 0, load_shared, nullptr);
    run_offscreen(body_losing);
}

TEST(shared_meshes_and_a_list_that_owns_them_are_lost_together_and_made_again_in_their_handles) {
    struct test_child child;
    SPAWN(loses_shared, &child);
    check_child(&child);
}
