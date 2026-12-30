// The loader of materials' files, "*.material.json" (architecture.md, Scene, Materials), over the apis of core and
// scene, in an object file of its own that only cog_material_loader_register brings in: a game without it links none of
// it. What a file's keys are is material_form.h's, and what they name is loaded and made by material_parts.h.

#include "core/api.h"
#include "scene/api.h"
#include "scene/material_parts.h"
#include "cog.h"

#include <stdio.h>
#include <string.h>

// Makes the material once its shader has compiled.
static void take_shader(void *payload, cog_resource res, const bool *, uint32_t) {
    scene_material_form *form = payload;
    switch (scene_material_form_take_shader(form)) {
    case COG_RESOURCE_PENDING: core_api->resources_wait(res, &form->shader, 1, take_shader, form); return;
    case COG_RESOURCE_FAILED: return;
    case COG_RESOURCE_READY: break;
    }
    scene_material_form_load_parts(form);
    scene_api->material_create(res, &form->desc);
}

static void load_material(void *, cog_resource res, const char *, cog_bytes bytes, cog_bytes, bool) {
    scene_material_form *form = core_api->resource_alloc(res, sizeof *form);
    form->res = res;
    form->file = core_api->resource_id_of(res.id); // the one given may not outlast this call
    form->place = "";
    const size_t prefix_size = strlen(form->file) + sizeof "#";
    char *prefix = core_api->resource_alloc(res, prefix_size);
    snprintf(prefix, prefix_size, "%s#", form->file);
    form->part_prefix = prefix;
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
