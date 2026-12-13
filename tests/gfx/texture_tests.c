// Textures beyond the plain 2D one: each desc mapped to what the device makes and each format to its upload layout,
// with no adapter; descs and updates WebGPU forbids refused at the call; every type and uncompressed format created
// with data and updated at a mip, a layer, a cube face and a 3D slice; compressed formats as the device has them, and
// failing where it lacks them; mip 0 and updates read back; the render callback's target as a texture; and updates
// to a texture still loading or reloading held until its loader's data (api.md, Textures, Handles and formats;
// architecture.md, Graphics, Resources and Errors). Engine tests run in a child each.

#include "core/core.h"
#include "gfx/gfx.h"
#include "cog.h"
#include "cog_test.h"
#include "gfx/resources.h"
#include "probe.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

#if !defined(__wasm__)
#include "gfx/native/native.h"
#endif

static uint8_t bytes[8 * 8 * 16 * 6];

// ---- Resolving descs and mapping them, with no adapter

#if !defined(__wasm__)

// What a desc should map to.
typedef struct mapped {
    cog_gfx_texture_desc desc;
    WGPUTextureDimension dimension;
    WGPUTextureViewDimension view;
    uint32_t width, height, layers, mips, samples;
    WGPUTextureUsage usage;
} mapped;

#define copied (WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst)

static const mapped mappings[] = {
    {{.format = COG_GFX_FORMAT_RGBA8, .size = {16, 8}}, WGPUTextureDimension_2D, WGPUTextureViewDimension_2D, 16, 8, 1,
     1, 1, copied},
    {{.format = COG_GFX_FORMAT_R8, .size = {16, 8}, .mips = COG_GFX_ALL_MIPS}, WGPUTextureDimension_2D,
     WGPUTextureViewDimension_2D, 16, 8, 1, 5, 1, copied},
    {{.type = COG_GFX_TEXTURE_2D_ARRAY, .format = COG_GFX_FORMAT_RG8, .size = {4, 4}}, WGPUTextureDimension_2D,
     WGPUTextureViewDimension_2DArray, 4, 4, 1, 1, 1, copied},
    {{.type = COG_GFX_TEXTURE_2D_ARRAY, .format = COG_GFX_FORMAT_RGBA16F, .size = {4, 4}, .layers = 7, .mips = 2},
     WGPUTextureDimension_2D, WGPUTextureViewDimension_2DArray, 4, 4, 7, 2, 1, copied},
    {{.type = COG_GFX_TEXTURE_CUBE, .format = COG_GFX_FORMAT_RGBA8_SRGB, .size = {32, 32}, .mips = COG_GFX_ALL_MIPS},
     WGPUTextureDimension_2D, WGPUTextureViewDimension_Cube, 32, 32, 6, 6, 1, copied},
    {{.type = COG_GFX_TEXTURE_CUBE, .format = COG_GFX_FORMAT_DEPTH32F, .size = {8, 8}, .layers = 6,
      .render_target = true},
     WGPUTextureDimension_2D, WGPUTextureViewDimension_Cube, 8, 8, 6, 1, 1, copied | WGPUTextureUsage_RenderAttachment},
    // A 3D texture's chain counts its depth.
    {{.type = COG_GFX_TEXTURE_3D, .format = COG_GFX_FORMAT_R32F, .size = {4, 2}, .layers = 16, .mips = COG_GFX_ALL_MIPS,
      .storage = true},
     WGPUTextureDimension_3D, WGPUTextureViewDimension_3D, 4, 2, 16, 5, 1, copied | WGPUTextureUsage_StorageBinding},
    {{.format = COG_GFX_FORMAT_RGBA8, .size = {64, 32}, .samples = 4, .render_target = true}, WGPUTextureDimension_2D,
     WGPUTextureViewDimension_2D, 64, 32, 1, 1, 4, WGPUTextureUsage_TextureBinding | WGPUTextureUsage_RenderAttachment},
    {{.format = COG_GFX_FORMAT_DEPTH24_STENCIL8, .size = {64, 32}, .samples = 4, .render_target = true},
     WGPUTextureDimension_2D, WGPUTextureViewDimension_2D, 64, 32, 1, 1, 4,
     WGPUTextureUsage_TextureBinding | WGPUTextureUsage_RenderAttachment},
    {{.format = COG_GFX_FORMAT_BC7, .size = {12, 8}, .mips = COG_GFX_ALL_MIPS}, WGPUTextureDimension_2D,
     WGPUTextureViewDimension_2D, 12, 8, 1, 4, 1, copied},
    {{.type = COG_GFX_TEXTURE_2D_ARRAY, .format = COG_GFX_FORMAT_ASTC_4X4, .size = {8, 8}, .layers = 3},
     WGPUTextureDimension_2D, WGPUTextureViewDimension_2DArray, 8, 8, 3, 1, 1, copied},
};

TEST(each_desc_maps_to_webgpus_dimension_view_dimension_layers_mips_samples_and_usages) {
    for (size_t i = 0; i < sizeof mappings / sizeof *mappings; i++) {
        const mapped *m = &mappings[i];
        cog_gfx_texture_shape shape;
        CHECK(cog_gfx_texture_resolve("test", &m->desc, &shape));
        WGPUTextureDescriptor desc = cog_gfx_texture_descriptor(&shape);
        WGPUTextureViewDescriptor view = cog_gfx_texture_view_descriptor(&shape);
        CHECK_EQ_INT(m->dimension, desc.dimension);
        CHECK_EQ_INT(m->view, view.dimension);
        CHECK_EQ_UINT(m->width, desc.size.width);
        CHECK_EQ_UINT(m->height, desc.size.height);
        CHECK_EQ_UINT(m->layers, desc.size.depthOrArrayLayers);
        CHECK_EQ_UINT(m->mips, desc.mipLevelCount);
        CHECK_EQ_UINT(m->samples, desc.sampleCount);
        CHECK_EQ_UINT(m->usage, desc.usage);
        CHECK_EQ_INT(cog_gfx_texture_format(m->desc.format), desc.format);
        CHECK(desc.format != WGPUTextureFormat_Undefined);
    }
}

#endif

// Every format's upload layout: blocks, their bytes, and whether data is written into it.
typedef struct laid_out {
    cog_gfx_format format;
    uint32_t block, block_bytes;
    bool writable;
} laid_out;

static const laid_out layouts[] = {
    {COG_GFX_FORMAT_NONE, 0, 0, false},
    {COG_GFX_FORMAT_R8, 1, 1, true},
    {COG_GFX_FORMAT_RG8, 1, 2, true},
    {COG_GFX_FORMAT_RGBA8, 1, 4, true},
    {COG_GFX_FORMAT_RGBA8_SRGB, 1, 4, true},
    {COG_GFX_FORMAT_BGRA8, 1, 4, true},
    {COG_GFX_FORMAT_BGRA8_SRGB, 1, 4, true},
    {COG_GFX_FORMAT_RGB10A2, 1, 4, true},
    {COG_GFX_FORMAT_R16F, 1, 2, true},
    {COG_GFX_FORMAT_RG16F, 1, 4, true},
    {COG_GFX_FORMAT_RGBA16F, 1, 8, true},
    {COG_GFX_FORMAT_R32F, 1, 4, true},
    {COG_GFX_FORMAT_RG32F, 1, 8, true},
    {COG_GFX_FORMAT_RGBA32F, 1, 16, true},
    {COG_GFX_FORMAT_R32U, 1, 4, true},
    {COG_GFX_FORMAT_DEPTH16, 1, 2, true},
    {COG_GFX_FORMAT_DEPTH32F, 1, 4, false},
    {COG_GFX_FORMAT_DEPTH24_STENCIL8, 1, 0, false},
    {COG_GFX_FORMAT_BC1, 4, 8, true},
    {COG_GFX_FORMAT_BC3, 4, 16, true},
    {COG_GFX_FORMAT_BC5, 4, 16, true},
    {COG_GFX_FORMAT_BC7, 4, 16, true},
    {COG_GFX_FORMAT_ETC2_RGB8, 4, 8, true},
    {COG_GFX_FORMAT_ETC2_RGBA8, 4, 16, true},
    {COG_GFX_FORMAT_ASTC_4X4, 4, 16, true},
};

TEST(each_format_maps_to_its_upload_layout_compressed_blocks_included) {
    CHECK_EQ_UINT(COG_GFX_FORMAT_ASTC_4X4 + 1, sizeof layouts / sizeof *layouts);
    for (size_t i = 0; i < sizeof layouts / sizeof *layouts; i++) {
        const laid_out *l = &layouts[i];
        cog_gfx_format_layout layout = cog_gfx_format_layout_of(l->format);
        CHECK_EQ_INT(i, l->format);
        CHECK_EQ_UINT(l->block, layout.block);
        CHECK_EQ_UINT(l->block_bytes, layout.block_bytes);
        CHECK_EQ_INT(l->writable, layout.writable);
        CHECK_EQ_INT(l->block == 4, layout.compressed);
    }
}

TEST(no_format_is_supported_before_the_device_exists) {
    for (cog_gfx_format format = COG_GFX_FORMAT_NONE; format <= COG_GFX_FORMAT_ASTC_4X4; format++)
        CHECK(!cog_gfx_is_format_supported(format));
}

// ---- Descs WebGPU forbids

typedef struct refused {
    cog_gfx_texture_desc desc;
    const char *error;
} refused;

static const refused refusals[] = {
    {{.type = (cog_gfx_texture_type)4, .format = COG_GFX_FORMAT_RGBA8, .size = {4, 4}}, "type is no cog_gfx_texture_type"},
    {{.format = (cog_gfx_format)99, .size = {4, 4}}, "format is no cog_gfx_format"},
    {{.format = COG_GFX_FORMAT_BC1, .size = {4, 4}, .render_target = true},
     "render_target is set for BC1, a compressed format"},
    {{.format = COG_GFX_FORMAT_ETC2_RGB8, .size = {4, 4}, .storage = true},
     "storage is set for ETC2_RGB8, a compressed format"},
    {{.format = COG_GFX_FORMAT_ASTC_4X4, .size = {4, 4}, .samples = 4},
     "samples is 4 for ASTC_4X4, a compressed format"},
    {{.type = COG_GFX_TEXTURE_3D, .format = COG_GFX_FORMAT_BC7, .size = {4, 4}, .layers = 4},
     "type is 3D for BC7, a compressed format"},
    {{.format = COG_GFX_FORMAT_BC3, .size = {6, 4}}, "size {6, 4} is not whole 4x4 blocks of BC3"},
    {{.format = COG_GFX_FORMAT_RGBA8, .size = {4, 4}, .samples = 4, .render_target = true, .mips = 2},
     "samples is 4 with mips 2: a multisampled texture has one"},
    {{.type = COG_GFX_TEXTURE_2D_ARRAY, .format = COG_GFX_FORMAT_RGBA8, .size = {4, 4}, .layers = 2, .samples = 4,
      .render_target = true},
     "samples is 4 for a 2D_ARRAY texture: a multisampled texture is 2D"},
    {{.type = COG_GFX_TEXTURE_CUBE, .format = COG_GFX_FORMAT_RGBA8, .size = {4, 4}, .samples = 4,
      .render_target = true},
     "samples is 4 for a CUBE texture: a multisampled texture is 2D"},
    {{.format = COG_GFX_FORMAT_RGBA8, .size = {4, 4}, .samples = 4},
     "samples is 4 without render_target: only a render target is multisampled"},
    {{.format = COG_GFX_FORMAT_RGBA8, .size = {4, 4}, .samples = 2}, "samples is 2, not 1 or 4"},
    {{.format = COG_GFX_FORMAT_RGBA8_SRGB, .size = {4, 4}, .storage = true},
     "storage is set for RGBA8_SRGB, an sRGB format"},
    {{.format = COG_GFX_FORMAT_DEPTH32F, .size = {4, 4}, .storage = true},
     "storage is set for DEPTH32F, a depth format"},
    {{.format = COG_GFX_FORMAT_R8, .size = {4, 4}, .storage = true},
     "storage is set for R8, a format no storage texture takes"},
    {{.type = COG_GFX_TEXTURE_3D, .format = COG_GFX_FORMAT_DEPTH16, .size = {4, 4}},
     "type is 3D for DEPTH16, a depth format"},
    {{.type = COG_GFX_TEXTURE_CUBE, .format = COG_GFX_FORMAT_RGBA8, .size = {4, 4}, .layers = 12},
     "layers is 12 for a cube, not 0 or 6"},
    {{.type = COG_GFX_TEXTURE_CUBE, .format = COG_GFX_FORMAT_RGBA8, .size = {4, 8}},
     "size {4, 8} is not square, as a cube's faces are"},
    {{.format = COG_GFX_FORMAT_RGBA8, .size = {4, 4}, .layers = 2},
     "layers is 2 for a 2D texture, which has one: use COG_GFX_TEXTURE_2D_ARRAY"},
    {{.format = COG_GFX_FORMAT_RGBA8, .size = {4, 4}, .mips = 4}, "mips is 4, more than the 3 of a full chain"},
    {{.format = COG_GFX_FORMAT_RGBA8, .render_target = true}, "a screen-sized render target is not supported yet"},
    {{.format = COG_GFX_FORMAT_DEPTH32F, .size = {1, 1}, .data = {bytes, 4}},
     "data is given, but the texture is DEPTH32F, a format no data is written into"},
    {{.format = COG_GFX_FORMAT_DEPTH24_STENCIL8, .size = {1, 1}, .data = {bytes, 4}},
     "data is given, but the texture is DEPTH24_STENCIL8, a format no data is written into"},
    {{.format = COG_GFX_FORMAT_RGBA8, .size = {1, 1}, .samples = 4, .render_target = true, .data = {bytes, 4}},
     "data is given, but the texture is multisampled, which no data is written into"},
    {{.type = COG_GFX_TEXTURE_CUBE, .format = COG_GFX_FORMAT_R8, .size = {2, 2}, .data = {bytes, 4}},
     "data is 4 bytes, not the 24 of 6 layers of {2, 2} pixels"},
    {{.type = COG_GFX_TEXTURE_3D, .format = COG_GFX_FORMAT_RG8, .size = {2, 2}, .layers = 3, .data = {bytes, 8}},
     "data is 8 bytes, not the 24 of 3 layers of {2, 2} pixels"},
    {{.format = COG_GFX_FORMAT_BC1, .size = {8, 4}, .data = {bytes, 32}}, "data is 32 bytes, not the 16 of {8, 4} pixels"},
};

// The harness takes 8 expected errors a test, so each test checks 8 refusals from first.
static void check_refusals(size_t first) {
    char error[160];
    for (size_t i = first; i < first + 8 && i < sizeof refusals / sizeof *refusals; i++) {
        snprintf(error, sizeof error, "cog_gfx_texture_create: %s", refusals[i].error);
        EXPECT_ERROR(strdup(error));
        CHECK_EQ_UINT(0, cog_gfx_texture_create(cog_new_resource_id(), &refusals[i].desc).id);
        CHECK_EQ_STR(error, cog_get_last_error());
    }
}

TEST(a_compressed_render_target_storage_or_msaa_texture_returns_0_sets_the_last_error_and_logs_the_field) {
    check_refusals(0);
}

TEST(msaa_with_mips_layers_or_no_render_target_and_storage_in_srgb_or_depth_return_0_and_log_the_field) {
    check_refusals(8);
}

TEST(a_cube_of_layers_other_than_0_or_6_and_other_descs_webgpu_forbids_return_0_and_log_the_field) {
    check_refusals(16);
}

TEST(data_of_the_wrong_size_or_for_a_texture_taking_none_returns_0_and_logs_the_field) {
    CHECK_EQ_UINT(27, sizeof refusals / sizeof *refusals);
    check_refusals(24);
}

// ---- Updates refused at the call

typedef struct update_refused {
    cog_gfx_texture_desc desc;
    cog_gfx_texture_region region;
    size_t size;
    const char *error;
} update_refused;

static const update_refused update_refusals[] = {
    {{.format = COG_GFX_FORMAT_RGBA8, .size = {8, 8}, .mips = 2}, {.mip = 2}, 4,
     "region->mip 2 is past the texture's 2 mips"},
    {{.type = COG_GFX_TEXTURE_2D_ARRAY, .format = COG_GFX_FORMAT_RGBA8, .size = {8, 8}, .layers = 3}, {.layer = 3}, 4,
     "region->layer 3 is past the 3 layers of mip 0"},
    {{.type = COG_GFX_TEXTURE_CUBE, .format = COG_GFX_FORMAT_RGBA8, .size = {8, 8}}, {.layer = 6}, 4,
     "region->layer 6 is past the 6 layers of mip 0"},
    {{.type = COG_GFX_TEXTURE_3D, .format = COG_GFX_FORMAT_R8, .size = {8, 8}, .layers = 4, .mips = 2},
     {.mip = 1, .layer = 2}, 1, "region->layer 2 is past the 2 slices of mip 1"},
    {{.format = COG_GFX_FORMAT_RGBA8, .size = {8, 8}, .mips = 2}, {.mip = 1, .x = 2, .y = 2, .size = {4, 4}}, 64,
     "region {2, 2, 4, 4} is outside mip 1's {4, 4}"},
    {{.format = COG_GFX_FORMAT_RGBA8, .size = {8, 8}}, {.x = -1, .size = {1, 1}}, 4,
     "region {-1, 0, 1, 1} is outside mip 0's {8, 8}"},
    {{.format = COG_GFX_FORMAT_RGBA8, .size = {8, 8}}, {.x = 1, .size = {0, 0}}, 4,
     "region's size is {0, 0}, the whole mip, from {1, 0}, not {0, 0}"},
    {{.format = COG_GFX_FORMAT_RGBA8, .size = {8, 8}}, {.size = {2, 2}}, 15,
     "data is 15 bytes, not the 16 of the region's {2, 2}"},
    {{.format = COG_GFX_FORMAT_BC1, .size = {8, 8}}, {.x = 2, .size = {4, 4}}, 8,
     "region {2, 0, 4, 4} is not whole 4x4 blocks of BC1"},
    {{.format = COG_GFX_FORMAT_BC7, .size = {8, 8}}, {.size = {4, 2}}, 16,
     "region {0, 0, 4, 2} is not whole 4x4 blocks of BC7"},
    {{.format = COG_GFX_FORMAT_BC1, .size = {8, 8}}, {}, 16, "data is 16 bytes, not the 32 of the region's {8, 8}"},
    {{.format = COG_GFX_FORMAT_DEPTH32F, .size = {8, 8}, .render_target = true}, {}, 256,
     "the texture is DEPTH32F, a format no data is written into"},
    {{.format = COG_GFX_FORMAT_DEPTH24_STENCIL8, .size = {8, 8}, .render_target = true}, {}, 256,
     "the texture is DEPTH24_STENCIL8, a format no data is written into"},
    {{.format = COG_GFX_FORMAT_RGBA8, .size = {8, 8}, .samples = 4, .render_target = true}, {}, 256,
     "the texture is multisampled, which no data is written into"},
    {{.format = COG_GFX_FORMAT_DEPTH16, .size = {8, 8}}, {.size = {4, 4}}, 32,
     "region {0, 0, 4, 4} is not the whole of mip 0, as WebGPU writes DEPTH16"},
};

// Checks 7 update refusals from first, as the harness takes 8 expected errors a test.
static void check_update_refusals(size_t first) {
    char error[160];
    for (size_t i = first; i < first + 7 && i < sizeof update_refusals / sizeof *update_refusals; i++) {
        const update_refused *u = &update_refusals[i];
        cog_gfx_texture texture = cog_gfx_texture_create(cog_new_resource_id(), &u->desc);
        CHECK(texture.id != 0);
        snprintf(error, sizeof error, "cog_gfx_texture_update: %s", u->error);
        EXPECT_ERROR(strdup(error));
        cog_gfx_texture_update(texture, &u->region, (cog_bytes){bytes, u->size});
        CHECK_EQ_STR(error, cog_get_last_error());
        cog_gfx_texture_destroy(texture);
    }
}

TEST(an_update_outside_its_mip_or_layer_does_nothing_sets_the_last_error_and_logs_it) {
    check_update_refusals(0);
}

TEST(an_update_of_the_wrong_size_off_whole_blocks_or_into_depth32f_d24s8_or_msaa_does_nothing_and_logs_it) {
    CHECK_EQ_UINT(15, sizeof update_refusals / sizeof *update_refusals);
    check_update_refusals(7);
}

TEST(an_update_with_no_data_is_refused_and_one_to_handle_0_ignored) {
    EXPECT_ERROR("cog_gfx_texture_update: data.ptr is NULL");
    cog_gfx_texture_update((cog_gfx_texture){1}, nullptr, (cog_bytes){});
    CHECK_EQ_STR("cog_gfx_texture_update: data.ptr is NULL", cog_get_last_error());
    // Handle 0, silently.
    cog_gfx_texture_update((cog_gfx_texture){}, nullptr, COG_BYTES(bytes));
}

#if TARGET_OS_OSX

// A cog_test_run body running checks, whose CHECKs return from it.
#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// The child's output once the version's line is past, where a format the runner lacks names itself.
static const char lacks[] = "the device lacks ";

// Skips a test whose child found the device lacking a compressed format's feature, or checks the child.
#define CHECK_CHILD_OR_SKIP(child)                                                                                     \
    do {                                                                                                               \
        const char *lacking_ = strstr((child)->output, lacks);                                                         \
        if (lacking_ && (child)->exit_code == 0) SKIP("%.*s", (int)strcspn(lacking_, "\n"), lacking_);                 \
        check_child(child);                                                                                            \
    } while (0)

// ---- Every type and uncompressed format, created with data and updated

static const cog_gfx_texture_type types[] = {COG_GFX_TEXTURE_2D, COG_GFX_TEXTURE_2D_ARRAY, COG_GFX_TEXTURE_CUBE,
                                             COG_GFX_TEXTURE_3D};

static cog_gfx_texture made[4 * COG_GFX_FORMAT_ASTC_4X4 + 8];
static uint32_t made_count;

// Creates an 8x8 texture of type and format, with data where it takes any, a full chain of mips, and updates it at
// mip 1, and at mip 0 of its second layer, face or slice; a render target where it takes no data.
static void make_and_update(cog_gfx_texture_type type, cog_gfx_format format) {
    cog_gfx_format_layout layout = cog_gfx_format_layout_of(format);
    uint32_t layers = type == COG_GFX_TEXTURE_2D ? 1 : type == COG_GFX_TEXTURE_CUBE ? 6 : 4;
    size_t size = 8 * 8 * layout.block_bytes * layers;
    cog_gfx_texture_desc desc = {.type = type,
                                 .format = format,
                                 .size = {8, 8},
                                 .layers = type == COG_GFX_TEXTURE_CUBE ? 0 : layers,
                                 .mips = COG_GFX_ALL_MIPS,
                                 .render_target = !layout.writable,
                                 .data = layout.writable ? (cog_bytes){bytes, size} : (cog_bytes){}};
    cog_gfx_texture texture = cog_gfx_texture_create(cog_new_resource_id(), &desc);
    CHECK(texture.id != 0);
    made[made_count++] = texture;
    if (!layout.writable) return;
    cog_gfx_texture_update(texture, &(cog_gfx_texture_region){.mip = 1},
                           (cog_bytes){bytes, 4 * 4 * layout.block_bytes});
    // A depth texture is written a whole mip at a time.
    cog_gfx_texture_region layer = {.layer = layers > 1 ? 3 % layers : 0, .x = 2, .y = 2, .size = {4, 4}};
    if (layout.depth) layer = (cog_gfx_texture_region){.layer = layer.layer, .size = {8, 8}};
    cog_gfx_texture_update(texture, &layer,
                           (cog_bytes){bytes, (size_t)layer.size.w * (size_t)layer.size.h * layout.block_bytes});
    // The last mip, of a 3D texture its last slice.
    cog_gfx_texture_update(texture, &(cog_gfx_texture_region){.mip = 3}, (cog_bytes){bytes, layout.block_bytes});
}

static void check_every_type_and_format(void) {
    made_count = 0;
    for (size_t t = 0; t < 4; t++)
        for (cog_gfx_format format = COG_GFX_FORMAT_R8; format <= COG_GFX_FORMAT_DEPTH24_STENCIL8; format++)
            if (!(types[t] == COG_GFX_TEXTURE_3D && cog_gfx_format_layout_of(format).depth))
                make_and_update(types[t], format);
    // Multisampled and storage textures.
    const cog_gfx_texture_desc more[] = {
        {.format = COG_GFX_FORMAT_RGBA8_SRGB, .size = {8, 8}, .samples = 4, .render_target = true},
        {.format = COG_GFX_FORMAT_DEPTH32F, .size = {8, 8}, .samples = 4, .render_target = true},
        {.format = COG_GFX_FORMAT_RGBA8, .size = {8, 8}, .storage = true},
        {.format = COG_GFX_FORMAT_BGRA8, .size = {8, 8}, .storage = true, .render_target = true},
        {.type = COG_GFX_TEXTURE_3D, .format = COG_GFX_FORMAT_RGBA32F, .size = {8, 8}, .layers = 4, .storage = true},
        {.type = COG_GFX_TEXTURE_2D_ARRAY, .format = COG_GFX_FORMAT_R32U, .size = {8, 8}, .layers = 2, .storage = true},
    };
    for (size_t i = 0; i < sizeof more / sizeof *more; i++) {
        made[made_count] = cog_gfx_texture_create(cog_new_resource_id(), &more[i]);
        CHECK(made[made_count++].id != 0);
    }
    CHECK(cog_test_step());
    for (uint32_t i = 0; i < made_count; i++) CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_texture_get_state(made[i]));
    // Every update has run: a device error would be logged by now.
    CHECK(cog_test_step());
    CHECK_EQ_STR("", cog_get_last_error());
}

BODY(check_every_type_and_format)

TEST_CHILD(makes_every_type_and_format) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_check_every_type_and_format, nullptr));
}

TEST(every_type_and_uncompressed_format_is_created_with_data_and_updated_at_a_mip_a_layer_a_face_and_a_slice) {
    struct test_child child;
    SPAWN(makes_every_type_and_format, &child);
    check_child(&child);
}

// ---- Formats the device supports

static void check_supported_formats(void) {
    for (cog_gfx_format format = COG_GFX_FORMAT_R8; format <= COG_GFX_FORMAT_DEPTH24_STENCIL8; format++)
        CHECK(cog_gfx_is_format_supported(format));
    CHECK(!cog_gfx_is_format_supported(COG_GFX_FORMAT_NONE));
    WGPUDevice device = cog_gfx_device();
    bool bc = wgpuDeviceHasFeature(device, WGPUFeatureName_TextureCompressionBC);
    bool etc2 = wgpuDeviceHasFeature(device, WGPUFeatureName_TextureCompressionETC2);
    bool astc = wgpuDeviceHasFeature(device, WGPUFeatureName_TextureCompressionASTC);
    for (cog_gfx_format format = COG_GFX_FORMAT_BC1; format <= COG_GFX_FORMAT_BC7; format++)
        CHECK_EQ_INT(bc, cog_gfx_is_format_supported(format));
    CHECK_EQ_INT(etc2, cog_gfx_is_format_supported(COG_GFX_FORMAT_ETC2_RGB8));
    CHECK_EQ_INT(etc2, cog_gfx_is_format_supported(COG_GFX_FORMAT_ETC2_RGBA8));
    CHECK_EQ_INT(astc, cog_gfx_is_format_supported(COG_GFX_FORMAT_ASTC_4X4));
}

BODY(check_supported_formats)

TEST_CHILD(reads_the_formats_supported) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_check_supported_formats, nullptr));
}

TEST(once_the_device_exists_every_uncompressed_format_is_supported_and_compressed_ones_as_its_features_say) {
    struct test_child child;
    SPAWN(reads_the_formats_supported, &child);
    check_child(&child);
}

// ---- Compressed formats

// Creates 8x8 textures in each of formats, 2D with a full chain, a 2D array and a cube, with data, and updates them
// at a block of mip 0, the whole of mip 1 and mip 3, whose 1 pixel is a block; or names the feature the device lacks.
static void check_compressed(const cog_gfx_format *formats, uint32_t count, WGPUFeatureName feature, const char *name) {
    if (!wgpuDeviceHasFeature(cog_gfx_device(), feature)) {
        printf("%s%s\n", lacks, name);
        return;
    }
    cog_gfx_texture textures[3 * 4];
    uint32_t n = 0;
    for (uint32_t i = 0; i < count; i++) {
        CHECK(cog_gfx_is_format_supported(formats[i]));
        uint32_t block = cog_gfx_format_layout_of(formats[i]).block_bytes;
        for (size_t t = 0; t < 3; t++) {
            uint32_t layers = t == 0 ? 1 : t == 1 ? 2 : 6;
            cog_gfx_texture_desc desc = {.type = types[t],
                                         .format = formats[i],
                                         .size = {8, 8},
                                         .layers = t == 1 ? 2 : 0,
                                         .mips = COG_GFX_ALL_MIPS,
                                         .data = {bytes, 4 * block * layers}};
            cog_gfx_texture texture = cog_gfx_texture_create(cog_new_resource_id(), &desc);
            CHECK(texture.id != 0);
            textures[n++] = texture;
            cog_gfx_texture_update(texture,
                                   &(cog_gfx_texture_region){.layer = layers - 1, .x = 4, .y = 4, .size = {4, 4}},
                                   (cog_bytes){bytes, block});
            cog_gfx_texture_update(texture, &(cog_gfx_texture_region){.mip = 1}, (cog_bytes){bytes, block});
            cog_gfx_texture_update(texture, &(cog_gfx_texture_region){.mip = 3, .size = {4, 4}}, (cog_bytes){bytes, block});
        }
    }
    CHECK(cog_test_step());
    for (uint32_t i = 0; i < n; i++) CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_texture_get_state(textures[i]));
    CHECK(cog_test_step());
    CHECK_EQ_STR("", cog_get_last_error());
}

static void check_bc(void) {
    static const cog_gfx_format bc[] = {COG_GFX_FORMAT_BC1, COG_GFX_FORMAT_BC3, COG_GFX_FORMAT_BC5, COG_GFX_FORMAT_BC7};
    check_compressed(bc, 4, WGPUFeatureName_TextureCompressionBC, "texture-compression-bc");
}

static void check_etc2(void) {
    static const cog_gfx_format etc2[] = {COG_GFX_FORMAT_ETC2_RGB8, COG_GFX_FORMAT_ETC2_RGBA8};
    check_compressed(etc2, 2, WGPUFeatureName_TextureCompressionETC2, "texture-compression-etc2");
}

static void check_astc(void) {
    static const cog_gfx_format astc[] = {COG_GFX_FORMAT_ASTC_4X4};
    check_compressed(astc, 1, WGPUFeatureName_TextureCompressionASTC, "texture-compression-astc");
}

BODY(check_bc)
BODY(check_etc2)
BODY(check_astc)

TEST_CHILD(makes_bc_textures) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_check_bc, nullptr));
}

TEST_CHILD(makes_etc2_textures) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_check_etc2, nullptr));
}

TEST_CHILD(makes_astc_textures) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_check_astc, nullptr));
}

TEST(bc_textures_are_created_with_data_and_updated_in_whole_blocks_where_the_device_has_them) {
    struct test_child child;
    SPAWN(makes_bc_textures, &child);
    CHECK_CHILD_OR_SKIP(&child);
}

TEST(etc2_textures_are_created_with_data_and_updated_in_whole_blocks_where_the_device_has_them) {
    struct test_child child;
    SPAWN(makes_etc2_textures, &child);
    CHECK_CHILD_OR_SKIP(&child);
}

TEST(astc_textures_are_created_with_data_and_updated_in_whole_blocks_where_the_device_has_them) {
    struct test_child child;
    SPAWN(makes_astc_textures, &child);
    CHECK_CHILD_OR_SKIP(&child);
}

// A device made without compression.

static void check_lacking(void) {
    CHECK(!cog_gfx_is_format_supported(COG_GFX_FORMAT_BC1));
    CHECK(!cog_gfx_is_format_supported(COG_GFX_FORMAT_ASTC_4X4));
    CHECK(cog_gfx_is_format_supported(COG_GFX_FORMAT_RGBA8));
    cog_gfx_texture texture = cog_gfx_texture_create(
        cog_new_resource_id(), &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_BC1, .size = {4, 4}});
    CHECK(texture.id != 0);
    CHECK(cog_test_step());
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_gfx_texture_get_state(texture));
    // Found later: no call failed.
    CHECK_EQ_STR("", cog_get_last_error());
    printf("handle 0x%016llx\n", (unsigned long long)texture.id);
}

BODY(check_lacking)

TEST_CHILD(makes_a_texture_the_device_lacks) {
    cog_gfx_without_compression = true;
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_check_lacking, nullptr));
}

TEST(a_compressed_texture_the_device_lacks_reads_failed_with_the_reason_logged_with_its_id_and_no_last_error) {
    struct test_child child;
    SPAWN(makes_a_texture_the_device_lacks, &child);
    CHECK_EQ_INT(0, child.exit_code);
    unsigned long long handle = 0;
    const char *printed = strstr(child.output, "handle 0x");
    CHECK(printed && sscanf(printed, "handle 0x%llx", &handle) == 1);
    char expected[160];
    snprintf(expected, sizeof expected,
             "ERROR: texture 0x%016llx: the device lacks texture-compression-bc, which BC1 needs\n", handle);
    CHECK(strstr(child.output, expected));
}

// ---- Read back: mip 0's data, then an update

static const uint8_t black[4] = {0, 0, 0, 255}, red[4] = {255, 0, 0, 255}, green[4] = {0, 255, 0, 255},
                     blue[4] = {0, 0, 255, 255};

// The texture the render callback reads with probe_read: 4x4, as the offscreen target is, which probe's size is.
static cog_gfx_texture probed;

static void render_reading(void *, cog_gfx_texture) {
    probe_read(probed);
}

// 4x4 RGBA8 pixels of colour.
static void fill(uint8_t pixels[4 * 4 * 4], const uint8_t colour[4], int count) {
    for (int i = 0; i < count; i++) memcpy(pixels + 4 * i, colour, 4);
}

static void check_read_back(void) {
    uint8_t pixels[4 * 4 * 4];
    for (int i = 0; i < 4 * 4 * 4; i++) pixels[i] = (uint8_t)(i * 3 + 1);
    probed = cog_gfx_texture_create(cog_new_resource_id(), &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8,
                                                                                   .size = {4, 4},
                                                                                   .mips = COG_GFX_ALL_MIPS,
                                                                                   .data = COG_BYTES(pixels)});
    PROBE({0, 0, {1, 4, 7, 10}}, {3, 0, {37, 40, 43, 46}}, {1, 2, {109, 112, 115, 118}},
          {3, 3, {181, 184, 187, 190}});
    uint8_t blues[2 * 2 * 4];
    fill(blues, blue, 4);
    cog_gfx_texture_update(probed, &(cog_gfx_texture_region){.x = 1, .y = 2, .size = {2, 2}}, COG_BYTES(blues));
    PROBE({0, 0, {1, 4, 7, 10}}, {1, 2, {0, 0, 255, 255}}, {2, 3, {0, 0, 255, 255}}, {3, 3, {181, 184, 187, 190}},
          {0, 2, {97, 100, 103, 106}});
}

BODY(check_read_back)

TEST_CHILD(reads_a_texture_back) {
    cog_on_render(render_reading, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {4, 4}}, body_check_read_back, nullptr));
}

TEST(mip_0_of_an_rgba8_texture_reads_back_what_its_data_held_and_then_its_update) {
    struct test_child child;
    SPAWN(reads_a_texture_back, &child);
    check_child(&child);
}

// ---- The render callback's target, a texture resource

static cog_resource_state target_state;
static cog_size target_size;

static void render_reading_the_target(void *, cog_gfx_texture target) {
    target_state = cog_gfx_texture_get_state(target);
    target_size = cog_gfx_texture_get_size(target);
}

static void check_target(void) {
    CHECK(cog_test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, target_state);
    CHECK_EQ_INT(70, target_size.w);
    CHECK_EQ_INT(33, target_size.h);
}

BODY(check_target)

TEST_CHILD(reads_the_target_as_a_texture) {
    cog_on_render(render_reading_the_target, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {70, 33}}, body_check_target, nullptr));
}

TEST(the_render_callbacks_target_is_a_texture_reading_ready_with_the_screens_size) {
    struct test_child child;
    SPAWN(reads_the_target_as_a_texture, &child);
    check_child(&child);
}

// ---- Updates held while loading and reloading

#include "gfx/served.h"

static const char held_id[] = "gen/held.tex";

// The texture's data: black, at every load.
static void load_held(void *, cog_resource res, const char *, cog_bytes, bool) {
    uint8_t pixels[4 * 4 * 4];
    fill(pixels, black, 16);
    cog_gfx_texture_create(res, &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8,
                                                         .size = {4, 4},
                                                         .data = COG_BYTES(pixels)});
}

// Steps until the file system holds a read of the texture's file.
static void step_until_read(void) {
    while (!held_count()) CHECK(cog_test_step());
}

static void step_until_ready(cog_gfx_texture texture) {
    while (cog_gfx_texture_get_state(texture) == COG_RESOURCE_PENDING) CHECK(cog_test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_texture_get_state(texture));
}

static void check_held(void) {
    serve(FILES({held_id, "texture"}), true);
    probed = cog_gfx_texture_get(held_id);
    step_until_read();
    CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_gfx_texture_get_state(probed));
    // Into a handle holding nothing yet: red, then blue over it, in order.
    uint8_t reds[2 * 2 * 4], blues[2 * 2 * 4], greens[2 * 2 * 4];
    fill(reds, red, 4);
    fill(blues, blue, 4);
    fill(greens, green, 4);
    cog_gfx_texture_update(probed, &(cog_gfx_texture_region){.size = {2, 2}}, COG_BYTES(reds));
    cog_gfx_texture_update(probed, &(cog_gfx_texture_region){.x = 1, .y = 1, .size = {2, 2}}, COG_BYTES(blues));
    answer_held();
    step_until_ready(probed);
    PROBE({0, 0, {255, 0, 0, 255}}, {1, 0, {255, 0, 0, 255}}, {1, 1, {0, 0, 255, 255}}, {2, 2, {0, 0, 255, 255}},
          {3, 3, {0, 0, 0, 255}});
    // Lost, as with the device, and reloading: green waits for the reload's black.
    cog_resource_lost(probed.id, cog_resource_object(probed.id, &cog_gfx_texture_resource, "test", nullptr, nullptr));
    cog_resource_reload(held_id);
    cog_gfx_texture_update(probed, &(cog_gfx_texture_region){.x = 2, .y = 2, .size = {2, 2}}, COG_BYTES(greens));
    step_until_read();
    answer_held();
    step_until_ready(probed);
    PROBE({0, 0, {0, 0, 0, 255}}, {1, 1, {0, 0, 0, 255}}, {2, 2, {0, 255, 0, 255}}, {3, 3, {0, 255, 0, 255}});
}

BODY(check_held)

TEST_CHILD(updates_a_loading_texture) {
    cog_on_resource_request(held_id, true, load_held, nullptr);
    cog_on_render(render_reading, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {4, 4}}, body_check_held, nullptr));
}

TEST(updates_to_a_texture_still_loading_or_reloading_are_held_and_applied_after_its_loaders_data_in_order) {
    struct test_child child;
    SPAWN(updates_a_loading_texture, &child);
    check_child(&child);
}

#endif
