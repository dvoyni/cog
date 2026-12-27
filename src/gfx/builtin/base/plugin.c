// What every implementation's plugin gives: gfx's loaders and its resource types (architecture.md, Plugins;
// api.md, gfx; base.h).

#include "gfx/api.h"
#include "gfx/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

// ---- loaders, each reaching gfx through the registry, so a gfx a game composed in cog's place is the one whose
// creates it calls

// Images: a texture as the file's traits say, sRGB, with its full mip chain, or a KTX2's own mips, without.
static void load_image(void *, cog_resource res, const char *id, cog_bytes file, cog_bytes traits, bool) {
    cog_gfx_image_desc desc = {};
    if (gfx_api->image_read_traits(res, id, traits, &desc)) gfx_api->texture_create_image(res, file, &desc);
}

// Shaders: a shader of the file's text, terminated, its relative includes resolved beside the file.
static void load_shader(void *, cog_resource res, const char *, cog_bytes file, cog_bytes, bool) {
    char *wgsl = core_api->alloc(file.size + 1);
    memcpy(wgsl, file.ptr, file.size);
    wgsl[file.size] = '\0';
    gfx_api->shader_create(res, wgsl, nullptr, 0);
    core_api->free(wgsl);
}

// Fonts: a font as the file's traits say, an SDF one, of the defaults, without.
static void load_font(void *, cog_resource res, const char *id, cog_bytes file, cog_bytes traits, bool) {
    cog_gfx_font_desc desc = {};
    if (gfx_api->font_read_traits(res, id, traits, &desc)) gfx_api->font_create(res, file, &desc);
}

// Buffers: a GPU buffer of every usage, holding the file's bytes.
static void load_buffer(void *, cog_resource res, const char *, cog_bytes file, cog_bytes, bool) {
    gfx_api->buffer_create(res, COG_GFX_BUFFER_ALL, file);
}

void cog_gfx_register_loaders(void) {
    constexpr uint32_t with_traits = COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS;
    static const struct {
        const char *pattern;
        cog_resource_loader_fn fn;
        uint32_t flags;
    } loaders[] = {
        {"*.png", load_image, with_traits},
        {"*.jpg", load_image, with_traits},
        {"*.jpeg", load_image, with_traits},
        {"*.webp", load_image, with_traits},
        {"*.ktx2", load_image, with_traits},
        {"*.wgsl", load_shader, COG_LOADER_READ_FILE},
        {"*.ttf", load_font, with_traits},
        {"*.otf", load_font, with_traits},
        {"*.bin", load_buffer, COG_LOADER_READ_FILE},
    };
    for (size_t i = 0; i < sizeof loaders / sizeof *loaders; i++)
        core_api->loader_register(loaders[i].pattern, loaders[i].flags, loaders[i].fn, nullptr);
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
