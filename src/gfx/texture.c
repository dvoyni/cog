// Textures created from any thread, 2D with mip 0's data, and uploaded on the main thread; their size and state, and
// the gets (api.md, Textures; architecture.md, Graphics and Resources; gfx.h). Other types, mips, render targets,
// storage, and depth and compressed formats are refused until they are built.

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "cog.h"

#include <inttypes.h>

const cog_resource_type cog_gfx_texture_resource = {.name = "texture", .destroy = cog_gfx_release};

// A pixel's bytes in format, or 0 for a format a texture cannot be created in yet.
static uint32_t pixel_bytes(cog_gfx_format format) {
    switch (format) {
    case COG_GFX_FORMAT_R8: return 1;
    case COG_GFX_FORMAT_RG8:
    case COG_GFX_FORMAT_R16F: return 2;
    case COG_GFX_FORMAT_RGBA8:
    case COG_GFX_FORMAT_RGBA8_SRGB:
    case COG_GFX_FORMAT_BGRA8:
    case COG_GFX_FORMAT_BGRA8_SRGB:
    case COG_GFX_FORMAT_RGB10A2:
    case COG_GFX_FORMAT_RG16F:
    case COG_GFX_FORMAT_R32F:
    case COG_GFX_FORMAT_R32U: return 4;
    case COG_GFX_FORMAT_RGBA16F:
    case COG_GFX_FORMAT_RG32F: return 8;
    case COG_GFX_FORMAT_RGBA32F: return 16;
    default: return 0;
    }
}

// Whether desc asks for nothing but what a texture can be created with yet, failing call if not.
static bool supported(const char *call, const cog_gfx_texture_desc *desc) {
    const char *what = desc->type != COG_GFX_TEXTURE_2D             ? "a texture type other than 2D"
                       : desc->layers > 1                           ? "layers"
                       : desc->mips > 1                             ? "mips"
                       : desc->samples > 1                          ? "multisampling"
                       : desc->render_target                        ? "a render target"
                       : desc->storage                              ? "a storage texture"
                       : !pixel_bytes(desc->format)                 ? "a depth or compressed format"
                                                                    : nullptr;
    if (what) cog_fail_at_call(call, "%s is not supported yet", what);
    return !what;
}

// Whether desc describes a texture, failing call with why if not.
static bool valid(const char *call, const cog_gfx_texture_desc *desc) {
    const char *wrong = !desc                                      ? "desc is NULL"
                        : desc->format == COG_GFX_FORMAT_NONE      ? "format is NONE"
                        : desc->format > COG_GFX_FORMAT_ASTC_4X4   ? "format is no cog_gfx_format"
                                                                   : nullptr;
    if (wrong) {
        cog_fail_at_call(call, "%s", wrong);
        return false;
    }
    if (!supported(call, desc) || !cog_size_ok(call, desc->size)) return false;
    if (!desc->data.ptr && desc->data.size) {
        cog_fail_at_call(call, "data.ptr is NULL with a size of %zu", desc->data.size);
        return false;
    }
    uint64_t want = (uint64_t)desc->size.w * (uint64_t)desc->size.h * pixel_bytes(desc->format);
    if (desc->data.ptr && desc->data.size != want) {
        cog_fail_at_call(call, "data is %zu bytes, not the %" PRIu64 " of {%" PRId32 ", %" PRId32 "} pixels",
                         desc->data.size, want, desc->size.w, desc->size.h);
        return false;
    }
    return true;
}

cog_gfx_texture cog_gfx_texture_create(cog_resource res, const cog_gfx_texture_desc *desc) {
    if (!res.id || !valid(__func__, desc)) return (cog_gfx_texture){};
    cog_gfx_object *texture = cog_gfx_object_new(COG_GFX_KIND_TEXTURE, desc->data.ptr, desc->data.size);
    texture->texture.format = desc->format;
    texture->texture.size = desc->size;
    return (cog_gfx_texture){cog_gfx_put(res, &cog_gfx_texture_resource, texture, __func__)};
}

cog_size cog_gfx_texture_get_size(cog_gfx_texture texture) {
    cog_resource_state state;
    const cog_gfx_object *object = cog_resource_object(texture.id, &cog_gfx_texture_resource, __func__, &state, nullptr);
    return object && state == COG_RESOURCE_READY ? object->texture.size : (cog_size){};
}

cog_resource_state cog_gfx_texture_get_state(cog_gfx_texture texture) {
    cog_resource_state state;
    cog_resource_object(texture.id, &cog_gfx_texture_resource, __func__, &state, nullptr);
    return state;
}

cog_gfx_texture cog_gfx_texture_get(const char *id) {
    return (cog_gfx_texture){cog_resource_get(id, &cog_gfx_texture_resource, __func__, nullptr).id};
}

void cog_gfx_texture_destroy(cog_gfx_texture texture) {
    cog_resource_destroy(texture.id, &cog_gfx_texture_resource, __func__);
}
