// ui's metrics, read from core's list, in a child stepping a headless cog_test_run (architecture.md, Profiling): the
// elements laid out, summed over a frame's updates, a hidden one not among them, and the time of ui_api->input and of
// ui_api->update.

#include "metrics.h"
#include "run.h"
#include "test.h"

#include "cog.h"

static cog_world world;

// A node under parent with one more component of value, and hidden where asked.
static cog_entity make_node(cog_entity parent, cog_component component, const void *value, bool hidden) {
    const cog_node node = {.parent = parent};
    const cog_visibility visibility = {.visible = !hidden, .layers = 1};
    cog_entity entity;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->node_component(), scene_api->visibility_component(), component},
        (const void *const[]){&node, &visibility, value}, 3, &entity);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    return entity;
}

// Steps, then checks how many elements the frame laid out, and whether ui took any of its time.
static void check_frame(double elements, bool timed) {
    CHECK(platform_api->test_step());
    cog_metric_value update = find_metric("cog.ui.update");
    CHECK(update.name && update.unit == COG_METRIC_SECONDS && !update.stands);
    CHECK(timed == (update.value > 0));
    CHECK_EQ_FLOAT(elements, find_metric("cog.ui.elements").value, 0);
}

static void count_elements(void) {
    world = ecs_api->world_create();
    cog_ui ui = ui_api->create(scene_api->create(world));
    const cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC};
    const cog_ui_element element = {.width = 10, .height = 10};
    cog_entity root = make_node((cog_entity){}, scene_api->camera_component(), &camera, false);
    cog_entity panel = make_node(root, ui_api->element_component(), &element, false);
    make_node(panel, ui_api->element_component(), &element, false);
    make_node(panel, ui_api->element_component(), &element, true);

    ui_api->input(ui);
    check_frame(0, true);
    check_frame(0, false);
    ui_api->update(ui);
    ui_api->update(ui);
    check_frame(4, true);
    cog_metric_value elements = find_metric("cog.ui.elements");
    CHECK(elements.unit == COG_METRIC_COUNT && !elements.stands);
}

static int body_counting_elements(void *) {
    count_elements();
    return 0;
}

TEST_CHILD(counts_elements) {
    test_register_headless();
    cog_core_metrics_register();
    register_stepped_clock();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {640, 200}}, body_counting_elements, nullptr));
}

TEST(elements_laid_out_sum_over_a_frames_updates_and_uis_input_and_update_are_timed) {
    struct test_child child;
    SPAWN(counts_elements, &child);
    check_child(&child);
}
