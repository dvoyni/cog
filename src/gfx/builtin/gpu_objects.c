// The GPU objects of buffers, textures and samplers, and writes into textures and buffers, through webgpu.h on every
// system: wgpu-native's natively, cog.js's on the web, whose device answers its error scopes in a later frame, so an
// object it refuses fails then, and a write it refuses is logged then (api.md, Buffers, Textures, Samplers;
// architecture.md, Graphics, Resources and Errors; gpu.h); and what profiling counts of them, the uniforms' and the
// readbacks' buffers too. All of it is the main thread's.

#include "core/api.h"
#include "gfx/builtin/gfx.h"
#include "gfx/builtin/gpu.h"
#include "cog.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

uint32_t cog_gfx_gpu_buffers_made, cog_gfx_gpu_buffers_released;

static cog_kept_metric writes = {"cog.gfx.writes", COG_METRIC_COUNT, false};
static cog_kept_metric written_bytes = {"cog.gfx.written_bytes", COG_METRIC_BYTES, false};
static cog_kept_metric texture_bytes = {"cog.gfx.texture_bytes", COG_METRIC_BYTES, true};
static cog_kept_metric buffer_bytes = {"cog.gfx.buffer_bytes", COG_METRIC_BYTES, true};

// ---- What profiling counts (architecture.md, Profiling)

WGPUBuffer cog_gfx_make_gpu_buffer(WGPUDevice device, const WGPUBufferDescriptor *descriptor) {
    WGPUBuffer buffer = wgpuDeviceCreateBuffer(device, descriptor);
    if (buffer) metric_count(&buffer_bytes, (double)descriptor->size);
    return buffer;
}

void cog_gfx_release_gpu_buffer(WGPUBuffer buffer, uint64_t size) {
    wgpuBufferRelease(buffer);
    metric_count(&buffer_bytes, -(double)size);
}

void cog_gfx_count_write(uint64_t bytes) {
    if (!is_metric_on(&writes)) return;
    metric_count(&writes, 1);
    metric_count(&written_bytes, (double)bytes);
}

// The bytes of gpu, made for texture: of the layers gpu has, since an atlas's pages raise its shape's before it grows.
static double compute_texture_bytes(const cog_gfx_object *texture, WGPUTexture gpu) {
    const cog_gfx_texture_shape *shape = &texture->texture;
    cog_gfx_format_layout layout = cog_gfx_format_layout_of(shape->format);
    // The device's own to lay out, 24 bits of depth and 8 of stencil.
    if (shape->format == COG_GFX_FORMAT_DEPTH24_STENCIL8) layout.block_bytes = 4;
    uint32_t layers = wgpuTextureGetDepthOrArrayLayers(gpu);
    uint64_t bytes = 0;
    for (uint32_t mip = 0; mip < shape->mips; mip++) {
        uint32_t slices = shape->type != COG_GFX_TEXTURE_3D ? layers : layers >> mip ? layers >> mip : 1;
        bytes += cog_gfx_region_bytes(layout, cog_gfx_mip_size(shape, mip)) * slices;
    }
    return (double)(bytes * shape->samples);
}

static void release_gpu_texture(const cog_gfx_object *texture, WGPUTexture gpu) {
    if (is_metric_on(&texture_bytes)) metric_count(&texture_bytes, -compute_texture_bytes(texture, gpu));
    wgpuTextureRelease(gpu);
}

// ---- Formats and descriptors

WGPUFeatureName cog_gfx_format_feature(cog_gfx_format format) {
    switch (format) {
    case COG_GFX_FORMAT_BC1:
    case COG_GFX_FORMAT_BC1_SRGB:
    case COG_GFX_FORMAT_BC4:
    case COG_GFX_FORMAT_BC5:
    case COG_GFX_FORMAT_BC7:
    case COG_GFX_FORMAT_BC7_SRGB: return WGPUFeatureName_TextureCompressionBC;
    case COG_GFX_FORMAT_ASTC_4X4:
    case COG_GFX_FORMAT_ASTC_4X4_SRGB:
    case COG_GFX_FORMAT_ASTC_6X6:
    case COG_GFX_FORMAT_ASTC_6X6_SRGB:
    case COG_GFX_FORMAT_ASTC_8X8:
    case COG_GFX_FORMAT_ASTC_8X8_SRGB: return WGPUFeatureName_TextureCompressionASTC;
    default: return 0;
    }
}

const char *cog_gfx_feature_name(WGPUFeatureName feature) {
    return feature == WGPUFeatureName_TextureCompressionBC ? "texture-compression-bc" : "texture-compression-astc";
}

WGPUTextureFormat cog_gfx_texture_format(cog_gfx_format format) {
    switch (format) {
    case COG_GFX_FORMAT_R8: return WGPUTextureFormat_R8Unorm;
    case COG_GFX_FORMAT_RG8: return WGPUTextureFormat_RG8Unorm;
    case COG_GFX_FORMAT_RGBA8: return WGPUTextureFormat_RGBA8Unorm;
    case COG_GFX_FORMAT_RGBA8_SRGB: return WGPUTextureFormat_RGBA8UnormSrgb;
    case COG_GFX_FORMAT_BGRA8: return WGPUTextureFormat_BGRA8Unorm;
    case COG_GFX_FORMAT_BGRA8_SRGB: return WGPUTextureFormat_BGRA8UnormSrgb;
    case COG_GFX_FORMAT_RGB10A2: return WGPUTextureFormat_RG11B10Ufloat;
    case COG_GFX_FORMAT_R16F: return WGPUTextureFormat_R16Float;
    case COG_GFX_FORMAT_RG16F: return WGPUTextureFormat_RG16Float;
    case COG_GFX_FORMAT_RGBA16F: return WGPUTextureFormat_RGBA16Float;
    case COG_GFX_FORMAT_R32F: return WGPUTextureFormat_R32Float;
    case COG_GFX_FORMAT_RG32F: return WGPUTextureFormat_RG32Float;
    case COG_GFX_FORMAT_RGBA32F: return WGPUTextureFormat_RGBA32Float;
    case COG_GFX_FORMAT_R32U: return WGPUTextureFormat_R32Uint;
    case COG_GFX_FORMAT_DEPTH16: return WGPUTextureFormat_Depth16Unorm;
    case COG_GFX_FORMAT_DEPTH32F: return WGPUTextureFormat_Depth32Float;
    case COG_GFX_FORMAT_DEPTH24_STENCIL8: return WGPUTextureFormat_Depth24PlusStencil8;
    case COG_GFX_FORMAT_BC1: return WGPUTextureFormat_BC1RGBAUnorm;
    case COG_GFX_FORMAT_BC1_SRGB: return WGPUTextureFormat_BC1RGBAUnormSrgb;
    case COG_GFX_FORMAT_BC4: return WGPUTextureFormat_BC4RUnorm;
    case COG_GFX_FORMAT_BC5: return WGPUTextureFormat_BC5RGUnorm;
    case COG_GFX_FORMAT_BC7: return WGPUTextureFormat_BC7RGBAUnorm;
    case COG_GFX_FORMAT_BC7_SRGB: return WGPUTextureFormat_BC7RGBAUnormSrgb;
    case COG_GFX_FORMAT_ASTC_4X4: return WGPUTextureFormat_ASTC4x4Unorm;
    case COG_GFX_FORMAT_ASTC_4X4_SRGB: return WGPUTextureFormat_ASTC4x4UnormSrgb;
    case COG_GFX_FORMAT_ASTC_6X6: return WGPUTextureFormat_ASTC6x6Unorm;
    case COG_GFX_FORMAT_ASTC_6X6_SRGB: return WGPUTextureFormat_ASTC6x6UnormSrgb;
    case COG_GFX_FORMAT_ASTC_8X8: return WGPUTextureFormat_ASTC8x8Unorm;
    case COG_GFX_FORMAT_ASTC_8X8_SRGB: return WGPUTextureFormat_ASTC8x8UnormSrgb;
    default: return WGPUTextureFormat_Undefined;
    }
}

static WGPUBufferUsage buffer_usage(uint32_t usage) {
    WGPUBufferUsage wgpu = WGPUBufferUsage_CopyDst | WGPUBufferUsage_CopySrc;
    if (usage & COG_GFX_BUFFER_VERTEX) wgpu |= WGPUBufferUsage_Vertex;
    if (usage & COG_GFX_BUFFER_INDEX) wgpu |= WGPUBufferUsage_Index;
    if (usage & COG_GFX_BUFFER_UNIFORM) wgpu |= WGPUBufferUsage_Uniform;
    if (usage & COG_GFX_BUFFER_STORAGE) wgpu |= WGPUBufferUsage_Storage;
    if (usage & COG_GFX_BUFFER_INDIRECT) wgpu |= WGPUBufferUsage_Indirect;
    return wgpu;
}

static WGPUAddressMode address_mode(cog_gfx_address address) {
    switch (address) {
    case COG_GFX_ADDRESS_CLAMP: return WGPUAddressMode_ClampToEdge;
    case COG_GFX_ADDRESS_MIRROR: return WGPUAddressMode_MirrorRepeat;
    default: return WGPUAddressMode_Repeat;
    }
}

static WGPUFilterMode filter_mode(cog_gfx_filter filter) {
    return filter == COG_GFX_FILTER_NEAREST ? WGPUFilterMode_Nearest : WGPUFilterMode_Linear;
}

static WGPUCompareFunction compare_function(cog_gfx_compare compare) {
    switch (compare) {
    case COG_GFX_COMPARE_NEVER: return WGPUCompareFunction_Never;
    case COG_GFX_COMPARE_LESS: return WGPUCompareFunction_Less;
    case COG_GFX_COMPARE_LESS_EQUAL: return WGPUCompareFunction_LessEqual;
    case COG_GFX_COMPARE_EQUAL: return WGPUCompareFunction_Equal;
    case COG_GFX_COMPARE_GREATER: return WGPUCompareFunction_Greater;
    case COG_GFX_COMPARE_GREATER_EQUAL: return WGPUCompareFunction_GreaterEqual;
    case COG_GFX_COMPARE_NOT_EQUAL: return WGPUCompareFunction_NotEqual;
    case COG_GFX_COMPARE_ALWAYS: return WGPUCompareFunction_Always;
    default: return WGPUCompareFunction_Undefined;
    }
}

// A buffer of every usage leaves INDIRECT out where the device makes no indirect buffers, and so its draws and
// dispatches refuse it there as one without it.
static void make_buffer(cog_gfx_object *object) {
    if (object->all_usages)
        object->usage = cog_gfx_makes_indirect_buffers() ? object->usage | COG_GFX_BUFFER_INDIRECT
                                                         : object->usage & ~COG_GFX_BUFFER_INDIRECT;
    WGPUBufferDescriptor descriptor = {
        .usage = buffer_usage(object->usage),
        .size = cog_gfx_buffer_size_get(object),
#if !defined(__wasm__) // see fill_buffer
        .mappedAtCreation = object->data != nullptr,
#endif
    };
    object->gpu = cog_gfx_make_gpu_buffer(cog_gfx_device(), &descriptor);
    if (object->gpu) __atomic_add_fetch(&cog_gfx_gpu_buffers_made, 1, __ATOMIC_RELAXED);
}

static void unmake_buffer(const cog_gfx_object *object) {
    cog_gfx_release_gpu_buffer(object->gpu, cog_gfx_buffer_size_get(object));
    __atomic_add_fetch(&cog_gfx_gpu_buffers_released, 1, __ATOMIC_RELAXED);
}

// Writes a made buffer's data: through its mapping, or on the web by the queue, which copies the bytes once from wasm
// memory. A mapping there is copied into memory of cog's own and back, and Chromium's GPU process, once many are done,
// holds a frame for 100 ms to let go of them.
static void fill_buffer(cog_gfx_object *object) {
    if (!object->data) return;
#if defined(__wasm__)
    // The queue takes multiples of 4 bytes, so what is left past the last goes by itself, zeros after it.
    const uint8_t *data = object->data;
    const size_t rest = object->size % 4, whole = object->size - rest;
    if (whole) wgpuQueueWriteBuffer(cog_gfx_queue(), object->gpu, 0, data, whole);
    if (rest) {
        uint8_t last[4] = {};
        memcpy(last, data + whole, rest);
        wgpuQueueWriteBuffer(cog_gfx_queue(), object->gpu, whole, last, sizeof last);
    }
#else
    void *mapped = wgpuBufferGetMappedRange(object->gpu, 0, cog_gfx_buffer_size_get(object));
    if (mapped) memcpy(mapped, object->data, object->size);
    wgpuBufferUnmap(object->gpu);
#endif
    cog_gfx_count_write(object->size);
}

WGPUTextureDescriptor cog_gfx_texture_descriptor(const cog_gfx_texture_shape *shape) {
    WGPUTextureUsage usage = WGPUTextureUsage_TextureBinding;
    // A multisampled texture is neither copied nor written: its resolve texture is.
    if (shape->samples == 1) usage |= WGPUTextureUsage_CopyDst | WGPUTextureUsage_CopySrc;
    // Mips are generated by rendering each from the one above.
    if (shape->render_target || (shape->mips > 1 && cog_gfx_mips_generated(shape, nullptr, 0)))
        usage |= WGPUTextureUsage_RenderAttachment;
    if (shape->storage) usage |= WGPUTextureUsage_StorageBinding;
#if defined(__wasm__)
    // A compressed image's blocks are written, never rendered.
    if (shape->images && !cog_gfx_format_layout_of(shape->format).compressed) usage |= WGPUTextureUsage_RenderAttachment;
#endif
    cog_size size = cog_gfx_mip_size(shape, 0);
    return (WGPUTextureDescriptor){
        .usage = usage,
        .dimension = shape->type == COG_GFX_TEXTURE_3D ? WGPUTextureDimension_3D : WGPUTextureDimension_2D,
        .size = {(uint32_t)size.w, (uint32_t)size.h, cog_gfx_mip_layers(shape, 0)},
        .format = cog_gfx_texture_format(shape->format),
        .mipLevelCount = shape->mips,
        .sampleCount = shape->samples,
    };
}

WGPUTextureViewDescriptor cog_gfx_texture_view_descriptor(const cog_gfx_texture_shape *shape) {
    static const WGPUTextureViewDimension dimensions[] = {
        [COG_GFX_TEXTURE_2D] = WGPUTextureViewDimension_2D,
        [COG_GFX_TEXTURE_2D_ARRAY] = WGPUTextureViewDimension_2DArray,
        [COG_GFX_TEXTURE_CUBE] = WGPUTextureViewDimension_Cube,
        [COG_GFX_TEXTURE_3D] = WGPUTextureViewDimension_3D,
    };
    WGPUTextureViewDescriptor view = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
    view.dimension = dimensions[shape->type];
    return view;
}

void cog_gfx_make_texture(cog_gfx_object *object) {
    WGPUTextureDescriptor desc = cog_gfx_texture_descriptor(&object->texture);
    object->gpu = wgpuDeviceCreateTexture(cog_gfx_device(), &desc);
    if (object->gpu && is_metric_on(&texture_bytes))
        metric_count(&texture_bytes, compute_texture_bytes(object, object->gpu));
}

WGPUTextureView cog_gfx_make_view(const cog_gfx_object *object) {
    WGPUTextureViewDescriptor view = cog_gfx_texture_view_descriptor(&object->texture);
    return wgpuTextureCreateView(object->gpu, &view);
}

// Writes data, rows of blocks of the texture's format tightly packed, into a region of size of mip of texture,
// starting at origin, its z the first layer or slice, and over layers of them.
static void write_region(const cog_gfx_object *texture, uint32_t mip, WGPUOrigin3D origin, cog_size size,
                         uint32_t layers, const void *data, size_t bytes) {
    cog_gfx_format_layout layout = cog_gfx_format_layout_of(texture->texture.format);
    cog_size blocks = cog_gfx_blocks(layout, size);
    wgpuQueueWriteTexture(cog_gfx_queue(),
                          &(WGPUTexelCopyTextureInfo){.texture = texture->gpu,
                                                      .mipLevel = mip,
                                                      .origin = origin,
                                                      .aspect = WGPUTextureAspect_All},
                          data, bytes,
                          &(WGPUTexelCopyBufferLayout){.bytesPerRow = (uint32_t)blocks.w * layout.block_bytes,
                                                       .rowsPerImage = (uint32_t)blocks.h},
                          &(WGPUExtent3D){(uint32_t)size.w, (uint32_t)size.h, layers});
    cog_gfx_count_write(bytes);
}

// Makes object's view, and writes its data into mip 0 of every layer.
static void fill_texture(cog_gfx_object *object) {
    object->view = cog_gfx_make_view(object);
    if (!object->data) return;
    write_region(object, 0, (WGPUOrigin3D){}, cog_gfx_mip_size(&object->texture, 0),
                 cog_gfx_mip_layers(&object->texture, 0), object->data, object->size);
}

// Whether the device makes textures in object's format, with why if not.
static bool format_made(const cog_gfx_object *object, char why[cog_gfx_why_size]) {
    cog_gfx_format format = object->texture.format;
    if (gfx_is_format_supported(format)) return true;
    snprintf(why, cog_gfx_why_size, "the device lacks %s, which %s needs",
             cog_gfx_feature_name(cog_gfx_format_feature(format)), cog_gfx_format_name(format));
    return false;
}

static void make_sampler(cog_gfx_object *object) {
    const cog_gfx_sampler_desc *desc = &object->sampler;
    WGPUAddressMode address = address_mode(desc->address);
    // WebGPU clamps it to what the device supports, at most 16 everywhere, but takes only 16 bits of it.
    uint16_t anisotropy = desc->anisotropy > 16 ? 16 : desc->anisotropy ? (uint16_t)desc->anisotropy : 1;
    WGPUSamplerDescriptor descriptor = {
        .addressModeU = address,
        .addressModeV = address,
        .addressModeW = address,
        .magFilter = filter_mode(desc->filter),
        .minFilter = filter_mode(desc->filter),
        .mipmapFilter = desc->mip_filter == COG_GFX_FILTER_NEAREST ? WGPUMipmapFilterMode_Nearest
                                                                   : WGPUMipmapFilterMode_Linear,
        .lodMaxClamp = 32,
        .compare = compare_function(desc->compare),
        .maxAnisotropy = anisotropy,
    };
    object->gpu = wgpuDeviceCreateSampler(cog_gfx_device(), &descriptor);
}

// An object the device refused once made, as the web's device tells in a later frame: unmade, no longer listed for a
// device loss nor following the screen, and failed with why.
static void refused_made(cog_gfx_object *object, const char *why) {
    cog_gfx_made_remove(&object->made);
    if (cog_gfx_screen_sized(object)) cog_gfx_unfollow_screen(object);
    cog_gfx_unmake(object);
    core_api->resource_failed(object->handle, object, "%s", why);
}

// A write the device refused once written, as the web's device tells in a later frame: logged with its object.
static void refused_write(cog_gfx_object *object, const char *why) {
    core_api->fail_later("%s 0x%016" PRIx64 ": a write was refused: %s",
                   object->kind == COG_GFX_KIND_BUFFER ? "buffer" : "texture", object->handle, why);
}

// Writes a buffer's or a texture's data into its GPU object, and makes a texture's view.
static void fill(cog_gfx_object *object) {
    if (object->kind == COG_GFX_KIND_BUFFER) fill_buffer(object);
    if (object->kind == COG_GFX_KIND_TEXTURE) fill_texture(object);
}

bool cog_gfx_make(cog_gfx_object *object, char why[cog_gfx_why_size]) {
    if (object->kind == COG_GFX_KIND_TEXTURE && !format_made(object, why)) return false;
    cog_gfx_catch_errors();
    switch (object->kind) {
    case COG_GFX_KIND_BUFFER: make_buffer(object); break;
    case COG_GFX_KIND_TEXTURE: cog_gfx_make_texture(object); break;
    case COG_GFX_KIND_SAMPLER: make_sampler(object); break;
    }
    if (!cog_gfx_object_caught(object, fill, refused_made, why)) {
        cog_gfx_unmake(object);
        return false;
    }
    if (object->gpu) return true;
    snprintf(why, cog_gfx_why_size, "the device made none");
    return false;
}

void cog_gfx_unmake(cog_gfx_object *object) {
    // The device's own, as a game destroying the target it was given cannot take it away.
    if (object->screen) return;
    if (object->gpu) cog_gfx_bind_groups_forget(object);
    if (object->view) wgpuTextureViewRelease(object->view);
    if (object->gpu) {
        switch (object->kind) {
        case COG_GFX_KIND_BUFFER: unmake_buffer(object); break;
        case COG_GFX_KIND_TEXTURE: release_gpu_texture(object, object->gpu); break;
        case COG_GFX_KIND_SAMPLER: wgpuSamplerRelease(object->gpu); break;
        }
    }
    object->gpu = object->view = nullptr;
}

// Writes write's data, the whole mips it holds one after another, the first of write's size.
static void write_data(const cog_gfx_write *write) {
    const cog_gfx_texture_shape *shape = &write->object->texture;
    const cog_gfx_format_layout layout = cog_gfx_format_layout_of(shape->format);
    const uint8_t *data = write->data;
    for (uint32_t i = 0; i < (write->data_mips ? write->data_mips : 1); i++) {
        const cog_size size = i ? cog_gfx_mip_whole_size(shape, write->mip + i) : write->size;
        const size_t bytes = (size_t)cog_gfx_region_bytes(layout, size);
        write_region(write->object, write->mip + i,
                     (WGPUOrigin3D){(uint32_t)write->x, (uint32_t)write->y, write->layer}, size, 1, data, bytes);
        data += bytes;
    }
}

bool cog_gfx_write_texture(const cog_gfx_write *write, char why[cog_gfx_why_size]) {
    cog_gfx_catch_errors();
    bool copied = true;
#if defined(__wasm__)
    if (write->bitmap.image) {
        copied = cog_gfx_copy_bitmap(write, why);
        // One write of its pixels, as natively, however many copies fill the padding around it.
        cog_gfx_count_write(cog_gfx_region_bytes(cog_gfx_format_layout_of(write->object->texture.format), write->size));
    } else
#endif
        write_data(write);
    // The catch ends either way.
    return cog_gfx_object_caught(write->object, nullptr, refused_write, why) && copied;
}

bool cog_gfx_write_buffer(const cog_gfx_write *write, char why[cog_gfx_why_size]) {
    cog_gfx_catch_errors();
    wgpuQueueWriteBuffer(cog_gfx_queue(), write->object->gpu, write->offset, write->data, write->bytes);
    cog_gfx_count_write(write->bytes);
    return cog_gfx_object_caught(write->object, nullptr, refused_write, why);
}

// A texture grows by a copy of its layers into one of more, its own commands, as natively the device answers at once,
// and on the web in a later frame, whose refusal is logged then.
bool cog_gfx_grow_texture(cog_gfx_object *texture, char why[cog_gfx_why_size]) {
    if (texture->texture.type != COG_GFX_TEXTURE_2D_ARRAY) return true;
    WGPUTexture old = texture->gpu;
    uint32_t had = wgpuTextureGetDepthOrArrayLayers(old);
    if (cog_gfx_mip_layers(&texture->texture, 0) <= had) return true;
    cog_gfx_catch_errors();
    cog_gfx_make_texture(texture);
    WGPUTexture grown = texture->gpu;
    // Its own commands, submitted at once, so the copy lands before the writes queued after it.
    WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(cog_gfx_device(), nullptr);
    uint32_t width = wgpuTextureGetWidth(old), height = wgpuTextureGetHeight(old);
    for (uint32_t level = 0, levels = wgpuTextureGetMipLevelCount(old); level < levels; level++) {
        WGPUExtent3D size = {width >> level ? width >> level : 1, height >> level ? height >> level : 1, had};
        wgpuCommandEncoderCopyTextureToTexture(
            encoder, &(WGPUTexelCopyTextureInfo){.texture = old, .mipLevel = level, .aspect = WGPUTextureAspect_All},
            &(WGPUTexelCopyTextureInfo){.texture = grown, .mipLevel = level, .aspect = WGPUTextureAspect_All}, &size);
    }
    WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder, nullptr);
    wgpuQueueSubmit(cog_gfx_queue(), 1, &commands);
    wgpuCommandBufferRelease(commands);
    wgpuCommandEncoderRelease(encoder);
    if (!cog_gfx_caught(why)) {
        if (grown) release_gpu_texture(texture, grown);
        texture->gpu = old;
        return false;
    }
    // Released, the old texture and its view go once the commands using them have finished.
    cog_gfx_bind_groups_forget(texture);
    wgpuTextureViewRelease(texture->view);
    release_gpu_texture(texture, old);
    texture->view = cog_gfx_make_view(texture);
    return true;
}
