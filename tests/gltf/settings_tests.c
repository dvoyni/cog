// How models load (architecture.md, Models, What is the game's): what cog_gltf_loader_set_settings takes and refuses,
// what it does to the levels that cog makes of the models loaded after it, and to none before, and what a model's
// traits say in its place, key by key, right and wrong. What each setting of the levels does to a mesh is in
// mesh_lods_tests.c. Each body is a child's, on headless, since the settings are the whole process's.

#include "gltf/good_files.h"
#include "run.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK_CHILD_PASSED(name)                                                                                       \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        CHECK_EQ_STR("", child.output);                                                                                \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

static char logged[1024];

static void keep_log(void *, cog_log_level, const char *text) {
    const size_t used = strlen(logged);
    snprintf(logged + used, sizeof logged - used, "%s%s", used ? "\n" : "", text);
}

static int run_body(void *checks) {
    core_api->on_log(keep_log, nullptr);
    ((void (*)(void))checks)();
    return 0;
}

static void run(void (*checks)(void)) {
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN); // without cog's start line
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true}, run_body, (void *)checks));
}

// ---- what a game sets

static void check_refused(const cog_gltf_settings *settings, const char *problem) {
    char error[200];
    snprintf(error, sizeof error, "cog_gltf_loader_set_settings: settings%s", problem);
    cog_gltf_loader_set_settings(settings);
    CHECK_EQ_STR(error, core_api->get_last_error());
}

static void check_setting(void) {
    const cog_gltf_settings defaults = cog_gltf_loader_get_settings();
    CHECK(defaults.make_mesh_lods);
    CHECK_EQ_UINT(5, defaults.mesh_lods.error_count);
    CHECK_EQ_FLOAT(0.1f, defaults.mesh_lods.errors[4], 0);
    CHECK_EQ_UINT(100, defaults.mesh_lods.least_triangles);

    cog_gltf_settings settings = {.mesh_lods = {.errors = {0.25f}, .error_count = 1, .least_triangles = 7}};
    cog_gltf_loader_set_settings(&settings);

    // None of these changes a thing, though each has another field that is right.
    check_refused(nullptr, " is NULL");
    cog_gltf_settings wrong = defaults;
    wrong.mesh_lods.errors[1] = 0.001f;
    check_refused(&wrong, "->mesh_lods.errors[1] is 0.001, not above 0.005, the one before it");
    wrong = defaults;
    wrong.mesh_lods.error_count = 8;
    check_refused(&wrong, "->mesh_lods.error_count is 8, not from 0 to 7");
    wrong = defaults;
    wrong.mesh_lods.most_triangles_kept = INFINITY;
    check_refused(&wrong, "->mesh_lods.most_triangles_kept is inf, not from 0 to 1");
    wrong = defaults;
    wrong.mesh_lods.least_area_kept = 1.5f;
    check_refused(&wrong, "->mesh_lods.least_area_kept is 1.5, not from 0 to 1");

    settings = cog_gltf_loader_get_settings();
    CHECK(!settings.make_mesh_lods);
    CHECK_EQ_FLOAT(0.25f, settings.mesh_lods.errors[0], 0);
    CHECK_EQ_UINT(1, settings.mesh_lods.error_count);
    CHECK_EQ_UINT(7, settings.mesh_lods.least_triangles);
    CHECK_EQ_FLOAT(0, settings.mesh_lods.most_triangles_kept, 0);
}

TEST_CHILD(sets_without_a_loader) {
    test_register_headless();
    run(check_setting);
}

TEST(how_models_load_is_set_whole_or_not_at_all_and_read_back_with_no_loader_registered) {
    CHECK_CHILD_PASSED(sets_without_a_loader);
}

// ---- what it does to a model

static cog_bytes model_text, model_data;
static const char *traits_text; // of the model being loaded, NULL for none

static cog_bytes get_file(const char *path) {
    if (strstr(path, "data.bin")) return model_data;
    if (strstr(path, ".gltf.traits")) return (cog_bytes){traits_text, traits_text ? strlen(traits_text) : 0};
    return strstr(path, ".gltf") ? model_text : (cog_bytes){};
}

static void mount_model(void) {
    const char *text = get_made_levels_text();
    model_text = (cog_bytes){text, strlen(text)};
    model_data = get_made_levels_data();
    mount_file_bytes(get_file);
}

static uint32_t count_levels(const char *id) {
    char list[64];
    snprintf(list, sizeof list, "%s#mesh_lods/1/0", id);
    return scene_api->mesh_lods_get_count((cog_mesh_lods){core_api->resource_id(list).id});
}

// Loads the file as the model of that id beside its traits, and gives how many levels its two balls of 768 triangles
// have, with the full one: 0 for its mesh alone, and -1 where it fails.
static int load(const char *id, const char *traits) {
    traits_text = traits;
    *logged = '\0';
    core_api->resources_load(&id, 1);
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    return core_api->get_resource_state(id) == COG_RESOURCE_READY ? (int)count_levels(id) : -1;
}

static void lose_device(void) {
    gfx_api->lose_device();
    do CHECK(platform_api->test_step());
    while (core_api->get_resource_state("before.gltf") == COG_RESOURCE_PENDING ||
           core_api->get_resource_state("own.gltf") == COG_RESOURCE_PENDING);
}

static void check_choice(void) {
    mount_model();
    cog_gltf_settings settings = cog_gltf_loader_get_settings();
    const int by_default = load("before.gltf", nullptr);
    CHECK(by_default > 2);
    CHECK_EQ_INT(2, load("own.gltf", "{\"mesh_lods\": {\"errors\": [0.03]}}"));

    settings.mesh_lods.errors[0] = 0.03f;
    settings.mesh_lods.error_count = 1;
    settings.mesh_lods.least_triangles = 769;
    cog_gltf_loader_set_settings(&settings);
    CHECK_EQ_INT(0, load("large.gltf", nullptr));
    // Each key is for itself, and the rest is the game's.
    CHECK_EQ_INT(0, load("errors.gltf", "{\"mesh_lods\": {\"errors\": [0.01, 0.03]}}"));
    CHECK_EQ_INT(2, load("least.gltf", "{\"mesh_lods\": {\"least_triangles\": 768}}"));
    CHECK_EQ_INT(3, load("both.gltf", "{\"mesh_lods\": {\"least_triangles\": 768, \"errors\": [0.01, 0.03]}}"));
    CHECK_EQ_INT(0, load("none.gltf", "{\"mesh_lods\": {\"least_triangles\": 768, \"errors\": []}}"));
    CHECK_EQ_INT(0, load("kept.gltf", "{\"mesh_lods\": {\"least_triangles\": 0, \"most_triangles_kept\": 0}}"));
    CHECK_EQ_INT(0, load("area.gltf", "{\"mesh_lods\": {\"least_triangles\": 0, \"least_area_kept\": 1}}"));
    CHECK_EQ_STR("", logged);

    // An unknown key is skipped with a warning, and the rest is read.
    CHECK_EQ_INT(2, load("unknown.gltf", "{\"mesh_lods\": {\n\"error_count\": [3],\n\"least_triangles\": 1}}"));
    CHECK_EQ_STR("\"unknown.gltf.traits\": line 2: cog knows no trait \"mesh_lods.error_count\"", logged);

    // A device lost, and lost again, has the levels made again as they were, neither by the game's word since nor by
    // other traits.
    traits_text = nullptr;
    lose_device();
    lose_device();
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("before.gltf"));
    CHECK_EQ_INT(by_default, (int)count_levels("before.gltf"));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("own.gltf"));
    CHECK_EQ_INT(2, (int)count_levels("own.gltf"));
    CHECK(scene_api->mesh_get_bounds(scene_api->mesh_get("own.gltf#mesh_lods/1/0/1")).max.x > 0);

    // And loaded anew, though it was unloaded while it was made again, a model goes by what is said now.
    const char *id = "own.gltf";
    gfx_api->lose_device();
    for (int i = 0; i < 100 && core_api->get_resource_state(id) == COG_RESOURCE_READY; i++) platform_api->test_step();
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state(id));
    core_api->resources_unload(&id, 1);
    CHECK_EQ_INT(3, load(id, "{\"mesh_lods\": {\"least_triangles\": 768, \"errors\": [0.01, 0.03]}}"));
}

TEST_CHILD(loads_by_settings) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    run(check_choice);
}

TEST(models_get_their_levels_by_what_the_game_set_before_them_and_key_by_key_by_their_traits) {
    CHECK_CHILD_PASSED(loads_by_settings);
}

static void check_wrong_traits(void) {
    static const struct {
        const char *mesh_lods, *problem;
    } wrong[] = {
        {"true", "line 2: mesh_lods is not an object"},
        {"{\"errors\": 0.1}", "line 2: mesh_lods.errors is not an array"},
        {"{\"errors\": [0.02,\n0.01]}", "line 3: mesh_lods.errors[1] is 0.01, not above 0.02, the one before it"},
        {"{\"errors\": [0.01, \"far\"]}", "line 2: mesh_lods.errors[1] is not a finite number"},
        {"{\"errors\": [0.1, 1]}", "line 2: mesh_lods.errors[1] is 1, not above 0 and below 1"},
        {"{\"errors\": [0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8]}",
         "line 2: mesh_lods.errors holds more than 7 numbers"},
        {"{\"least_triangles\": 1.5}",
         "line 2: mesh_lods.least_triangles is not a whole number from 0 to 4294967295"},
        {"{\"least_triangles\": 4294967296}",
         "line 2: mesh_lods.least_triangles is not a whole number from 0 to 4294967295"},
        {"{\"most_triangles_kept\": 1e99}", "line 2: mesh_lods.most_triangles_kept is not a finite number"},
        {"{\"most_triangles_kept\": 1.5}", "line 2: mesh_lods.most_triangles_kept is 1.5, not from 0 to 1"},
        {"{\"least_area_kept\": -1}", "line 2: mesh_lods.least_area_kept is -1, not from 0 to 1"},
    };
    mount_model();
    for (size_t i = 0; i < sizeof wrong / sizeof *wrong; i++) {
        char id[20], traits[200], failure[300];
        snprintf(id, sizeof id, "wrong%zu.gltf", i);
        // It is wrong though no levels are made.
        snprintf(traits, sizeof traits, "{\"make_mesh_lods\": false,\n\"mesh_lods\": %s}", wrong[i].mesh_lods);
        snprintf(failure, sizeof failure, "\"%s\": \"%s.traits\": %s", id, id, wrong[i].problem);
        CHECK_EQ_INT(-1, load(id, traits));
        CHECK_EQ_STR(failure, logged);
    }
}

TEST_CHILD(loads_wrong_level_traits) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    run(check_wrong_traits);
}

TEST(a_wrong_value_in_the_traits_of_a_models_levels_fails_it_naming_the_file_the_line_and_the_key) {
    CHECK_CHILD_PASSED(loads_wrong_level_traits);
}
