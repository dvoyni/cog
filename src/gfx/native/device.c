// gfx's device natively: wgpu-native's instance, adapter and device, the window's surface or a test's offscreen target,
// each frame's target and commands, the GPU objects of buffers, textures and samplers, writes into textures and their
// growth by layers, passes, and readbacks' copies (api.md, Handles and formats, Buffers, Textures, Samplers, Atlases, Passes, Readback;
// architecture.md, Graphics, Main loop, Window and Errors).
// All of it is the main thread's, but the screen format, which any thread reads.

#include "core/core.h"
#include "gfx/gfx.h"
#include "gfx/native/native.h"
#include "cog.h"
#include "wgpu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

cog_handles cog_gfx_textures = {.name = "texture"};
const char *cog_gfx_device_failure, *cog_gfx_surface_failure;
bool cog_gfx_window_occluded;

// A texture handle's object: for the window's target, the frame's texture, NULL between frames; for the offscreen
// target, its texture for good.
typedef struct texture {
    WGPUTexture texture;
    WGPUTextureView view;
} texture;

static struct {
    WGPUInstance instance;
    WGPUDevice device;
    WGPUQueue queue;
    WGPUSurface surface;             // NULL offscreen
    WGPUSurfaceConfiguration config; // its size 0 until configured
    WGPUTextureFormat view_format;   // the sRGB format the target is drawn through
    bool reconfigure;                // the surface reported outdated
    cog_size (*pixels)(void);
    texture screen; // the window's target or the offscreen one, under screen_handle
    cog_gfx_texture screen_handle;
    WGPUCommandEncoder encoder; // the frame's, while rendering
    WGPURenderPassEncoder pass; // the pass begun, if any
    cog_gfx_targets targets;    // what it draws into
    struct copy *copies;        // the readbacks' copies the frame's commands make, mapped once submitted
} gpu;

// The adapter's vendor and name, written once as the device is made, then published by adapter_known, an atomic, for
// any thread to read.
static char adapter_vendor[64], adapter_name[128];
static bool adapter_known;

// A cog_gfx_format, which updates read.
static uint32_t screen_format;

// The main thread's, from acquiring a target to presenting it: while the render callback runs.
static thread_local bool rendering;

cog_gfx_format cog_gfx_get_screen_format(void) {
    return (cog_gfx_format)__atomic_load_n(&screen_format, __ATOMIC_ACQUIRE);
}

WGPUDevice cog_gfx_device(void) {
    return gpu.device;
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
    WGPUSurface surface = nullptr;
    if (window->metal_layer)
        surface = wgpuInstanceCreateSurface(gpu.instance, &(WGPUSurfaceDescriptor){.nextInChain = &metal.chain});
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

static WGPUAdapter request_adapter(WGPUSurface compatible) {
    answer adapter = unanswered;
    wgpuInstanceRequestAdapter(gpu.instance, &(WGPURequestAdapterOptions){.compatibleSurface = compatible},
                               (WGPURequestAdapterCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous,
                                                                .callback = adapter_given,
                                                                .userdata1 = &adapter});
    if (!adapter.given) cannot_go_on("no GPU adapter", adapter.why);
    return adapter.given;
}

// The device, with float32-filterable where the adapter has it, so 32-bit float textures can be bound to the
// filterable bindings reflection gives every f32 texture.
static WGPUDevice request_device(WGPUAdapter adapter) {
    if (cog_gfx_device_failure) cannot_go_on("no GPU device", cog_gfx_device_failure);
    answer device = unanswered;
    WGPUFeatureName features[] = {WGPUFeatureName_Float32Filterable};
    WGPUDeviceDescriptor desc = {
        .requiredFeatureCount = wgpuAdapterHasFeature(adapter, WGPUFeatureName_Float32Filterable) ? 1 : 0,
        .requiredFeatures = features,
        .uncapturedErrorCallbackInfo = {.callback = uncaptured_error},
    };
    wgpuAdapterRequestDevice(adapter, &desc,
                             (WGPURequestDeviceCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous,
                                                             .callback = device_given,
                                                             .userdata1 = &device});
    if (!device.given) cannot_go_on("no GPU device", device.why);
    return device.given;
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

// Makes the device and its queue on an adapter compatible with surface, if any: the adapter, to be released.
static WGPUAdapter make_device(WGPUSurface compatible) {
    WGPUAdapter adapter = request_adapter(compatible);
    gpu.device = request_device(adapter);
    keep_adapter_info(adapter);
    gpu.queue = wgpuDeviceGetQueue(gpu.device);
    cog_gfx_upload_waiting();
    return adapter;
}

// Makes the handle of the screen's target, and gives the screen format the format it is drawn through.
static void make_screen(void) {
    gpu.screen_handle.id = cog_handle_make(&cog_gfx_textures, &gpu.screen);
    cog_gfx_format screen =
        gpu.view_format == WGPUTextureFormat_BGRA8UnormSrgb ? COG_GFX_FORMAT_BGRA8_SRGB : COG_GFX_FORMAT_RGBA8_SRGB;
    __atomic_store_n(&screen_format, screen, __ATOMIC_RELEASE);
}

void cog_gfx_open_window(const cog_gfx_window *window) {
    make_instance();
    gpu.surface = make_surface(window);
    WGPUAdapter adapter = make_device(gpu.surface);
    WGPUTextureFormat format = pick_format(adapter);
    wgpuAdapterRelease(adapter);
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
    if (gpu.screen.texture) {
        wgpuTextureViewRelease(gpu.screen.view);
        wgpuTextureRelease(gpu.screen.texture);
    }
    gpu.screen.texture = wgpuDeviceCreateTexture(
        gpu.device, &(WGPUTextureDescriptor){
                        .usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc |
                                 WGPUTextureUsage_TextureBinding,
                        .dimension = WGPUTextureDimension_2D,
                        .size = {(uint32_t)size.w, (uint32_t)size.h, 1},
                        .format = gpu.view_format,
                        .mipLevelCount = 1,
                        .sampleCount = 1,
                    });
    gpu.screen.view = wgpuTextureCreateView(gpu.screen.texture, nullptr);
}

void cog_gfx_open_offscreen(cog_size (*pixels)(void)) {
    make_instance();
    wgpuAdapterRelease(make_device(nullptr));
    gpu.view_format = WGPUTextureFormat_BGRA8UnormSrgb;
    gpu.pixels = pixels;
    make_offscreen_target(pixels());
    make_screen();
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

// Starts a frame drawing into target, whose texture is acquired: the render callback runs until end_frame.
static cog_gfx_texture begin_frame(cog_gfx_texture target) {
    gpu.encoder = wgpuDeviceCreateCommandEncoder(gpu.device, nullptr);
    rendering = true;
    return target;
}

static void end_pass(void) {
    cog_gfx_draw_reset();
    if (!gpu.pass) return;
    wgpuRenderPassEncoderEnd(gpu.pass);
    wgpuRenderPassEncoderRelease(gpu.pass);
    gpu.pass = nullptr;
    gpu.targets = (cog_gfx_targets){};
}

static void map_copies(void);

// Ends the frame begin_frame started, with a pass the render left begun, submits its commands, maps its readbacks'
// copies, and lands the readbacks whose copies are mapped by now, or, if wait and it made copies, once the GPU has
// finished the frame.
static void end_frame(bool wait) {
    rendering = false;
    end_pass();
    WGPUCommandBuffer commands = wgpuCommandEncoderFinish(gpu.encoder, nullptr);
    wgpuQueueSubmit(gpu.queue, 1, &commands);
    wgpuCommandBufferRelease(commands);
    wgpuCommandEncoderRelease(gpu.encoder);
    gpu.encoder = nullptr;
    wait &= gpu.copies != nullptr;
    map_copies();
    // What finished is let go too.
    wgpuDevicePoll(gpu.device, wait, nullptr);
}

cog_gfx_texture cog_gfx_acquire_window(void) {
    if (!gpu.surface || !fit_surface()) return (cog_gfx_texture){};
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
    gpu.screen.texture = acquired.texture;
    gpu.screen.view = wgpuTextureCreateView(acquired.texture, &(WGPUTextureViewDescriptor){
                                                                  .format = gpu.view_format,
                                                                  .dimension = WGPUTextureViewDimension_2D,
                                                                  .mipLevelCount = 1,
                                                                  .arrayLayerCount = 1,
                                                                  .aspect = WGPUTextureAspect_All,
                                                              });
    return begin_frame(gpu.screen_handle);
}

cog_gfx_texture cog_gfx_acquire_offscreen(void) {
    if (!gpu.screen.texture) return (cog_gfx_texture){};
    cog_size size = gpu.pixels();
    if ((uint32_t)size.w != wgpuTextureGetWidth(gpu.screen.texture) ||
        (uint32_t)size.h != wgpuTextureGetHeight(gpu.screen.texture))
        make_offscreen_target(size);
    return begin_frame(gpu.screen_handle);
}

cog_size cog_gfx_target_size(void) {
    if (!rendering) return (cog_size){};
    WGPUTexture target = gpu.screen.texture;
    return (cog_size){(int32_t)wgpuTextureGetWidth(target), (int32_t)wgpuTextureGetHeight(target)};
}

// A test's step that reads back waits for the GPU, so its readbacks land in the step that started them.
void cog_gfx_present_offscreen(void) {
    if (rendering) end_frame(true);
}

void cog_gfx_present_window(void) {
    if (!rendering) return;
    end_frame(false);
    wgpuSurfacePresent(gpu.surface);
    wgpuTextureViewRelease(gpu.screen.view);
    wgpuTextureRelease(gpu.screen.texture);
    gpu.screen = (texture){};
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
}

static void fill_buffer(cog_gfx_object *object) {
    if (!object->data) return;
    void *mapped = wgpuBufferGetMappedRange(object->gpu, 0, buffer_size(object));
    if (mapped) memcpy(mapped, object->data, object->size);
    wgpuBufferUnmap(object->gpu);
}

// Its layers are read atomically, since an atlas raises them from any thread as it adds pages.
static WGPUExtent3D texture_size(const cog_gfx_object *object) {
    uint32_t layers = __atomic_load_n(&object->texture.layers, __ATOMIC_ACQUIRE);
    return (WGPUExtent3D){(uint32_t)object->texture.size.w, (uint32_t)object->texture.size.h, layers ? layers : 1};
}

static void make_texture(cog_gfx_object *object) {
    object->gpu = wgpuDeviceCreateTexture(
        gpu.device, &(WGPUTextureDescriptor){
                        .usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst | WGPUTextureUsage_CopySrc,
                        .dimension = WGPUTextureDimension_2D,
                        .size = texture_size(object),
                        .format = cog_gfx_texture_format(object->texture.format),
                        .mipLevelCount = 1,
                        .sampleCount = 1,
                    });
}

static WGPUTextureView make_view(const cog_gfx_object *object) {
    WGPUTextureViewDescriptor view = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
    if (object->texture.type == COG_GFX_TEXTURE_2D_ARRAY) view.dimension = WGPUTextureViewDimension_2DArray;
    return wgpuTextureCreateView(object->gpu, &view);
}

static void fill_texture(cog_gfx_object *object) {
    object->view = make_view(object);
    if (!object->data) return;
    WGPUExtent3D size = texture_size(object);
    wgpuQueueWriteTexture(gpu.queue, &(WGPUTexelCopyTextureInfo){.texture = object->gpu, .aspect = WGPUTextureAspect_All},
                          object->data, object->size,
                          &(WGPUTexelCopyBufferLayout){.bytesPerRow = (uint32_t)(object->size / size.height),
                                                       .rowsPerImage = size.height},
                          &size);
}

static void make_sampler(cog_gfx_object *object) {
    const cog_gfx_sampler_desc *desc = &object->sampler;
    WGPUAddressMode address = address_mode(desc->address);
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
                                                          .maxAnisotropy = 1,
                                                      });
}

bool cog_gfx_make(cog_gfx_object *object, char why[cog_gfx_why_size]) {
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
    if (object->view) wgpuTextureViewRelease(object->view);
    if (object->gpu) {
        switch (object->kind) {
        case COG_GFX_KIND_BUFFER: wgpuBufferRelease(object->gpu); break;
        case COG_GFX_KIND_TEXTURE: wgpuTextureRelease(object->gpu); break;
        case COG_GFX_KIND_SAMPLER: wgpuSamplerRelease(object->gpu); break;
        }
    }
    object->gpu = object->view = nullptr;
}

bool cog_gfx_write_texture(const cog_gfx_write *write, char why[cog_gfx_why_size]) {
    WGPUExtent3D size = {(uint32_t)write->size.w, (uint32_t)write->size.h, 1};
    cog_gfx_catch_errors();
    wgpuQueueWriteTexture(gpu.queue,
                          &(WGPUTexelCopyTextureInfo){.texture = write->texture->gpu,
                                                      .origin = {(uint32_t)write->x, (uint32_t)write->y, write->layer},
                                                      .aspect = WGPUTextureAspect_All},
                          write->data, write->bytes,
                          &(WGPUTexelCopyBufferLayout){.bytesPerRow = (uint32_t)(write->bytes / size.height),
                                                       .rowsPerImage = size.height},
                          &size);
    return cog_gfx_caught(why);
}

bool cog_gfx_grow_texture(cog_gfx_object *texture, char why[cog_gfx_why_size]) {
    WGPUTexture old = texture->gpu;
    uint32_t had = wgpuTextureGetDepthOrArrayLayers(old);
    if (texture_size(texture).depthOrArrayLayers <= had) return true;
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

WGPURenderPassEncoder cog_gfx_pass_begun(void) {
    return gpu.pass;
}

cog_gfx_targets cog_gfx_pass_targets(void) {
    return gpu.targets;
}

void cog_gfx_pass_begin(const cog_gfx_pass *pass) {
    static const char call[] = "cog_gfx_pass_begin";
    if (!cog_gfx_may_draw(call)) return;
    if (!pass) {
        cog_fail_at_call(call, "pass is NULL");
        return;
    }
    if (gpu.pass) {
        cog_fail_at_call(call, "a pass is begun already: end it first");
        return;
    }
    WGPURenderPassColorAttachment colors[4] = {};
    // The only textures a pass draws into yet are the screen's target, in the screen format.
    cog_gfx_targets targets = {.samples = 1};
    size_t count = 0;
    for (size_t i = 0; i < 4; i++) {
        const cog_gfx_attachment *color = &pass->color[i];
        if (!color->texture.id) continue;
        texture *target = cog_handle_get(&cog_gfx_textures, color->texture.id, call, nullptr);
        // A stale texture failed the call; one with no texture yet does nothing.
        if (!target || !target->view) return;
        cog_vec4 clear = color->clear;
        colors[i] = (WGPURenderPassColorAttachment){
            .view = target->view,
            .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
            .loadOp = color->keep ? WGPULoadOp_Load : WGPULoadOp_Clear,
            .storeOp = WGPUStoreOp_Store,
            .clearValue = {clear.x, clear.y, clear.z, clear.w},
        };
        targets.color[i] = cog_gfx_get_screen_format();
        count = i + 1;
    }
    if (!count) return;
    gpu.targets = targets;
    gpu.pass = wgpuCommandEncoderBeginRenderPass(
        gpu.encoder, &(WGPURenderPassDescriptor){.colorAttachmentCount = count, .colorAttachments = colors});
}

void cog_gfx_pass_end(void) {
    if (cog_gfx_may_draw("cog_gfx_pass_end")) end_pass();
}

// ---- Readback

// A texture the frame's commands copy into a buffer, rows padded as copies need, until the buffer is mapped and the
// rows land in its readback.
typedef struct copy {
    cog_gfx_readback_object *readback;
    WGPUBuffer buffer;
    uint32_t row_bytes, padded_row_bytes, rows;
    struct copy *next; // the frame's next, until mapped
} copy;

// Copies' rows are padded to a multiple of this.
constexpr uint32_t row_alignment = 256;

// The bytes of c's buffer, its padded rows.
static size_t copy_size(const copy *c) {
    return (size_t)c->padded_row_bytes * c->rows;
}

static void mapped(WGPUMapAsyncStatus status, WGPUStringView message, void *to, void *) {
    copy *c = to;
    cog_bytes data = {};
    const uint8_t *rows = status == WGPUMapAsyncStatus_Success
                              ? wgpuBufferGetConstMappedRange(c->buffer, 0, copy_size(c))
                              : nullptr;
    if (rows) {
        size_t size = (size_t)c->row_bytes * c->rows;
        uint8_t *packed = cog_alloc(size);
        for (uint32_t y = 0; y < c->rows; y++)
            memcpy(packed + (size_t)y * c->row_bytes, rows + (size_t)y * c->padded_row_bytes, c->row_bytes);
        data = (cog_bytes){packed, size};
        wgpuBufferUnmap(c->buffer);
    } else {
        cog_fail_later("cog_gfx_read_texture: the copy could not be read: %.*s", length(message), message.data);
    }
    wgpuBufferRelease(c->buffer);
    cog_gfx_readback_land(c->readback, data);
    cog_free(c);
}

static void map_copies(void) {
    for (copy *c = gpu.copies, *next; c; c = next) {
        next = c->next;
        wgpuBufferMapAsync(c->buffer, WGPUMapMode_Read, 0, copy_size(c),
                           (WGPUBufferMapCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous,
                                                       .callback = mapped,
                                                       .userdata1 = c});
    }
    gpu.copies = nullptr;
}

// Whether region reads the whole of mip 0, the only region read yet: NULL, or all zero.
static bool whole(const cog_gfx_texture_region *region) {
    return !region || (!region->mip && !region->layer && !region->x && !region->y && !region->size.w && !region->size.h);
}

// The GPU texture handle holds: the frame's target's, or a ready texture's. NULL otherwise, failing call for a stale
// handle.
static WGPUTexture gpu_texture(cog_gfx_texture handle, const char *call) {
    texture *target = cog_handle_get(&cog_gfx_textures, handle.id, nullptr, nullptr);
    if (target) return target->texture;
    cog_resource_state state;
    const cog_gfx_object *object = cog_resource_object(handle.id, &cog_gfx_texture_resource, call, &state, nullptr);
    return object && state == COG_RESOURCE_READY ? object->gpu : nullptr;
}

// Whether source can be read yet: one layer, in RGBA8, BGRA8 or their sRGB formats. Fails call if not.
static bool readable(WGPUTexture source, const char *call) {
    if (wgpuTextureGetDepthOrArrayLayers(source) > 1) {
        cog_fail_at_call(call, "a texture of layers is not read yet");
        return false;
    }
    switch (wgpuTextureGetFormat(source)) {
    case WGPUTextureFormat_RGBA8Unorm:
    case WGPUTextureFormat_RGBA8UnormSrgb:
    case WGPUTextureFormat_BGRA8Unorm:
    case WGPUTextureFormat_BGRA8UnormSrgb: return true;
    default: cog_fail_at_call(call, "only RGBA8, BGRA8 and their sRGB formats are read yet"); return false;
    }
}

cog_gfx_readback cog_gfx_read_texture(cog_gfx_texture handle, const cog_gfx_texture_region *region) {
    static const char call[] = "cog_gfx_read_texture";
    if (!handle.id || !cog_gfx_may_draw(call)) return (cog_gfx_readback){};
    if (gpu.pass) {
        cog_fail_at_call(call, "valid only outside passes: end the pass first");
        return (cog_gfx_readback){};
    }
    if (!whole(region)) {
        cog_fail_at_call(call, "a region other than the whole of mip 0 is not read yet");
        return (cog_gfx_readback){};
    }
    WGPUTexture source = gpu_texture(handle, call);
    if (!source || !readable(source, call)) return (cog_gfx_readback){};
    WGPUExtent3D size = {wgpuTextureGetWidth(source), wgpuTextureGetHeight(source), 1};
    copy *c = cog_alloc(sizeof *c);
    *c = (copy){.row_bytes = size.width * 4, .rows = size.height, .next = gpu.copies};
    c->padded_row_bytes = (c->row_bytes + row_alignment - 1) / row_alignment * row_alignment;
    c->buffer = wgpuDeviceCreateBuffer(gpu.device, &(WGPUBufferDescriptor){
                                                       .usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst,
                                                       .size = copy_size(c),
                                                   });
    wgpuCommandEncoderCopyTextureToBuffer(
        gpu.encoder, &(WGPUTexelCopyTextureInfo){.texture = source, .aspect = WGPUTextureAspect_All},
        &(WGPUTexelCopyBufferInfo){.layout = {.bytesPerRow = c->padded_row_bytes, .rowsPerImage = c->rows},
                                   .buffer = c->buffer},
        &size);
    gpu.copies = c;
    cog_gfx_readback readback;
    c->readback = cog_gfx_readback_start(&readback);
    return readback;
}
