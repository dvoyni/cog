// Readbacks' copies through webgpu.h on every system (api.md, Readback; architecture.md, Graphics, Readback): a
// texture's region or a buffer's range copied by the frame's commands into a staging buffer, mapped once the frame is
// submitted, its rows packed as it lands in its readback. Natively the map's answer comes as the device is polled, and
// on the web from wgpuInstanceProcessEvents, at a later frame's acquire. All of it is the main thread's.

#include "gfx/gfx.h"
#include "gfx/gpu.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <string.h>

// A string view's length, for "%.*s".
static int length(WGPUStringView text) {
    if (!text.data) return 0;
    return (int)(text.length == WGPU_STRLEN ? strlen(text.data) : text.length);
}

// A texture's region or a buffer's range the frame's commands copy into a staging buffer, rows padded as copies need,
// until the buffer is mapped and the region's rows land in its readback, tightly packed.
typedef struct copy {
    cog_gfx_readback_object *readback;
    const char *call; // the call that started it, for its failure
    WGPUDevice device; // the device it was made on, whose loss fails it silently
    WGPUBuffer buffer;
    size_t bytes;            // the staging buffer's
    size_t padded_row_bytes; // its rows'
    size_t row_bytes, rows;  // the region's
    size_t first;            // its first byte in the staging buffer
    struct copy *next;       // the frame's next, until mapped
} copy;

// The readbacks' copies the frames' commands made, mapped once submitted.
static copy *copies;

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
        uint8_t *packed = core_api->alloc(size);
        for (size_t y = 0; y < c->rows; y++)
            memcpy(packed + y * c->row_bytes, rows + c->first + y * c->padded_row_bytes, c->row_bytes);
        data = (cog_bytes){packed, size};
        wgpuBufferUnmap(c->buffer);
    } else if (c->device == cog_gfx_device() && !cog_gfx_device_lost()) {
        core_api->fail_later("%s: the copy could not be read: %.*s", c->call, length(message), message.data);
    }
    wgpuBufferRelease(c->buffer);
    staging_buffers--;
    cog_gfx_readback_land(c->readback, data);
    core_api->free(c);
}

bool cog_gfx_readbacks_map(void) {
    bool any = copies != nullptr;
    for (copy *c = copies, *next; c; c = next) {
        next = c->next;
        wgpuBufferMapAsync(c->buffer, WGPUMapMode_Read, 0, c->bytes,
                           (WGPUBufferMapCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous,
                                                       .callback = mapped,
                                                       .userdata1 = c});
    }
    copies = nullptr;
    return any;
}

// Whether a read may start: in the render callback, outside passes. Fails call if not.
static bool may_read(const char *call) {
    if (!cog_gfx_may_draw(call)) return false;
    if (!cog_gfx_in_pass()) return true;
    core_api->fail_at_call(call, "valid only outside passes: end the pass first");
    return false;
}

// A copy of the frame's, as planned, into a new staging buffer of its bytes, which the frame's commands are to fill,
// and its readback, in a new handle given in readback.
static copy *start_copy(const copy *planned, cog_gfx_readback *readback) {
    copy *c = core_api->alloc(sizeof *c);
    *c = *planned;
    c->next = copies;
    c->device = cog_gfx_device();
    c->buffer = wgpuDeviceCreateBuffer(
        c->device, &(WGPUBufferDescriptor){.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst, .size = c->bytes});
    staging_buffers++;
    copies = c;
    c->readback = cog_gfx_readback_start(readback);
    return c;
}

cog_gfx_readback cog_gfx_read_texture(cog_gfx_texture handle, const cog_gfx_texture_region *region) {
    static const char call[] = "cog_gfx_read_texture";
    if (!handle.id || !may_read(call)) return (cog_gfx_readback){};
    cog_resource_state state;
    const cog_gfx_object *texture = core_api->resource_object(handle.id, &cog_gfx_texture_resource, call, &state, nullptr);
    if (!texture) return (cog_gfx_readback){};
    // Refused by its shape, known from its create, whether it is ready yet or not.
    cog_gfx_read_plan plan;
    char why[256];
    if (!cog_gfx_read_resolve(&texture->texture, region, &plan, why, sizeof why)) {
        core_api->fail_at_call(call, "%s", why);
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
        cog_gfx_frame_encoder(),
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
        core_api->fail_at_call(call,
                         "a range of %" PRIu64 " bytes at %" PRIu64 ": both must be multiples of 4, the size above 0",
                         size, offset);
        return (cog_gfx_readback){};
    }
    cog_resource_state state;
    const cog_gfx_object *buffer = core_api->resource_object(handle.id, &cog_gfx_buffer_resource, call, &state, nullptr);
    if (!buffer) return (cog_gfx_readback){};
    if (offset > buffer->size || size > buffer->size - offset) {
        core_api->fail_at_call(call, "a range of %" PRIu64 " bytes at %" PRIu64 " runs past the buffer's %zu", size, offset,
                         buffer->size);
        return (cog_gfx_readback){};
    }
    if (state != COG_RESOURCE_READY || !buffer->gpu) return (cog_gfx_readback){};
    // One row, the range.
    copy planned = {.call = call, .bytes = size, .padded_row_bytes = size, .row_bytes = size, .rows = 1};
    cog_gfx_readback readback;
    copy *c = start_copy(&planned, &readback);
    wgpuCommandEncoderCopyBufferToBuffer(cog_gfx_frame_encoder(), buffer->gpu, offset, c->buffer, 0, size);
    return readback;
}

void cog_gfx_readbacks_abandon(void) {
    for (copy *c = copies, *next; c; c = next) {
        next = c->next;
        wgpuBufferRelease(c->buffer);
        staging_buffers--;
        cog_gfx_readback_land(c->readback, (cog_bytes){});
        core_api->free(c);
    }
    copies = nullptr;
}
