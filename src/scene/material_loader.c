// The loader of materials' files, "*.material.json" (architecture.md, Scene, Materials), over the apis of core, fs, gfx
// and scene, in an object file of its own that only cog_material_loader_register brings in: a game without it links
// none of it. What a file's keys are is material_form.h's. What a file makes is made into its sub-ids' handles, a list
// of images' texture and a sampler described in place, so that they go with the material, and are made again with it
// after a lost device; one image is a resource of its own.

#include "core/api.h"
#include "gfx/api.h"
#include "platform/api.h"
#include "scene/api.h"
#include "scene/material_form.h"
#include "cog.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

// The handle of what the file makes for its shader's name, "gold.material.json#base_color_texture".
static cog_resource get_part_id(const scene_material_form *form, const char *name) {
    const size_t size = strlen(form->file) + strlen(name) + sizeof "#";
    char *id = core_api->resource_alloc(form->res, size);
    snprintf(id, size, "%s#%s", form->file, name);
    return core_api->resource_id(id);
}

// ---- lists of images

// The files of a texture made of a list of images, read one after another, each inside the callback of the one before,
// which keeps the bytes of them all until the last has come.
typedef struct image_list {
    const scene_material_form *form;
    const scene_material_texture *texture;
    cog_bytes *files;
    uint32_t read_count;
} image_list;

static void create_texture(const image_list *list) {
    const scene_material_texture *texture = list->texture;
    const cog_resource res = get_part_id(list->form, texture->name);
    const cog_gfx_image_desc desc = {.linear = texture->is_linear};
    const cog_gfx_texture made =
        texture->dimension == COG_WGSL_CUBE
            ? gfx_api->texture_create_cubemap(res, list->files, &desc)
            : gfx_api->texture_create_image_array(res, list->files, texture->image_count, &desc);
    if (!made.id)
        core_api->resource_fail(list->form->res, "line %" PRIu32 ": \"%s\" was not made", texture->line, texture->name);
}

static void read_next_image(image_list *list);

static void take_image(void *payload, cog_resource res, cog_file_state state, cog_bytes data) {
    image_list *list = payload;
    const scene_material_texture *texture = list->texture;
    if (state != COG_FILE_READY || !data.size) {
        core_api->resource_fail(res, "line %" PRIu32 ": the image \"%s\" of \"%s\" %s", texture->line,
                                texture->images[list->read_count], texture->name,
                                state == COG_FILE_NOT_FOUND ? "is not found"
                                : state == COG_FILE_READY   ? "is empty"
                                                            : "could not be read");
        return;
    }
    list->files[list->read_count++] = data;
    if (list->read_count < texture->image_count) read_next_image(list);
    else create_texture(list);
}

static void read_next_image(image_list *list) {
    const scene_material_texture *texture = list->texture;
    const char *path = texture->images[list->read_count];
    const char *problem = fs_api->get_path_problem(path);
    if (problem)
        core_api->resource_fail(list->form->res, "line %" PRIu32 ": \"%s\": %s", texture->line, texture->name, problem);
    else
        fs_api->resource_read(list->form->res, path, take_image, list);
}

static void read_images(const scene_material_form *form, const scene_material_texture *texture) {
    image_list *list = core_api->resource_alloc(form->res, sizeof *list);
    *list = (image_list){.form = form, .texture = texture};
    list->files = core_api->resource_alloc(form->res, texture->image_count * sizeof *list->files);
    read_next_image(list);
}

// ---- images and samplers of their own ids

// What is wrong with id as one of gfx's of that type, NULL unless it failed.
static const char *find_failure(const char *id, cog_gfx_resource type) {
    cog_resource_state state;
    char why[COG_RESOURCE_WHY_SIZE];
    core_api->resource_object_why(core_api->resource_id(id).id, gfx_resource_type_get(type), nullptr, &state, why);
    if (state != COG_RESOURCE_FAILED) return nullptr;
    // Of another type, as a file that no loader is registered for is, loaded as plain data, it has no reason.
    return why[0]                             ? "failed"
           : type == COG_GFX_RESOURCE_TEXTURE ? "is not loaded as a texture"
                                              : "is not loaded as a sampler";
}

// Looks at each image and sampler that has an id of its own, made or failed. An image that failed is told of, and drawn
// as any that failed is.
static void check_ids(void *payload, cog_resource res, const bool *, uint32_t) {
    const scene_material_form *form = payload;
    for (uint32_t i = 0; i < form->texture_count; i++) {
        const scene_material_texture *texture = &form->textures[i];
        if (texture->dimension != COG_WGSL_2D) continue;
        const char *failure = find_failure(texture->images[0], COG_GFX_RESOURCE_TEXTURE);
        if (failure)
            core_api->log(COG_LOG_WARN, "\"%s\": line %" PRIu32 ": the image \"%s\" of \"%s\" %s", form->file,
                          texture->line, texture->images[0], texture->name, failure);
    }
    for (uint32_t i = 0; i < form->sampler_count; i++) {
        const scene_material_sampler *sampler = &form->samplers[i];
        const char *failure = sampler->id ? find_failure(sampler->id, COG_GFX_RESOURCE_SAMPLER) : nullptr;
        if (failure)
            core_api->resource_fail(res, "line %" PRIu32 ": the sampler \"%s\" of \"%s\" %s", sampler->line,
                                    sampler->id, sampler->name, failure);
    }
}

// ---- the material

// Lists form's textures and samplers in its desc, by the handles that hold them or will, makes the samplers described
// in place, and begins to read the lists of images and to load what has an id of its own.
static void load_bindings(scene_material_form *form) {
    cog_material_texture *textures = core_api->resource_alloc(form->res, form->texture_count * sizeof *textures);
    cog_material_sampler *samplers = core_api->resource_alloc(form->res, form->sampler_count * sizeof *samplers);
    const char **ids =
        core_api->resource_alloc(form->res, ((size_t)form->texture_count + form->sampler_count) * sizeof *ids);
    uint32_t id_count = 0;
    for (uint32_t i = 0; i < form->texture_count; i++) {
        const scene_material_texture *texture = &form->textures[i];
        const bool is_one = texture->dimension == COG_WGSL_2D;
        const cog_resource res =
            is_one ? core_api->resource_id(texture->images[0]) : get_part_id(form, texture->name);
        textures[i] = (cog_material_texture){texture->name, {res.id}};
        if (is_one) ids[id_count++] = texture->images[0];
        else read_images(form, texture);
    }
    for (uint32_t i = 0; i < form->sampler_count; i++) {
        const scene_material_sampler *sampler = &form->samplers[i];
        const cog_resource res = sampler->id ? core_api->resource_id(sampler->id) : get_part_id(form, sampler->name);
        samplers[i] = (cog_material_sampler){sampler->name, {res.id}};
        if (sampler->id) ids[id_count++] = sampler->id;
        else gfx_api->sampler_create(res, &sampler->desc);
    }
    form->desc.textures = textures;
    form->desc.texture_count = form->texture_count;
    form->desc.samplers = samplers;
    form->desc.sampler_count = form->sampler_count;
    if (id_count) core_api->resources_wait(form->res, ids, id_count, check_ids, form);
}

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
    load_bindings(form);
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
