// A prefab read from its file whose components are ui's: a label whose words, font and style the file has, laid out by them
// in each copy.

#include "run.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>

static const char *get_text(const char *) {
    return "[{\"entity\": 1, \"cog_node\": {}, \"cog_ui_element\": {\"flags\": [\"auto_width\", \"auto_height\"],\n"
           "  \"text\": {\"font\": \"cog:fonts/default\", \"string\": \"New game\", \"style\": {\"size\": 20}}}}]";
}

static void check_label(void) {
    mount_text_files(get_text);
    cog_prefab label = ecs_api->prefab_get("label.prefab.json");
    while (core_api->get_resource_state("label.prefab.json") == COG_RESOURCE_PENDING && platform_api->test_step()) {}

    cog_world world = ecs_api->world_create();
    cog_ui ui = ui_api->create(scene_api->create(world));
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    const cog_node node = {};
    const cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC};
    cog_entity screen, labels[2];
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->node_component(), scene_api->camera_component()},
        (const void *const[]){&node, &camera}, 2, &screen);
    const cog_node nodes[2] = {{.parent = screen}, {.parent = screen}};
    const cog_component node_component = scene_api->node_component();
    CHECK(ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = label, .count = 2, .components = &node_component, .values = (const void *const[]){nodes},
        .component_count = 1, .roots = labels}));
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    ui_api->update(ui);

    for (int i = 0; i < 2; i++) {
        const cog_ui_element *element = ecs_api->entity_read(world, labels[i], ui_api->element_component());
        cog_gfx_text_info info = gfx_api->text_get_info(element->text);
        CHECK_EQ_STR("New game", info.string);
        CHECK(info.style.size == 20 && info.size.x > 0);
        const cog_ui_box *box = ecs_api->entity_read(world, labels[i], ui_api->box_component());
        CHECK(box);
        CHECK_EQ_FLOAT(ceilf(info.size.x), box->rect.w, 0.01f); // on whole pixels
        CHECK_EQ_FLOAT(ceilf(info.size.y), box->rect.h, 0.01f);
    }
}

static int run_body(void *) {
    check_label();
    return 0;
}

TEST_CHILD(lays_out_a_label_of_a_file) {
    test_register_headless();
    cog_prefab_loader_register();
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true}, run_body, nullptr));
}

TEST(a_label_of_a_prefabs_file_is_laid_out_by_its_words_in_every_copy) {
    struct test_child child;
    SPAWN(lays_out_a_label_of_a_file, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}
