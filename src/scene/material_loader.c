// The loader of materials' files, "*.material.json" (architecture.md, Scene, Materials), over the apis of core, gfx and
// scene, in an object file of its own that only cog_material_loader_register brings in: a game without it links none of
// it. What a file's keys are is material_form.h's.

#include "core/api.h"
#include "gfx/api.h"
#include "scene/api.h"
#include "scene/material_form.h"
#include "cog.h"

#include <inttypes.h>

// Makes the material once its shader has compiled: a shader is made before that, so one that has not is waited for
// again until then.
static void take_shader(void *payload, cog_resource res, const bool *, uint32_t) {
    scene_material_form *form = payload;
    const cog_gfx_shader shader = gfx_api->shader_get(form->shader);
    // 0 is an id that holds something else.
    const cog_resource_state state = shader.id ? gfx_api->shader_get_state(shader) : COG_RESOURCE_FAILED;
    if (state == COG_RESOURCE_PENDING) {
        core_api->resources_wait(res, &form->shader, 1, take_shader, form);
        return;
    }
    if (state == COG_RESOURCE_FAILED) {
        core_api->resource_fail(res, "line %" PRIu32 ": the shader \"%s\" %s", form->shader_line, form->shader,
                                shader.id ? "failed" : "is not loaded as a shader");
        return;
    }
    const char *problem = scene_material_form_fit(form, gfx_api->shader_reflection(shader));
    if (problem) {
        core_api->resource_fail(res, "%s", problem);
        return;
    }
    form->desc.shader = shader;
    scene_api->material_create(res, &form->desc);
}

static void load_material(void *, cog_resource res, const char *, cog_bytes bytes, cog_bytes, bool) {
    scene_material_form *form = core_api->resource_alloc(res, sizeof *form);
    form->res = res;
    form->file = core_api->resource_id_of(res.id); // the one given may not outlast this call
    form->shader = "cog:shaders/lit";
    cog_json in = cog_json_open(bytes);
    scene_material_form_read(form, &in);
    if (!cog_json_close(&in)) {
        core_api->resource_fail(res, "%s", in.problem);
        return;
    }
    // scene embeds its shaders, and the sources that others include, at its first call for a material.
    scene_api->material_get("cog:materials/default");
    core_api->resources_wait(res, &form->shader, 1, take_shader, form);
}

void cog_material_loader_register(void) {
    core_api->loader_register("*.material.json", COG_LOADER_READ_FILE, load_material, nullptr);
}
