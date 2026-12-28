// A prefab read from its file whose components are ui's: a label whose words, font and style the file has, laid out by
// them in each copy, and an input that shows its string, as they are and as another file, which copies the prefab in,
// changes them; prefabs of ui's components written as files and loaded again; and a world of them written as a save, which
// another world lays out the same.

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

static const char *written_text;

static const char *get_text(const char *path) {
    if (strcmp(path, "again.prefab.json") == 0) return written_text;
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

// Records a root for elements, with a camera.
static void record_screen(cog_command_buffer buffer, cog_entity *screen) {
    const cog_node node = {};
    const cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC};
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->node_component(), scene_api->camera_component()},
        (const void *const[]){&node, &camera}, 2, screen);
}

static void check_dialogs(void) {
    mount_text_files(get_text);
    cog_world world = ecs_api->world_create();
    cog_ui ui = ui_api->create(scene_api->create(world));
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity screen;
    record_screen(buffer, &screen);
    ecs_api->world_submit(world, buffer);
    check_copies(ui, world, screen, "changed.prefab.json", "Load a game", 30, "Bob");
    // The one it copied in keeps its own.
    check_copies(ui, world, screen, "dialog.prefab.json", "New game", 20, "Ann");
}

// Writes prefab as a file and gives again what that loads, which is written the same.
static void write_and_load(cog_prefab prefab, cog_prefab *again) {
    char *text = cog_prefab_serialize(prefab);
    CHECK(text);
    written_text = text;
    *again = ecs_api->prefab_get("again.prefab.json");
    while (core_api->get_resource_state("again.prefab.json") == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    char *same = cog_prefab_serialize(*again);
    CHECK_EQ_STR(text, same);
    core_api->free(same);
    core_api->free(text);
}

static void check_written_dialog(void) {
    mount_text_files(get_text);
    cog_prefab dialog = ecs_api->prefab_get("changed.prefab.json");
    while (core_api->get_resource_state("changed.prefab.json") == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    cog_prefab again = {};
    write_and_load(dialog, &again);
    cog_component element_component = ui_api->element_component();
    static const char *const names[] = {"title", "input"};
    for (int i = 0; i < 2; i++) {
        const cog_ui_element *element =
            ecs_api->prefab_read(dialog, ecs_api->prefab_find(dialog, (cog_entity){}, names[i]), element_component);
        const cog_ui_element *read =
            ecs_api->prefab_read(again, ecs_api->prefab_find(again, (cog_entity){}, names[i]), element_component);
        CHECK(element && read && read->text.id != element->text.id);
        cog_ui_element expected = *element;
        expected.text = read->text;
        CHECK(memcmp(&expected, read, sizeof expected) == 0);
        CHECK_EQ_STR(i ? "" : "Load a game", gfx_api->text_get_info(read->text).string);
    }
    const cog_ui_field *field = ecs_api->prefab_read(
        again, ecs_api->prefab_find(again, (cog_entity){}, "input"), ui_api->field_component());
    CHECK(field);
    CHECK_EQ_STR("Bob", field->string);
}

// An entity with every component of scene's and ui's, each at its default.
static void check_written_defaults(void) {
    mount_text_files(get_text);
    enum { MOST = 64 };
    cog_component components[MOST], end = ecs_api->component_register("end", 0);
    const void *values[MOST];
    uint32_t count = 0;
    for (cog_component component = 1; component < end; component++) {
        cog_component_desc desc;
        if (!ecs_api->component_get_desc(component, &desc)) continue;
        CHECK(count < MOST);
        components[count] = component;
        values[count++] = desc.default_value;
    }
    cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
    cog_entity root;
    ecs_api->command_buffer_create_entities(buffer, 1, components, values, count, &root);
    cog_prefab again = {};
    write_and_load(ecs_api->prefab_create(core_api->new_resource_id(), buffer, root), &again);
    for (uint32_t i = 0; i < count; i++) {
        cog_component_desc desc;
        uint32_t size;
        const void *read = ecs_api->prefab_read(again, (cog_entity){}, components[i]);
        CHECK(ecs_api->component_get_desc(components[i], &desc));
        CHECK(ecs_api->component_info(components[i], nullptr, &size));
        bool is_inspected_alone = !desc.field_count && desc.inspected_count;
        CHECK(is_inspected_alone ? !read : read && (!size || memcmp(values[i], read, size) == 0));
    }
}

// Checks that every entity below a, and it, is laid out in its world as the one in its place below b is in the other.
static void check_laid_out_alike(cog_world world, cog_entity a, cog_world other, cog_entity b, uint32_t *box_count) {
    const cog_ui_box *box = ecs_api->entity_read(world, a, ui_api->box_component());
    const cog_ui_box *read = ecs_api->entity_read(other, b, ui_api->box_component());
    CHECK(!box == !read && (!box || memcmp(&box->rect, &read->rect, sizeof box->rect) == 0));
    *box_count += box != nullptr;
    const cog_text *text = ecs_api->entity_read(world, a, scene_api->text_component());
    const cog_text *read_text = ecs_api->entity_read(other, b, scene_api->text_component());
    CHECK(!text == !read_text);
    if (text) CHECK_EQ_STR(gfx_api->text_get_info(text->text).string, gfx_api->text_get_info(read_text->text).string);
    cog_entity child = scene_api->node_get_first_child(world, a), again = scene_api->node_get_first_child(other, b);
    for (; child.index && again.index; child = scene_api->node_get_next_sibling(world, child),
                                       again = scene_api->node_get_next_sibling(other, again))
        check_laid_out_alike(world, child, other, again, box_count);
    CHECK(!child.index && !again.index);
}

// The save of a world that shows a dialog has none of the sprites, texts and clips ui gave its elements.
static void check_saved_dialog(void) {
    mount_text_files(get_text);
    cog_prefab prefab = ecs_api->prefab_get("dialog.prefab.json");
    while (core_api->get_resource_state("dialog.prefab.json") == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    cog_world world = ecs_api->world_create();
    cog_ui ui = ui_api->create(scene_api->create(world));
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity screen, input, part = ecs_api->prefab_find(prefab, (cog_entity){}, "input");
    record_screen(buffer, &screen);
    const cog_node below = {.parent = screen};
    CHECK(ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = prefab, .count = 1, .components = (const cog_component[]){scene_api->node_component()},
        .values = (const void *const[]){&below}, .component_count = 1, .parts = &part, .part_count = 1,
        .part_ids = &input}));
    const cog_ui_element pictured = {.sprite = gfx_api->sprite_get("cog:sprites/white"), .width = 10, .height = 10};
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->node_component(), ui_api->element_component()},
        (const void *const[]){&below, &pictured}, 2, nullptr);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    ui_api->update(ui);
    CHECK(ecs_api->entity_read(world, input, scene_api->text_component()) && // which ui gave it
          ecs_api->entity_read(world, input, scene_api->clip_component()));

    cog_json_writer out = {};
    cog_world_write_json(&out, nullptr, world, nullptr);
    CHECK(out.ptr && strstr(out.ptr, "\"cog_ui_field\":{\"string\":\"Ann\""));
    CHECK(strstr(out.ptr, "\"text\":\"dialog.prefab.json#text/0\"") && strstr(out.ptr, "cog:sprites/white"));
    CHECK(!strstr(out.ptr, "\"cog_sprite\"") && !strstr(out.ptr, "\"cog_text\"") && !strstr(out.ptr, "\"cog_clip\""));

    // ui gives the elements read their own again.
    cog_world other = ecs_api->world_create();
    cog_ui other_ui = ui_api->create(scene_api->create(other));
    cog_json in = cog_json_open((cog_bytes){out.ptr, out.size});
    cog_world_recording recording = cog_world_read_json(other, &in);
    CHECK(cog_json_close(&in) && recording.root_count == 1);
    const cog_entity again = recording.roots[0];
    ecs_api->world_submit(other, recording.buffer);
    ecs_api->world_drain_buffers(other);
    core_api->free(out.ptr);
    ui_api->update(ui);
    ui_api->update(other_ui);
    uint32_t box_count = 0;
    check_laid_out_alike(world, screen, other, again, &box_count);
    CHECK_EQ_UINT(4, box_count);
}

static int run_body(void *checks) {
    ((void (*)(void))checks)();
    return 0;
}

static void run(void (*checks)(void)) {
    test_register_headless();
    cog_prefab_loader_register();
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true}, run_body, (void *)checks));
}

TEST_CHILD(lays_out_dialogs_of_files) {
    run(check_dialogs);
}

TEST(a_label_and_an_input_of_a_prefabs_file_show_their_words_in_every_copy) {
    struct test_child child;
    SPAWN(lays_out_dialogs_of_files, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST_CHILD(writes_a_dialog) {
    run(check_written_dialog);
}

TEST(a_prefab_of_uis_components_written_as_a_file_loads_the_same) {
    struct test_child child;
    SPAWN(writes_a_dialog, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST_CHILD(writes_every_component) {
    run(check_written_defaults);
}

TEST(every_component_of_scenes_and_uis_is_written_and_read_back) {
    struct test_child child;
    SPAWN(writes_every_component, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST_CHILD(saves_a_dialog) {
    run(check_saved_dialog);
}

TEST(a_world_of_elements_is_saved_without_what_ui_gave_them) {
    struct test_child child;
    SPAWN(saves_a_dialog, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}
