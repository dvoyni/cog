// Builtin gfx's plugin constructor, the hooks it gives base, the api it registers and gfx's loaders (architecture.md, Plugins; api.md, gfx).

#include "gfx/api.h"
#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

// ---- loaders, registered by the plugin constructor, each reaching gfx through the registry, so a gfx a game composed
// in cog's place is the one whose creates it calls

// Images: a texture, sRGB, with its full mip chain.
static void load_image(void *, cog_resource res, const char *, cog_bytes file, bool) {
    gfx_api->texture_create_image(res, file, false);
}

// Shaders: a shader of the file's text, terminated, its relative includes resolved beside the file.
static void load_shader(void *, cog_resource res, const char *, cog_bytes file, bool) {
    char *wgsl = core_api->alloc(file.size + 1);
    memcpy(wgsl, file.ptr, file.size);
    wgsl[file.size] = '\0';
    gfx_api->shader_create(res, wgsl, nullptr, 0);
    core_api->free(wgsl);
}

// Fonts: an SDF font, of the defaults.
static void load_font(void *, cog_resource res, const char *, cog_bytes file, bool) {
    gfx_api->font_create(res, file, nullptr);
}

// Buffers: a GPU buffer of every usage, holding the file's bytes.
static void load_buffer(void *, cog_resource res, const char *, cog_bytes file, bool) {
    gfx_api->buffer_create(res, COG_GFX_BUFFER_ALL, file);
}

static const struct {
    const char *pattern;
    cog_resource_loader_fn fn;
} loaders[] = {
    {"*.png", load_image}, {"*.jpg", load_image}, {"*.wgsl", load_shader},
    {"*.ttf", load_font},  {"*.otf", load_font},  {"*.bin", load_buffer},
};

// ---- the api

const cog_resource_type *gfx_resource_type(cog_gfx_resource resource) {
    static const cog_resource_type *const types[] = {
        [COG_GFX_RESOURCE_BUFFER] = &cog_gfx_buffer_resource, [COG_GFX_RESOURCE_TEXTURE] = &cog_gfx_texture_resource,
        [COG_GFX_RESOURCE_SAMPLER] = &cog_gfx_sampler_resource, [COG_GFX_RESOURCE_ATLAS] = &cog_gfx_atlas_resource,
        [COG_GFX_RESOURCE_SPRITE] = &cog_gfx_sprite_resource, [COG_GFX_RESOURCE_FONT] = &cog_gfx_font_resource,
        [COG_GFX_RESOURCE_TEXT] = &cog_gfx_text_resource, [COG_GFX_RESOURCE_SHADER] = &cog_gfx_shader_resource,
        [COG_GFX_RESOURCE_PIPELINE] = &cog_gfx_pipeline_resource,
    };
    if ((uint32_t)resource < sizeof types / sizeof *types) return types[resource];
    core_api->fail_at_call("gfx_api->resource_type", "resource %u is no cog_gfx_resource", (unsigned)resource);
    return nullptr;
}

static const cog_gfx_api api = {
    .is_format_supported = gfx_is_format_supported,
    .get_screen_format = gfx_get_screen_format,
    .on_lost = gfx_on_lost,
    .buffer_create = gfx_buffer_create,
    .buffer_update = gfx_buffer_update,
    .buffer_get = gfx_buffer_get,
    .buffer_destroy = gfx_buffer_destroy,
    .texture_create = gfx_texture_create,
    .texture_create_image = gfx_texture_create_image,
    .texture_update = gfx_texture_update,
    .texture_generate_mips = gfx_texture_generate_mips,
    .texture_get_size = gfx_texture_get_size,
    .texture_get_state = gfx_texture_get_state,
    .texture_get = gfx_texture_get,
    .texture_destroy = gfx_texture_destroy,
    .sampler_create = gfx_sampler_create,
    .sampler_get = gfx_sampler_get,
    .sampler_destroy = gfx_sampler_destroy,
    .atlas_create = gfx_atlas_create,
    .atlas_get_texture = gfx_atlas_get_texture,
    .atlas_get = gfx_atlas_get,
    .atlas_destroy = gfx_atlas_destroy,
    .atlas_insert = gfx_atlas_insert,
    .atlas_insert_image = gfx_atlas_insert_image,
    .sprite_get = gfx_sprite_get,
    .sprite_update = gfx_sprite_update,
    .sprite_destroy = gfx_sprite_destroy,
    .sprite_get_info = gfx_sprite_get_info,
    .sprite_get_state = gfx_sprite_get_state,
    .font_create = gfx_font_create,
    .font_get = gfx_font_get,
    .font_destroy = gfx_font_destroy,
    .font_set_fallback = gfx_font_set_fallback,
    .font_get_atlas = gfx_font_get_atlas,
    .font_get_state = gfx_font_get_state,
    .font_preload = gfx_font_preload,
    .font_get_metrics = gfx_font_get_metrics,
    .font_layout_text = gfx_font_layout_text,
    .text_create = gfx_text_create,
    .text_update = gfx_text_update,
    .text_destroy = gfx_text_destroy,
    .text_get_state = gfx_text_get_state,
    .text_get_info = gfx_text_get_info,
    .text_get_caret = gfx_text_get_caret,
    .text_get_offset_at = gfx_text_get_offset_at,
    .text_get_line = gfx_text_get_line,
    .text_set_composition = gfx_text_set_composition,
    .shader_create = gfx_shader_create,
    .shader_get = gfx_shader_get,
    .shader_get_state = gfx_shader_get_state,
    .shader_destroy = gfx_shader_destroy,
    .pipeline_create = gfx_pipeline_create,
    .pipeline_get = gfx_pipeline_get,
    .pipeline_get_state = gfx_pipeline_get_state,
    .pipeline_destroy = gfx_pipeline_destroy,
    .pass_begin = gfx_pass_begin,
    .pass_end = gfx_pass_end,
    .set_pipeline = gfx_set_pipeline,
    .set_vertex_buffers = gfx_set_vertex_buffers,
    .set_index_buffer = gfx_set_index_buffer,
    .set_binding = gfx_set_binding,
    .set_group = gfx_set_group,
    .set_viewport = gfx_set_viewport,
    .set_scissor = gfx_set_scissor,
    .draw = gfx_draw,
    .draw_indexed = gfx_draw_indexed,
    .draw_indirect = gfx_draw_indirect,
    .draw_indexed_indirect = gfx_draw_indexed_indirect,
    .dispatch = gfx_dispatch,
    .dispatch_indirect = gfx_dispatch_indirect,
    .read_texture = gfx_read_texture,
    .read_buffer = gfx_read_buffer,
    .readback_poll = gfx_readback_poll,
    .readback_get_data = gfx_readback_get_data,
    .readback_close = gfx_readback_close,
    .resource_type = gfx_resource_type,
    .buffer_create_part = gfx_buffer_create_part,
    .texture_ready = gfx_texture_ready,
    .target_size = cog_gfx_target_size,
    .rendering = cog_gfx_rendering,
    .pass_targets = cog_gfx_pass_targets,
    .lost_since = cog_gfx_lost_since,
    .made_add = cog_gfx_made_add,
    .made_remove = cog_gfx_made_remove,
    .shader_reflection = cog_gfx_shader_reflection,
    .wgsl_find_binding = cog_wgsl_find_binding,
    .embed_wgsl = cog_gfx_embed_wgsl,
    .text_hold_layout = cog_gfx_text_hold_layout,
    .text_layout_drop = cog_gfx_text_layout_drop,
    .text_layouts_made = cog_gfx_text_layouts_made,
    .text_layout_pending = cog_gfx_text_layout_pending,
    .open_window = cog_gfx_open_window,
    .drop_surface = cog_gfx_drop_surface,
    .acquire_window = cog_gfx_acquire_window,
    .present_window = cog_gfx_present_window,
    .open_offscreen = cog_gfx_open_offscreen,
    .acquire_offscreen = cog_gfx_acquire_offscreen,
    .present_offscreen = cog_gfx_present_offscreen,
    .has_device = cog_gfx_has_device,
    .wait_for_gpu = cog_gfx_wait_for_gpu,
    .adapter_vendor = cog_gfx_adapter_vendor,
    .adapter_name = cog_gfx_adapter_name,
    .lose_device = cog_gfx_lose_device,
};

void *cog_gfx_builtin_plugin(const void *current, uint32_t *out_version) {
    (void)current; // cog's gfx replaces whatever is there
    cog_gfx_hooks = (cog_gfx_device_hooks){
        .has_device = cog_gfx_has_device,
        .make = cog_gfx_make,
        .unmake = cog_gfx_unmake,
        .write_texture = cog_gfx_write_texture,
        .write_buffer = cog_gfx_write_buffer,
        .generate_mips = cog_gfx_generate_mips,
        .grow_texture = cog_gfx_grow_texture,
        .shader_compile = cog_gfx_shader_compile,
        .shader_release = cog_gfx_shader_release,
        .pipeline_compile = cog_gfx_pipeline_compile,
        .pipeline_release = cog_gfx_pipeline_release,
        .encode_pass_begin = cog_gfx_encode_pass_begin,
        .encode_pass_end = cog_gfx_encode_pass_end,
        .uniform_write = cog_gfx_uniform_write,
        .encode_draw = cog_gfx_encode_draw,
        .encode_dispatch = cog_gfx_encode_dispatch,
        .encode_viewport = cog_gfx_encode_viewport,
        .encode_scissor = cog_gfx_encode_scissor,
    };
    for (size_t i = 0; i < sizeof loaders / sizeof *loaders; i++)
        cog_plugin_register_loader(loaders[i].pattern, true, loaders[i].fn, nullptr);
    *out_version = COG_GFX_API_VERSION;
    return (void *)&api;
}
