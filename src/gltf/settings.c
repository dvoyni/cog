// The settings of the loader of models (settings.h): their defaults, what the game has set, whole, from any thread, and
// the reading of a model's own from its traits. The ranges of mesh_lods are in mesh_levels.c.

#include "gltf/settings.h"

#include "core/api.h"
#include "gltf/gltf.h"
#include "gltf/mesh_levels.h"

#include <inttypes.h>
#include <stdio.h>

static cog_gltf_settings settings = {.make_mesh_lods = true, .mesh_lods = gltf_default_mesh_lods_settings};
static cog_mutex lock; // of settings

// Whether each field of given is in its range. Otherwise false, with the first that is not in problem, which has room for
// GLTF_PROBLEM_SIZE bytes and begins with the field's name, as it is in a model's traits: "mesh_lods.errors[1] is ...".
static bool check_settings(const cog_gltf_settings *given, char *problem) {
    char of_mesh_lods[GLTF_PROBLEM_SIZE];
    if (gltf_check_mesh_lods_settings(&given->mesh_lods, of_mesh_lods)) return true;
    snprintf(problem, GLTF_PROBLEM_SIZE, "mesh_lods.%s", of_mesh_lods);
    return false;
}

void cog_gltf_loader_set_settings(const cog_gltf_settings *given) {
    static const char call[] = "cog_gltf_loader_set_settings";
    if (!given) {
        core_api->fail_at_call(call, "settings is NULL");
        return;
    }
    // Once, so that what is checked is what is kept.
    const cog_gltf_settings checked = *given;
    char problem[GLTF_PROBLEM_SIZE];
    if (!check_settings(&checked, problem)) {
        core_api->fail_at_call(call, "settings->%s", problem);
        return;
    }
    core_api->mutex_lock(&lock);
    settings = checked;
    core_api->mutex_unlock(&lock);
}

cog_gltf_settings cog_gltf_loader_get_settings(void) {
    core_api->mutex_lock(&lock);
    const cog_gltf_settings loaded = settings;
    core_api->mutex_unlock(&lock);
    return loaded;
}

// ---- traits

// Reads the number due, the value of the trait of that name. One that is none, or past a float's range, is a problem
// that names it, where the reader's own would name its line alone.
static float read_number(cog_json *in, const char *name) {
    cog_json tried = *in;
    const float number = cog_json_read_float(&tried);
    if (tried.problem[0]) cog_json_fail(in, "%s is not a finite number", name);
    else *in = tried;
    return number;
}

// The same for a whole number that 32 bits hold.
static uint32_t read_count(cog_json *in, const char *name) {
    cog_json tried = *in;
    const uint64_t count = cog_json_read_uint64(&tried);
    if (tried.problem[0] || count > UINT32_MAX)
        cog_json_fail(in, "%s is not a whole number from 0 to %" PRIu32, name, UINT32_MAX);
    else *in = tried;
    return (uint32_t)count;
}

// Adds a problem where a field of given, which were in their range before the trait at hand, is out of it.
static void check_read(cog_json *in, const cog_gltf_settings *given) {
    char problem[GLTF_PROBLEM_SIZE];
    if (!check_settings(given, problem)) cog_json_fail(in, "%s", problem);
}

static void read_errors(cog_json *in, cog_gltf_settings *given) {
    constexpr uint32_t most_errors = GLTF_MESH_MAX_LEVELS - 1;
    cog_mesh_lods_settings *mesh_lods = &given->mesh_lods;
    if (cog_json_get_type(in) != COG_JSON_ARRAY) cog_json_fail(in, "mesh_lods.errors is not an array");
    mesh_lods->error_count = 0;
    cog_json_begin_array(in);
    while (cog_json_take_item(in)) {
        if (mesh_lods->error_count == most_errors) {
            cog_json_fail(in, "mesh_lods.errors holds more than %" PRIu32 " numbers", most_errors);
            return;
        }
        char name[32];
        snprintf(name, sizeof name, "mesh_lods.errors[%" PRIu32 "]", mesh_lods->error_count);
        mesh_lods->errors[mesh_lods->error_count++] = read_number(in, name);
        check_read(in, given); // one by one, for each one's line
    }
}

void gltf_read_mesh_lods_trait(cog_json *in, const char *place, cog_gltf_settings *given) {
    if (cog_json_get_type(in) != COG_JSON_OBJECT) cog_json_fail(in, "mesh_lods is not an object");
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "errors")) {
            read_errors(in, given);
        } else if (cog_json_is_equal(name, "least_triangles")) {
            given->mesh_lods.least_triangles = read_count(in, "mesh_lods.least_triangles");
        } else if (cog_json_is_equal(name, "most_triangles_kept")) {
            given->mesh_lods.most_triangles_kept = read_number(in, "mesh_lods.most_triangles_kept");
        } else if (cog_json_is_equal(name, "least_area_kept")) {
            given->mesh_lods.least_area_kept = read_number(in, "mesh_lods.least_area_kept");
        } else {
            core_api->log(COG_LOG_WARN, "%sline %" PRIu32 ": cog knows no trait \"mesh_lods.%.*s\"", place,
                          cog_json_get_line(in), name.size < 64 ? (int)name.size : 64, name.ptr);
            cog_json_skip(in);
        }
        check_read(in, given);
    }
}
