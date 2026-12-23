// Readbacks' copies through webgpu.h on every system (api.md, Readback; architecture.md, Graphics, Readback): a
// texture's region or a buffer's range, checked by base, or the frame's whole target once all of it is drawn, copied by
// the frame's commands into a staging buffer, mapped once the frame is submitted, its rows packed as it lands in its
// readback. Natively the map's answer comes as the device is polled, and on the web from wgpuInstanceProcessEvents, at
// a later frame's acquire. All of it is the main thread's.

#include "gfx/builtin/gfx.h"
#include "gfx/builtin/gpu.h"
#include "cog.h"
#include "core/api.h"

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
    cog_size size;           // the region's, in pixels; {0, 0} for a buffer's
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
    cog_gfx_readback_land(c->readback, data, c->size);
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

// A copy of the frame's, as planned, into a new staging buffer of its bytes, which the frame's commands are to fill.
static copy *start_copy(const copy *planned) {
    copy *c = core_api->alloc(sizeof *c);
    *c = *planned;
    c->next = copies;
    c->device = cog_gfx_device();
    c->buffer = wgpuDeviceCreateBuffer(
        c->device, &(WGPUBufferDescriptor){.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst, .size = c->bytes});
    staging_buffers++;
    copies = c;
    return c;
}

void cog_gfx_encode_texture_read(const cog_gfx_object *texture, const cog_gfx_read_plan *plan,
                                 cog_gfx_readback_object *readback, const char *call) {
    cog_gfx_texture_region r = plan->region, copied = plan->copied;
    size_t copied_row_bytes = (size_t)copied.size.w * plan->pixel_bytes;
    size_t padded_row_bytes = (copied_row_bytes + row_alignment - 1) / row_alignment * row_alignment;
    const copy *c = start_copy(&(copy){
        .readback = readback,
        .call = call,
        .bytes = padded_row_bytes * (size_t)copied.size.h,
        .padded_row_bytes = padded_row_bytes,
        .row_bytes = (size_t)r.size.w * plan->pixel_bytes,
        .rows = (size_t)r.size.h,
        .size = r.size,
        .first = (size_t)(r.y - copied.y) * padded_row_bytes + (size_t)(r.x - copied.x) * plan->pixel_bytes,
    });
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
}

void cog_gfx_encode_buffer_read(const cog_gfx_object *buffer, uint64_t offset, uint64_t size,
                                cog_gfx_readback_object *readback, const char *call) {
    // One row, the range.
    const copy *c = start_copy(&(copy){.readback = readback,
                                       .call = call,
                                       .bytes = size,
                                       .padded_row_bytes = size,
                                       .row_bytes = size,
                                       .rows = 1});
    wgpuCommandEncoderCopyBufferToBuffer(cog_gfx_frame_encoder(), buffer->gpu, offset, c->buffer, 0, size);
}

// ---- Whole frames

// A frame gfx_api->read_frame asked for, until one is drawn to its end.
typedef struct asked_frame {
    cog_gfx_readback_object *readback;
    struct asked_frame *next;
} asked_frame;

// Those asked for: they outlast the frames that acquire no target, as while a surface is dropped.
static asked_frame *asked_frames;

static const char read_frame_call[] = "gfx_api->read_frame";

cog_gfx_readback gfx_read_frame(void) {
    if (core_api->job_get_thread_index() != 0) {
        core_api->fail_at_call(read_frame_call,
                               "valid only on the main thread: queue it with platform_api->loop_queue");
        return (cog_gfx_readback){};
    }
    cog_gfx_readback readback;
    asked_frame *frame = core_api->alloc(sizeof *frame);
    *frame = (asked_frame){.readback = cog_gfx_readback_start(&readback), .next = asked_frames};
    asked_frames = frame;
    return readback;
}

bool cog_gfx_is_frame_asked(void) {
    return asked_frames;
}

// Takes the readback of a frame asked for off the list, which holds one.
static cog_gfx_readback_object *take_asked_frame(void) {
    asked_frame *frame = asked_frames;
    cog_gfx_readback_object *readback = frame->readback;
    asked_frames = frame->next;
    core_api->free(frame);
    return readback;
}

void cog_gfx_encode_frame_reads(const cog_gfx_object *screen) {
    if (!asked_frames) return;
    cog_gfx_read_plan plan;
    char why[256];
    // The whole of a colour target of one sample is never refused.
    bool resolved = cog_gfx_read_resolve(&screen->texture, nullptr, &plan, why, sizeof why);
    COG_ASSERT(resolved);
    while (asked_frames) {
        cog_gfx_readback_object *readback = take_asked_frame();
        if (!resolved || cog_gfx_readback_is_closed(readback))
            cog_gfx_readback_land(readback, (cog_bytes){}, (cog_size){});
        else
            cog_gfx_encode_texture_read(screen, &plan, readback, read_frame_call);
    }
}

void cog_gfx_readbacks_abandon(void) {
    while (asked_frames) cog_gfx_readback_land(take_asked_frame(), (cog_bytes){}, (cog_size){});
    for (copy *c = copies, *next; c; c = next) {
        next = c->next;
        wgpuBufferRelease(c->buffer);
        staging_buffers--;
        cog_gfx_readback_land(c->readback, (cog_bytes){}, (cog_size){});
        core_api->free(c);
    }
    copies = nullptr;
}
