// gfx's device natively: wgpu-native's instance, adapter and device, the window's surface or a test's offscreen target,
// each frame's target and commands, the error scopes the GPU objects of buffers, textures and samplers are made in
// (gpu_objects.c), textures' growth by layers, passes, readbacks' copies, and the device made again after a loss
// (api.md, Handles and formats, Buffers, Textures, Samplers, Atlases, Passes, Readback; architecture.md, Graphics, Main
// loop, Window, Resources and Errors).
// All of it is the main thread's, but the screen format and vsync, which any thread reads and asks for.

#include "gfx/builtin/gfx.h"
#include "gfx/builtin/gpu.h"
#include "cog.h"
#include "wgpu.h"
#include "core/api.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

const char *cog_gfx_device_failure, *cog_gfx_surface_failure;
bool cog_gfx_window_occluded, cog_gfx_without_compression, cog_gfx_readbacks_held, cog_gfx_only_vsync_offered;

static struct {
    WGPUInstance instance;
    WGPUAdapter adapter; // the device's, kept to make it again after a loss
    WGPUDevice device;
    WGPUQueue queue;
    WGPUSurface surface;             // NULL offscreen
    WGPUSurfaceConfiguration config; // its size 0 until configured
    WGPUTextureFormat view_format;   // the sRGB format the target is drawn through
    bool reconfigure;                // the surface reported outdated
    WGPUPresentMode unsynced_mode;   // the one without vsync: FIFO, vsync's own, where it offers no other
    cog_size (*pixels)(void);
    // The window's target or the offscreen one, a texture resource of the screen's size in its handle: the window's
    // GPU texture and view are the frame's, NULL between frames, an unseen frame's too; the offscreen ones are kept
    // until it is resized.
    cog_gfx_object *screen;
    cog_gfx_texture screen_handle;
    WGPUSurfaceTexture held_texture; // the surface's answer for the next acquire: status 0, none of WebGPU's, if none
    bool unseen;                // the frame draws offscreen for a readback, the window showing nothing of it
    bool lost;                  // the device was lost, atomically: made again at the next acquire
    bool ending;                // the device is being destroyed: its copies' maps fail silently
} gpu;

// The adapter's vendor and name, written once as the device is made, then published by adapter_known, an atomic, for
// any thread to read.
static char adapter_vendor[64], adapter_name[128];
static bool adapter_known;

// A cog_gfx_format, which updates read.
static uint32_t screen_format;

// The formats a texture can be made in, a bit for each cog_gfx_format, set once the device is made, atomically.
static uint64_t supported_formats;

// Vsync as asked and as the surface was last configured, atomics: held off, not on, so that both start on.
static bool vsync_asked_off, vsync_is_off;

void gfx_set_vsync(bool on) {
#if defined(__ANDROID__) || TARGET_OS_IOS
    (void)on; // the system's ticks pace a phone's frames
#else
    __atomic_store_n(&vsync_asked_off, !on, __ATOMIC_RELAXED);
#endif
}

bool gfx_is_vsync_on(void) {
    return !__atomic_load_n(&vsync_is_off, __ATOMIC_RELAXED);
}

cog_gfx_format gfx_get_screen_format(void) {
    return (cog_gfx_format)__atomic_load_n(&screen_format, __ATOMIC_ACQUIRE);
}

WGPUDevice cog_gfx_device(void) {
    return gpu.device;
}

WGPUQueue cog_gfx_queue(void) {
    return gpu.queue;
}

// A string view's length, for "%.*s".
static int length(WGPUStringView text) {
    if (!text.data) return 0;
    return (int)(text.length == WGPU_STRLEN ? strlen(text.data) : text.length);
}

[[noreturn]] static void cannot_go_on(const char *what, const char *why) {
    core_api->fail_engine("cog_run: %s: %s", what, why);
}

static void uncaptured_error(WGPUDevice const *, WGPUErrorType type, WGPUStringView message, void *, void *) {
    core_api->fail_later("the GPU device: %s error: %.*s", cog_gfx_error_name(type), length(message), message.data);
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
    WGPUSurfaceSourceAndroidNativeWindow android = {.chain.sType = WGPUSType_SurfaceSourceAndroidNativeWindow,
                                                    .window = window->android_window};
    const WGPUChainedStruct *source = window->metal_layer       ? &metal.chain
                                      : window->xlib_display    ? &xlib.chain
                                      : window->wayland_display ? &wayland.chain
                                      : window->hwnd            ? &hwnd.chain
                                      : window->android_window  ? &android.chain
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

// Keeps the formats the device makes textures in: every uncompressed one, and the compressed ones whose features it
// has.
static void keep_supported_formats(WGPUDevice device) {
    uint64_t formats = 0;
    for (cog_gfx_format format = COG_GFX_FORMAT_R8; format <= cog_gfx_last_format; format++) {
        WGPUFeatureName feature = cog_gfx_format_feature(format);
        if (!feature || wgpuDeviceHasFeature(device, feature)) formats |= (uint64_t)1 << format;
    }
    __atomic_store_n(&supported_formats, formats, __ATOMIC_RELEASE);
}

bool gfx_is_format_supported(cog_gfx_format format) {
    return format <= cog_gfx_last_format &&
       __atomic_load_n(&supported_formats, __ATOMIC_ACQUIRE) & ((uint64_t)1 << format);
}

// Whether the device makes indirect buffers, asked as it is made. The main thread's.
static bool indirect_buffers;

// Keeps whether the device just made makes a buffer of INDIRECT usage, by making one inside the error scopes:
// wgpu-native refuses it where the adapter lacks the INDIRECT_EXECUTION downlevel flag, which its webgpu.h and wgpu.h
// give no way to ask.
static void keep_indirect_buffers(void) {
    cog_gfx_catch_errors();
    wgpuBufferRelease(
        wgpuDeviceCreateBuffer(gpu.device, &(WGPUBufferDescriptor){.usage = WGPUBufferUsage_Indirect, .size = 16}));
    char why[cog_gfx_why_size];
    indirect_buffers = cog_gfx_caught(why);
}

bool cog_gfx_makes_indirect_buffers(void) {
    return indirect_buffers;
}

// The device's loss, called once: counted unless the instance's end cancelled its callback, or its creation failed.
static void device_lost(WGPUDevice const *, WGPUDeviceLostReason reason, WGPUStringView, void *, void *) {
    if (reason == WGPUDeviceLostReason_CallbackCancelled || reason == WGPUDeviceLostReason_FailedCreation) return;
    __atomic_store_n(&gpu.lost, true, __ATOMIC_RELEASE);
}

static bool device_is_lost(void) {
    return __atomic_load_n(&gpu.lost, __ATOMIC_ACQUIRE);
}

bool cog_gfx_device_lost(void) {
    return gpu.ending || device_is_lost();
}

// WebGPU's default limits, as a browser's device has them, each held to the adapter's own. Asked for none, wgpu-native
// gives an adapter missing any of them its downlevel limits instead, as the iOS Simulator's, with 15 inter-stage
// variables of 16, would get 4 storage buffers a stage of its 31.
static WGPULimits default_limits(WGPUAdapter adapter) {
    WGPULimits has = WGPU_LIMITS_INIT, limits = WGPU_LIMITS_INIT;
    wgpuAdapterGetLimits(adapter, &has);
#define AT_MOST(limit, value) limits.limit = has.limit < (value) ? has.limit : (value)
#define AT_LEAST(limit, value) limits.limit = has.limit > (value) ? has.limit : (value)
    AT_MOST(maxTextureDimension1D, 8192);
    AT_MOST(maxTextureDimension2D, 8192);
    AT_MOST(maxTextureDimension3D, 2048);
    AT_MOST(maxTextureArrayLayers, 256);
    AT_MOST(maxBindGroups, 4);
    AT_MOST(maxBindingsPerBindGroup, 1000);
    AT_MOST(maxDynamicUniformBuffersPerPipelineLayout, 8);
    AT_MOST(maxDynamicStorageBuffersPerPipelineLayout, 4);
    AT_MOST(maxSampledTexturesPerShaderStage, 16);
    AT_MOST(maxSamplersPerShaderStage, 16);
    AT_MOST(maxStorageBuffersPerShaderStage, 8);
    AT_MOST(maxStorageTexturesPerShaderStage, 4);
    AT_MOST(maxUniformBuffersPerShaderStage, 12);
    AT_MOST(maxUniformBufferBindingSize, 64 << 10);
    AT_MOST(maxStorageBufferBindingSize, 128 << 20);
    AT_LEAST(minUniformBufferOffsetAlignment, 256);
    AT_LEAST(minStorageBufferOffsetAlignment, 256);
    AT_MOST(maxVertexBuffers, 8);
    AT_MOST(maxBufferSize, 256 << 20);
    AT_MOST(maxVertexAttributes, 16);
    AT_MOST(maxVertexBufferArrayStride, 2048);
    AT_MOST(maxInterStageShaderVariables, 16);
    AT_MOST(maxColorAttachments, 8);
    AT_MOST(maxColorAttachmentBytesPerSample, 32);
    AT_MOST(maxComputeWorkgroupStorageSize, 16384);
    AT_MOST(maxComputeInvocationsPerWorkgroup, 256);
    AT_MOST(maxComputeWorkgroupSizeX, 256);
    AT_MOST(maxComputeWorkgroupSizeY, 256);
    AT_MOST(maxComputeWorkgroupSizeZ, 64);
    AT_MOST(maxComputeWorkgroupsPerDimension, 65535);
#undef AT_MOST
#undef AT_LEAST
    return limits;
}

// The device, with WebGPU's default limits as the adapter has them, and each of these features the adapter has:
// float32-filterable, so 32-bit float textures can be bound to the filterable bindings reflection gives every f32
// texture; bgra8unorm-storage, for BGRA8 storage textures; the texture compressions, unless a test asks for none; and
// with profiling on, which a metric gfx always names tells, timestamps, for cog.gpu. Given, or refused with why.
static answer request_device(WGPUAdapter adapter) {
    static cog_kept_metric draws = {"cog.gfx.draws", COG_METRIC_COUNT, false};
    answer device = unanswered;
    if (cog_gfx_device_failure) {
        snprintf(device.why, sizeof device.why, "%s", cog_gfx_device_failure);
        return device;
    }
    static const WGPUFeatureName wanted[] = {WGPUFeatureName_Float32Filterable, WGPUFeatureName_BGRA8UnormStorage, WGPUFeatureName_RG11B10UfloatRenderable};
    static const WGPUFeatureName compressions[] = {WGPUFeatureName_TextureCompressionBC,
                                                   WGPUFeatureName_TextureCompressionASTC};
    WGPUFeatureName features[3 + 2 + 1];
    size_t count = 0;
    for (size_t i = 0; i < 3; i++)
        if (wgpuAdapterHasFeature(adapter, wanted[i])) features[count++] = wanted[i];
    for (size_t i = 0; i < 2 && !cog_gfx_without_compression; i++)
        if (wgpuAdapterHasFeature(adapter, compressions[i])) features[count++] = compressions[i];
    if (is_metric_on(&draws) && wgpuAdapterHasFeature(adapter, WGPUFeatureName_TimestampQuery))
        features[count++] = WGPUFeatureName_TimestampQuery;
    WGPULimits limits = default_limits(adapter);
    WGPUDeviceDescriptor desc = {
        .requiredFeatureCount = count,
        .requiredFeatures = features,
        .requiredLimits = &limits,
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

// The mode a surface presents in with vsync off: Immediate, else Mailbox, whose newest frame waits for the display while
// the loop does not, else FIFO, vsync's own, which every surface offers.
static WGPUPresentMode pick_unsynced_mode(const WGPUSurfaceCapabilities *caps) {
    WGPUPresentMode picked = WGPUPresentMode_Fifo;
    for (size_t i = 0; i < caps->presentModeCount && picked != WGPUPresentMode_Immediate; i++)
        if (caps->presentModes[i] == WGPUPresentMode_Immediate || caps->presentModes[i] == WGPUPresentMode_Mailbox)
            picked = caps->presentModes[i];
    return picked;
}

// The surface's format: BGRA8_SRGB, else RGBA8_SRGB, else the first plain one with an sRGB variant to view it
// through. Sets the format the target is drawn through, the mode it presents in with vsync off, and the alpha mode:
// opaque where the surface offers it, else the first it offers, as Android's Vulkan surfaces offer inherit alone.
static WGPUTextureFormat pick_format(WGPUAdapter adapter, WGPUCompositeAlphaMode *alpha_mode) {
    WGPUSurfaceCapabilities caps = {};
    wgpuSurfaceGetCapabilities(gpu.surface, adapter, &caps);
    *alpha_mode = WGPUCompositeAlphaMode_Opaque;
    bool opaque_offered = false;
    for (size_t i = 0; i < caps.alphaModeCount; i++)
        opaque_offered |= caps.alphaModes[i] == WGPUCompositeAlphaMode_Opaque;
    if (!opaque_offered && caps.alphaModeCount) *alpha_mode = caps.alphaModes[0];
    WGPUTextureFormat picked = offers(&caps, WGPUTextureFormat_BGRA8UnormSrgb)   ? WGPUTextureFormat_BGRA8UnormSrgb
                               : offers(&caps, WGPUTextureFormat_RGBA8UnormSrgb) ? WGPUTextureFormat_RGBA8UnormSrgb
                                                                                 : WGPUTextureFormat_Undefined;
    gpu.unsynced_mode = pick_unsynced_mode(&caps);
    gpu.view_format = picked;
    for (size_t i = 0; !picked && i < caps.formatCount; i++)
        if ((gpu.view_format = srgb_variant(caps.formats[i]))) picked = caps.formats[i];
    wgpuSurfaceCapabilitiesFreeMembers(caps);
    if (!picked) cannot_go_on("the window's surface cannot be made", "it offers no sRGB format, nor one to view as sRGB");
    return picked;
}

static void make_instance(void) {
#if defined(__ANDROID__)
    // Vulkan only (architecture.md, Targets): GLES's backend would load the EGL driver, whose unloading at exit some
    // drivers, as Mali's, crash in.
    WGPUInstanceExtras vulkan = {.chain.sType = (WGPUSType)WGPUSType_InstanceExtras,
                                 .backends = WGPUInstanceBackend_Vulkan};
    gpu.instance = wgpuCreateInstance(&(WGPUInstanceDescriptor){.nextInChain = &vulkan.chain});
#else
    gpu.instance = wgpuCreateInstance(nullptr);
#endif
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
    keep_indirect_buffers();
    keep_adapter_info(gpu.adapter);
    gpu.queue = wgpuDeviceGetQueue(gpu.device);
    cog_gfx_make_gpu_measures();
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
    gpu.screen = cog_gfx_screen_create(screen, gpu.pixels(), &gpu.screen_handle);
    __atomic_store_n(&screen_format, screen, __ATOMIC_RELEASE);
}

void cog_gfx_open_window(const cog_gfx_window *window) {
    if (gpu.device) {
        gpu.surface = make_surface(window);
        gpu.reconfigure = true;
        return;
    }
    make_instance();
    gpu.surface = make_surface(window);
    make_device(gpu.surface);
    WGPUCompositeAlphaMode alpha_mode;
    WGPUTextureFormat format = pick_format(gpu.adapter, &alpha_mode);
    gpu.pixels = window->pixels;
    gpu.config = (WGPUSurfaceConfiguration){
        .device = gpu.device,
        .format = format,
        .usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc,
        .viewFormatCount = format == gpu.view_format ? 0 : 1,
        .viewFormats = &gpu.view_format,
        .alphaMode = alpha_mode,
    };
    make_screen();
}

// Lets go of the surface's texture held for the next acquire, if one is, unpresented.
static void drop_held_texture(void) {
    if (gpu.held_texture.texture) wgpuTextureRelease(gpu.held_texture.texture);
    gpu.held_texture = (WGPUSurfaceTexture){};
}

// The surface's last reference, let go, ends its swapchain once the GPU is idle and destroys it before returning.
void cog_gfx_drop_surface(void) {
    if (!gpu.surface) return;
    drop_held_texture();
    wgpuSurfaceRelease(gpu.surface);
    gpu.surface = nullptr;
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

// Configures the surface at the window's size, with vsync as asked, when it was outdated or no longer has either, the
// texture held of it as it was let go: false while the window has no area.
static bool fit_surface(void) {
    cog_size size = gpu.pixels();
    if (size.w <= 0 || size.h <= 0) return false;
    bool without_vsync = __atomic_load_n(&vsync_asked_off, __ATOMIC_RELAXED) && !cog_gfx_only_vsync_offered;
    WGPUPresentMode mode = without_vsync ? gpu.unsynced_mode : WGPUPresentMode_Fifo;
    if (!gpu.reconfigure && mode == gpu.config.presentMode && (uint32_t)size.w == gpu.config.width &&
        (uint32_t)size.h == gpu.config.height)
        return true;
    drop_held_texture();
    gpu.config.width = (uint32_t)size.w;
    gpu.config.height = (uint32_t)size.h;
    gpu.config.presentMode = mode;
    wgpuSurfaceConfigure(gpu.surface, &gpu.config);
    gpu.reconfigure = false;
    __atomic_store_n(&vsync_is_off, mode != WGPUPresentMode_Fifo, __ATOMIC_RELAXED);
    return true;
}

// Ends the frame cog_gfx_frame_begin started, and lands the readbacks whose copies are mapped by now, or, if wait and
// it mapped copies, once the GPU has finished the frame. A frame whose device was lost meanwhile submits nothing.
static void end_frame(bool wait) {
    bool submit = !device_is_lost();
    bool mapped = cog_gfx_frame_end(submit);
    // What finished is let go too.
    if (submit && !cog_gfx_readbacks_held) wgpuDevicePoll(gpu.device, wait && mapped, nullptr);
}

// Takes a loss gfx_api->lose_device asked for, and makes a lost device again: false then, so the frame renders
// nothing. Device loss's section.
static bool keep_device(void);

// The target of a frame the window shows nothing of: an offscreen one of the window's size where a frame was asked for,
// else 0. As no frame may follow to land them, it first lands the readbacks whose copies are mapped by now.
static cog_gfx_texture begin_unseen_frame(void) {
    if (cog_gfx_staging_buffer_count() && !cog_gfx_readbacks_held) wgpuDevicePoll(gpu.device, false, nullptr);
    cog_size size = gpu.pixels();
    if (!cog_gfx_is_frame_asked() || size.w <= 0 || size.h <= 0) return (cog_gfx_texture){};
    make_offscreen_target(size);
    gpu.unseen = true;
    return cog_gfx_frame_begin(gpu.screen, gpu.screen_handle);
}

// Asks the surface, as the window is now, for its next texture, unless its answer is held already: false while the
// window has no area.
static bool hold_surface_texture(void) {
    if (!fit_surface()) return false;
    if (!gpu.held_texture.status) wgpuSurfaceGetCurrentTexture(gpu.surface, &gpu.held_texture);
    return true;
}

// A lost device is the acquire's to make again.
void cog_gfx_wait_for_surface(void) {
    if (gpu.surface && !device_is_lost()) hold_surface_texture();
}

cog_gfx_texture cog_gfx_acquire_window(void) {
    if (!gpu.surface || !keep_device() || !hold_surface_texture()) return (cog_gfx_texture){};
    cog_size size = {(int32_t)gpu.config.width, (int32_t)gpu.config.height};
    WGPUSurfaceTexture acquired = gpu.held_texture;
    gpu.held_texture = (WGPUSurfaceTexture){};
    cog_gfx_window_occluded = acquired.status == (WGPUSurfaceGetCurrentTextureStatus)WGPUSurfaceGetCurrentTextureStatus_Occluded;
    switch (acquired.status) {
    case WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal: break;
    case WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal: gpu.reconfigure = true; break;
    case WGPUSurfaceGetCurrentTextureStatus_Outdated:
    case WGPUSurfaceGetCurrentTextureStatus_Lost: gpu.reconfigure = true; [[fallthrough]];
    default:
        if (acquired.texture) wgpuTextureRelease(acquired.texture);
        // The system gives no picture to draw into, and may give none for as long as the window is covered.
        if (cog_gfx_window_occluded || acquired.status == WGPUSurfaceGetCurrentTextureStatus_Timeout)
            return begin_unseen_frame();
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
    return cog_gfx_frame_begin(gpu.screen, gpu.screen_handle);
}

cog_gfx_texture cog_gfx_acquire_offscreen(void) {
    if (!gpu.screen || !gpu.screen->gpu || !keep_device()) return (cog_gfx_texture){};
    cog_size size = gpu.pixels();
    if ((uint32_t)size.w != wgpuTextureGetWidth(gpu.screen->gpu) ||
        (uint32_t)size.h != wgpuTextureGetHeight(gpu.screen->gpu))
        make_offscreen_target(size);
    return cog_gfx_frame_begin(gpu.screen, gpu.screen_handle);
}

cog_gfx_texture cog_gfx_acquire_unseen(void) {
    if (gpu.surface) return keep_device() ? begin_unseen_frame() : (cog_gfx_texture){};
    return cog_gfx_is_frame_asked() ? cog_gfx_acquire_offscreen() : (cog_gfx_texture){};
}

cog_size cog_gfx_target_size(void) {
    if (!cog_gfx_rendering()) return (cog_size){};
    WGPUTexture target = gpu.screen->gpu;
    return (cog_size){(int32_t)wgpuTextureGetWidth(target), (int32_t)wgpuTextureGetHeight(target)};
}

void cog_gfx_wait_for_gpu(void) {
    if (gpu.device && !device_is_lost()) wgpuDevicePoll(gpu.device, true, nullptr);
}

// A test's step that reads back waits for the GPU, so its readbacks land in the step that started them.
void cog_gfx_present_offscreen(void) {
    if (cog_gfx_rendering()) end_frame(true);
}

// A surface found outdated or lost as it presents counts as having taken the frame: the next acquire finds it so and
// renders nothing, so the loop sleeps then.
bool cog_gfx_present_window(void) {
    if (!cog_gfx_rendering()) return false;
    end_frame(false);
    bool presented = !gpu.unseen && !device_is_lost() && wgpuSurfacePresent(gpu.surface) == WGPUStatus_Success;
    wgpuTextureViewRelease(gpu.screen->view);
    wgpuTextureRelease(gpu.screen->gpu);
    set_screen(nullptr, nullptr, cog_gfx_mip_size(&gpu.screen->texture, 0));
    gpu.unseen = false;
    return presented;
}

// ---- Error scopes

bool cog_gfx_has_device(void) {
    return gpu.device;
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
    snprintf(answer->why, cog_gfx_why_size, "%s error: %.*s", cog_gfx_error_name(type), length(message), message.data);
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

// wgpu-native answers at once.
bool cog_gfx_object_caught(cog_gfx_object *object, void (*fill)(cog_gfx_object *object),
                           void (*)(cog_gfx_object *object, const char *why), char why[cog_gfx_why_size]) {
    if (!cog_gfx_caught(why)) return false;
    if (fill && object->gpu) fill(object);
    return true;
}

// ---- Device loss

// Destroys the device, and waits for the GPU to be done with it: the maps of its readbacks' copies end, failing
// silently, and the loss callback is called, as wgpu-native calls them once a destroyed device's queue is done with.
// Destroying a device lost already changes nothing.
static void end_device(void) {
    drop_held_texture();
    gpu.ending = true;
    wgpuDeviceDestroy(gpu.device);
    wgpuDevicePoll(gpu.device, true, nullptr);
    gpu.ending = false;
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
    // The frames asked for, and the readbacks whose copies a test held back, land FAILED.
    cog_gfx_readbacks_abandon();
    if (gpu.surface) wgpuSurfaceUnconfigure(gpu.surface);
    answer device = request_device(gpu.adapter);
    if (!device.given) {
        wgpuAdapterRelease(gpu.adapter);
        answer adapter = request_adapter(gpu.surface);
        device = adapter;
        if ((gpu.adapter = adapter.given)) device = request_device(gpu.adapter);
    }
    if (!(gpu.device = device.given)) cannot_go_on("the lost GPU device cannot be made again", device.why);
    keep_indirect_buffers();
    gpu.queue = wgpuDeviceGetQueue(gpu.device);
    cog_gfx_make_gpu_measures();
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
