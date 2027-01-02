// What another module puts on a mesh (api.md, scene, cog_mesh_extra; architecture.md, Scene), by a module of the
// test's own, in children on headless: its flag, which chooses the variant of a shader that tests it and makes nothing
// of its own for one that does not; its data, given back while the mesh is ready; an update refused, one held while the
// mesh loads too; and the data released once, on the main thread and between frames, for a mesh refused, destroyed,
// loaded again, lost with its device, unloaded, and there still as the game quits.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "run.h"
#include "scene_run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

static const cog_mesh_layout position_only = {{COG_GFX_VERTEX_FLOAT32X3}};
static const float triangle[] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
static const char loaded[] = "extra/loaded.mesh";

// The module's data, a count of its releases each.
static uint32_t releases[8];

static void release(void *data) {
    CHECK_EQ_UINT(0, core_api->job_get_thread_index());
    ++*(uint32_t *)data;
}

static cog_mesh make_flagged(cog_resource res, cog_mesh_layout layout, uint32_t *data, const char *flag) {
    const cog_mesh_extra extra = {.flag = flag, .data = data, .release = release};
    return scene_api->mesh_create_with_extra(res, layout, COG_BYTES(triangle), (cog_bytes){}, &extra);
}

static cog_mesh make(uint32_t *data) {
    return make_flagged(core_api->new_resource_id(), position_only, data, nullptr);
}

// ---- its flag

#define VERTEX "@vertex fn vs_color(@location(0) p: vec3f) -> @builtin(position) vec4f { return vec4f(p, 1.0); }\n"

// Gives the pipelines that draw plain and flagged, 0 for none, with a material of the shader of wgsl.
static void find_pipelines(const char *wgsl, cog_mesh plain, cog_mesh flagged, uint64_t pipelines[2]) {
    const cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), wgsl, nullptr, 0);
    const cog_material material =
        scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader});
    CHECK(step_until_shader_ready(shader));
    const cog_gfx_targets targets = {.depth = COG_GFX_FORMAT_DEPTH32F, .samples = 1};
    const cog_mesh meshes[] = {plain, flagged};
    // The first time asks for the variants.
    for (int time = 0; time < 2; time++) {
        for (int i = 0; i < 2; i++)
            pipelines[i] = scene_material_pipeline(material, &(cog_scene_pass){.name = "color"},
                                                   scene_mesh_ready(meshes[i], "test"), false, false, 0,
                                                   (scene_flag_names){}, &targets, "test")
                               .pipeline.id;
        CHECK(step_until_variants_ready());
    }
}

static void choosing_by_its_flag(void) {
    char flag[] = "HAS_SHAPES";
    const cog_mesh plain = make(&releases[0]);
    const cog_mesh flagged = make_flagged(core_api->new_resource_id(), position_only, &releases[1], flag);
    flag[4] = 'X'; // copied
    CHECK(step_until_mesh_ready(plain) && step_until_mesh_ready(flagged));
    CHECK_EQ_STR("HAS_SHAPES", scene_api->mesh_get_extra(flagged)->flag);

    // One that draws with the flag alone, then one that tests another.
    uint64_t pipelines[2];
    find_pipelines("//#if HAS_SHAPES\n" VERTEX "//#endif\n", plain, flagged, pipelines);
    CHECK_EQ_UINT(0, pipelines[0]);
    CHECK(pipelines[1]);
    find_pipelines("//#if HAS_OTHERS\nconst on = 1;\n//#endif\n" VERTEX, plain, flagged, pipelines);
    CHECK(pipelines[0]);
    CHECK_EQ_UINT(pipelines[0], pipelines[1]);
}

BODY(choosing_by_its_flag)

TEST_CHILD(chooses_by_its_flag) {
    test_register_headless();
    test_get_apis();
    run_offscreen(body_choosing_by_its_flag);
}

TEST(a_shader_testing_a_meshs_flag_has_a_variant_for_it_and_one_that_does_not_draws_every_mesh_by_one_pipeline) {
    struct test_child child;
    SPAWN(chooses_by_its_flag, &child);
    check_child(&child);
}

// ---- its data released

// The data each load of the mesh gives it.
static uint32_t *loading_data;

static void load_mesh(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    make_flagged(res, position_only, loading_data, "HAS_SHAPES");
}

static void check_releases(int line, const uint32_t (*expected)[8]) {
    for (int i = 0; i < 8; i++) {
        char message[64];
        snprintf(message, sizeof message, "data %d is released %u times, not %u", i, releases[i], (*expected)[i]);
        test_check(releases[i] == (*expected)[i], __FILE__, line, message);
    }
}

#define CHECK_RELEASES(...) check_releases(__LINE__, &(const uint32_t[8]){__VA_ARGS__})

static void refusing(void) {
    const cog_mesh made = make(&releases[7]);
    make_flagged((cog_resource){}, position_only, &releases[0], nullptr);
    make_flagged(core_api->new_resource_id(), (cog_mesh_layout){}, &releases[1], nullptr);
    make_flagged(core_api->new_resource_id(), position_only, &releases[2], "SHAPES");
    // Into a handle that holds a mesh.
    CHECK_EQ_UINT(0, make_flagged((cog_resource){made.id}, position_only, &releases[3], nullptr).id);
    CHECK_RELEASES(0);
    CHECK(platform_api->test_step() && platform_api->test_step());
    CHECK_RELEASES(1, 1, 1, 1);
    scene_api->mesh_destroy(made);
    CHECK_RELEASES(1, 1, 1, 1);
    CHECK(platform_api->test_step() && platform_api->test_step());
    CHECK_RELEASES(1, 1, 1, 1, 0, 0, 0, 1);
}

static void losing(void) {
    loading_data = &releases[0];
    const cog_mesh mesh = scene_api->mesh_get(loaded), own = make(&releases[1]);
    CHECK(settle_id(loaded) && step_until_mesh_ready(own));
    CHECK(scene_api->mesh_get_extra(mesh)->data == &releases[0]);
    // Loaded again, a mesh there still is kept, and the new one's data goes.
    loading_data = &releases[2];
    core_api->resource_reload(loaded);
    CHECK(settle_id(loaded) && platform_api->test_step());
    CHECK_RELEASES(0, 0, 1);
    CHECK(scene_api->mesh_get_extra(mesh)->data == &releases[0]);
    // Lost, its reload brings data anew, and the game's own mesh waits for the game with none.
    loading_data = &releases[3];
    platform_api->test_lose_device();
    while (!releases[0]) CHECK(platform_api->test_step());
    CHECK(settle_id(loaded) && step_until_mesh_ready(mesh));
    CHECK_RELEASES(1, 1, 1);
    CHECK(scene_api->mesh_get_extra(mesh)->data == &releases[3]);
    CHECK(!scene_api->mesh_get_extra(own));
    scene_api->mesh_destroy(own);
    core_api->resources_unload((const char *const[]){loaded}, 1);
    CHECK_RELEASES(1, 1, 1);
    CHECK(platform_api->test_step() && platform_api->test_step());
    CHECK_RELEASES(1, 1, 1, 1);
    // There still as the game quits, and one let go of in its last frame.
    make(&releases[4]);
    scene_api->mesh_destroy(make(&releases[5]));
}

BODY(refusing)
BODY(losing)

TEST_CHILD(releases_the_refused) {
    test_register_headless();
    test_get_apis();
    run_offscreen(body_refusing);
}

TEST_CHILD(releases_the_lost) {
    test_register_headless();
    test_get_apis();
    core_api->loader_register(loaded, 0, load_mesh, nullptr);
    run_offscreen(body_losing);
    CHECK_RELEASES(1, 1, 1, 1, 1, 1);
}

TEST(a_meshs_data_is_released_once_and_never_inside_the_call_for_a_mesh_refused_or_destroyed) {
    struct test_child child;
    SPAWN(releases_the_refused, &child);
    CHECK(strstr(child.output, "scene_api->mesh_create_with_extra: layout has no position at location 0"));
    CHECK(strstr(child.output, "scene_api->mesh_create_with_extra: extra->flag begins with no HAS_"));
    CHECK_EQ_INT(0, child.exit_code);
}

TEST(a_meshs_data_is_released_once_as_it_is_loaded_again_lost_with_its_device_unloaded_and_as_the_game_quits) {
    struct test_child child;
    SPAWN(releases_the_lost, &child);
    check_child(&child);
}

// ---- read until the frame ends, and no update

static cog_mesh read_mesh;
static const cog_mesh_extra *read_extra;

static void destroy_what_is_read(void *) {
    if (read_extra) return;
    read_extra = scene_api->mesh_get_extra(read_mesh);
    scene_api->mesh_destroy(read_mesh);
}

static bool has_rendered;

static void render_what_is_read(void *, cog_gfx_texture) {
    if (!read_extra) return;
    if (!has_rendered) CHECK_EQ_UINT(0, *(const uint32_t *)read_extra->data);
    has_rendered = true;
}

static void reading_and_updating(void) {
    read_mesh = make(&releases[0]);
    CHECK(step_until_mesh_ready(read_mesh));
    const cog_mesh mesh = scene_api->mesh_create_with_extra(core_api->new_resource_id(), position_only,
                                                            COG_BYTES(triangle), (cog_bytes){}, nullptr);
    CHECK(step_until_mesh_ready(mesh));
    CHECK(!scene_api->mesh_get_extra(mesh));
    CHECK(!scene_api->mesh_get_extra((cog_mesh){}));
    platform_api->on_render(render_what_is_read, nullptr);
    platform_api->on_update(destroy_what_is_read, nullptr);
    while (!has_rendered) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(1, releases[0]);
    CHECK_EQ_STR("", core_api->get_last_error());

    // Refused at once, and where it was held while the mesh loaded.
    const cog_mesh own = make(&releases[1]);
    scene_api->mesh_update(own, COG_BYTES(triangle), (cog_bytes){});
    CHECK_EQ_STR("scene_api->mesh_update: made with an extra, it takes no update: make a new one",
                 core_api->get_last_error());
    loading_data = &releases[2];
    const cog_mesh late = scene_api->mesh_get(loaded);
    scene_api->mesh_update(late, COG_BYTES(triangle), (cog_bytes){});
    CHECK(settle_id(loaded));
}

BODY(reading_and_updating)

TEST_CHILD(reads_and_updates) {
    test_register_headless();
    test_get_apis();
    core_api->loader_register(loaded, 0, load_mesh, nullptr);
    run_offscreen(body_reading_and_updating);
}

TEST(a_meshs_data_is_there_until_the_frame_it_is_destroyed_in_ends_and_such_a_mesh_takes_no_update) {
    struct test_child child;
    SPAWN(reads_and_updates, &child);
    const char *refused = strstr(child.output, "made with an extra, it takes no update");
    CHECK(refused && strstr(refused + 1, "made with an extra, it takes no update"));
    CHECK_EQ_INT(0, child.exit_code);
}
