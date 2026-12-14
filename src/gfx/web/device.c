// gfx's device on the web, through cog.js's webgpu.h: the instance, adapter and device, requested as the window opens,
// or as an offscreen test starts, and given some frames later, each answer delivered from wgpuInstanceProcessEvents as
// a frame's target is acquired; until the device comes, frames render nothing and uploads wait for it. No adapter or
// device ends the engine. The error scopes buffers, textures and samplers are made and written in (gpu_objects.c) are
// answered then too, in a later frame. The canvas's surface and the offscreen target are still to come, so nothing
// renders, and every pass, draw, dispatch and readback is called outside the render callback; shaders and pipelines
// wait for a device, and textures neither grow nor have their mips generated, which need command encoders (api.md,
// Handles and formats, Buffers, Textures, Samplers, Shaders, Pipelines, Passes, Drawing, Readback; architecture.md,
// Graphics, Window and Errors; gfx.h). All of it is the main thread's, but the formats and the adapter's info, which
// any thread reads.

#include "core/core.h"
#include "gfx/gfx.h"
#include "gfx/gpu.h"
#include "cog.h"
#include "webgpu.h"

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

static const char *error_name(WGPUErrorType type) {
    switch (type) {
    case WGPUErrorType_Validation: return "validation";
    case WGPUErrorType_OutOfMemory: return "out of memory";
    case WGPUErrorType_Internal: return "internal";
    default: return "unknown";
    }
}

static void uncaptured_error(WGPUDevice const *, WGPUErrorType type, WGPUStringView message, void *, void *) {
    cog_fail_later("the GPU device: %s error: %.*s", error_name(type), length(message), message.data);
}

// ---- Making the device

// Keeps the formats the device makes textures in: every uncompressed one, and the compressed ones whose features it
// has.
static void keep_supported_formats(WGPUDevice device) {
    uint64_t formats = 0;
    for (cog_gfx_format format = COG_GFX_FORMAT_R8; format <= COG_GFX_FORMAT_ASTC_4X4; format++) {
        WGPUFeatureName feature = cog_gfx_format_feature(format);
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

// Asks for the instance's adapter, and with it the device.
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

// The offscreen target comes with the command encoders that draw into it; until then the device alone is made.
void cog_gfx_open_offscreen(cog_size (*)(void)) {
    request_gpu();
}

WGPUDevice cog_gfx_device(void) {
    return gpu.device;
}

WGPUQueue cog_gfx_queue(void) {
    return gpu.queue;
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

// As the window's, with no target yet.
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

cog_gfx_compiled cog_gfx_shader_compile(cog_bytes, const cog_wgsl_reflection *, cog_gfx_shader_gpu **,
                                        cog_gfx_refusal *) {
    return COG_GFX_NO_DEVICE;
}

void cog_gfx_shader_release(cog_gfx_shader_gpu *) {}

cog_gfx_compiled cog_gfx_pipeline_compile(const cog_gfx_pipeline_desc *, const cog_gfx_shader_gpu *,
                                          cog_gfx_pipeline_gpu **, char *, size_t) {
    return COG_GFX_NO_DEVICE;
}

void cog_gfx_pipeline_release(cog_gfx_pipeline_gpu *) {}

bool cog_gfx_has_device(void) {
    return gpu.device;
}

bool cog_gfx_rendering(void) {
    return false;
}

cog_gfx_targets cog_gfx_pass_targets(void) {
    return (cog_gfx_targets){};
}

cog_size cog_gfx_target_size(void) {
    return (cog_size){};
}

// ---- Error scopes, and what needs command encoders

// What the two scopes cog_gfx_catch_errors pushed caught, answered in a later frame: the object made or written into,
// held, NULL where nothing was made, and its GPU object at the call; and the first error's message.
typedef struct caught {
    cog_gfx_object *object;
    void *gpu;
    void (*refused)(cog_gfx_object *object, const char *why);
    uint32_t answers;
    bool failed;
    char why[cog_gfx_why_size];
} caught;

// Once both scopes have answered, an error is told to refused unless the object has been released, or no longer holds
// the GPU object it held, unmade or made again since.
static void scope_answered(WGPUPopErrorScopeStatus status, WGPUErrorType type, WGPUStringView message, void *to,
                           void *) {
    caught *c = to;
    if (!c->failed && status == WGPUPopErrorScopeStatus_Success && type != WGPUErrorType_NoError) {
        c->failed = true;
        snprintf(c->why, sizeof c->why, "%s error: %.*s", error_name(type), length(message), message.data);
    }
    if (++c->answers < 2) return;
    if (c->object) {
        if (c->failed && c->object->gpu == c->gpu && !__atomic_load_n(&c->object->released, __ATOMIC_ACQUIRE))
            c->refused(c->object, c->why);
        cog_gfx_object_drop(c->object);
    }
    cog_free(c);
}

void cog_gfx_catch_errors(void) {
    wgpuDevicePushErrorScope(gpu.device, WGPUErrorFilter_Validation);
    wgpuDevicePushErrorScope(gpu.device, WGPUErrorFilter_OutOfMemory);
}

bool cog_gfx_object_caught(cog_gfx_object *object, void (*fill)(cog_gfx_object *object),
                           void (*refused)(cog_gfx_object *object, const char *why), char *) {
    if (fill && object->gpu) fill(object);
    caught *c = cog_alloc(sizeof *c);
    *c = (caught){.object = object->gpu ? object : nullptr, .gpu = object->gpu, .refused = refused};
    if (c->object) cog_gfx_object_hold(object);
    for (int i = 0; i < 2; i++)
        wgpuDevicePopErrorScope(gpu.device, (WGPUPopErrorScopeCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents,
                                                                            .callback = scope_answered,
                                                                            .userdata1 = c});
    return true;
}

// No bind group is made on the web yet.
void cog_gfx_bind_groups_forget(const cog_gfx_object *) {}

// Mips are generated by render passes, which come with the web's command encoders.
bool cog_gfx_generate_mips(cog_gfx_object *, uint32_t, uint32_t, char *why) {
    snprintf(why, cog_gfx_why_size, "mips are not generated on the web yet");
    return false;
}

// A texture grows by copies, which come with the web's command encoders; one that need not grow is left as it is.
bool cog_gfx_grow_texture(cog_gfx_object *texture, char *why) {
    if (texture->texture.type != COG_GFX_TEXTURE_2D_ARRAY ||
        cog_gfx_mip_layers(&texture->texture, 0) <= wgpuTextureGetDepthOrArrayLayers(texture->gpu))
        return true;
    snprintf(why, cog_gfx_why_size, "textures are not grown on the web yet");
    return false;
}
