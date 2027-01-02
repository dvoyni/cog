// How models load (architecture.md, Models, What is the game's): what cog_gltf_loader_set_settings takes and refuses,
// what it does to the models loaded after it, their levels, lamps, glass and curves, and to none before, and what a
// model's traits say in its place, key by key, right and wrong. What each setting of the levels does to a mesh is in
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

    cog_gltf_settings settings = {.mesh_lods = {.errors = {0.25f}, .error_count = 1, .least_triangles = 7},
                                  .light_range_end = 1,
                                  .curve_rate = 2};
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

    wrong = defaults;
    wrong.light_scale = -1;
    check_refused(&wrong, "->light_scale is -1, not a finite number of 0 or more");
    wrong.light_scale = INFINITY;
    check_refused(&wrong, "->light_scale is inf, not a finite number of 0 or more");
    wrong = defaults;
    wrong.light_range_end = 0;
    check_refused(&wrong, "->light_range_end is 0, not a finite number above 0 and up to 1");
    wrong = defaults;
    wrong.least_glass_cover = 1.5f;
    check_refused(&wrong, "->least_glass_cover is 1.5, not a finite number from 0 to 1");
    wrong = defaults;
    wrong.curve_rate = 0;
    check_refused(&wrong, "->curve_rate is 0, not a finite number above 0");

    settings = cog_gltf_loader_get_settings();
    CHECK(!settings.make_mesh_lods);
    CHECK_EQ_FLOAT(0.25f, settings.mesh_lods.errors[0], 0);
    CHECK_EQ_UINT(1, settings.mesh_lods.error_count);
    CHECK_EQ_UINT(7, settings.mesh_lods.least_triangles);
    CHECK_EQ_FLOAT(0, settings.mesh_lods.most_triangles_kept, 0);
    CHECK_EQ_FLOAT(0, settings.light_scale, 0);
    CHECK_EQ_FLOAT(1, settings.light_range_end, 0);
    CHECK_EQ_FLOAT(0, settings.least_glass_cover, 0);
    CHECK_EQ_FLOAT(2, settings.curve_rate, 0);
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

static void mount_model(const char *text, cog_bytes data) {
    model_text = (cog_bytes){text, strlen(text)};
    model_data = data;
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
    mount_model(get_made_levels_text(), get_made_levels_data());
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

// ---- its lamps, its glass and its curves

static const struct {
    float times[3];
    float curve[3][3][3]; // for each key a tangent, the value and a tangent
    float corners[3][3];
} curved_data = {.times = {0, 0.25f, 1.25f}, .curve = {{{0}}, {{0}, {1, 0, 0}}}, .corners = {{0}, {1, 0, 0}, {0, 1, 0}}};

static_assert(sizeof curved_data == 156);

// Two lamps of 1 by the default light_scale, one with a range of its own, a pane of wholly clear glass, and a node that
// a curve moves, its keys a quarter of a second apart and then a whole one.
static const char curved_text[] =
    "{\"asset\": {\"version\": \"2.0\"}, "
    "\"extensionsUsed\": [\"KHR_lights_punctual\", \"KHR_materials_transmission\"], "
    "\"extensions\": {\"KHR_lights_punctual\": {\"lights\": [{\"type\": \"point\", \"intensity\": 683}, "
    "{\"type\": \"point\", \"intensity\": 683, \"range\": 12}]}}, "
    "\"nodes\": [{\"name\": \"room\", \"children\": [1, 2, 3, 4]}, "
    "{\"name\": \"lamp\", \"extensions\": {\"KHR_lights_punctual\": {\"light\": 0}}}, "
    "{\"name\": \"ranged lamp\", \"extensions\": {\"KHR_lights_punctual\": {\"light\": 1}}}, "
    "{\"name\": \"pane\", \"mesh\": 0}, {\"name\": \"door\"}], "
    "\"meshes\": [{\"primitives\": [{\"attributes\": {\"POSITION\": 2}, \"material\": 0}]}], "
    "\"materials\": [{\"pbrMetallicRoughness\": {\"metallicFactor\": 0}, "
    "\"extensions\": {\"KHR_materials_transmission\": {\"transmissionFactor\": 1}}}], "
    "\"animations\": [{\"name\": \"Open\", \"channels\": [{\"sampler\": 0, "
    "\"target\": {\"node\": 4, \"path\": \"translation\"}}], "
    "\"samplers\": [{\"input\": 0, \"output\": 1, \"interpolation\": \"CUBICSPLINE\"}]}], "
    "\"accessors\": [{\"bufferView\": 0, \"componentType\": 5126, \"count\": 3, \"type\": \"SCALAR\"}, "
    "{\"bufferView\": 0, \"byteOffset\": 12, \"componentType\": 5126, \"count\": 9, \"type\": \"VEC3\"}, "
    "{\"bufferView\": 0, \"byteOffset\": 120, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\"}], "
    "\"bufferViews\": [{\"buffer\": 0, \"byteLength\": 156}], "
    "\"buffers\": [{\"byteLength\": 156, \"uri\": \"data.bin\"}]}";

// What scene and mesh_anim were last given to make of it, by wrappers of them, as a game's plugin wraps an api.
static const cog_scene_api *wrapped_scene;
static const cog_mesh_anim_api *wrapped_mesh_anim;
static cog_gfx_blend glass_blend;
static float glass_alpha;
static uint32_t key_count;

static cog_material note_material(cog_resource res, const cog_material_desc *desc) {
    glass_blend = desc->blend;
    return wrapped_scene->material_create(res, desc);
}

static void note_binding(cog_material material, const char *name, cog_gfx_bind bind) {
    glass_alpha = ((const float *)bind.data.ptr)[3]; // the base colour's, which lit's values begin with
    wrapped_scene->material_set_binding(material, name, bind);
}

static cog_motion note_motion(cog_resource res, const cog_motion_desc *desc) {
    key_count = desc->track_count == 1 ? desc->tracks[0].key_count : 0;
    return wrapped_mesh_anim->motion_create(res, desc);
}

static void *wrap_scene(void *, const void *current, uint32_t *) {
    static cog_scene_api api;
    wrapped_scene = current;
    api = *wrapped_scene;
    api.material_create = note_material;
    api.material_set_binding = note_binding;
    return &api;
}

static void *wrap_mesh_anim(void *, const void *current, uint32_t *) {
    static cog_mesh_anim_api api;
    wrapped_mesh_anim = current;
    api = *wrapped_mesh_anim;
    api.motion_create = note_motion;
    return &api;
}

static const cog_light *read_light(const char *id, const char *name) {
    const cog_prefab prefab = ecs_api->prefab_get(id);
    return ecs_api->prefab_read(prefab, ecs_api->prefab_find(prefab, (cog_entity){}, name),
                                scene_api->light_component());
}

static void check_numbers(void) {
    mount_model(curved_text, COG_BYTES(curved_data));
    CHECK_EQ_INT(0, load("before.gltf", nullptr));
    CHECK_EQ_FLOAT(1, read_light("before.gltf", "lamp")->intensity, 1e-6);
    const float range = read_light("before.gltf", "lamp")->range;
    CHECK_EQ_INT(COG_GFX_BLEND_ALPHA, glass_blend);
    CHECK_EQ_FLOAT(0.25, glass_alpha, 0);
    CHECK_EQ_UINT(1 + 15 + 32, key_count); // 60 a second, but no more than 31 between two

    cog_gltf_settings settings = cog_gltf_loader_get_settings();
    settings.light_range_end /= 100;
    settings.least_glass_cover = 0;
    settings.curve_rate = 4;
    cog_gltf_loader_set_settings(&settings);
    CHECK_EQ_INT(0, load("game.gltf", nullptr));
    CHECK_EQ_FLOAT(1, read_light("game.gltf", "lamp")->intensity, 1e-6);
    CHECK_EQ_FLOAT(10 * range, read_light("game.gltf", "lamp")->range, 1e-3);
    CHECK_EQ_FLOAT(12, read_light("game.gltf", "ranged lamp")->range, 0);
    CHECK_EQ_INT(COG_GFX_BLEND_ALPHA, glass_blend);
    CHECK_EQ_FLOAT(0, glass_alpha, 0);
    CHECK_EQ_UINT(1 + 1 + 4, key_count);

    // Each key of the traits is for itself, and the rest is the game's.
    settings.light_scale = 2;
    cog_gltf_loader_set_settings(&settings);
    CHECK_EQ_INT(0, load("rate.gltf", "{\"curve_rate\": 8}"));
    CHECK_EQ_UINT(1 + 2 + 8, key_count);
    CHECK_EQ_FLOAT(0, glass_alpha, 0);
    CHECK_EQ_FLOAT(1366, read_light("rate.gltf", "ranged lamp")->intensity, 0);
    CHECK_EQ_INT(0, load("cover.gltf", "{\"least_glass_cover\": 1, \"light_scale\": 0.5}"));
    CHECK_EQ_INT(COG_GFX_BLEND_NONE, glass_blend);
    CHECK_EQ_FLOAT(1, glass_alpha, 0);
    CHECK_EQ_UINT(1 + 1 + 4, key_count);
    CHECK_EQ_FLOAT(341.5, read_light("cover.gltf", "ranged lamp")->intensity, 0);
    CHECK_EQ_INT(0, load("end.gltf", "{\"light_range_end\": 1, \"light_scale\": 314.159265}"));
    CHECK_EQ_FLOAT(sqrt(683 * 100), read_light("end.gltf", "lamp")->range, 1e-2);
    CHECK_EQ_INT(0, load("library.gltf", "{\"motions_only\": true, \"curve_rate\": 1000}"));
    CHECK_EQ_UINT(1 + 32 + 32, key_count);
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(loads_by_numbers) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    cog_api_register(COG_SCENE_API, wrap_scene, nullptr);
    cog_api_register(COG_MESH_ANIM_API, wrap_mesh_anim, nullptr);
    run(check_numbers);
}

TEST(a_models_lamps_glass_and_curves_go_by_what_the_game_set_before_it_and_key_by_key_by_its_traits) {
    CHECK_CHILD_PASSED(loads_by_numbers);
}

// Glass is made again with its device, and is to cover as much as it did.
static void check_kept_glass(void) {
    mount_model(curved_text, COG_BYTES(curved_data));
    CHECK_EQ_INT(0, load("before.gltf", "{\"make_mesh_lods\": false}"));
    cog_gltf_settings settings = cog_gltf_loader_get_settings();
    settings.least_glass_cover = 1;
    cog_gltf_loader_set_settings(&settings);
    glass_alpha = -1;
    lose_device();
    CHECK_EQ_INT(COG_GFX_BLEND_ALPHA, glass_blend);
    CHECK_EQ_FLOAT(0.25, glass_alpha, 0);
}

TEST_CHILD(makes_glass_again) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    cog_api_register(COG_SCENE_API, wrap_scene, nullptr);
    run(check_kept_glass);
}

TEST(glass_covers_as_much_after_a_lost_device_whatever_the_game_has_set_since) {
    CHECK_CHILD_PASSED(makes_glass_again);
}

// ---- wrong traits

static void check_wrong_traits(void) {
    static const struct {
        const char *trait, *problem;
    } wrong[] = {
        {"\"mesh_lods\": true", "line 2: mesh_lods is not an object"},
        {"\"mesh_lods\": {\"errors\": 0.1}", "line 2: mesh_lods.errors is not an array"},
        {"\"mesh_lods\": {\"errors\": [0.02,\n0.01]}",
         "line 3: mesh_lods.errors[1] is 0.01, not above 0.02, the one before it"},
        {"\"mesh_lods\": {\"errors\": [0.01, \"far\"]}", "line 2: mesh_lods.errors[1] is not a finite number"},
        {"\"mesh_lods\": {\"errors\": [0.1, 1]}", "line 2: mesh_lods.errors[1] is 1, not above 0 and below 1"},
        {"\"mesh_lods\": {\"errors\": [0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8]}",
         "line 2: mesh_lods.errors holds more than 7 numbers"},
        {"\"mesh_lods\": {\"least_triangles\": 1.5}",
         "line 2: mesh_lods.least_triangles is not a whole number from 0 to 4294967295"},
        {"\"mesh_lods\": {\"least_triangles\": 4294967296}",
         "line 2: mesh_lods.least_triangles is not a whole number from 0 to 4294967295"},
        {"\"mesh_lods\": {\"most_triangles_kept\": 1e99}",
         "line 2: mesh_lods.most_triangles_kept is not a finite number"},
        {"\"mesh_lods\": {\"most_triangles_kept\": 1.5}",
         "line 2: mesh_lods.most_triangles_kept is 1.5, not from 0 to 1"},
        {"\"mesh_lods\": {\"least_area_kept\": -1}", "line 2: mesh_lods.least_area_kept is -1, not from 0 to 1"},
        {"\"light_scale\": -1", "line 2: light_scale is -1, not a finite number of 0 or more"},
        {"\"light_scale\": \"bright\"", "line 2: light_scale is not a finite number"},
        {"\"light_range_end\": 0", "line 2: light_range_end is 0, not a finite number above 0 and up to 1"},
        {"\"light_range_end\": 1.5", "line 2: light_range_end is 1.5, not a finite number above 0 and up to 1"},
        {"\"least_glass_cover\": -0.5", "line 2: least_glass_cover is -0.5, not a finite number from 0 to 1"},
        {"\"curve_rate\": 0", "line 2: curve_rate is 0, not a finite number above 0"},
    };
    mount_model(get_made_levels_text(), get_made_levels_data());
    for (size_t i = 0; i < sizeof wrong / sizeof *wrong; i++) {
        char id[20], traits[200], failure[300];
        snprintf(id, sizeof id, "wrong%zu.gltf", i);
        // It is wrong though no levels are made.
        snprintf(traits, sizeof traits, "{\"make_mesh_lods\": false,\n%s}", wrong[i].trait);
        snprintf(failure, sizeof failure, "\"%s\": \"%s.traits\": %s", id, id, wrong[i].problem);
        CHECK_EQ_INT(-1, load(id, traits));
        CHECK_EQ_STR(failure, logged);
    }
}

TEST_CHILD(loads_wrong_settings) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    run(check_wrong_traits);
}

TEST(a_wrong_value_in_a_models_traits_fails_it_naming_the_file_the_line_and_the_key) {
    CHECK_CHILD_PASSED(loads_wrong_settings);
}
