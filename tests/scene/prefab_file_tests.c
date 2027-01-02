// A prefab read from its file whose components are scene's: their values and defaults, by names ecs has none of, and a
// copy of it in a scene, its nodes linked and placed; another file that moves it, keeping its scale; and a label whose
// words the file has, shown in each copy, read back and kept through a device loss; each written as a file and loaded
// again; and a world of scene's components written as a save, which another world shows the same.

#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <string.h>

static const char turret_text[] =
    "[{\"entity\": 1, \"cog_node\": {}, \"cog_transform\": {\"position\": [1, 0, 0], \"scale\": [2, 2, 2]}},\n"
    " {\"entity\": 2, \"name\": \"barrel\", \"cog_node\": {\"parent\": 1},\n"
    "  \"cog_transform\": {\"position\": [0, 3, 0]}, \"cog_sprite\": {\"sprite\": \"cog:sprites/white\",\n"
    "   \"color\": \"#ffcc00\", \"size\": [4, 5]}, \"cog_no_shadow\": {}},\n"
    " {\"entity\": 3, \"cog_node\": {\"parent\": 1}, \"cog_visibility\": {\"visible\": false}, \"cog_tint\": {},\n"
    "  \"cog_camera_shadows\": {\"cascades\": 2, \"cascade_ends\": [9, 0, 0]}, \"cog_fog\": {},\n"
    "  \"cog_light\": {\"type\": \"spot\", \"color\": [1, 0.5, 0]}}]";

// Another file, whose root is a copy of it, moved.
static const char moved_text[] = "[{\"entity\": 1, \"prefab\": \"turret.prefab.json\", \"cog_visibility\": {},\n"
                                 "  \"cog_transform\": {\"position\": [7, 0, 0]}}]";

static const char label_text[] =
    "[{\"entity\": 1, \"cog_node\": {}, \"cog_text\": {\"color\": \"#ff0000\", \"text\": {\n"
    "  \"font\": \"cog:fonts/default\", \"string\": \"Hello\\nthere\",\n"
    "  \"style\": {\"size\": 0.5, \"max_width\": 9, \"align\": \"right\", \"line_height\": 2, \"letter_spacing\": 0.1,\n"
    "            \"pivot\": [0.5, -0.5], \"mask\": 42, \"markup\": true}}}}]";

static const char *written_text;

static const char *get_text(const char *path) {
    if (strncmp(path, "again_", strlen("again_")) == 0) return written_text;
    if (strcmp(path, "turret.prefab.json") == 0) return turret_text;
    if (strcmp(path, "moved.prefab.json") == 0) return moved_text;
    if (strcmp(path, "label.prefab.json") == 0) return label_text;
    if (strcmp(path, "unlabelled.prefab.json") == 0)
        return "[{\"entity\": 1, \"cog_node\": {}, \"cog_text\": {\"text\": {\"font\": \"lost.ttf\", \"string\": \"Hello\"}}},\n"
               " {\"entity\": 2, \"cog_node\": {\"parent\": 1}, \"cog_text\": {\"text\":\n"
               "  {\"font\": \"cog:fonts/default\", \"string\": \"Bye\", \"style\": {\"size\": 1}}}}]";
    return nullptr;
}

static cog_prefab load(const char *id) {
    cog_prefab prefab = ecs_api->prefab_get(id);
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    return prefab;
}

static void check_turret(void) {
    cog_prefab turret = load("turret.prefab.json");
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_entity root, barrel, part = ecs_api->prefab_find(turret, (cog_entity){}, "barrel");
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    CHECK(ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = turret, .count = 1, .roots = &root, .parts = &part, .part_count = 1, .part_ids = &barrel}));
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    scene_api->update(scene);

    CHECK(cog_entity_equal(root, scene_api->node_get_parent(world, barrel)));
    CHECK(cog_entity_equal(barrel, scene_api->node_get_first_child(world, root)));
    const cog_world_transform *placed = ecs_api->entity_read(world, barrel, scene_api->world_transform_component());
    CHECK(placed && placed->shown && placed->matrix.m[0] == 2 && placed->matrix.m[12] == 1 &&
                    placed->matrix.m[13] == 6);
    const cog_sprite *sprite = ecs_api->entity_read(world, barrel, scene_api->sprite_component());
    CHECK(sprite && sprite->size.y == 5 && sprite->color.g == 204 && sprite->color.a == 255);
    CHECK(ecs_api->entity_read(world, barrel, scene_api->sprite_data_component())); // drawn
    CHECK(ecs_api->entity_read(world, barrel, scene_api->no_shadow_component()));
    cog_entity lamp = scene_api->node_get_next_sibling(world, barrel);
    const cog_visibility *visibility = ecs_api->entity_read(world, lamp, scene_api->visibility_component());
    CHECK(visibility && !visibility->visible && visibility->layers == 1);
    const cog_tint *tint = ecs_api->entity_read(world, lamp, scene_api->tint_component());
    CHECK(tint && tint->color.r == 255 && tint->color.a == 255); // white
    const cog_camera_shadows *shadows = ecs_api->entity_read(world, lamp, scene_api->camera_shadows_component());
    CHECK(shadows && shadows->cascades == 2 && shadows->cascade_ends[0] == 9 && shadows->distance == 500 &&
          shadows->cascade_blend == .1f && shadows->suns == 1 && shadows->spot_lights);
    const cog_fog *fog = ecs_api->entity_read(world, lamp, scene_api->fog_component()),
                  default_fog = scene_api->get_default_fog();
    CHECK(fog && fog->half_distance == 250 && fog->most_cover == 1);
    CHECK(!memcmp(fog, &default_fog, offsetof(cog_fog, keep_clear_color) + sizeof fog->keep_clear_color));
    const cog_light *light = ecs_api->entity_read(world, lamp, scene_api->light_component());
    CHECK(light && light->type == COG_LIGHT_SPOT && light->color.y == 0.5f);
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

static void check_moved_turret(void) {
    cog_prefab moved = load("moved.prefab.json");
    const cog_transform *transform = ecs_api->prefab_read(moved, (cog_entity){}, scene_api->transform_component());
    CHECK(transform && transform->position.x == 7 && transform->scale.x == 2);
    const cog_visibility *added = ecs_api->prefab_read(moved, (cog_entity){}, scene_api->visibility_component());
    CHECK(added && added->visible && added->layers == 1);
    CHECK(ecs_api->prefab_find(moved, (cog_entity){}, "barrel").index);
}

static bool has_label_words(cog_gfx_text text) {
    cog_gfx_text_info info = gfx_api->text_get_info(text);
    cog_gfx_text_style style = info.style;
    return info.font.id == gfx_api->font_get("cog:fonts/default").id && info.string &&
           strcmp(info.string, "Hello\nthere") == 0 && style.size == 0.5f && style.max_width == 9 &&
           style.align == COG_GFX_TEXT_ALIGN_RIGHT && style.line_height == 2 && style.letter_spacing == 0.1f &&
           style.pivot.x == 0.5f && style.pivot.y == -0.5f && style.mask == 42 && style.markup;
}

static void check_label(void) {
    cog_prefab label = load("label.prefab.json");
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_entity roots[2];
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    CHECK(ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = label, .count = 2, .roots = roots}));
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    scene_api->update(scene);
    for (int i = 0; i < 2; i++) {
        const cog_text *text = ecs_api->entity_read(world, roots[i], scene_api->text_component());
        CHECK(text && has_label_words(text->text) && text->color.r == 255 && !text->color.g);
        CHECK(ecs_api->entity_read(world, roots[i], scene_api->text_data_component())); // drawn
    }

    // What the form reads back is what it makes the same text from.
    cog_component_desc desc;
    CHECK(ecs_api->component_get_desc(scene_api->text_component(), &desc));
    const cog_resource_form *form = desc.fields[0].form;
    _Alignas(max_align_t) char source[256] = {};
    CHECK(form && form->size <= sizeof source);
    cog_gfx_text text = ((const cog_text *)ecs_api->prefab_read(label, (cog_entity){}, scene_api->text_component()))->text;
    CHECK(form->read(form->payload, text.id, source));
    cog_resource again = core_api->new_resource_id();
    CHECK(form->make(form->payload, again, source) && has_label_words((cog_gfx_text){again.id}));
    gfx_api->text_destroy((cog_gfx_text){again.id});

    gfx_api->lose_device();
    CHECK(platform_api->test_step());
    core_api->resource_reload("label.prefab.json");
    CHECK(load("label.prefab.json").id == label.id);
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("label.prefab.json"));
    CHECK(has_label_words(text));

    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
    core_api->resources_unload((const char *const[]){"label.prefab.json"}, 1);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->text_get_state(text));
}

// How wide the mesh is that scene draws entity with, below 0 for none.
static float get_drawn_width(cog_world world, cog_entity entity) {
    const cog_mesh *mesh = ecs_api->entity_read(world, entity, scene_api->mesh_component());
    if (!mesh) return -1;
    cog_box bounds = scene_api->mesh_get_bounds(*mesh);
    return bounds.max.x - bounds.min.x;
}

static void check_lost_font(void) {
    cog_prefab prefab = load("unlabelled.prefab.json");
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("unlabelled.prefab.json"));
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_entity root;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    CHECK(ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = prefab, .count = 1, .roots = &root}));
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    for (int i = 0; i < 2; i++) {
        scene_api->update(scene);
        CHECK(platform_api->test_step());
    }
    // The label with no font has no extent, and the other's words are there.
    CHECK_EQ_FLOAT(0, get_drawn_width(world, root), 0);
    CHECK(get_drawn_width(world, scene_api->node_get_first_child(world, root)) > 0);
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

// Checks that both have the same value of component, or neither one, on an entity of each.
static void check_same_value(cog_prefab prefab, cog_entity entity, cog_prefab again, cog_entity other,
                             cog_component component) {
    uint32_t size;
    CHECK(ecs_api->component_info(component, nullptr, &size));
    const void *value = ecs_api->prefab_read(prefab, entity, component);
    const void *read = ecs_api->prefab_read(again, other, component);
    CHECK(!value == !read && (!value || memcmp(value, read, size) == 0));
}

// Each prefab written as a file, "moved" with what it copied in, and loaded again.
static void check_written(void) {
    static const char *const ids[][2] = {{"turret.prefab.json", "again_turret.prefab.json"},
                                         {"moved.prefab.json", "again_moved.prefab.json"},
                                         {"label.prefab.json", "again_label.prefab.json"}};
    const cog_component components[] = {scene_api->transform_component(), scene_api->sprite_component(),
                                        scene_api->visibility_component(), scene_api->light_component(),
                                        scene_api->no_shadow_component()};
    for (int i = 0; i < 3; i++) {
        cog_prefab prefab = load(ids[i][0]);
        char *text = cog_prefab_serialize(prefab);
        CHECK(text && !strstr(text, "\"prefab\""));
        written_text = text;
        cog_prefab again = load(ids[i][1]);
        for (int j = 0; j < 5; j++) {
            check_same_value(prefab, (cog_entity){}, again, (cog_entity){}, components[j]);
            if (i < 2)
                check_same_value(prefab, ecs_api->prefab_find(prefab, (cog_entity){}, "barrel"), again,
                                 ecs_api->prefab_find(again, (cog_entity){}, "barrel"), components[j]);
        }
        const cog_text *label = ecs_api->prefab_read(again, (cog_entity){}, scene_api->text_component());
        CHECK(!label == (i < 2) && (!label || has_label_words(label->text)));
        char *same = cog_prefab_serialize(again);
        CHECK_EQ_STR(text, same);
        core_api->free(same);
        core_api->free(text);
    }
}

static const unsigned char jetbrains_mono[] = {
#embed "../../vendor/jetbrains_mono/JetBrainsMono-Latin1.ttf"
};

// Writes entity with all below it as a save, which the caller frees.
static char *write_save(cog_world world, cog_entity entity) {
    cog_json_writer out = {};
    cog_world_write_json(&out, nullptr, world, &(cog_world_writing){.entities = &entity, .entity_count = 1});
    return out.ptr;
}

// Reads text into a world of its own, whose scene's first root it gives.
static cog_scene load_save(const char *text, cog_world *world, cog_entity *root) {
    cog_json in = cog_json_open((cog_bytes){text, strlen(text)});
    *world = ecs_api->world_create();
    cog_scene scene = scene_api->create(*world);
    cog_world_recording recording = cog_world_read_json(*world, &in);
    if (cog_json_close(&in) && recording.root_count) {
        *root = recording.roots[0];
        ecs_api->world_submit(*world, recording.buffer);
        ecs_api->world_drain_buffers(*world);
    }
    return scene;
}

// Checks that both entities are drawn alike, or neither: where, how wide, and of which material.
static void check_drawn_alike(cog_world world, cog_entity entity, cog_world other, cog_entity again) {
    const cog_component transform = scene_api->world_transform_component(), material = scene_api->material_component();
    const cog_world_transform *placed = ecs_api->entity_read(world, entity, transform);
    const cog_world_transform *read = ecs_api->entity_read(other, again, transform);
    CHECK(placed && read && memcmp(&placed->matrix, &read->matrix, sizeof read->matrix) == 0);
    CHECK_EQ_FLOAT(get_drawn_width(world, entity), get_drawn_width(other, again), 0);
    const cog_material *drawn = ecs_api->entity_read(world, entity, material);
    const cog_material *redrawn = ecs_api->entity_read(other, again, material);
    CHECK(!drawn == !redrawn && (!drawn || drawn->id == redrawn->id));
}

// Sprites and labels whose meshes and materials scene gave them, their order changed after they were made.
static void check_world(void) {
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    const cog_component node_component = scene_api->node_component();
    cog_entity root, children[3];
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, 1, &node_component, nullptr, 1, &root);
    const cog_node nodes[3] = {{.parent = root}, {.parent = root}, {.parent = root}};
    ecs_api->command_buffer_create_entities(buffer, 3, &node_component, (const void *const[]){nodes}, 1, children);

    const cog_gfx_text_style style = {.size = 2};
    cog_gfx_text label = gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"),
                                              "Hello", &style);
    cog_gfx_font loose_font =
        gfx_api->font_create(core_api->new_resource_id(), COG_BYTES(jetbrains_mono), &(cog_gfx_font_desc){});
    cog_gfx_text loose = gfx_api->text_create(core_api->new_resource_id(), loose_font, "Bye", &style);
    const cog_color red = {255, 0, 0, 255};
    ecs_api->command_buffer_add(buffer, &children[0], 1, scene_api->sprite_component(),
                                &(cog_sprite){.sprite = gfx_api->sprite_get("cog:sprites/white"), .color = red});
    ecs_api->command_buffer_add(buffer, &children[1], 1, scene_api->text_component(), &(cog_text){label, red});
    ecs_api->command_buffer_add(buffer, &children[2], 1, scene_api->text_component(), &(cog_text){loose, red});
    for (int i = 0; i < 3; i++)
        ecs_api->command_buffer_add(buffer, &children[i], 1, scene_api->transform_component(),
                                    &(cog_transform){{(float)i, 2, 0}, {0, 0, 0, 1}, {2, 2, 2}});
    const cog_component no_shadow = scene_api->no_shadow_component();
    ecs_api->command_buffer_add(buffer, &children[0], 1, no_shadow, nullptr);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    scene_api->update(scene);
    CHECK(ecs_api->entity_read(world, children[0], scene_api->material_component())); // which scene gave it
    scene_api->node_set_parent_after(world, children[1], root, (cog_entity){});       // the first of the three

    char *text = write_save(world, root);
    CHECK(text && !strstr(text, "cog_mesh") && !strstr(text, "cog_material"));
    const char *first = strstr(text, "\"string\":\"Hello\""), *second = strstr(text, "cog:sprites/white"),
               *third = strstr(text, "\"text\":null"); // its font has no id, and its colour is kept
    CHECK(first && second && third && first < second && second < third && strstr(third, "\"color\":\"#ff0000\""));

    cog_world other;
    cog_entity again = {};
    cog_scene other_scene = load_save(text, &other, &again);
    core_api->free(text);
    CHECK(again.index);
    const cog_entity ordered[3] = {children[1], children[0], children[2]};
    do { // until both have the first label laid out
        CHECK(platform_api->test_step());
        scene_api->update(scene);
        scene_api->update(other_scene);
    } while (get_drawn_width(world, ordered[0]) < 0 ||
             get_drawn_width(other, scene_api->node_get_first_child(other, again)) < 0);
    CHECK(get_drawn_width(world, ordered[1]) > 0);
    cog_entity child = scene_api->node_get_first_child(other, again);
    for (int i = 0; i < 2; i++, child = scene_api->node_get_next_sibling(other, child)) {
        check_drawn_alike(world, ordered[i], other, child);
        CHECK(!ecs_api->entity_read(other, child, no_shadow) == !i); // the second's alone
    }
    CHECK(child.index && get_drawn_width(other, child) < 0); // the label whose font has no id
    CHECK(!scene_api->node_get_next_sibling(other, child).index);
    scene_api->destroy(other_scene);
    ecs_api->world_destroy(other);
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

static int run_body(void *checks) {
    mount_text_files(get_text);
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

static void check_turrets(void) {
    check_turret();
    check_moved_turret();
}

TEST_CHILD(copies_a_turret_of_a_file) {
    run(check_turrets);
}

TEST(a_prefabs_file_of_scenes_components_is_copied_into_a_scene) {
    struct test_child child;
    SPAWN(copies_a_turret_of_a_file, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST_CHILD(copies_a_label_of_a_file) {
    run(check_label);
}

TEST(a_label_of_a_prefabs_file_shows_its_words_in_every_copy) {
    struct test_child child;
    SPAWN(copies_a_label_of_a_file, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST_CHILD(writes_prefabs_of_files) {
    run(check_written);
}

TEST(a_prefab_of_scenes_components_written_as_a_file_loads_the_same) {
    struct test_child child;
    SPAWN(writes_prefabs_of_files, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST_CHILD(loads_a_label_without_its_font) {
    run(check_lost_font);
}

TEST(a_label_whose_font_is_missing_shows_nothing_and_its_prefab_loads) {
    struct test_child child;
    SPAWN(loads_a_label_without_its_font, &child);
    CHECK_EQ_STR("ERROR: \"lost.ttf\": file not found\nERROR: \"unlabelled.prefab.json#text/0\": text: it draws nothing: "
                 "its font lost.ttf failed or is gone\n", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST_CHILD(writes_a_world) {
    run(check_world);
}

TEST(a_world_is_saved_in_its_trees_order_without_what_scene_gave_and_a_label_of_a_font_with_no_id_as_null) {
    struct test_child child;
    SPAWN(writes_a_world, &child);
    CHECK_EQ_STR("WARN: cog_world_write_json: entity 4: cog_text's \"text\" is made with a resource that has no id, its "
                 "\"font\", so all of it is written as null: give that one an id by a loader\n", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}
