// What every implementation's plugin gives: gfx's loaders and its resource types (architecture.md, Plugins;
// api.md, gfx; base.h).

#include "gfx/api.h"
#include "gfx/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

// ---- loaders, each reaching gfx through the registry, so a gfx a game composed in cog's place is the one whose
// creates it calls

// Images: a texture, sRGB, with its full mip chain, or a KTX2's own mips.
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

void cog_gfx_register_loaders(void) {
    static const struct {
        const char *pattern;
        cog_resource_loader_fn fn;
    } loaders[] = {
        {"*.png", load_image},  {"*.jpg", load_image},   {"*.webp", load_image},
        {"*.ktx2", load_image}, {"*.wgsl", load_shader}, {"*.ttf", load_font},
        {"*.otf", load_font},   {"*.bin", load_buffer},
    };
    for (size_t i = 0; i < sizeof loaders / sizeof *loaders; i++)
        cog_plugin_register_loader(loaders[i].pattern, true, loaders[i].fn, nullptr);
}

// ---- resource types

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
