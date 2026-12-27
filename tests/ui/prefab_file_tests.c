// A prefab read from its file whose components are ui's: a label whose words, font and style the file has, laid out by
// them in each copy, and an input that shows its string, as they are and as another file, which copies the prefab in,
// changes them.

#include "run.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>
#include <string.h>

static const char dialog_text[] =
    "[{\"entity\": 1, \"cog_node\": {}, \"cog_ui_element\": {}},\n"
    " {\"entity\": 2, \"name\": \"title\", \"cog_node\": {\"parent\": 1},\n"
    "  \"cog_ui_element\": {\"flags\": [\"auto_width\", \"auto_height\"],\n"
    "   \"text\": {\"font\": \"cog:fonts/default\", \"string\": \"New game\", \"style\": {\"size\": 20}}}},\n"
    " {\"entity\": 3, \"name\": \"input\", \"cog_node\": {\"parent\": 1}, \"cog_ui_field\": {\"string\": \"Ann\"},\n"
    "  \"cog_ui_element\": {\"width\": 200,\n"
    "   \"text\": {\"font\": \"cog:fonts/default\", \"style\": {\"size\": 20}}}}]";

static const char changed_text[] =
    "[{\"entity\": 1, \"prefab\": \"dialog.prefab.json\"},\n"
    " {\"entity\": 2, \"part\": \"title\", \"of\": 1, \"cog_ui_element\": {\n"
    "  \"text\": {\"font\": \"cog:fonts/default\", \"string\": \"Load a game\", \"style\": {\"size\": 30}}}},\n"
    " {\"entity\": 3, \"part\": \"input\", \"of\": 1, \"cog_ui_field\": {\"string\": \"Bob\"}}]";

static const char *get_text(const char *path) {
    return strcmp(path, "changed.prefab.json") == 0 ? changed_text : dialog_text;
}

// Checks two copies of the prefab of that id below screen: their label's words and size, and their input's string.
static void check_copies(cog_ui ui, cog_world world, cog_entity screen, const char *id, const char *words, float size,
                         const char *typed) {
    cog_prefab prefab = ecs_api->prefab_get(id);
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    const cog_entity parts[2] = {ecs_api->prefab_find(prefab, (cog_entity){}, "title"),
                                 ecs_api->prefab_find(prefab, (cog_entity){}, "input")};
    const cog_node nodes[2] = {{.parent = screen}, {.parent = screen}};
    const cog_component node_component = scene_api->node_component();
    cog_entity roots[2], copied[4]; // each copy's title and input
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    CHECK(ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = prefab, .count = 2, .components = &node_component, .values = (const void *const[]){nodes},
        .component_count = 1, .roots = roots, .parts = parts, .part_count = 2, .part_ids = copied}));
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    ui_api->update(ui);

    for (int i = 0; i < 2; i++) {
        cog_entity title = copied[i * 2], input = copied[i * 2 + 1];
        const cog_ui_element *element = ecs_api->entity_read(world, title, ui_api->element_component());
        cog_gfx_text_info info = gfx_api->text_get_info(element->text);
        CHECK_EQ_STR(words, info.string);
        CHECK(info.style.size == size && info.size.x > 0);
        const cog_ui_box *box = ecs_api->entity_read(world, title, ui_api->box_component());
        CHECK(box);
        CHECK_EQ_FLOAT(ceilf(info.size.x), box->rect.w, 0.01f); // on whole pixels
        CHECK_EQ_FLOAT(ceilf(info.size.y), box->rect.h, 0.01f);
        const cog_text *drawn = ecs_api->entity_read(world, input, scene_api->text_component());
        CHECK(drawn);
        CHECK_EQ_STR(typed, gfx_api->text_get_info(drawn->text).string);
    }
}

static void check_dialogs(void) {
    mount_text_files(get_text);
    cog_world world = ecs_api->world_create();
    cog_ui ui = ui_api->create(scene_api->create(world));
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    const cog_node node = {};
    const cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC};
    cog_entity screen;
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->node_component(), scene_api->camera_component()},
        (const void *const[]){&node, &camera}, 2, &screen);
    ecs_api->world_submit(world, buffer);
    check_copies(ui, world, screen, "changed.prefab.json", "Load a game", 30, "Bob");
    // The one it copied in keeps its own.
    check_copies(ui, world, screen, "dialog.prefab.json", "New game", 20, "Ann");
}

static int run_body(void *) {
    check_dialogs();
    return 0;
}

TEST_CHILD(lays_out_dialogs_of_files) {
    test_register_headless();
    cog_prefab_loader_register();
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true}, run_body, nullptr));
}

TEST(a_label_and_an_input_of_a_prefabs_file_show_their_words_in_every_copy) {
    struct test_child child;
    SPAWN(lays_out_dialogs_of_files, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}
