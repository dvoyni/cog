// scene's metrics, read from core's list, in a child stepping a headless cog_test_run (architecture.md, Profiling): the
// entities drawn after culling once for each camera, whatever passes it draws and whatever view it shares, and the
// times of scene_api->update and scene_api->render_forward, each in the frames that make the call.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "metrics.h"
#include "run.h"
#include "scene_run.h"
#include "test.h"

static bool updating = true, drawing = true;

// Updates and draws the scene, each where asked, then draws one camera's view again in a pass of the game's own.
static void render_twice(void *, cog_gfx_texture target) {
    if (updating) scene_api->update(scene);
    if (!drawing) return;
    scene_api->render_forward(scene, target);
    scene_api->draw(scene, &(cog_scene_pass){.name = "color",
                                             .camera = scene_camera,
                                             .targets.color[0] = {.texture = target, .keep = true}});
}

// A camera as the scene's own, at x.
static void add_camera(float x) {
    const cog_transform transform = {{x, 0, 0}, cog_quat_identity(), {1, 1, 1}};
    const cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .keep_color = true};
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                (const void *const[]){&transform, &camera}, 2);
}

static void counting_drawn_entities(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    add_camera(0);
    add_camera(1000);
    // Two that both cameras at 0 see, one that the camera at 1000 sees, and one that none does.
    const float places[] = {0, 200, 1000, 5000};
    for (int i = 0; i < 4; i++) square((cog_entity){}, places[i], 0, (cog_material){});
    platform_api->on_render(render_twice, nullptr);
    CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/unlit")));
    CHECK(platform_api->test_step());
    cog_metric_value drawn = find_metric("cog.scene.drawn");
    CHECK(drawn.name && !drawn.stands && drawn.unit == COG_METRIC_COUNT);
    CHECK_EQ_FLOAT(5, drawn.value, 0);
    cog_metric_value update = find_metric("cog.scene.update"), draw = find_metric("cog.scene.draw");
    CHECK(update.unit == COG_METRIC_SECONDS && !update.stands && update.value > 0);
    CHECK(draw.unit == COG_METRIC_SECONDS && !draw.stands && draw.value > 0);

    updating = false;
    CHECK(platform_api->test_step());
    CHECK_EQ_FLOAT(0, find_metric("cog.scene.update").value, 0);
    CHECK(find_metric("cog.scene.draw").value > 0);
    updating = true, drawing = false;
    CHECK(platform_api->test_step());
    CHECK(find_metric("cog.scene.update").value > 0);
    CHECK_EQ_FLOAT(0, find_metric("cog.scene.draw").value, 0);
    CHECK_EQ_FLOAT(0, find_metric("cog.scene.drawn").value, 0);
}

BODY(counting_drawn_entities)

TEST_CHILD(counts_drawn_entities) {
    test_register_headless();
    cog_core_metrics_register();
    register_stepped_clock();
    test_get_apis();
    run_offscreen(body_counting_drawn_entities);
}

TEST(entities_drawn_count_once_for_each_camera_and_scenes_update_and_draw_are_timed) {
    struct test_child child;
    SPAWN(counts_drawn_entities, &child);
    check_child(&child);
}
