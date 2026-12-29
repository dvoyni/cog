// What a material's keys name, waited for, loaded and made (material_parts.h).

#include "scene/material_parts.h"
#include "core/api.h"
#include "gfx/api.h"
#include "platform/api.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

cog_resource_state scene_material_form_take_shader(scene_material_form *form) {
    const cog_gfx_shader shader = gfx_api->shader_get(form->shader);
    // 0 is an id that holds something else.
    const cog_resource_state state = shader.id ? gfx_api->shader_get_state(shader) : COG_RESOURCE_FAILED;
    if (state == COG_RESOURCE_PENDING) return state;
    if (state == COG_RESOURCE_FAILED) {
        core_api->resource_fail(form->res, "%sline %" PRIu32 ": the shader \"%s\" %s", form->place, form->shader_line,
                                form->shader, shader.id ? "failed" : "is not loaded as a shader");
        return state;
    }
    const char *problem = scene_material_form_fit(form, gfx_api->shader_reflection(shader));
    if (problem) {
        core_api->resource_fail(form->res, "%s%s", form->place, problem);
        return COG_RESOURCE_FAILED;
    }
    form->desc.shader = shader;
    return COG_RESOURCE_READY;
}

// The handle of what is made for the shader's name, "gold.material.json#base_color_texture".
static cog_resource get_part_id(const scene_material_form *form, const char *name) {
    const size_t size = strlen(form->part_prefix) + strlen(name) + 1;
    char *id = core_api->resource_alloc(form->res, size);
    snprintf(id, size, "%s%s", form->part_prefix, name);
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
        core_api->resource_fail(list->form->res, "%sline %" PRIu32 ": \"%s\" was not made", list->form->place,
                                texture->line, texture->name);
}

static void read_next_image(image_list *list);

static void take_image(void *payload, cog_resource res, cog_file_state state, cog_bytes data) {
    image_list *list = payload;
    const scene_material_texture *texture = list->texture;
    if (state != COG_FILE_READY || !data.size) {
        core_api->resource_fail(res, "%sline %" PRIu32 ": the image \"%s\" of \"%s\" %s", list->form->place,
                                texture->line, texture->images[list->read_count], texture->name,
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
        core_api->resource_fail(list->form->res, "%sline %" PRIu32 ": \"%s\": %s", list->form->place, texture->line,
                                texture->name, problem);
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
    bool has_another_type;
    if (gfx_resource_get_state(core_api->resource_id(id).id, type, &has_another_type) != COG_RESOURCE_FAILED)
        return nullptr;
    return !has_another_type                  ? "failed"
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
            core_api->resource_fail(res, "%sline %" PRIu32 ": the sampler \"%s\" of \"%s\" %s", form->place,
                                    sampler->line, sampler->id, sampler->name, failure);
    }
}

void scene_material_form_load_parts(scene_material_form *form) {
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
