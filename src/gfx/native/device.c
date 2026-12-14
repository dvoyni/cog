// gfx's device natively: wgpu-native's instance, adapter and device, the window's surface or a test's offscreen target,
// each frame's target and commands, the GPU objects of buffers, textures and samplers, writes into textures and their
// growth by layers, passes, readbacks' copies, and the device made again after a loss (api.md, Handles and formats,
// Buffers, Textures, Samplers, Atlases, Passes, Readback; architecture.md, Graphics, Main loop, Window, Resources and
// Errors).
// All of it is the main thread's, but the screen format, which any thread reads.

#include "core/core.h"
#include "gfx/gfx.h"
#include "gfx/native/native.h"
#include "cog.h"
#include "wgpu.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *cog_gfx_device_failure, *cog_gfx_surface_failure;
bool cog_gfx_window_occluded, cog_gfx_without_compression, cog_gfx_readbacks_held;

static struct {
    WGPUInstance instance;
    WGPUAdapter adapter; // the device's, kept to make it again after a loss
    WGPUDevice device;
    WGPUQueue queue;
    WGPUSurface surface;             // NULL offscreen
    WGPUSurfaceConfiguration config; // its size 0 until configured
    WGPUTextureFormat view_format;   // the sRGB format the target is drawn through
    bool reconfigure;                // the surface reported outdated
    cog_size (*pixels)(void);
    // The window's target or the offscreen one, a texture resource of the screen's size in its handle: the window's
    // GPU texture and view are the frame's, NULL between frames; the offscreen ones are kept until it is resized.
    cog_gfx_object *screen;
    cog_gfx_texture screen_handle;
    WGPUCommandEncoder encoder; // the frame's, while rendering
    // The pass begun, if any: whether there is one, and while it is encoded, its encoder and what it draws into, its
    // textures held. One refused, or whose textures are not ready, draws nothing.
    bool in_pass;
    WGPURenderPassEncoder pass;
    cog_gfx_pass_plan plan;
    struct copy *copies;        // the readbacks' copies the frames' commands made, mapped once submitted
    bool lost;                  // the device was lost, atomically: made again at the next acquire
    bool ending;                // the device is being destroyed: its copies' maps fail silently
} gpu;

uint32_t cog_gfx_gpu_buffers_made, cog_gfx_gpu_buffers_released;

// The adapter's vendor and name, written once as the device is made, then published by adapter_known, an atomic, for
// any thread to read.
static char adapter_vendor[64], adapter_name[128];
static bool adapter_known;

// A cog_gfx_format, which updates read.
static uint32_t screen_format;

// The formats a texture can be made in, a bit for each cog_gfx_format, set once the device is made, atomically.
static uint64_t supported_formats;

// The main thread's, from acquiring a target to presenting it: while the render callback runs.
static thread_local bool rendering;

cog_gfx_format cog_gfx_get_screen_format(void) {
    return (cog_gfx_format)__atomic_load_n(&screen_format, __ATOMIC_ACQUIRE);
}

WGPUDevice cog_gfx_device(void) {
    return gpu.device;
}

WGPUCommandEncoder cog_gfx_frame_encoder(void) {
    return gpu.encoder;
}

// A string view's length, for "%.*s".
static int length(WGPUStringView text) {
    if (!text.data) return 0;
    return (int)(text.length == WGPU_STRLEN ? strlen(text.data) : text.length);
}

[[noreturn]] static void cannot_go_on(const char *what, const char *why) {
    cog_log(COG_LOG_ERROR, "cog_run: %s: %s", what, why);
    exit(1);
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

static WGPUSurface make_surface(const cog_gfx_window *window) {
    if (cog_gfx_surface_failure) cannot_go_on("the window's surface cannot be made", cog_gfx_surface_failure);
    WGPUSurfaceSourceMetalLayer metal = {.chain.sType = WGPUSType_SurfaceSourceMetalLayer, .layer = window->metal_layer};
    WGPUSurfaceSourceXlibWindow xlib = {.chain.sType = WGPUSType_SurfaceSourceXlibWindow,
                                        .display = window->xlib_display,
                                        .window = window->xlib_window};
    WGPUSurfaceSourceWaylandSurface wayland = {.chain.sType = WGPUSType_SurfaceSourceWaylandSurface,
                                               .display = window->wayland_display,
                                               .surface = window->wayland_surface};
    WGPUSurfaceSourceWindowsHWND hwnd = {
        .chain.sType = WGPUSType_SurfaceSourceWindowsHWND, .hinstance = window->hinstance, .hwnd = window->hwnd};
    const WGPUChainedStruct *source = window->metal_layer       ? &metal.chain
                                      : window->xlib_display    ? &xlib.chain
                                      : window->wayland_display ? &wayland.chain
                                      : window->hwnd            ? &hwnd.chain
                                                                : nullptr;
    WGPUSurface surface = nullptr;
    if (source) surface = wgpuInstanceCreateSurface(gpu.instance, &(WGPUSurfaceDescriptor){.nextInChain = source});
    if (!surface) cannot_go_on("the window's surface cannot be made", "wgpu-native made none from the window");
    return surface;
}

// A request's answer, which wgpu-native gives before the request returns.
typedef struct answer {
    void *given; // the adapter or device, NULL if refused
    char why[256];
} answer;

static const answer unanswered = {.why = "the request was not answered"};

static void answer_with(answer *answer, void *given, WGPUStringView why) {
    answer->given = given;
    snprintf(answer->why, sizeof answer->why, "%.*s", length(why), why.data);
}

static void adapter_given(WGPURequestAdapterStatus, WGPUAdapter adapter, WGPUStringView why, void *to, void *) {
    answer_with(to, adapter, why);
}

static void device_given(WGPURequestDeviceStatus, WGPUDevice device, WGPUStringView why, void *to, void *) {
    answer_with(to, device, why);
}

// An adapter compatible with surface, if any, given or refused with why.
static answer request_adapter(WGPUSurface compatible) {
    answer adapter = unanswered;
    wgpuInstanceRequestAdapter(gpu.instance, &(WGPURequestAdapterOptions){.compatibleSurface = compatible},
                               (WGPURequestAdapterCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous,
                                                                .callback = adapter_given,
                                                                .userdata1 = &adapter});
    return adapter;
}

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

static const char *feature_name(WGPUFeatureName feature) {
    switch (feature) {
    case WGPUFeatureName_TextureCompressionBC: return "texture-compression-bc";
    case WGPUFeatureName_TextureCompressionETC2: return "texture-compression-etc2";
    default: return "texture-compression-astc";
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

// The device's loss, called once: counted unless the instance's end cancelled its callback, or its creation failed.
static void device_lost(WGPUDevice const *, WGPUDeviceLostReason reason, WGPUStringView, void *, void *) {
    if (reason == WGPUDeviceLostReason_CallbackCancelled || reason == WGPUDeviceLostReason_FailedCreation) return;
    __atomic_store_n(&gpu.lost, true, __ATOMIC_RELEASE);
}

static bool device_is_lost(void) {
    return __atomic_load_n(&gpu.lost, __ATOMIC_ACQUIRE);
}

// The device, with each of these features the adapter has: float32-filterable, so 32-bit float textures can be bound
// to the filterable bindings reflection gives every f32 texture; bgra8unorm-storage, for BGRA8 storage textures; and
// the texture compressions, unless a test asks for none. Given, or refused with why.
static answer request_device(WGPUAdapter adapter) {
    answer device = unanswered;
    if (cog_gfx_device_failure) {
        snprintf(device.why, sizeof device.why, "%s", cog_gfx_device_failure);
        return device;
    }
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
        .deviceLostCallbackInfo = {.mode = WGPUCallbackMode_AllowSpontaneous, .callback = device_lost},
    };
    wgpuAdapterRequestDevice(adapter, &desc,
                             (WGPURequestDeviceCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous,
                                                             .callback = device_given,
                                                             .userdata1 = &device});
    if (device.given) keep_supported_formats(device.given);
    return device;
}

// The sRGB variant of a plain format, or Undefined.
static WGPUTextureFormat srgb_variant(WGPUTextureFormat format) {
    switch (format) {
    case WGPUTextureFormat_BGRA8Unorm: return WGPUTextureFormat_BGRA8UnormSrgb;
    case WGPUTextureFormat_RGBA8Unorm: return WGPUTextureFormat_RGBA8UnormSrgb;
    default: return WGPUTextureFormat_Undefined;
    }
}

static bool offers(const WGPUSurfaceCapabilities *caps, WGPUTextureFormat format) {
    for (size_t i = 0; i < caps->formatCount; i++)
        if (caps->formats[i] == format) return true;
    return false;
}

// The surface's format: BGRA8_SRGB, else RGBA8_SRGB, else the first plain one with an sRGB variant to view it
// through. Sets the format the target is drawn through.
static WGPUTextureFormat pick_format(WGPUAdapter adapter) {
    WGPUSurfaceCapabilities caps = {};
    wgpuSurfaceGetCapabilities(gpu.surface, adapter, &caps);
    WGPUTextureFormat picked = offers(&caps, WGPUTextureFormat_BGRA8UnormSrgb)   ? WGPUTextureFormat_BGRA8UnormSrgb
                               : offers(&caps, WGPUTextureFormat_RGBA8UnormSrgb) ? WGPUTextureFormat_RGBA8UnormSrgb
                                                                                 : WGPUTextureFormat_Undefined;
    gpu.view_format = picked;
    for (size_t i = 0; !picked && i < caps.formatCount; i++)
        if ((gpu.view_format = srgb_variant(caps.formats[i]))) picked = caps.formats[i];
    wgpuSurfaceCapabilitiesFreeMembers(caps);
    if (!picked) cannot_go_on("the window's surface cannot be made", "it offers no sRGB format, nor one to view as sRGB");
    return picked;
}

static void make_instance(void) {
    gpu.instance = wgpuCreateInstance(nullptr);
    if (!gpu.instance) cannot_go_on("no GPU instance", "wgpu-native made none");
}

// Keeps the adapter's vendor and name. wgpu-native's Metal adapter names no vendor, but cog runs on Apple's GPUs alone
// there, its Macs being arm64's.
static void keep_adapter_info(WGPUAdapter adapter) {
    WGPUAdapterInfo info = {};
    wgpuAdapterGetInfo(adapter, &info);
    if (length(info.vendor))
        snprintf(adapter_vendor, sizeof adapter_vendor, "%.*s", length(info.vendor), info.vendor.data);
    else if (info.backendType == WGPUBackendType_Metal)
        snprintf(adapter_vendor, sizeof adapter_vendor, "Apple");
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

// Makes the device and its queue on an adapter compatible with surface, if any, kept.
static void make_device(WGPUSurface compatible) {
    answer adapter = request_adapter(compatible);
    if (!(gpu.adapter = adapter.given)) cannot_go_on("no GPU adapter", adapter.why);
    answer device = request_device(gpu.adapter);
    if (!(gpu.device = device.given)) cannot_go_on("no GPU device", device.why);
    keep_adapter_info(gpu.adapter);
    gpu.queue = wgpuDeviceGetQueue(gpu.device);
    cog_gfx_upload_waiting();
}

// The screen's target's GPU texture and view, or none, and its size.
static void set_screen(WGPUTexture texture, WGPUTextureView view, cog_size size) {
    gpu.screen->gpu = texture;
    gpu.screen->view = view;
    __atomic_store_n(&gpu.screen->texture.size.w, size.w, __ATOMIC_RELAXED);
    __atomic_store_n(&gpu.screen->texture.size.h, size.h, __ATOMIC_RELAXED);
}

// Makes the screen's target, a texture resource whose GPU objects the frames give, in an unmanaged handle, and gives
// the screen format the format it is drawn through.
static void make_screen(void) {
    cog_gfx_format screen =
        gpu.view_format == WGPUTextureFormat_BGRA8UnormSrgb ? COG_GFX_FORMAT_BGRA8_SRGB : COG_GFX_FORMAT_RGBA8_SRGB;
    // Its handle's reference, and the device's, kept for good.
    gpu.screen = cog_gfx_object_new(COG_GFX_KIND_TEXTURE, nullptr, 0);
    gpu.screen->screen = true;
    gpu.screen->texture = (cog_gfx_texture_shape){.format = screen, .size = gpu.pixels(), .layers = 1, .mips = 1,
                                                  .samples = 1, .render_target = true};
    cog_resource res = cog_new_resource_id();
    gpu.screen->handle = res.id;
    gpu.screen_handle.id =
        cog_resource_put_part(res, &cog_gfx_texture_resource, gpu.screen, COG_RESOURCE_READY, "cog_run");
    __atomic_store_n(&screen_format, screen, __ATOMIC_RELEASE);
}

void cog_gfx_open_window(const cog_gfx_window *window) {
    make_instance();
    gpu.surface = make_surface(window);
    make_device(gpu.surface);
    WGPUTextureFormat format = pick_format(gpu.adapter);
    gpu.pixels = window->pixels;
    gpu.config = (WGPUSurfaceConfiguration){
        .device = gpu.device,
        .format = format,
        .usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc,
        .viewFormatCount = format == gpu.view_format ? 0 : 1,
        .viewFormats = &gpu.view_format,
        .alphaMode = WGPUCompositeAlphaMode_Opaque,
        .presentMode = WGPUPresentMode_Fifo,
    };
    make_screen();
}

// Makes the offscreen target at size, in place of the one before, if any: the handle stays.
static void make_offscreen_target(cog_size size) {
    if (gpu.screen->gpu) {
        wgpuTextureViewRelease(gpu.screen->view);
        wgpuTextureRelease(gpu.screen->gpu);
    }
    WGPUTexture texture = wgpuDeviceCreateTexture(
        gpu.device, &(WGPUTextureDescriptor){
                        .usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc |
                                 WGPUTextureUsage_TextureBinding,
                        .dimension = WGPUTextureDimension_2D,
                        .size = {(uint32_t)size.w, (uint32_t)size.h, 1},
                        .format = gpu.view_format,
                        .mipLevelCount = 1,
                        .sampleCount = 1,
                    });
    set_screen(texture, wgpuTextureCreateView(texture, nullptr), size);
}

void cog_gfx_open_offscreen(cog_size (*pixels)(void)) {
    make_instance();
    make_device(nullptr);
    gpu.view_format = WGPUTextureFormat_BGRA8UnormSrgb;
    gpu.pixels = pixels;
    make_screen();
    make_offscreen_target(pixels());
}

// ---- Frames

// Configures the surface at the window's size when it was outdated or no longer has it: false while the window has
// no area.
static bool fit_surface(void) {
    cog_size size = gpu.pixels();
    if (size.w <= 0 || size.h <= 0) return false;
    if (!gpu.reconfigure && (uint32_t)size.w == gpu.config.width && (uint32_t)size.h == gpu.config.height) return true;
    gpu.config.width = (uint32_t)size.w;
    gpu.config.height = (uint32_t)size.h;
    wgpuSurfaceConfigure(gpu.surface, &gpu.config);
    gpu.reconfigure = false;
    return true;
}

// Starts a frame drawing into target, whose texture is acquired, the textures following the screen made at its size
// first: the render callback runs until end_frame.
static cog_gfx_texture begin_frame(cog_gfx_texture target) {
    cog_gfx_follow_screen(cog_gfx_mip_size(&gpu.screen->texture, 0));
    gpu.encoder = wgpuDeviceCreateCommandEncoder(gpu.device, nullptr);
    rendering = true;
    return target;
}

// Holds plan's textures while its pass is encoded, or, if not hold, lets them go.
static void hold_textures(const cog_gfx_pass_plan *plan, bool hold) {
    for (int i = 0; i < 5; i++) {
        cog_gfx_object *objects[] = {plan->attached[i].texture, plan->attached[i].resolve};
        for (int j = 0; j < 2; j++) {
            if (!objects[j]) continue;
            if (hold)
                cog_gfx_object_hold(objects[j]);
            else
                cog_gfx_object_drop(objects[j]);
        }
    }
}

static void end_pass(void) {
    cog_gfx_draw_reset();
    gpu.in_pass = false;
    if (!gpu.pass) return;
    wgpuRenderPassEncoderEnd(gpu.pass);
    wgpuRenderPassEncoderRelease(gpu.pass);
    gpu.pass = nullptr;
    hold_textures(&gpu.plan, false);
    gpu.plan = (cog_gfx_pass_plan){};
}

static void map_copies(void);

// Ends the frame begin_frame started, with a pass the render left begun, submits its commands after the uniform memory
// its data bindings wrote and the mips of the layers written, maps its readbacks' copies, unless a test holds them, and
// lands the readbacks whose copies are mapped by now, or, if wait and it made copies, once the GPU has finished the
// frame. A frame whose device was lost meanwhile submits nothing and generates no mips: the layers written wait for the
// next frame, whose generation skips the textures the loss released.
static void end_frame(bool wait) {
    rendering = false;
    end_pass();
    bool submit = !device_is_lost();
    if (submit) {
        WGPUCommandBuffer commands = wgpuCommandEncoderFinish(gpu.encoder, nullptr);
        // Submitted at once, the mips of the layers written so far go before the frame's draws.
        cog_gfx_generate_written_mips();
        cog_gfx_uniforms_submit(gpu.queue, commands);
        wgpuCommandBufferRelease(commands);
    }
    wgpuCommandEncoderRelease(gpu.encoder);
    gpu.encoder = nullptr;
    if (!submit || cog_gfx_readbacks_held) return;
    wait &= gpu.copies != nullptr;
    map_copies();
    // What finished is let go too.
    wgpuDevicePoll(gpu.device, wait, nullptr);
}

// Takes a loss cog_test_lose_device asked for, and makes a lost device again: false then, so the frame renders
// nothing. Device loss's section.
static bool keep_device(void);

cog_gfx_texture cog_gfx_acquire_window(void) {
    if (!gpu.surface || !keep_device() || !fit_surface()) return (cog_gfx_texture){};
    cog_size size = {(int32_t)gpu.config.width, (int32_t)gpu.config.height};
    WGPUSurfaceTexture acquired = {};
    wgpuSurfaceGetCurrentTexture(gpu.surface, &acquired);
    cog_gfx_window_occluded = acquired.status == (WGPUSurfaceGetCurrentTextureStatus)WGPUSurfaceGetCurrentTextureStatus_Occluded;
    switch (acquired.status) {
    case WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal: break;
    case WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal: gpu.reconfigure = true; break;
    case WGPUSurfaceGetCurrentTextureStatus_Outdated:
    case WGPUSurfaceGetCurrentTextureStatus_Lost: gpu.reconfigure = true; [[fallthrough]];
    default:
        if (acquired.texture) wgpuTextureRelease(acquired.texture);
        return (cog_gfx_texture){};
    }
    WGPUTextureView view = wgpuTextureCreateView(acquired.texture, &(WGPUTextureViewDescriptor){
                                                                       .format = gpu.view_format,
                                                                       .dimension = WGPUTextureViewDimension_2D,
                                                                       .mipLevelCount = 1,
                                                                       .arrayLayerCount = 1,
                                                                       .aspect = WGPUTextureAspect_All,
                                                                   });
    set_screen(acquired.texture, view, size);
    return begin_frame(gpu.screen_handle);
}

cog_gfx_texture cog_gfx_acquire_offscreen(void) {
    if (!gpu.screen || !gpu.screen->gpu || !keep_device()) return (cog_gfx_texture){};
    cog_size size = gpu.pixels();
    if ((uint32_t)size.w != wgpuTextureGetWidth(gpu.screen->gpu) ||
        (uint32_t)size.h != wgpuTextureGetHeight(gpu.screen->gpu))
        make_offscreen_target(size);
    return begin_frame(gpu.screen_handle);
}

cog_size cog_gfx_target_size(void) {
    if (!rendering) return (cog_size){};
    WGPUTexture target = gpu.screen->gpu;
    return (cog_size){(int32_t)wgpuTextureGetWidth(target), (int32_t)wgpuTextureGetHeight(target)};
}

// A test's step that reads back waits for the GPU, so its readbacks land in the step that started them.
void cog_gfx_present_offscreen(void) {
    if (rendering) end_frame(true);
}

void cog_gfx_present_window(void) {
    if (!rendering) return;
    end_frame(false);
    if (!device_is_lost()) wgpuSurfacePresent(gpu.surface);
    wgpuTextureViewRelease(gpu.screen->view);
    wgpuTextureRelease(gpu.screen->gpu);
    set_screen(nullptr, nullptr, cog_gfx_mip_size(&gpu.screen->texture, 0));
}

// ---- Buffers, textures and samplers

bool cog_gfx_has_device(void) {
    return gpu.device;
}

bool cog_gfx_rendering(void) {
    return rendering;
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

// The device's first error since the scope was pushed: wgpu-native answers before popping returns.
typedef struct scope_answer {
    bool failed;
    char *why;
} scope_answer;

static void scope_popped(WGPUPopErrorScopeStatus status, WGPUErrorType type, WGPUStringView message, void *to, void *) {
    scope_answer *answer = to;
    if (answer->failed || status != WGPUPopErrorScopeStatus_Success || type == WGPUErrorType_NoError) return;
    answer->failed = true;
    snprintf(answer->why, cog_gfx_why_size, "%s error: %.*s", error_name(type), length(message), message.data);
}

// In place of the uncaptured error callback.
void cog_gfx_catch_errors(void) {
    wgpuDevicePushErrorScope(gpu.device, WGPUErrorFilter_Validation);
    wgpuDevicePushErrorScope(gpu.device, WGPUErrorFilter_OutOfMemory);
}

bool cog_gfx_caught(char why[cog_gfx_why_size]) {
    scope_answer answer = {.why = why};
    for (int i = 0; i < 2; i++)
        wgpuDevicePopErrorScope(gpu.device, (WGPUPopErrorScopeCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous,
                                                                            .callback = scope_popped,
                                                                            .userdata1 = &answer});
    return !answer.failed;
}

// Mapped at creation, a buffer's size is a multiple of 4.
static uint64_t buffer_size(const cog_gfx_object *object) {
    return (object->size + 3) & ~(uint64_t)3;
}

static void make_buffer(cog_gfx_object *object) {
    object->gpu = wgpuDeviceCreateBuffer(gpu.device, &(WGPUBufferDescriptor){
                                                         .usage = buffer_usage(object->usage),
                                                         .size = buffer_size(object),
                                                         .mappedAtCreation = object->data != nullptr,
                                                     });
    if (object->gpu) __atomic_add_fetch(&cog_gfx_gpu_buffers_made, 1, __ATOMIC_RELAXED);
}

static void unmake_buffer(WGPUBuffer buffer) {
    wgpuBufferRelease(buffer);
    __atomic_add_fetch(&cog_gfx_gpu_buffers_released, 1, __ATOMIC_RELAXED);
}

static void fill_buffer(cog_gfx_object *object) {
    if (!object->data) return;
    void *mapped = wgpuBufferGetMappedRange(object->gpu, 0, buffer_size(object));
    if (mapped) memcpy(mapped, object->data, object->size);
    wgpuBufferUnmap(object->gpu);
}

WGPUTextureDescriptor cog_gfx_texture_descriptor(const cog_gfx_texture_shape *shape) {
    WGPUTextureUsage usage = WGPUTextureUsage_TextureBinding;
    // A multisampled texture is neither copied nor written: its resolve texture is.
    if (shape->samples == 1) usage |= WGPUTextureUsage_CopyDst | WGPUTextureUsage_CopySrc;
    // Mips are generated by rendering each from the one above.
    if (shape->render_target || (shape->mips > 1 && cog_gfx_mips_generated(shape, nullptr, 0)))
        usage |= WGPUTextureUsage_RenderAttachment;
    if (shape->storage) usage |= WGPUTextureUsage_StorageBinding;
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

static void make_texture(cog_gfx_object *object) {
    WGPUTextureDescriptor desc = cog_gfx_texture_descriptor(&object->texture);
    object->gpu = wgpuDeviceCreateTexture(gpu.device, &desc);
}

static WGPUTextureView make_view(const cog_gfx_object *object) {
    WGPUTextureViewDescriptor view = cog_gfx_texture_view_descriptor(&object->texture);
    return wgpuTextureCreateView(object->gpu, &view);
}

// Writes data, rows of blocks of the texture's format tightly packed, into a region of size of mip of texture,
// starting at origin, its z the first layer or slice, and over layers of them.
static void write_region(const cog_gfx_object *texture, uint32_t mip, WGPUOrigin3D origin, cog_size size,
                         uint32_t layers, const void *data, size_t bytes) {
    cog_gfx_format_layout layout = cog_gfx_format_layout_of(texture->texture.format);
    cog_size blocks = cog_gfx_blocks(layout, size);
    wgpuQueueWriteTexture(gpu.queue,
                          &(WGPUTexelCopyTextureInfo){.texture = texture->gpu,
                                                      .mipLevel = mip,
                                                      .origin = origin,
                                                      .aspect = WGPUTextureAspect_All},
                          data, bytes,
                          &(WGPUTexelCopyBufferLayout){.bytesPerRow = (uint32_t)blocks.w * layout.block_bytes,
                                                       .rowsPerImage = (uint32_t)blocks.h},
                          &(WGPUExtent3D){(uint32_t)size.w, (uint32_t)size.h, layers});
}

// Makes object's view, and writes its data into mip 0 of every layer.
static void fill_texture(cog_gfx_object *object) {
    object->view = make_view(object);
    if (!object->data) return;
    write_region(object, 0, (WGPUOrigin3D){}, cog_gfx_mip_size(&object->texture, 0),
                 cog_gfx_mip_layers(&object->texture, 0), object->data, object->size);
}

// Whether the device makes textures in object's format, with why if not.
static bool format_made(const cog_gfx_object *object, char why[cog_gfx_why_size]) {
    cog_gfx_format format = object->texture.format;
    if (cog_gfx_is_format_supported(format)) return true;
    snprintf(why, cog_gfx_why_size, "the device lacks %s, which %s needs", feature_name(feature_of(format)),
             cog_gfx_format_name(format));
    return false;
}

static void make_sampler(cog_gfx_object *object) {
    const cog_gfx_sampler_desc *desc = &object->sampler;
    WGPUAddressMode address = address_mode(desc->address);
    // WebGPU clamps it to what the device supports, at most 16 everywhere, but takes only 16 bits of it.
    uint16_t anisotropy = desc->anisotropy > 16 ? 16 : desc->anisotropy ? (uint16_t)desc->anisotropy : 1;
    object->gpu = wgpuDeviceCreateSampler(gpu.device, &(WGPUSamplerDescriptor){
                                                          .addressModeU = address,
                                                          .addressModeV = address,
                                                          .addressModeW = address,
                                                          .magFilter = filter_mode(desc->filter),
                                                          .minFilter = filter_mode(desc->filter),
                                                          .mipmapFilter = desc->mip_filter == COG_GFX_FILTER_NEAREST
                                                                              ? WGPUMipmapFilterMode_Nearest
                                                                              : WGPUMipmapFilterMode_Linear,
                                                          .lodMaxClamp = 32,
                                                          .compare = compare_function(desc->compare),
                                                          .maxAnisotropy = anisotropy,
                                                      });
}

bool cog_gfx_make(cog_gfx_object *object, char why[cog_gfx_why_size]) {
    if (object->kind == COG_GFX_KIND_TEXTURE && !format_made(object, why)) return false;
    cog_gfx_catch_errors();
    switch (object->kind) {
    case COG_GFX_KIND_BUFFER: make_buffer(object); break;
    case COG_GFX_KIND_TEXTURE: make_texture(object); break;
    case COG_GFX_KIND_SAMPLER: make_sampler(object); break;
    }
    if (!cog_gfx_caught(why)) {
        cog_gfx_unmake(object);
        return false;
    }
    if (!object->gpu) {
        snprintf(why, cog_gfx_why_size, "the device made none");
        return false;
    }
    // Filled once the device took it, since an object it refused cannot be.
    if (object->kind == COG_GFX_KIND_BUFFER) fill_buffer(object);
    if (object->kind == COG_GFX_KIND_TEXTURE) fill_texture(object);
    return true;
}

void cog_gfx_unmake(cog_gfx_object *object) {
    // The device's own, as a game destroying the target it was given cannot take it away.
    if (object->screen) return;
    if (object->gpu) cog_gfx_bind_groups_forget(object);
    if (object->view) wgpuTextureViewRelease(object->view);
    if (object->gpu) {
        switch (object->kind) {
        case COG_GFX_KIND_BUFFER: unmake_buffer(object->gpu); break;
        case COG_GFX_KIND_TEXTURE: wgpuTextureRelease(object->gpu); break;
        case COG_GFX_KIND_SAMPLER: wgpuSamplerRelease(object->gpu); break;
        }
    }
    object->gpu = object->view = nullptr;
}

bool cog_gfx_write_texture(const cog_gfx_write *write, char why[cog_gfx_why_size]) {
    cog_gfx_catch_errors();
    write_region(write->object, write->mip, (WGPUOrigin3D){(uint32_t)write->x, (uint32_t)write->y, write->layer},
                 write->size, 1, write->data, write->bytes);
    return cog_gfx_caught(why);
}

bool cog_gfx_write_buffer(const cog_gfx_write *write, char why[cog_gfx_why_size]) {
    cog_gfx_catch_errors();
    wgpuQueueWriteBuffer(gpu.queue, write->object->gpu, write->offset, write->data, write->bytes);
    return cog_gfx_caught(why);
}

bool cog_gfx_grow_texture(cog_gfx_object *texture, char why[cog_gfx_why_size]) {
    if (texture->texture.type != COG_GFX_TEXTURE_2D_ARRAY) return true;
    WGPUTexture old = texture->gpu;
    uint32_t had = wgpuTextureGetDepthOrArrayLayers(old);
    if (cog_gfx_mip_layers(&texture->texture, 0) <= had) return true;
    cog_gfx_catch_errors();
    make_texture(texture);
    WGPUTexture grown = texture->gpu;
    // Its own commands, submitted at once, so the copy lands before the writes queued after it.
    WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(gpu.device, nullptr);
    uint32_t width = wgpuTextureGetWidth(old), height = wgpuTextureGetHeight(old);
    for (uint32_t level = 0, levels = wgpuTextureGetMipLevelCount(old); level < levels; level++) {
        WGPUExtent3D size = {width >> level ? width >> level : 1, height >> level ? height >> level : 1, had};
        wgpuCommandEncoderCopyTextureToTexture(
            encoder, &(WGPUTexelCopyTextureInfo){.texture = old, .mipLevel = level, .aspect = WGPUTextureAspect_All},
            &(WGPUTexelCopyTextureInfo){.texture = grown, .mipLevel = level, .aspect = WGPUTextureAspect_All}, &size);
    }
    WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder, nullptr);
    wgpuQueueSubmit(gpu.queue, 1, &commands);
    wgpuCommandBufferRelease(commands);
    wgpuCommandEncoderRelease(encoder);
    if (!cog_gfx_caught(why)) {
        if (grown) wgpuTextureRelease(grown);
        texture->gpu = old;
        return false;
    }
    // Released, the old texture and its view go once the commands using them have finished.
    cog_gfx_bind_groups_forget(texture);
    wgpuTextureViewRelease(texture->view);
    wgpuTextureRelease(old);
    texture->view = make_view(texture);
    return true;
}

// ---- Passes

bool cog_gfx_may_draw(const char *call) {
    if (!rendering) cog_fail_at_call(call, "valid only inside the render callback");
    return rendering;
}

bool cog_gfx_in_pass(void) {
    return gpu.in_pass;
}

WGPURenderPassEncoder cog_gfx_pass_begun(void) {
    return gpu.pass;
}

cog_gfx_targets cog_gfx_pass_targets(void) {
    return gpu.plan.targets;
}

cog_size cog_gfx_pass_size(void) {
    return gpu.plan.size;
}

bool cog_gfx_pass_renders_into(const cog_gfx_object *texture) {
    if (!texture) return false;
    for (int i = 0; i < 5; i++)
        if (gpu.plan.attached[i].texture == texture || gpu.plan.attached[i].resolve == texture) return true;
    return false;
}

// The views a pass begun draws through, released once it holds them.
static struct {
    WGPUTextureView views[9];
    uint32_t count;
} viewed;

// A view of texture's one mip and one layer, or a 3D texture's mip, in its format, for a pass to draw through: the
// render callback's target's in the screen format, which a surface of a plain format is drawn through.
static WGPUTextureView view_of(const cog_gfx_object *texture, uint32_t mip, uint32_t layer) {
    bool slices = texture->texture.type == COG_GFX_TEXTURE_3D;
    WGPUTextureViewDescriptor desc = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
    desc.format = cog_gfx_texture_format(texture->texture.format);
    desc.dimension = slices ? WGPUTextureViewDimension_3D : WGPUTextureViewDimension_2D;
    desc.baseMipLevel = mip;
    desc.mipLevelCount = 1;
    desc.baseArrayLayer = slices ? 0 : layer;
    desc.arrayLayerCount = 1;
    return viewed.views[viewed.count++] = wgpuTextureCreateView(texture->gpu, &desc);
}

// The colour attachment at, drawing into its mip and layer, or resolving into them.
static WGPURenderPassColorAttachment color_attachment(const cog_gfx_attached *at) {
    bool resolved = at->resolve != nullptr;
    WGPUTextureView view = view_of(at->texture, resolved ? 0 : at->mip, resolved ? 0 : at->layer);
    bool slices = !resolved && at->texture->texture.type == COG_GFX_TEXTURE_3D;
    return (WGPURenderPassColorAttachment){
        .view = view,
        .depthSlice = slices ? at->layer : WGPU_DEPTH_SLICE_UNDEFINED,
        .resolveTarget = resolved ? view_of(at->resolve, at->mip, at->layer) : nullptr,
        .loadOp = at->keep ? WGPULoadOp_Load : WGPULoadOp_Clear,
        .storeOp = WGPUStoreOp_Store,
        .clearValue = {at->clear.x, at->clear.y, at->clear.z, at->clear.w},
    };
}

// The depth attachment at, its stencil cleared to 0 or kept where its format has one.
static WGPURenderPassDepthStencilAttachment depth_attachment(const cog_gfx_attached *at) {
    WGPULoadOp load = at->keep ? WGPULoadOp_Load : WGPULoadOp_Clear;
    bool stencil = at->texture->texture.format == COG_GFX_FORMAT_DEPTH24_STENCIL8;
    return (WGPURenderPassDepthStencilAttachment){
        .view = view_of(at->texture, at->mip, at->layer),
        .depthLoadOp = load,
        .depthStoreOp = WGPUStoreOp_Store,
        .depthClearValue = at->clear.x,
        .stencilLoadOp = stencil ? load : WGPULoadOp_Undefined,
        .stencilStoreOp = stencil ? WGPUStoreOp_Store : WGPUStoreOp_Undefined,
    };
}

void cog_gfx_pass_begin(const cog_gfx_pass *pass) {
    static const char call[] = "cog_gfx_pass_begin";
    if (!cog_gfx_may_draw(call)) return;
    if (gpu.in_pass) {
        cog_fail_at_call(call, "a pass is begun already: end it first");
        return;
    }
    // Refused or not ready, it is begun still, drawing nothing until it ends.
    gpu.in_pass = true;
    cog_gfx_pass_plan plan;
    if (!cog_gfx_pass_check(pass, &plan, call)) return;
    WGPURenderPassColorAttachment colors[4];
    size_t count = 0;
    for (size_t i = 0; i < 4; i++) {
        const cog_gfx_attached *at = &plan.attached[i];
        colors[i] = at->texture ? color_attachment(at)
                                : (WGPURenderPassColorAttachment){.depthSlice = WGPU_DEPTH_SLICE_UNDEFINED};
        if (at->texture) count = i + 1;
    }
    const cog_gfx_attached *depth = &plan.attached[cog_gfx_depth_attached];
    WGPURenderPassDepthStencilAttachment depth_stencil;
    if (depth->texture) depth_stencil = depth_attachment(depth);
    hold_textures(&plan, true);
    gpu.plan = plan;
    gpu.pass = wgpuCommandEncoderBeginRenderPass(
        gpu.encoder, &(WGPURenderPassDescriptor){.colorAttachmentCount = count,
                                                 .colorAttachments = colors,
                                                 .depthStencilAttachment = depth->texture ? &depth_stencil : nullptr});
    // The pass holds its views from here.
    for (uint32_t i = 0; i < viewed.count; i++) wgpuTextureViewRelease(viewed.views[i]);
    viewed.count = 0;
}

void cog_gfx_pass_end(void) {
    static const char call[] = "cog_gfx_pass_end";
    if (!cog_gfx_may_draw(call)) return;
    if (!gpu.in_pass) {
        cog_fail_at_call(call, "no pass is begun");
        return;
    }
    end_pass();
}

// ---- Readback

// A texture's region or a buffer's range the frame's commands copy into a staging buffer, rows padded as copies need,
// until the buffer is mapped and the region's rows land in its readback, tightly packed.
typedef struct copy {
    cog_gfx_readback_object *readback;
    const char *call; // the call that started it, for its failure
    WGPUBuffer buffer;
    size_t bytes;            // the staging buffer's
    size_t padded_row_bytes; // its rows'
    size_t row_bytes, rows;  // the region's
    size_t first;            // its first byte in the staging buffer
    struct copy *next;       // the frame's next, until mapped
} copy;

// Copies' rows are padded to a multiple of this.
constexpr uint32_t row_alignment = 256;

// The staging buffers held now: from the read to the end of its copy.
static uint32_t staging_buffers;

uint32_t cog_gfx_staging_buffer_count(void) {
    return staging_buffers;
}

static void mapped(WGPUMapAsyncStatus status, WGPUStringView message, void *to, void *) {
    copy *c = to;
    cog_bytes data = {};
    const uint8_t *rows =
        status == WGPUMapAsyncStatus_Success ? wgpuBufferGetConstMappedRange(c->buffer, 0, c->bytes) : nullptr;
    if (rows) {
        size_t size = c->row_bytes * c->rows;
        uint8_t *packed = cog_alloc(size);
        for (size_t y = 0; y < c->rows; y++)
            memcpy(packed + y * c->row_bytes, rows + c->first + y * c->padded_row_bytes, c->row_bytes);
        data = (cog_bytes){packed, size};
        wgpuBufferUnmap(c->buffer);
    } else if (!gpu.ending && !device_is_lost()) {
        cog_fail_later("%s: the copy could not be read: %.*s", c->call, length(message), message.data);
    }
    wgpuBufferRelease(c->buffer);
    staging_buffers--;
    cog_gfx_readback_land(c->readback, data);
    cog_free(c);
}

static void map_copies(void) {
    for (copy *c = gpu.copies, *next; c; c = next) {
        next = c->next;
        wgpuBufferMapAsync(c->buffer, WGPUMapMode_Read, 0, c->bytes,
                           (WGPUBufferMapCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous,
                                                       .callback = mapped,
                                                       .userdata1 = c});
    }
    gpu.copies = nullptr;
}

// Whether a read may start: in the render callback, outside passes. Fails call if not.
static bool may_read(const char *call) {
    if (!cog_gfx_may_draw(call)) return false;
    if (!gpu.in_pass) return true;
    cog_fail_at_call(call, "valid only outside passes: end the pass first");
    return false;
}

// A copy of the frame's, as planned, into a new staging buffer of its bytes, which the frame's commands are to fill,
// and its readback, in a new handle given in readback.
static copy *start_copy(const copy *planned, cog_gfx_readback *readback) {
    copy *c = cog_alloc(sizeof *c);
    *c = *planned;
    c->next = gpu.copies;
    c->buffer = wgpuDeviceCreateBuffer(gpu.device, &(WGPUBufferDescriptor){
                                                       .usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst,
                                                       .size = c->bytes,
                                                   });
    staging_buffers++;
    gpu.copies = c;
    c->readback = cog_gfx_readback_start(readback);
    return c;
}

cog_gfx_readback cog_gfx_read_texture(cog_gfx_texture handle, const cog_gfx_texture_region *region) {
    static const char call[] = "cog_gfx_read_texture";
    if (!handle.id || !may_read(call)) return (cog_gfx_readback){};
    cog_resource_state state;
    const cog_gfx_object *texture = cog_resource_object(handle.id, &cog_gfx_texture_resource, call, &state, nullptr);
    if (!texture) return (cog_gfx_readback){};
    // Refused by its shape, known from its create, whether it is ready yet or not.
    cog_gfx_read_plan plan;
    char why[256];
    if (!cog_gfx_read_resolve(&texture->texture, region, &plan, why, sizeof why)) {
        cog_fail_at_call(call, "%s", why);
        return (cog_gfx_readback){};
    }
    if (state != COG_RESOURCE_READY || !texture->gpu) return (cog_gfx_readback){};
    cog_gfx_texture_region r = plan.region, copied = plan.copied;
    size_t copied_row_bytes = (size_t)copied.size.w * plan.pixel_bytes;
    size_t padded_row_bytes = (copied_row_bytes + row_alignment - 1) / row_alignment * row_alignment;
    copy planned = {
        .call = call,
        .bytes = padded_row_bytes * (size_t)copied.size.h,
        .padded_row_bytes = padded_row_bytes,
        .row_bytes = (size_t)r.size.w * plan.pixel_bytes,
        .rows = (size_t)r.size.h,
        .first = (size_t)(r.y - copied.y) * padded_row_bytes + (size_t)(r.x - copied.x) * plan.pixel_bytes,
    };
    cog_gfx_readback readback;
    copy *c = start_copy(&planned, &readback);
    // DEPTH32F, the one depth format read, has its depth alone, which All copies.
    wgpuCommandEncoderCopyTextureToBuffer(
        gpu.encoder,
        &(WGPUTexelCopyTextureInfo){.texture = texture->gpu,
                                    .mipLevel = copied.mip,
                                    .origin = {(uint32_t)copied.x, (uint32_t)copied.y, copied.layer},
                                    .aspect = WGPUTextureAspect_All},
        &(WGPUTexelCopyBufferInfo){.layout = {.bytesPerRow = (uint32_t)padded_row_bytes,
                                              .rowsPerImage = (uint32_t)copied.size.h},
                                   .buffer = c->buffer},
        &(WGPUExtent3D){(uint32_t)copied.size.w, (uint32_t)copied.size.h, 1});
    return readback;
}

cog_gfx_readback cog_gfx_read_buffer(cog_gfx_buffer handle, uint64_t offset, uint64_t size) {
    static const char call[] = "cog_gfx_read_buffer";
    if (!handle.id || !may_read(call)) return (cog_gfx_readback){};
    if (offset % 4 || size % 4 || !size) {
        cog_fail_at_call(call,
                         "a range of %" PRIu64 " bytes at %" PRIu64 ": both must be multiples of 4, the size above 0",
                         size, offset);
        return (cog_gfx_readback){};
    }
    cog_resource_state state;
    const cog_gfx_object *buffer = cog_resource_object(handle.id, &cog_gfx_buffer_resource, call, &state, nullptr);
    if (!buffer) return (cog_gfx_readback){};
    if (offset > buffer->size || size > buffer->size - offset) {
        cog_fail_at_call(call, "a range of %" PRIu64 " bytes at %" PRIu64 " runs past the buffer's %zu", size, offset,
                         buffer->size);
        return (cog_gfx_readback){};
    }
    if (state != COG_RESOURCE_READY || !buffer->gpu) return (cog_gfx_readback){};
    // One row, the range.
    copy planned = {.call = call, .bytes = size, .padded_row_bytes = size, .row_bytes = size, .rows = 1};
    cog_gfx_readback readback;
    copy *c = start_copy(&planned, &readback);
    wgpuCommandEncoderCopyBufferToBuffer(gpu.encoder, buffer->gpu, offset, c->buffer, 0, size);
    return readback;
}

// ---- Device loss

// Destroys the device, and waits for the GPU to be done with it: the maps of its readbacks' copies end, failing
// silently, and the loss callback is called, as wgpu-native calls them once a destroyed device's queue is done with.
// Destroying a device lost already changes nothing.
static void end_device(void) {
    gpu.ending = true;
    wgpuDeviceDestroy(gpu.device);
    wgpuDevicePoll(gpu.device, true, nullptr);
    gpu.ending = false;
}

// Lands the readbacks whose copies a test held back FAILED.
static void abandon_copies(void) {
    for (copy *c = gpu.copies, *next; c; c = next) {
        next = c->next;
        wgpuBufferRelease(c->buffer);
        staging_buffers--;
        cog_gfx_readback_land(c->readback, (cog_bytes){});
        cog_free(c);
    }
    gpu.copies = nullptr;
}

// Makes the device, ended, again, from its adapter or, if that refuses, from a new one, configures the surface for it
// at the next acquire, or makes the offscreen target on it, then loses what the old device held and lets it go. The
// surface is unconfigured first, ending its swapchain while the device that made it is still held: left to the new
// device's configure, after the old device is let go, that end crashes NVIDIA's Vulkan driver.
// If no device can be made, the engine cannot go on.
static void replace_device(void) {
    WGPUDevice old = gpu.device;
    WGPUQueue old_queue = gpu.queue;
    __atomic_store_n(&gpu.lost, false, __ATOMIC_RELEASE);
    abandon_copies();
    if (gpu.surface) wgpuSurfaceUnconfigure(gpu.surface);
    answer device = request_device(gpu.adapter);
    if (!device.given) {
        wgpuAdapterRelease(gpu.adapter);
        answer adapter = request_adapter(gpu.surface);
        device = adapter;
        if ((gpu.adapter = adapter.given)) device = request_device(gpu.adapter);
    }
    if (!(gpu.device = device.given)) cannot_go_on("the lost GPU device cannot be made again", device.why);
    gpu.queue = wgpuDeviceGetQueue(gpu.device);
    gpu.config.device = gpu.device;
    gpu.reconfigure = true;
    if (!gpu.surface) make_offscreen_target(gpu.pixels());
    cog_gfx_bind_groups_forget_all();
    cog_gfx_uniforms_lose();
    cog_gfx_mips_lose();
    cog_gfx_lose_made();
    wgpuQueueRelease(old_queue);
    wgpuDeviceRelease(old);
}

static bool keep_device(void) {
    // Destroyed, the device's loss callback reports it as it reports a real loss.
    bool asked = cog_gfx_loss_asked();
    if (asked) end_device();
    if (!device_is_lost()) return true;
    // A real loss's device ends too, so its copies' maps end.
    if (!asked) end_device();
    replace_device();
    return false;
}
