// The GPU's time of a frame, the metric cog.gpu, natively (architecture.md, Profiling, The GPU's time): a timestamp as
// the frame's first pass starts and one as each of its passes ends, copied by the frame's commands into a buffer that
// is mapped once they are submitted, whose answer comes as the device is polled. A few measures take turns, and a frame
// that finds all of them still awaiting theirs is not measured. The device has timestamps only where profiling was on
// as it was made and the adapter has them, and with none nothing here is made. All of it is the main thread's.

#include "gfx/builtin/gpu.h"
#include "wgpu.h"
#include "core/api.h"

// The timestamps of a frame: its start's, then one for the end of each pass, the last one's written again by each pass
// past them.
constexpr uint32_t timestamp_count = 256;

// A frame's timestamps, on their way from the GPU while awaited. Its buffers are not in cog.gfx.buffer_bytes, so that
// measuring is not in what it measures.
typedef struct measure {
    WGPUQuerySet timestamps;
    WGPUBuffer resolved, read;
    uint32_t end; // the timestamp the frame's last pass so far writes as it ends, 0 before its first
    bool awaited;
} measure;

constexpr size_t measure_count = 4;
static measure measures[measure_count];

// The running frame's, NULL where it is not measured.
static measure *measuring;

// A timestamp's unit on the device, in seconds.
static double tick;

void cog_gfx_make_gpu_measures(void) {
    measuring = nullptr;
    for (size_t i = 0; i < measure_count; i++) {
        measure *old = &measures[i];
        if (old->timestamps) {
            wgpuQuerySetRelease(old->timestamps);
            wgpuBufferRelease(old->resolved);
            wgpuBufferRelease(old->read);
        }
        *old = (measure){};
    }
    WGPUDevice device = cog_gfx_device();
    if (!wgpuDeviceHasFeature(device, WGPUFeatureName_TimestampQuery)) return;
    tick = wgpuQueueGetTimestampPeriod(cog_gfx_queue()) * 1e-9;
    constexpr uint64_t bytes = timestamp_count * sizeof(uint64_t);
    for (size_t i = 0; i < measure_count; i++)
        measures[i] = (measure){
            .timestamps = wgpuDeviceCreateQuerySet(
                device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Timestamp, .count = timestamp_count}),
            .resolved = wgpuDeviceCreateBuffer(
                device, &(WGPUBufferDescriptor){.usage = WGPUBufferUsage_QueryResolve | WGPUBufferUsage_CopySrc,
                                                .size = bytes}),
            .read = wgpuDeviceCreateBuffer(
                device,
                &(WGPUBufferDescriptor){.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst, .size = bytes}),
        };
}

void cog_gfx_begin_gpu_measure(void) {
    measuring = nullptr;
    for (size_t i = 0; i < measure_count && !measuring; i++)
        if (measures[i].timestamps && !measures[i].awaited) measuring = &measures[i];
    if (measuring) measuring->end = 0;
}

const WGPUPassTimestampWrites *cog_gfx_measure_pass(void) {
    if (!measuring) return nullptr;
    static WGPUPassTimestampWrites writes;
    writes = (WGPUPassTimestampWrites){
        .querySet = measuring->timestamps,
        .beginningOfPassWriteIndex = measuring->end ? WGPU_QUERY_SET_INDEX_UNDEFINED : 0,
        .endOfPassWriteIndex = measuring->end < timestamp_count - 1 ? measuring->end + 1 : measuring->end,
    };
    measuring->end = writes.endOfPassWriteIndex;
    return &writes;
}

void cog_gfx_encode_gpu_measure(WGPUCommandEncoder encoder) {
    if (!measuring || !measuring->end) return;
    uint32_t count = measuring->end + 1;
    wgpuCommandEncoderResolveQuerySet(encoder, measuring->timestamps, 0, count, measuring->resolved, 0);
    wgpuCommandEncoderCopyBufferToBuffer(encoder, measuring->resolved, 0, measuring->read, 0, count * sizeof(uint64_t));
}

// Keeps the time between two timestamps as the newest known, unless it is wrong: none or negative, as when the GPU's
// counter was set back, or with an end of all ones, Metal's for a timestamp it failed to take.
static void keep_time(uint64_t start, uint64_t end) {
    static cog_kept_metric gpu_time = {"cog.gpu", COG_METRIC_SECONDS, true};
    static double known;
    if (!start || end <= start || end == UINT64_MAX) return;
    double seconds = (double)(end - start) * tick;
    metric_count(&gpu_time, seconds - known);
    known = seconds;
}

// A measure whose device was lost fails, and is let go with it.
static void take_timestamps(WGPUMapAsyncStatus status, WGPUStringView, void *of, void *) {
    measure *answered = of;
    answered->awaited = false;
    if (status != WGPUMapAsyncStatus_Success) return;
    const uint64_t *timestamps =
        wgpuBufferGetConstMappedRange(answered->read, 0, (answered->end + 1) * sizeof(uint64_t));
    if (timestamps) keep_time(timestamps[0], timestamps[answered->end]);
    wgpuBufferUnmap(answered->read);
}

void cog_gfx_read_gpu_measure(void) {
    if (!measuring || !measuring->end) return;
    measuring->awaited = true;
    wgpuBufferMapAsync(measuring->read, WGPUMapMode_Read, 0, (measuring->end + 1) * sizeof(uint64_t),
                       (WGPUBufferMapCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous,
                                                   .callback = take_timestamps,
                                                   .userdata1 = measuring});
}
