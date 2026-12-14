// gfx's device on the web, through cog.js's webgpu.h: the instance, adapter and device, requested as the window opens,
// or as a test's offscreen run starts, and given some frames later, each answer delivered from wgpuInstanceProcessEvents
// as a frame's target is acquired; until the device comes, frames render nothing and uploads wait for it. No adapter or
// device ends the engine. The canvas's surface and the offscreen target are still to come, so no frame renders, and
// every pass, draw, dispatch and readback is called outside the render callback; shaders and pipelines are made through
// gfx/gpu.h's shared code once the device has come, and buffers, textures and samplers are not made (api.md, Handles
// and formats, Shaders, Pipelines, Passes, Drawing, Readback; architecture.md, Graphics, Window and Errors; gfx.h). All
// of it is the main thread's, but the formats and the adapter's info, which any thread reads.

#include "core/core.h"
#include "gfx/gpu.h"
#include "cog.h"

#include <stdio.h>
#include <string.h>

const char *cog_gfx_device_failure, *cog_gfx_surface_failure;
bool cog_gfx_window_occluded, cog_gfx_without_compression, cog_gfx_readbacks_held;

static struct {
    WGPUInstance instance;
    WGPUAdapter adapter;
    WGPUDevice device;
    WGPUQueue queue;
} gpu;

// The adapter's vendor and name, written once as the device is made, then published by adapter_known, an atomic, for
// any thread to read.
static char adapter_vendor[64], adapter_name[128];
static bool adapter_known;

// The formats a texture can be made in, a bit for each cog_gfx_format, set once the device is made, atomically.
static uint64_t supported_formats;

// A string view's length, for "%.*s".
static int length(WGPUStringView text) {
    if (!text.data) return 0;
    return (int)(text.length == WGPU_STRLEN ? strlen(text.data) : text.length);
}

[[noreturn]] static void cannot_go_on(const char *what, WGPUStringView why) {
    cog_fail_engine("cog_run: %s: %.*s", what, length(why), why.data);
}

static void uncaptured_error(WGPUDevice const *, WGPUErrorType type, WGPUStringView message, void *, void *) {
    cog_fail_later("the GPU device: %s error: %.*s", cog_gfx_error_name(type), length(message), message.data);
}

// ---- Making the device

// The feature a compressed format needs, or 0 for an uncompressed one.
static WGPUFeatureName feature_of(cog_gfx_format format) {
    switch (format) {
    case COG_GFX_FORMAT_BC1:
    case COG_GFX_FORMAT_BC3:
    case COG_GFX_FORMAT_BC5:
    case COG_GFX_FORMAT_BC7: return WGPUFeatureName_TextureCompressionBC;
    case COG_GFX_FORMAT_ETC2_RGB8:
    case COG_GFX_FORMAT_ETC2_RGBA8: return WGPUFeatureName_TextureCompressionETC2;
    case COG_GFX_FORMAT_ASTC_4X4: return WGPUFeatureName_TextureCompressionASTC;
    default: return 0;
    }
}

// Keeps the formats the device makes textures in: every uncompressed one, and the compressed ones whose features it
// has.
static void keep_supported_formats(WGPUDevice device) {
    uint64_t formats = 0;
    for (cog_gfx_format format = COG_GFX_FORMAT_R8; format <= COG_GFX_FORMAT_ASTC_4X4; format++) {
        WGPUFeatureName feature = feature_of(format);
        if (!feature || wgpuDeviceHasFeature(device, feature)) formats |= (uint64_t)1 << format;
    }
    __atomic_store_n(&supported_formats, formats, __ATOMIC_RELEASE);
}

bool cog_gfx_is_format_supported(cog_gfx_format format) {
    return format <= COG_GFX_FORMAT_ASTC_4X4 &&
           __atomic_load_n(&supported_formats, __ATOMIC_ACQUIRE) & ((uint64_t)1 << format);
}

// Keeps the adapter's vendor and name.
static void keep_adapter_info(WGPUAdapter adapter) {
    WGPUAdapterInfo info = {};
    wgpuAdapterGetInfo(adapter, &info);
    snprintf(adapter_vendor, sizeof adapter_vendor, "%.*s", length(info.vendor), info.vendor.data);
    snprintf(adapter_name, sizeof adapter_name, "%.*s", length(info.device), info.device.data);
    wgpuAdapterInfoFreeMembers(info);
    __atomic_store_n(&adapter_known, true, __ATOMIC_RELEASE);
}

const char *cog_gfx_adapter_vendor(void) {
    return __atomic_load_n(&adapter_known, __ATOMIC_ACQUIRE) ? adapter_vendor : "";
}

const char *cog_gfx_adapter_name(void) {
    return __atomic_load_n(&adapter_known, __ATOMIC_ACQUIRE) ? adapter_name : "";
}

// The device, from wgpuInstanceProcessEvents, or from inside its request as wgpu-native gives it: its queue and
// formats kept, then the uploads waiting for it made.
static void device_given(WGPURequestDeviceStatus, WGPUDevice device, WGPUStringView why, void *, void *) {
    if (!device) cannot_go_on("no GPU device", why);
    gpu.device = device;
    gpu.queue = wgpuDeviceGetQueue(device);
    keep_supported_formats(device);
    cog_gfx_upload_waiting();
}

// Asks the adapter for the device, with each of these features it has: float32-filterable, so 32-bit float textures
// can be bound to the filterable bindings reflection gives every f32 texture; bgra8unorm-storage, for BGRA8 storage
// textures; and the texture compressions, unless a test asks for none.
static void request_device(WGPUAdapter adapter) {
    if (cog_gfx_device_failure) cannot_go_on("no GPU device", (WGPUStringView){cog_gfx_device_failure, WGPU_STRLEN});
    static const WGPUFeatureName wanted[] = {WGPUFeatureName_Float32Filterable, WGPUFeatureName_BGRA8UnormStorage};
    static const WGPUFeatureName compressions[] = {WGPUFeatureName_TextureCompressionBC,
                                                   WGPUFeatureName_TextureCompressionETC2,
                                                   WGPUFeatureName_TextureCompressionASTC};
    WGPUFeatureName features[2 + 3];
    size_t count = 0;
    for (size_t i = 0; i < 2; i++)
        if (wgpuAdapterHasFeature(adapter, wanted[i])) features[count++] = wanted[i];
    for (size_t i = 0; i < 3 && !cog_gfx_without_compression; i++)
        if (wgpuAdapterHasFeature(adapter, compressions[i])) features[count++] = compressions[i];
    WGPUDeviceDescriptor desc = {
        .requiredFeatureCount = count,
        .requiredFeatures = features,
        .uncapturedErrorCallbackInfo = {.callback = uncaptured_error},
    };
    wgpuAdapterRequestDevice(adapter, &desc,
                             (WGPURequestDeviceCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents,
                                                             .callback = device_given});
}

static void adapter_given(WGPURequestAdapterStatus, WGPUAdapter adapter, WGPUStringView why, void *, void *) {
    if (!adapter) cannot_go_on("no GPU adapter", why);
    gpu.adapter = adapter;
    keep_adapter_info(adapter);
    request_device(adapter);
}

// Asks the browser for the instance, then the adapter and the device, each given at a later frame's acquire.
static void request_gpu(void) {
    gpu.instance = wgpuCreateInstance(nullptr);
    if (!gpu.instance) cannot_go_on("no GPU instance", (WGPUStringView){"the browser has no WebGPU", WGPU_STRLEN});
    wgpuInstanceRequestAdapter(gpu.instance, nullptr,
                               (WGPURequestAdapterCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents,
                                                                .callback = adapter_given});
}

// The canvas's surface comes with the web's own ticket for it; until then the window's pixels go unread.
void cog_gfx_open_window(const cog_gfx_window *) {
    request_gpu();
}

// The device alone: the offscreen target comes with the web's passes and readbacks, so a test's offscreen frames render
// nothing until then, but its shaders and pipelines are made.
void cog_gfx_open_offscreen(cog_size (*)(void)) {
    request_gpu();
}

// ---- Frames

// Delivers the answers that came since the last frame, the device's among them; with no surface yet, there is no
// target to give.
cog_gfx_texture cog_gfx_acquire_window(void) {
    if (gpu.instance) wgpuInstanceProcessEvents(gpu.instance);
    return (cog_gfx_texture){};
}

// Never called with a target, none being acquired.
void cog_gfx_present_window(void) {}

// As the window's, with no offscreen target yet.
cog_gfx_texture cog_gfx_acquire_offscreen(void) {
    return cog_gfx_acquire_window();
}

void cog_gfx_present_offscreen(void) {}

cog_gfx_format cog_gfx_get_screen_format(void) {
    return COG_GFX_FORMAT_NONE;
}

void cog_gfx_pass_begin(const cog_gfx_pass *) {
    cog_fail_at_call("cog_gfx_pass_begin", "valid only inside the render callback");
}

void cog_gfx_pass_end(void) {
    cog_fail_at_call("cog_gfx_pass_end", "valid only inside the render callback");
}

void cog_gfx_set_pipeline(cog_gfx_pipeline) {
    cog_fail_at_call("cog_gfx_set_pipeline", "valid only inside the render callback");
}

void cog_gfx_set_vertex_buffers(const cog_gfx_buffer *, uint32_t) {
    cog_fail_at_call("cog_gfx_set_vertex_buffers", "valid only inside the render callback");
}

void cog_gfx_set_binding(cog_gfx_slot, cog_gfx_bind) {
    cog_fail_at_call("cog_gfx_set_binding", "valid only inside the render callback");
}

void cog_gfx_set_viewport(cog_rect) {
    cog_fail_at_call("cog_gfx_set_viewport", "valid only inside the render callback");
}

void cog_gfx_set_scissor(cog_rect) {
    cog_fail_at_call("cog_gfx_set_scissor", "valid only inside the render callback");
}

void cog_gfx_set_group(uint32_t, const cog_gfx_bind *, uint32_t) {
    cog_fail_at_call("cog_gfx_set_group", "valid only inside the render callback");
}

void cog_gfx_set_index_buffer(cog_gfx_buffer, cog_gfx_index_format) {
    cog_fail_at_call("cog_gfx_set_index_buffer", "valid only inside the render callback");
}

void cog_gfx_draw(uint32_t, uint32_t, uint32_t) {
    cog_fail_at_call("cog_gfx_draw", "valid only inside the render callback");
}

void cog_gfx_draw_indexed(uint32_t, uint32_t, uint32_t) {
    cog_fail_at_call("cog_gfx_draw_indexed", "valid only inside the render callback");
}

void cog_gfx_draw_indirect(cog_gfx_buffer, uint64_t) {
    cog_fail_at_call("cog_gfx_draw_indirect", "valid only inside the render callback");
}

void cog_gfx_draw_indexed_indirect(cog_gfx_buffer, uint64_t) {
    cog_fail_at_call("cog_gfx_draw_indexed_indirect", "valid only inside the render callback");
}

void cog_gfx_dispatch(uint32_t, uint32_t, uint32_t) {
    cog_fail_at_call("cog_gfx_dispatch", "valid only inside the render callback");
}

void cog_gfx_dispatch_indirect(cog_gfx_buffer, uint64_t) {
    cog_fail_at_call("cog_gfx_dispatch_indirect", "valid only inside the render callback");
}

cog_gfx_readback cog_gfx_read_texture(cog_gfx_texture texture, const cog_gfx_texture_region *) {
    if (texture.id) cog_fail_at_call("cog_gfx_read_texture", "valid only inside the render callback");
    return (cog_gfx_readback){};
}

cog_gfx_readback cog_gfx_read_buffer(cog_gfx_buffer buffer, uint64_t, uint64_t) {
    if (buffer.id) cog_fail_at_call("cog_gfx_read_buffer", "valid only inside the render callback");
    return (cog_gfx_readback){};
}

bool cog_gfx_has_device(void) {
    return gpu.device;
}

WGPUDevice cog_gfx_device(void) {
    return gpu.device;
}

WGPUTextureFormat cog_gfx_texture_format(cog_gfx_format format) {
    switch (format) {
    case COG_GFX_FORMAT_R8: return WGPUTextureFormat_R8Unorm;
    case COG_GFX_FORMAT_RG8: return WGPUTextureFormat_RG8Unorm;
    case COG_GFX_FORMAT_RGBA8: return WGPUTextureFormat_RGBA8Unorm;
    case COG_GFX_FORMAT_RGBA8_SRGB: return WGPUTextureFormat_RGBA8UnormSrgb;
    case COG_GFX_FORMAT_BGRA8: return WGPUTextureFormat_BGRA8Unorm;
    case COG_GFX_FORMAT_BGRA8_SRGB: return WGPUTextureFormat_BGRA8UnormSrgb;
    case COG_GFX_FORMAT_RGB10A2: return WGPUTextureFormat_RGB10A2Unorm;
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
    case COG_GFX_FORMAT_BC3: return WGPUTextureFormat_BC3RGBAUnorm;
    case COG_GFX_FORMAT_BC5: return WGPUTextureFormat_BC5RGUnorm;
    case COG_GFX_FORMAT_BC7: return WGPUTextureFormat_BC7RGBAUnorm;
    case COG_GFX_FORMAT_ETC2_RGB8: return WGPUTextureFormat_ETC2RGB8Unorm;
    case COG_GFX_FORMAT_ETC2_RGBA8: return WGPUTextureFormat_ETC2RGBA8Unorm;
    case COG_GFX_FORMAT_ASTC_4X4: return WGPUTextureFormat_ASTC4x4Unorm;
    default: return WGPUTextureFormat_Undefined;
    }
}

// No bind group is made on the web yet: they come with the web's draws.
void cog_gfx_bind_groups_forget_layout(WGPUBindGroupLayout) {}

bool cog_gfx_rendering(void) {
    return false;
}

cog_gfx_targets cog_gfx_pass_targets(void) {
    return (cog_gfx_targets){};
}

cog_size cog_gfx_target_size(void) {
    return (cog_size){};
}

// Buffers, textures and samplers come with cog.js's own ticket for them.
bool cog_gfx_make(cog_gfx_object *, char *why) {
    snprintf(why, cog_gfx_why_size, "GPU objects are not made on the web yet");
    return false;
}

void cog_gfx_unmake(cog_gfx_object *) {}

// Never called, no object being made.
bool cog_gfx_write_texture(const cog_gfx_write *, char *) {
    return false;
}

// Never called, no object being made.
bool cog_gfx_write_buffer(const cog_gfx_write *, char *) {
    return false;
}

// Never called, no object being made.
bool cog_gfx_generate_mips(cog_gfx_object *, uint32_t, uint32_t, char *) {
    return false;
}

// Never called, no object being made.
bool cog_gfx_grow_texture(cog_gfx_object *, char *) {
    return false;
}
