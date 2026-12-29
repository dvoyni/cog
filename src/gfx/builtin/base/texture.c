// Textures created from any thread, of every type and format, with mip 0's data, and uploaded on the main thread;
// their updates, mips generated, size and state, and the gets (api.md, Textures, Handles and formats; architecture.md,
// Graphics and Resources; base.h). A desc is resolved into the shape the device makes, its defaults filled in, refusing
// what WebGPU forbids, and a screen-sized one checked as cog builds it.

#include "core/api.h"
#include "gfx/builtin/base/base.h"
#include "platform/api.h"
#include "cog.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>

const cog_resource_type cog_gfx_texture_resource = {.name = "texture", .destroy = cog_gfx_release};

static const char *const format_names[] = {
    [COG_GFX_FORMAT_NONE] = "NONE",
    [COG_GFX_FORMAT_R8] = "R8",
    [COG_GFX_FORMAT_RG8] = "RG8",
    [COG_GFX_FORMAT_RGBA8] = "RGBA8",
    [COG_GFX_FORMAT_RGBA8_SRGB] = "RGBA8_SRGB",
    [COG_GFX_FORMAT_BGRA8] = "BGRA8",
    [COG_GFX_FORMAT_BGRA8_SRGB] = "BGRA8_SRGB",
    [COG_GFX_FORMAT_RGB10A2] = "RGB10A2",
    [COG_GFX_FORMAT_R16F] = "R16F",
    [COG_GFX_FORMAT_RG16F] = "RG16F",
    [COG_GFX_FORMAT_RGBA16F] = "RGBA16F",
    [COG_GFX_FORMAT_R32F] = "R32F",
    [COG_GFX_FORMAT_RG32F] = "RG32F",
    [COG_GFX_FORMAT_RGBA32F] = "RGBA32F",
    [COG_GFX_FORMAT_R32U] = "R32U",
    [COG_GFX_FORMAT_DEPTH16] = "DEPTH16",
    [COG_GFX_FORMAT_DEPTH32F] = "DEPTH32F",
    [COG_GFX_FORMAT_DEPTH24_STENCIL8] = "DEPTH24_STENCIL8",
    [COG_GFX_FORMAT_BC1] = "BC1",
    [COG_GFX_FORMAT_BC1_SRGB] = "BC1_SRGB",
    [COG_GFX_FORMAT_BC4] = "BC4",
    [COG_GFX_FORMAT_BC5] = "BC5",
    [COG_GFX_FORMAT_BC7] = "BC7",
    [COG_GFX_FORMAT_BC7_SRGB] = "BC7_SRGB",
    [COG_GFX_FORMAT_ASTC_4X4] = "ASTC_4X4",
    [COG_GFX_FORMAT_ASTC_4X4_SRGB] = "ASTC_4X4_SRGB",
    [COG_GFX_FORMAT_ASTC_6X6] = "ASTC_6X6",
    [COG_GFX_FORMAT_ASTC_6X6_SRGB] = "ASTC_6X6_SRGB",
    [COG_GFX_FORMAT_ASTC_8X8] = "ASTC_8X8",
    [COG_GFX_FORMAT_ASTC_8X8_SRGB] = "ASTC_8X8_SRGB",
};

static const char *const type_names[] = {"2D", "2D_ARRAY", "CUBE", "3D"};

const char *cog_gfx_format_name(cog_gfx_format format) {
    return format <= cog_gfx_last_format ? format_names[format] : "?";
}

uint32_t cog_gfx_pixel_bytes(cog_gfx_format format) {
    cog_gfx_format_layout layout = cog_gfx_format_layout_of(format);
    return layout.compressed || layout.depth ? 0 : layout.block_bytes;
}

cog_gfx_format_layout cog_gfx_format_layout_of(cog_gfx_format format) {
    switch (format) {
    case COG_GFX_FORMAT_R8: return (cog_gfx_format_layout){1, 1, true, true};
    case COG_GFX_FORMAT_RG8:
    case COG_GFX_FORMAT_R16F: return (cog_gfx_format_layout){1, 2, true, true};
    case COG_GFX_FORMAT_RGBA8_SRGB:
    case COG_GFX_FORMAT_BGRA8_SRGB: return (cog_gfx_format_layout){1, 4, true, true, .srgb = true};
    case COG_GFX_FORMAT_RGBA8:
    case COG_GFX_FORMAT_BGRA8:
    case COG_GFX_FORMAT_RGB10A2:
    case COG_GFX_FORMAT_RG16F:
    case COG_GFX_FORMAT_R32F:
    case COG_GFX_FORMAT_R32U: return (cog_gfx_format_layout){1, 4, true, true};
    case COG_GFX_FORMAT_RGBA16F:
    case COG_GFX_FORMAT_RG32F: return (cog_gfx_format_layout){1, 8, true, true};
    case COG_GFX_FORMAT_RGBA32F: return (cog_gfx_format_layout){1, 16, true, true};
    // WebGPU copies into depth16unorm, but only out of depth32float, and neither way for depth24plus-stencil8's depth.
    case COG_GFX_FORMAT_DEPTH16: return (cog_gfx_format_layout){1, 2, true, false, .depth = true};
    case COG_GFX_FORMAT_DEPTH32F: return (cog_gfx_format_layout){1, 4, false, true, .depth = true};
    case COG_GFX_FORMAT_DEPTH24_STENCIL8: return (cog_gfx_format_layout){1, 0, false, false, .depth = true};
    case COG_GFX_FORMAT_BC1:
    case COG_GFX_FORMAT_BC4: return (cog_gfx_format_layout){4, 8, true, false, .compressed = true};
    case COG_GFX_FORMAT_BC1_SRGB: return (cog_gfx_format_layout){4, 8, true, false, .compressed = true, .srgb = true};
    case COG_GFX_FORMAT_BC5:
    case COG_GFX_FORMAT_BC7:
    case COG_GFX_FORMAT_ASTC_4X4: return (cog_gfx_format_layout){4, 16, true, false, .compressed = true};
    case COG_GFX_FORMAT_BC7_SRGB:
    case COG_GFX_FORMAT_ASTC_4X4_SRGB:
        return (cog_gfx_format_layout){4, 16, true, false, .compressed = true, .srgb = true};
    case COG_GFX_FORMAT_ASTC_6X6: return (cog_gfx_format_layout){6, 16, true, false, .compressed = true};
    case COG_GFX_FORMAT_ASTC_6X6_SRGB:
        return (cog_gfx_format_layout){6, 16, true, false, .compressed = true, .srgb = true};
    case COG_GFX_FORMAT_ASTC_8X8: return (cog_gfx_format_layout){8, 16, true, false, .compressed = true};
    case COG_GFX_FORMAT_ASTC_8X8_SRGB:
        return (cog_gfx_format_layout){8, 16, true, false, .compressed = true, .srgb = true};
    default: return (cog_gfx_format_layout){};
    }
}

cog_gfx_format cog_gfx_srgb_format(cog_gfx_format format) {
    switch (format) {
    case COG_GFX_FORMAT_RGBA8: return COG_GFX_FORMAT_RGBA8_SRGB;
    case COG_GFX_FORMAT_BC1: return COG_GFX_FORMAT_BC1_SRGB;
    case COG_GFX_FORMAT_BC7: return COG_GFX_FORMAT_BC7_SRGB;
    case COG_GFX_FORMAT_ASTC_4X4: return COG_GFX_FORMAT_ASTC_4X4_SRGB;
    case COG_GFX_FORMAT_ASTC_6X6: return COG_GFX_FORMAT_ASTC_6X6_SRGB;
    case COG_GFX_FORMAT_ASTC_8X8: return COG_GFX_FORMAT_ASTC_8X8_SRGB;
    default: return format;
    }
}

// Whether a storage texture can have format: the formats WGSL declares storage textures in, which cog's formats have.
static bool storable(cog_gfx_format format) {
    switch (format) {
    case COG_GFX_FORMAT_RGBA8:
    case COG_GFX_FORMAT_BGRA8:
    case COG_GFX_FORMAT_RGBA16F:
    case COG_GFX_FORMAT_R32F:
    case COG_GFX_FORMAT_RG32F:
    case COG_GFX_FORMAT_RGBA32F:
    case COG_GFX_FORMAT_R32U: return true;
    default: return false;
    }
}

static uint32_t larger(uint32_t a, uint32_t b) {
    return a > b ? a : b;
}

uint32_t cog_gfx_full_chain(uint32_t longest) {
    uint32_t mips = 1;
    while (longest >>= 1) mips++;
    return mips;
}

bool cog_gfx_mips_generated(const cog_gfx_texture_shape *shape, char *why, size_t why_size) {
    cog_gfx_format_layout layout = cog_gfx_format_layout_of(shape->format);
    const char *name = cog_gfx_format_name(shape->format);
    if (layout.compressed || layout.depth)
        snprintf(why, why_size, "the texture is %s, a %s format, whose mips are not generated", name,
                 layout.compressed ? "compressed" : "depth");
    else if (shape->format == COG_GFX_FORMAT_R32U)
        snprintf(why, why_size, "the texture is %s, an integer format, whose mips are not generated", name);
    else if (shape->samples > 1)
        snprintf(why, why_size, "the texture is multisampled, and has no mips");
    else if (shape->type == COG_GFX_TEXTURE_3D)
        snprintf(why, why_size, "the texture is 3D, whose mips are not generated");
    else
        return true;
    return false;
}

cog_size cog_gfx_mip_size(const cog_gfx_texture_shape *shape, uint32_t mip) {
    cog_size size = cog_gfx_shape_size_get(shape);
    return (cog_size){size.w >> mip ? size.w >> mip : 1, size.h >> mip ? size.h >> mip : 1};
}

uint32_t cog_gfx_mip_layers(const cog_gfx_texture_shape *shape, uint32_t mip) {
    uint32_t layers = __atomic_load_n(&shape->layers, __ATOMIC_ACQUIRE);
    if (shape->type != COG_GFX_TEXTURE_3D) return layers;
    return layers >> mip ? layers >> mip : 1;
}

bool cog_gfx_whole_blocks(cog_gfx_format_layout layout, int32_t a, int32_t b) {
    int32_t block = (int32_t)layout.block;
    return !(a % block) && !(b % block);
}

// Whether desc's layers, samples, render_target, storage or size do not go with its type and format, with why.
static bool layers_and_usage_wrong(const cog_gfx_texture_desc *desc, char *why, size_t size) {
    const char *name = cog_gfx_format_name(desc->format);
    cog_gfx_format_layout layout = cog_gfx_format_layout_of(desc->format);
    const char *kind = layout.compressed ? "a compressed" : layout.depth ? "a depth" : layout.srgb ? "an sRGB" : nullptr;
    bool msaa = desc->samples == 4;
    if (desc->type == COG_GFX_TEXTURE_2D && desc->layers > 1)
        snprintf(why, size, "layers is %" PRIu32 " for a 2D texture, which has one: use COG_GFX_TEXTURE_2D_ARRAY",
                 desc->layers);
    else if (desc->type == COG_GFX_TEXTURE_CUBE && desc->layers && desc->layers != 6)
        snprintf(why, size, "layers is %" PRIu32 " for a cube, not 0 or 6", desc->layers);
    else if (desc->type == COG_GFX_TEXTURE_CUBE && desc->size.w != desc->size.h)
        snprintf(why, size, "size {%" PRId32 ", %" PRId32 "} is not square, as a cube's faces are", desc->size.w,
                 desc->size.h);
    else if (desc->samples > 1 && !msaa)
        snprintf(why, size, "samples is %" PRIu32 ", not 1 or 4", desc->samples);
    else if (layout.compressed && desc->render_target)
        snprintf(why, size, "render_target is set for %s, a compressed format", name);
    else if (layout.compressed && msaa)
        snprintf(why, size, "samples is 4 for %s, a compressed format", name);
    else if ((layout.compressed || layout.depth) && desc->type == COG_GFX_TEXTURE_3D)
        snprintf(why, size, "type is 3D for %s, %s format", name, kind);
    else if (desc->storage && kind)
        snprintf(why, size, "storage is set for %s, %s format", name, kind);
    else if (desc->storage && !storable(desc->format))
        snprintf(why, size, "storage is set for %s, a format no storage texture takes", name);
    else if (msaa && desc->mips > 1)
        snprintf(why, size, "samples is 4 with mips %" PRIu32 ": a multisampled texture has one", desc->mips);
    else if (msaa && desc->type != COG_GFX_TEXTURE_2D)
        snprintf(why, size, "samples is 4 for a %s texture: a multisampled texture is 2D", type_names[desc->type]);
    else if (msaa && !desc->render_target)
        snprintf(why, size, "samples is 4 without render_target: only a render target is multisampled");
    else if (msaa && desc->storage)
        snprintf(why, size, "samples is 4 with storage: no storage texture is multisampled");
    else if (layout.compressed && !cog_gfx_whole_blocks(layout, desc->size.w, desc->size.h))
        snprintf(why, size, "size {%" PRId32 ", %" PRId32 "} is not whole %" PRIu32 "x%" PRIu32 " blocks of %s",
                 desc->size.w, desc->size.h, layout.block, layout.block, name);
    else
        return false;
    return true;
}

// Whether desc, of size {0, 0}, is no texture following the screen that cog builds, with why: one that is no render
// target, a cube, whose faces are square, or one of mips or data, which a size to come cannot give; or a screen_scale
// below 0.
static bool screen_sized_wrong(const cog_gfx_texture_desc *desc, char *why, size_t size) {
    if (!desc->render_target)
        snprintf(why, size, "size is {0, 0}, the screen's, without render_target: only a render target follows it");
    else if (!(desc->screen_scale >= 0 && isfinite(desc->screen_scale)))
        snprintf(why, size, "screen_scale is %g, not 0 or more", (double)desc->screen_scale);
    else if (desc->type == COG_GFX_TEXTURE_CUBE)
        snprintf(why, size, "type is CUBE for a texture of the screen's size: a cube's faces are square");
    else if (desc->mips == COG_GFX_ALL_MIPS)
        snprintf(why, size, "mips is COG_GFX_ALL_MIPS for a texture of the screen's size, which has one");
    else if (desc->mips > 1)
        snprintf(why, size, "mips is %" PRIu32 " for a texture of the screen's size, which has one", desc->mips);
    else if (desc->data.ptr || desc->data.size)
        snprintf(why, size, "data is given for a texture of the screen's size, whose size is not known yet");
    else
        return false;
    return true;
}

cog_size cog_gfx_blocks(cog_gfx_format_layout layout, cog_size size) {
    // Not rounded up by a sum, which a side near INT32_MAX would overflow.
    const int32_t block = (int32_t)layout.block;
    return (cog_size){size.w / block + (size.w % block != 0), size.h / block + (size.h % block != 0)};
}

cog_size cog_gfx_mip_whole_size(const cog_gfx_texture_shape *shape, uint32_t mip) {
    const cog_gfx_format_layout layout = cog_gfx_format_layout_of(shape->format);
    const cog_size blocks = cog_gfx_blocks(layout, cog_gfx_mip_size(shape, mip));
    return (cog_size){blocks.w * (int32_t)layout.block, blocks.h * (int32_t)layout.block};
}

uint64_t cog_gfx_region_bytes(cog_gfx_format_layout layout, cog_size size) {
    cog_size blocks = cog_gfx_blocks(layout, size);
    return (uint64_t)blocks.w * (uint64_t)blocks.h * layout.block_bytes;
}

// Whether no data is written into a texture of shape, for its format or its samples, with what it is in what.
static bool unwritable(const cog_gfx_texture_shape *shape, char *what, size_t size) {
    if (!cog_gfx_format_layout_of(shape->format).writable)
        snprintf(what, size, "%s, a format no data is written into", cog_gfx_format_name(shape->format));
    else if (shape->samples > 1)
        snprintf(what, size, "multisampled, which no data is written into");
    else
        return false;
    return true;
}

// Writes " in 6x6 blocks of ASTC_6X6", which follows a compressed format's size where its data is measured, "" for the
// other formats.
static void describe_blocks(cog_gfx_format format, char blocks[48]) {
    cog_gfx_format_layout layout = cog_gfx_format_layout_of(format);
    *blocks = '\0';
    if (layout.compressed)
        snprintf(blocks, 48, " in %" PRIu32 "x%" PRIu32 " blocks of %s", layout.block, layout.block,
                 cog_gfx_format_name(format));
}

// Whether desc's data is mip 0 of every one of shape's layers, failing call if not.
static bool data_fits(const char *call, const cog_gfx_texture_desc *desc, const cog_gfx_texture_shape *shape) {
    if (!desc->data.ptr && desc->data.size) {
        core_api->fail_at_call(call, "data.ptr is NULL with a size of %zu", desc->data.size);
        return false;
    }
    if (!desc->data.ptr) return true;
    char what[96];
    if (unwritable(shape, what, sizeof what)) {
        core_api->fail_at_call(call, "data is given, but the texture is %s", what);
        return false;
    }
    cog_gfx_format_layout layout = cog_gfx_format_layout_of(shape->format);
    uint64_t want = cog_gfx_region_bytes(layout, shape->size) * shape->layers;
    if (desc->data.size == want) return true;
    char blocks[48];
    describe_blocks(shape->format, blocks);
    if (shape->layers == 1)
        core_api->fail_at_call(call, "data is %zu bytes, not the %" PRIu64 " of {%" PRId32 ", %" PRId32 "} pixels%s",
                         desc->data.size, want, shape->size.w, shape->size.h, blocks);
    else
        core_api->fail_at_call(call,
                         "data is %zu bytes, not the %" PRIu64 " of %" PRIu32 " layers of {%" PRId32 ", %" PRId32
                         "} pixels%s",
                         desc->data.size, want, shape->layers, shape->size.w, shape->size.h, blocks);
    return false;
}

bool cog_gfx_texture_resolve(const char *call, const cog_gfx_texture_desc *desc, cog_gfx_texture_shape *shape) {
    const char *wrong = !desc                                      ? "desc is NULL"
                        : desc->type > COG_GFX_TEXTURE_3D          ? "type is no cog_gfx_texture_type"
                        : desc->format == COG_GFX_FORMAT_NONE      ? "format is NONE"
                        : desc->format > cog_gfx_last_format       ? "format is no cog_gfx_format"
                                                                   : nullptr;
    if (wrong) {
        core_api->fail_at_call(call, "%s", wrong);
        return false;
    }
    bool screen_sized = !desc->size.w && !desc->size.h;
    if (!screen_sized && !platform_api->size_ok(call, desc->size)) return false;
    char why[256];
    if ((screen_sized && screen_sized_wrong(desc, why, sizeof why)) || layers_and_usage_wrong(desc, why, sizeof why)) {
        core_api->fail_at_call(call, "%s", why);
        return false;
    }
    uint32_t layers = desc->type == COG_GFX_TEXTURE_CUBE ? 6 : desc->layers ? desc->layers : 1;
    uint32_t longest = larger((uint32_t)desc->size.w, (uint32_t)desc->size.h);
    uint32_t chain = cog_gfx_full_chain(desc->type == COG_GFX_TEXTURE_3D ? larger(longest, layers) : longest);
    uint32_t mips = desc->mips == COG_GFX_ALL_MIPS ? chain : desc->mips ? desc->mips : 1;
    if (mips > chain) {
        core_api->fail_at_call(call, "mips is %" PRIu32 ", more than the %" PRIu32 " of a full chain", mips, chain);
        return false;
    }
    *shape = (cog_gfx_texture_shape){
        .type = desc->type,
        .format = desc->format,
        .size = desc->size,
        .layers = layers,
        .mips = mips,
        .samples = desc->samples ? desc->samples : 1,
        .screen_scale = !screen_sized ? 0 : desc->screen_scale ? desc->screen_scale : 1,
        .render_target = desc->render_target,
        .storage = desc->storage,
    };
    return data_fits(call, desc, shape);
}

// Resolves region, NULL for the whole of mip 0 of layer 0, against a texture of shape into *r, its size {0, 0} made
// the whole mip, rounded up to whole blocks: false, with why, for a mip or layer past the texture's, or a
// rectangle outside its mip.
static bool region_inside(const cog_gfx_texture_shape *shape, const cog_gfx_texture_region *region,
                          cog_gfx_texture_region *r, char *why, size_t why_size) {
    *r = region ? *region : (cog_gfx_texture_region){};
    if (r->mip >= shape->mips) {
        snprintf(why, why_size, "region->mip %" PRIu32 " is past the texture's %" PRIu32 " mips", r->mip, shape->mips);
        return false;
    }
    uint32_t layers = cog_gfx_mip_layers(shape, r->mip);
    if (r->layer >= layers) {
        snprintf(why, why_size, "region->layer %" PRIu32 " is past the %" PRIu32 " %s of mip %" PRIu32, r->layer,
                 layers, shape->type == COG_GFX_TEXTURE_3D ? "slices" : "layers", r->mip);
        return false;
    }
    cog_size mip = cog_gfx_mip_size(shape, r->mip), whole = cog_gfx_mip_whole_size(shape, r->mip);
    if (!r->size.w && !r->size.h) {
        if (r->x || r->y) {
            snprintf(why, why_size, "region's size is {0, 0}, the whole mip, from {%" PRId32 ", %" PRId32 "}, not {0, 0}",
                     r->x, r->y);
            return false;
        }
        r->size = whole;
    }
    if (r->size.w <= 0 || r->size.h <= 0 || r->x < 0 || r->y < 0 || r->x > whole.w - r->size.w ||
        r->y > whole.h - r->size.h) {
        char in_blocks[48];
        describe_blocks(shape->format, in_blocks);
        snprintf(why, why_size,
                 "region {%" PRId32 ", %" PRId32 ", %" PRId32 ", %" PRId32 "} is outside mip %" PRIu32 "'s {%" PRId32
                 ", %" PRId32 "}%s",
                 r->x, r->y, r->size.w, r->size.h, r->mip, mip.w, mip.h, in_blocks);
        return false;
    }
    return true;
}

bool cog_gfx_write_resolve(const cog_gfx_texture_shape *shape, const cog_gfx_texture_region *region, size_t bytes,
                           cog_gfx_write *write, char *why, size_t why_size) {
    cog_gfx_format_layout layout = cog_gfx_format_layout_of(shape->format);
    const char *name = cog_gfx_format_name(shape->format);
    char what[96];
    if (unwritable(shape, what, sizeof what)) {
        snprintf(why, why_size, "the texture is %s", what);
        return false;
    }
    cog_gfx_texture_region r;
    if (!region_inside(shape, region, &r, why, why_size)) return false;
    if (!cog_gfx_whole_blocks(layout, r.x, r.y) || !cog_gfx_whole_blocks(layout, r.size.w, r.size.h)) {
        snprintf(why, why_size,
                 "region {%" PRId32 ", %" PRId32 ", %" PRId32 ", %" PRId32 "} is not whole %" PRIu32 "x%" PRIu32
                 " blocks of %s",
                 r.x, r.y, r.size.w, r.size.h, layout.block, layout.block, name);
        return false;
    }
    cog_size mip = cog_gfx_mip_size(shape, r.mip);
    if (layout.depth && (r.x || r.y || r.size.w != mip.w || r.size.h != mip.h)) {
        snprintf(why, why_size,
                 "region {%" PRId32 ", %" PRId32 ", %" PRId32 ", %" PRId32 "} is not the whole of mip %" PRIu32
                 ", as WebGPU writes %s",
                 r.x, r.y, r.size.w, r.size.h, r.mip, name);
        return false;
    }
    uint64_t want = cog_gfx_region_bytes(layout, r.size);
    if (bytes != want) {
        char blocks[48];
        describe_blocks(shape->format, blocks);
        snprintf(why, why_size, "data is %zu bytes, not the %" PRIu64 " of the region's {%" PRId32 ", %" PRId32 "}%s",
                 bytes, want, r.size.w, r.size.h, blocks);
        return false;
    }
    write->mip = r.mip;
    write->layer = r.layer;
    write->x = r.x;
    write->y = r.y;
    write->size = r.size;
    return true;
}

bool cog_gfx_read_resolve(const cog_gfx_texture_shape *shape, const cog_gfx_texture_region *region,
                          cog_gfx_read_plan *plan, char *why, size_t why_size) {
    cog_gfx_format_layout layout = cog_gfx_format_layout_of(shape->format);
    if (!layout.readable) {
        snprintf(why, why_size,
                 "the texture is %s, a format not read back: only uncompressed colour formats and DEPTH32F are",
                 cog_gfx_format_name(shape->format));
        return false;
    }
    if (shape->samples > 1) {
        snprintf(why, why_size, "the texture is multisampled, which is not read back: read its resolve texture");
        return false;
    }
    if (!region_inside(shape, region, &plan->region, why, why_size)) return false;
    plan->copied = plan->region;
    // WebGPU copies a depth texture a whole mip at a time.
    if (layout.depth)
        plan->copied = (cog_gfx_texture_region){.mip = plan->region.mip, .layer = plan->region.layer,
                                                .size = cog_gfx_mip_size(shape, plan->region.mip)};
    plan->pixel_bytes = layout.block_bytes;
    return true;
}

cog_gfx_texture gfx_texture_create(cog_resource res, const cog_gfx_texture_desc *desc) {
    cog_gfx_texture_shape shape;
    if (!res.id || !cog_gfx_texture_resolve("gfx_api->texture_create", desc, &shape)) return (cog_gfx_texture){};
    cog_gfx_object *texture = cog_gfx_object_new(COG_GFX_KIND_TEXTURE, desc->data.ptr, desc->data.size);
    texture->texture = shape;
    return (cog_gfx_texture){cog_gfx_put(res, &cog_gfx_texture_resource, texture, "gfx_api->texture_create")};
}

void gfx_texture_update(cog_gfx_texture texture, const cog_gfx_texture_region *region, cog_bytes data) {
    if (!texture.id) return;
    if (!data.ptr) {
        core_api->fail_at_call("gfx_api->texture_update", "data.ptr is NULL");
        return;
    }
    cog_gfx_queue_update(texture.id, region, data, "gfx_api->texture_update");
}

void gfx_texture_generate_mips(cog_gfx_texture texture) {
    if (texture.id) cog_gfx_queue_mips(texture.id, "gfx_api->texture_generate_mips");
}

cog_size gfx_texture_get_size(cog_gfx_texture texture) {
    cog_resource_state state;
    const cog_gfx_object *object = core_api->resource_object(texture.id, &cog_gfx_texture_resource, "gfx_api->texture_get_size", &state, nullptr);
    return object && state == COG_RESOURCE_READY ? cog_gfx_shape_size_get(&object->texture) : (cog_size){};
}

cog_gfx_object *cog_gfx_texture_ready(cog_gfx_texture handle, const char *call) {
    cog_resource_state state;
    cog_gfx_object *object = core_api->resource_object(handle.id, &cog_gfx_texture_resource, call, &state, nullptr);
    return object && state == COG_RESOURCE_READY && object->gpu ? object : nullptr;
}

bool gfx_texture_ready(cog_gfx_texture texture, uint32_t mip, const char *call, cog_size *size, uint32_t *samples) {
    const cog_gfx_object *object = cog_gfx_texture_ready(texture, call);
    if (!object) return false;
    if (size) *size = cog_gfx_mip_size(&object->texture, mip);
    if (samples) *samples = object->texture.samples;
    return true;
}

cog_resource_state gfx_texture_get_state(cog_gfx_texture texture) {
    cog_resource_state state;
    core_api->resource_object(texture.id, &cog_gfx_texture_resource, "gfx_api->texture_get_state", &state, nullptr);
    return state;
}

cog_gfx_format gfx_texture_get_format(cog_gfx_texture texture) {
    cog_resource_state state;
    const cog_gfx_object *object = core_api->resource_object(texture.id, &cog_gfx_texture_resource, "gfx_api->texture_get_format", &state, nullptr);
    if (!object || state == COG_RESOURCE_FAILED || __atomic_load_n(&object->format_pending, __ATOMIC_ACQUIRE))
        return COG_GFX_FORMAT_NONE;
    return __atomic_load_n(&object->texture.format, __ATOMIC_RELAXED);
}

uint32_t gfx_texture_get_layers(cog_gfx_texture texture) {
    cog_resource_state state;
    const cog_gfx_object *object = core_api->resource_object(texture.id, &cog_gfx_texture_resource, "gfx_api->texture_get_layers", &state, nullptr);
    if (!object || (object->from_files && state != COG_RESOURCE_READY)) return 0;
    return cog_gfx_mip_layers(&object->texture, 0);
}

cog_gfx_texture gfx_texture_get(const char *id) {
    cog_gfx_embed_defaults();
    return (cog_gfx_texture){core_api->resource_get(id, &cog_gfx_texture_resource, "gfx_api->texture_get", nullptr).id};
}

void gfx_texture_destroy(cog_gfx_texture texture) {
    core_api->resource_destroy(texture.id, &cog_gfx_texture_resource, "gfx_api->texture_destroy");
}
