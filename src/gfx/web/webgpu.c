// webgpu.h on the web: each function gfx calls passes its arguments on to cog.js's own, gfx's part of it, which
// implements it on the browser's WebGPU (architecture.md, Build). A struct passed by value goes as the address of its
// copy, and a WGPUFuture comes back as its id. cog.js delivers each asynchronous result from
// wgpuInstanceProcessEvents through the exports below, each calling its callback with the message it copies. Defining
// webgpu.h's functions here, rather than importing them under their own names, keeps every caller's object an ordinary
// C one: whatever calls one links this file, and with it the exports.

#include "core/core.h"
#include "gfx/web/web.h"
#include "webgpu.h"

#define COG_JS(name) [[clang::import_module("cog"), clang::import_name(name)]]

// ---- Handles

COG_JS("wgpu_add_ref") void cog_js_add_ref(const void *handle);
COG_JS("wgpu_release") void cog_js_release(const void *handle);
COG_JS("wgpu_handle_count") uint32_t cog_js_handle_count(void);

uint32_t cog_gfx_web_handle_count(void) {
    return cog_js_handle_count();
}

void wgpuInstanceAddRef(WGPUInstance instance) {
    cog_js_add_ref(instance);
}

void wgpuInstanceRelease(WGPUInstance instance) {
    cog_js_release(instance);
}

void wgpuAdapterAddRef(WGPUAdapter adapter) {
    cog_js_add_ref(adapter);
}

void wgpuAdapterRelease(WGPUAdapter adapter) {
    cog_js_release(adapter);
}

void wgpuDeviceAddRef(WGPUDevice device) {
    cog_js_add_ref(device);
}

void wgpuDeviceRelease(WGPUDevice device) {
    cog_js_release(device);
}

void wgpuQueueAddRef(WGPUQueue queue) {
    cog_js_add_ref(queue);
}

void wgpuQueueRelease(WGPUQueue queue) {
    cog_js_release(queue);
}

// ---- The instance

COG_JS("wgpuCreateInstance") WGPUInstance cog_js_create_instance(const WGPUInstanceDescriptor *descriptor);
COG_JS("wgpuInstanceRequestAdapter")
uint32_t cog_js_instance_request_adapter(WGPUInstance instance, const WGPURequestAdapterOptions *options,
                                         const WGPURequestAdapterCallbackInfo *callback_info);
COG_JS("wgpuInstanceProcessEvents") void cog_js_instance_process_events(WGPUInstance instance);

WGPUInstance wgpuCreateInstance(const WGPUInstanceDescriptor *descriptor) {
    return cog_js_create_instance(descriptor);
}

WGPUFuture wgpuInstanceRequestAdapter(WGPUInstance instance, const WGPURequestAdapterOptions *options,
                                      WGPURequestAdapterCallbackInfo callback_info) {
    return (WGPUFuture){cog_js_instance_request_adapter(instance, options, &callback_info)};
}

void wgpuInstanceProcessEvents(WGPUInstance instance) {
    cog_js_instance_process_events(instance);
}

// ---- Adapters

COG_JS("wgpuAdapterHasFeature") WGPUBool cog_js_adapter_has_feature(WGPUAdapter adapter, WGPUFeatureName feature);
COG_JS("wgpuAdapterGetLimits") WGPUStatus cog_js_adapter_get_limits(WGPUAdapter adapter, WGPULimits *limits);
COG_JS("wgpu_adapter_info_size") size_t cog_js_adapter_info_size(WGPUAdapter adapter);
COG_JS("wgpuAdapterGetInfo")
WGPUStatus cog_js_adapter_get_info(WGPUAdapter adapter, WGPUAdapterInfo *info, char *strings);
COG_JS("wgpuAdapterRequestDevice")
uint32_t cog_js_adapter_request_device(WGPUAdapter adapter, const WGPUDeviceDescriptor *descriptor,
                                       const WGPURequestDeviceCallbackInfo *callback_info);

WGPUBool wgpuAdapterHasFeature(WGPUAdapter adapter, WGPUFeatureName feature) {
    return cog_js_adapter_has_feature(adapter, feature);
}

WGPUStatus wgpuAdapterGetLimits(WGPUAdapter adapter, WGPULimits *limits) {
    return cog_js_adapter_get_limits(adapter, limits);
}

// The info's four strings sit in one allocation, the vendor's first, which wgpuAdapterInfoFreeMembers frees.
WGPUStatus wgpuAdapterGetInfo(WGPUAdapter adapter, WGPUAdapterInfo *info) {
    size_t size = cog_js_adapter_info_size(adapter);
    return cog_js_adapter_get_info(adapter, info, cog_alloc(size ? size : 1));
}

void wgpuAdapterInfoFreeMembers(WGPUAdapterInfo info) {
    cog_free((void *)info.vendor.data);
}

WGPUFuture wgpuAdapterRequestDevice(WGPUAdapter adapter, const WGPUDeviceDescriptor *descriptor,
                                    WGPURequestDeviceCallbackInfo callback_info) {
    return (WGPUFuture){cog_js_adapter_request_device(adapter, descriptor, &callback_info)};
}

// ---- Devices

COG_JS("wgpuDeviceHasFeature") WGPUBool cog_js_device_has_feature(WGPUDevice device, WGPUFeatureName feature);
COG_JS("wgpuDeviceGetLimits") WGPUStatus cog_js_device_get_limits(WGPUDevice device, WGPULimits *limits);
COG_JS("wgpuDeviceGetQueue") WGPUQueue cog_js_device_get_queue(WGPUDevice device);
COG_JS("wgpuDeviceDestroy") void cog_js_device_destroy(WGPUDevice device);
COG_JS("wgpuDevicePushErrorScope") void cog_js_device_push_error_scope(WGPUDevice device, WGPUErrorFilter filter);
COG_JS("wgpuDevicePopErrorScope")
uint32_t cog_js_device_pop_error_scope(WGPUDevice device, const WGPUPopErrorScopeCallbackInfo *callback_info);

WGPUBool wgpuDeviceHasFeature(WGPUDevice device, WGPUFeatureName feature) {
    return cog_js_device_has_feature(device, feature);
}

WGPUStatus wgpuDeviceGetLimits(WGPUDevice device, WGPULimits *limits) {
    return cog_js_device_get_limits(device, limits);
}

WGPUQueue wgpuDeviceGetQueue(WGPUDevice device) {
    return cog_js_device_get_queue(device);
}

void wgpuDeviceDestroy(WGPUDevice device) {
    cog_js_device_destroy(device);
}

void wgpuDevicePushErrorScope(WGPUDevice device, WGPUErrorFilter filter) {
    cog_js_device_push_error_scope(device, filter);
}

WGPUFuture wgpuDevicePopErrorScope(WGPUDevice device, WGPUPopErrorScopeCallbackInfo callback_info) {
    return (WGPUFuture){cog_js_device_pop_error_scope(device, &callback_info)};
}

// ---- Buffers

COG_JS("wgpuDeviceCreateBuffer")
WGPUBuffer cog_js_device_create_buffer(WGPUDevice device, const WGPUBufferDescriptor *descriptor);
COG_JS("wgpuBufferDestroy") void cog_js_buffer_destroy(WGPUBuffer buffer);
COG_JS("wgpuBufferGetSize") uint64_t cog_js_buffer_get_size(WGPUBuffer buffer);
COG_JS("wgpuBufferGetMapState") WGPUBufferMapState cog_js_buffer_get_map_state(WGPUBuffer buffer);
COG_JS("wgpuBufferMapAsync")
uint32_t cog_js_buffer_map_async(WGPUBuffer buffer, WGPUMapMode mode, size_t offset, size_t size,
                                 const WGPUBufferMapCallbackInfo *callback_info);
COG_JS("wgpuBufferUnmap") void cog_js_buffer_unmap(WGPUBuffer buffer);
COG_JS("wgpu_references") uint32_t cog_js_references(const void *handle);
COG_JS("wgpu_buffer_mapped_size") size_t cog_js_buffer_mapped_size(WGPUBuffer buffer, size_t offset, size_t size);
COG_JS("wgpu_buffer_copy_mapped") void cog_js_buffer_copy_mapped(WGPUBuffer buffer, void *copy, bool writable);
COG_JS("wgpu_buffer_take_copy") void *cog_js_buffer_take_copy(WGPUBuffer buffer);

WGPUBuffer wgpuDeviceCreateBuffer(WGPUDevice device, const WGPUBufferDescriptor *descriptor) {
    return cog_js_device_create_buffer(device, descriptor);
}

void wgpuBufferAddRef(WGPUBuffer buffer) {
    cog_js_add_ref(buffer);
}

// The copies of a buffer's mapped ranges, written back first where writable, freed.
static void free_mapped_copies(WGPUBuffer buffer) {
    void *copy;
    while ((copy = cog_js_buffer_take_copy(buffer))) cog_free(copy);
}

// Its last release frees the copies of its mapped ranges, which nothing can unmap after it.
void wgpuBufferRelease(WGPUBuffer buffer) {
    if (cog_js_references(buffer) == 1) free_mapped_copies(buffer);
    cog_js_release(buffer);
}

// Destroying a buffer unmaps it.
void wgpuBufferDestroy(WGPUBuffer buffer) {
    free_mapped_copies(buffer);
    cog_js_buffer_destroy(buffer);
}

uint64_t wgpuBufferGetSize(WGPUBuffer buffer) {
    return cog_js_buffer_get_size(buffer);
}

WGPUBufferMapState wgpuBufferGetMapState(WGPUBuffer buffer) {
    return cog_js_buffer_get_map_state(buffer);
}

WGPUFuture wgpuBufferMapAsync(WGPUBuffer buffer, WGPUMapMode mode, size_t offset, size_t size,
                              WGPUBufferMapCallbackInfo callback_info) {
    return (WGPUFuture){cog_js_buffer_map_async(buffer, mode, offset, size, &callback_info)};
}

// A mapped range lives outside wasm memory, so it is given as a copy in memory of cog's own, until the buffer is
// unmapped, which writes a writable one back and frees it; NULL where the browser refuses the range.
static void *copy_mapped_range(WGPUBuffer buffer, size_t offset, size_t size, bool writable) {
    // One more than the range's bytes, so an empty range has a copy too.
    size_t bytes_and_one = cog_js_buffer_mapped_size(buffer, offset, size);
    if (!bytes_and_one) return nullptr;
    void *copy = cog_alloc(bytes_and_one);
    cog_js_buffer_copy_mapped(buffer, copy, writable);
    return copy;
}

void *wgpuBufferGetMappedRange(WGPUBuffer buffer, size_t offset, size_t size) {
    return copy_mapped_range(buffer, offset, size, true);
}

const void *wgpuBufferGetConstMappedRange(WGPUBuffer buffer, size_t offset, size_t size) {
    return copy_mapped_range(buffer, offset, size, false);
}

void wgpuBufferUnmap(WGPUBuffer buffer) {
    free_mapped_copies(buffer);
    cog_js_buffer_unmap(buffer);
}

// ---- Shader modules

COG_JS("wgpuDeviceCreateShaderModule")
WGPUShaderModule cog_js_device_create_shader_module(WGPUDevice device, const WGPUShaderModuleDescriptor *descriptor);
COG_JS("wgpuShaderModuleGetCompilationInfo")
uint32_t cog_js_shader_module_get_compilation_info(WGPUShaderModule module,
                                                   const WGPUCompilationInfoCallbackInfo *callback_info);

WGPUShaderModule wgpuDeviceCreateShaderModule(WGPUDevice device, const WGPUShaderModuleDescriptor *descriptor) {
    return cog_js_device_create_shader_module(device, descriptor);
}

WGPUFuture wgpuShaderModuleGetCompilationInfo(WGPUShaderModule module, WGPUCompilationInfoCallbackInfo callback_info) {
    return (WGPUFuture){cog_js_shader_module_get_compilation_info(module, &callback_info)};
}

void wgpuShaderModuleAddRef(WGPUShaderModule module) {
    cog_js_add_ref(module);
}

void wgpuShaderModuleRelease(WGPUShaderModule module) {
    cog_js_release(module);
}

// ---- Bind group and pipeline layouts

COG_JS("wgpuDeviceCreateBindGroupLayout")
WGPUBindGroupLayout cog_js_device_create_bind_group_layout(WGPUDevice device,
                                                           const WGPUBindGroupLayoutDescriptor *descriptor);
COG_JS("wgpuDeviceCreatePipelineLayout")
WGPUPipelineLayout cog_js_device_create_pipeline_layout(WGPUDevice device,
                                                        const WGPUPipelineLayoutDescriptor *descriptor);

WGPUBindGroupLayout wgpuDeviceCreateBindGroupLayout(WGPUDevice device,
                                                    const WGPUBindGroupLayoutDescriptor *descriptor) {
    return cog_js_device_create_bind_group_layout(device, descriptor);
}

void wgpuBindGroupLayoutAddRef(WGPUBindGroupLayout layout) {
    cog_js_add_ref(layout);
}

void wgpuBindGroupLayoutRelease(WGPUBindGroupLayout layout) {
    cog_js_release(layout);
}

WGPUPipelineLayout wgpuDeviceCreatePipelineLayout(WGPUDevice device, const WGPUPipelineLayoutDescriptor *descriptor) {
    return cog_js_device_create_pipeline_layout(device, descriptor);
}

void wgpuPipelineLayoutAddRef(WGPUPipelineLayout layout) {
    cog_js_add_ref(layout);
}

void wgpuPipelineLayoutRelease(WGPUPipelineLayout layout) {
    cog_js_release(layout);
}

// ---- Pipelines

COG_JS("wgpuDeviceCreateRenderPipeline")
WGPURenderPipeline cog_js_device_create_render_pipeline(WGPUDevice device,
                                                        const WGPURenderPipelineDescriptor *descriptor);
COG_JS("wgpuDeviceCreateComputePipeline")
WGPUComputePipeline cog_js_device_create_compute_pipeline(WGPUDevice device,
                                                          const WGPUComputePipelineDescriptor *descriptor);

WGPURenderPipeline wgpuDeviceCreateRenderPipeline(WGPUDevice device, const WGPURenderPipelineDescriptor *descriptor) {
    return cog_js_device_create_render_pipeline(device, descriptor);
}

void wgpuRenderPipelineRelease(WGPURenderPipeline pipeline) {
    cog_js_release(pipeline);
}

WGPUComputePipeline wgpuDeviceCreateComputePipeline(WGPUDevice device,
                                                    const WGPUComputePipelineDescriptor *descriptor) {
    return cog_js_device_create_compute_pipeline(device, descriptor);
}

void wgpuComputePipelineRelease(WGPUComputePipeline pipeline) {
    cog_js_release(pipeline);
}

// ---- The canvas's surface

COG_JS("wgpu_canvas_surface") WGPUSurface cog_js_canvas_surface(WGPUInstance instance);
COG_JS("wgpu_preferred_canvas_format") WGPUTextureFormat cog_js_preferred_canvas_format(void);
COG_JS("wgpuSurfaceConfigure")
void cog_js_surface_configure(WGPUSurface surface, const WGPUSurfaceConfiguration *config);
COG_JS("wgpuSurfaceGetCurrentTexture")
void cog_js_surface_get_current_texture(WGPUSurface surface, WGPUSurfaceTexture *surface_texture);

WGPUSurface cog_gfx_web_canvas_surface(WGPUInstance instance) {
    return cog_js_canvas_surface(instance);
}

WGPUTextureFormat cog_gfx_web_preferred_canvas_format(void) {
    return cog_js_preferred_canvas_format();
}

void wgpuSurfaceAddRef(WGPUSurface surface) {
    cog_js_add_ref(surface);
}

void wgpuSurfaceRelease(WGPUSurface surface) {
    cog_js_release(surface);
}

void wgpuSurfaceConfigure(WGPUSurface surface, WGPUSurfaceConfiguration const *config) {
    cog_js_surface_configure(surface, config);
}

void wgpuSurfaceGetCurrentTexture(WGPUSurface surface, WGPUSurfaceTexture *surfaceTexture) {
    cog_js_surface_get_current_texture(surface, surfaceTexture);
}

// The browser shows the canvas's texture itself once the frame's task ends.
WGPUStatus wgpuSurfacePresent(WGPUSurface) {
    return WGPUStatus_Success;
}

// ---- Textures

COG_JS("wgpuDeviceCreateTexture")
WGPUTexture cog_js_device_create_texture(WGPUDevice device, const WGPUTextureDescriptor *descriptor);
COG_JS("wgpuTextureCreateView")
WGPUTextureView cog_js_texture_create_view(WGPUTexture texture, const WGPUTextureViewDescriptor *descriptor);
COG_JS("wgpuTextureDestroy") void cog_js_texture_destroy(WGPUTexture texture);
COG_JS("wgpuTextureGetWidth") uint32_t cog_js_texture_get_width(WGPUTexture texture);
COG_JS("wgpuTextureGetHeight") uint32_t cog_js_texture_get_height(WGPUTexture texture);
COG_JS("wgpuTextureGetDepthOrArrayLayers") uint32_t cog_js_texture_get_depth_or_array_layers(WGPUTexture texture);

WGPUTexture wgpuDeviceCreateTexture(WGPUDevice device, const WGPUTextureDescriptor *descriptor) {
    return cog_js_device_create_texture(device, descriptor);
}

WGPUTextureView wgpuTextureCreateView(WGPUTexture texture, WGPU_NULLABLE WGPUTextureViewDescriptor const *descriptor) {
    return cog_js_texture_create_view(texture, descriptor);
}

uint32_t wgpuTextureGetWidth(WGPUTexture texture) {
    return cog_js_texture_get_width(texture);
}

uint32_t wgpuTextureGetHeight(WGPUTexture texture) {
    return cog_js_texture_get_height(texture);
}

void wgpuTextureAddRef(WGPUTexture texture) {
    cog_js_add_ref(texture);
}

void wgpuTextureRelease(WGPUTexture texture) {
    cog_js_release(texture);
}

void wgpuTextureDestroy(WGPUTexture texture) {
    cog_js_texture_destroy(texture);
}

uint32_t wgpuTextureGetDepthOrArrayLayers(WGPUTexture texture) {
    return cog_js_texture_get_depth_or_array_layers(texture);
}

void wgpuTextureViewAddRef(WGPUTextureView view) {
    cog_js_add_ref(view);
}

void wgpuTextureViewRelease(WGPUTextureView textureView) {
    cog_js_release(textureView);
}

// ---- Samplers

COG_JS("wgpuDeviceCreateSampler")
WGPUSampler cog_js_device_create_sampler(WGPUDevice device, const WGPUSamplerDescriptor *descriptor);

WGPUSampler wgpuDeviceCreateSampler(WGPUDevice device, const WGPUSamplerDescriptor *descriptor) {
    return cog_js_device_create_sampler(device, descriptor);
}

void wgpuSamplerAddRef(WGPUSampler sampler) {
    cog_js_add_ref(sampler);
}

void wgpuSamplerRelease(WGPUSampler sampler) {
    cog_js_release(sampler);
}

// ---- The queue

COG_JS("wgpuQueueWriteBuffer")
void cog_js_queue_write_buffer(WGPUQueue queue, WGPUBuffer buffer, uint64_t buffer_offset, const void *data,
                               size_t size);
COG_JS("wgpuQueueWriteTexture")
void cog_js_queue_write_texture(WGPUQueue queue, const WGPUTexelCopyTextureInfo *destination, const void *data,
                                size_t data_size, const WGPUTexelCopyBufferLayout *data_layout,
                                const WGPUExtent3D *write_size);

void wgpuQueueWriteBuffer(WGPUQueue queue, WGPUBuffer buffer, uint64_t buffer_offset, const void *data, size_t size) {
    cog_js_queue_write_buffer(queue, buffer, buffer_offset, data, size);
}

void wgpuQueueWriteTexture(WGPUQueue queue, const WGPUTexelCopyTextureInfo *destination, const void *data,
                           size_t data_size, const WGPUTexelCopyBufferLayout *data_layout,
                           const WGPUExtent3D *write_size) {
    cog_js_queue_write_texture(queue, destination, data, data_size, data_layout, write_size);
}

// ---- Results, delivered from wgpuInstanceProcessEvents

// cog.js's: copies the message of the result being delivered, its length bytes, to destination.
COG_JS("wgpu_event_message") void cog_js_event_message(char *destination);

// The message of the result being delivered, in memory of its own, which free_message frees once its callback has
// returned.
static WGPUStringView copy_message(size_t length) {
    char *text = cog_alloc(length ? length : 1);
    cog_js_event_message(text);
    return (WGPUStringView){text, length};
}

static void free_message(WGPUStringView message) {
    cog_free((void *)message.data);
}

[[clang::export_name("cog_web_wgpu_adapter_answered")]]
void cog_web_wgpu_adapter_answered(WGPURequestAdapterCallback callback, WGPURequestAdapterStatus status,
                                   WGPUAdapter adapter, size_t message_length, void *payload1, void *payload2) {
    WGPUStringView message = copy_message(message_length);
    callback(status, adapter, message, payload1, payload2);
    free_message(message);
}

[[clang::export_name("cog_web_wgpu_device_answered")]]
void cog_web_wgpu_device_answered(WGPURequestDeviceCallback callback, WGPURequestDeviceStatus status, WGPUDevice device,
                                  size_t message_length, void *payload1, void *payload2) {
    WGPUStringView message = copy_message(message_length);
    callback(status, device, message, payload1, payload2);
    free_message(message);
}

[[clang::export_name("cog_web_wgpu_device_lost")]]
void cog_web_wgpu_device_lost(WGPUDeviceLostCallback callback, WGPUDevice device, WGPUDeviceLostReason reason,
                              size_t message_length, void *payload1, void *payload2) {
    WGPUStringView message = copy_message(message_length);
    callback(&device, reason, message, payload1, payload2);
    free_message(message);
}

[[clang::export_name("cog_web_wgpu_uncaptured_error")]]
void cog_web_wgpu_uncaptured_error(WGPUUncapturedErrorCallback callback, WGPUDevice device, WGPUErrorType type,
                                   size_t message_length, void *payload1, void *payload2) {
    WGPUStringView message = copy_message(message_length);
    callback(&device, type, message, payload1, payload2);
    free_message(message);
}

[[clang::export_name("cog_web_wgpu_error_scope_popped")]]
void cog_web_wgpu_error_scope_popped(WGPUPopErrorScopeCallback callback, WGPUPopErrorScopeStatus status,
                                     WGPUErrorType type, size_t message_length, void *payload1, void *payload2) {
    WGPUStringView message = copy_message(message_length);
    callback(status, type, message, payload1, payload2);
    free_message(message);
}

[[clang::export_name("cog_web_wgpu_buffer_mapped")]]
void cog_web_wgpu_buffer_mapped(WGPUBufferMapCallback callback, WGPUMapAsyncStatus status, size_t message_length,
                                void *payload1, void *payload2) {
    WGPUStringView message = copy_message(message_length);
    callback(status, message, payload1, payload2);
    free_message(message);
}

// cog.js's: writes the compilation messages being delivered into messages, room for each, and their text into strings,
// room for all of it.
COG_JS("wgpu_compilation_messages")
void cog_js_compilation_messages(WGPUCompilationMessage *messages, char *strings);

[[clang::export_name("cog_web_wgpu_compilation_info_given")]]
void cog_web_wgpu_compilation_info_given(WGPUCompilationInfoCallback callback, WGPUCompilationInfoRequestStatus status,
                                         size_t message_count, size_t strings_size, void *payload1, void *payload2) {
    WGPUCompilationMessage *messages = cog_alloc((message_count ? message_count : 1) * sizeof *messages);
    char *strings = cog_alloc(strings_size ? strings_size : 1);
    cog_js_compilation_messages(messages, strings);
    callback(status, &(WGPUCompilationInfo){.messageCount = message_count, .messages = messages}, payload1, payload2);
    cog_free(strings);
    cog_free(messages);
}
