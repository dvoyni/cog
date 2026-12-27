// The GPU's time of a frame, the metric cog.gpu, natively (architecture.md, Profiling, The GPU's time): a timestamp as
// the frame's first pass starts and one as each of its passes ends, copied by a frame's commands into a buffer that is
// mapped once they are submitted, whose answer comes as the device is polled: by the frame's own, but on Metal, which
// copies them without waiting for the passes, by those of a later frame, once the GPU has finished it. A few measures
// take turns, and a frame that finds the next one still awaiting its answer is not measured. The device has timestamps
// only where profiling was on as it was made and the adapter has them, and with none nothing here is made. All of it is
// the main thread's.

#include "gfx/builtin/gpu.h"
#include "wgpu.h"
#include "core/api.h"

// The timestamps of a frame: its start's, then one for the end of each pass, the last one's written again by each pass
// past them.
constexpr uint32_t timestamp_count = 256;

// Whether a copy of timestamps waits for the passes before it that write them: Metal's does not.
#if defined(__APPLE__)
constexpr bool copies_wait_for_passes = false;
#else
constexpr bool copies_wait_for_passes = true;
#endif

// How far a frame's timestamps are on their way from the GPU.
typedef enum measure_state {
    MEASURE_FREE,
    MEASURE_SUBMITTED, // the frame, whose passes the GPU may not have finished
    MEASURE_READY,     // to be copied
    MEASURE_COPIED,    // by the running frame's commands
    MEASURE_AWAITED,   // the copy
} measure_state;

// A frame's timestamps. Its buffers are not in cog.gfx.buffer_bytes, so that measuring is not in what it measures.
typedef struct measure {
    WGPUQuerySet timestamps;
    WGPUBuffer resolved, read;
    uint32_t end; // the timestamp the frame's last pass so far writes as it ends, 0 before its first
    measure_state state;
    uint64_t start; // the last frame's it measured
} measure;

constexpr size_t measure_count = 4;
static measure measures[measure_count];
static uint32_t oldest; // the one that takes the next frame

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
    measure *next = &measures[oldest];
    measuring = next->timestamps && next->state == MEASURE_FREE ? next : nullptr;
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
    if (measuring && measuring->end) {
        measuring->state = copies_wait_for_passes ? MEASURE_READY : MEASURE_SUBMITTED;
        oldest = (oldest + 1) % measure_count;
    }
    for (uint32_t i = 0; i < measure_count; i++) {
        measure *ready = &measures[(oldest + i) % measure_count];
        if (ready->state != MEASURE_READY) continue;
        uint32_t count = ready->end + 1;
        wgpuCommandEncoderResolveQuerySet(encoder, ready->timestamps, 0, count, ready->resolved, 0);
        wgpuCommandEncoderCopyBufferToBuffer(encoder, ready->resolved, 0, ready->read, 0, count * sizeof(uint64_t));
        ready->state = MEASURE_COPIED;
    }
}

// Keeps the time from the frame's start to the newest of its ends as the newest known. A pass may leave its timestamp
// as an earlier frame wrote it, or 0: on Metal one that only clears its end, and one that dispatches nothing both. So
// the ends before the start are none of the frame's, and with a start left so, or no end, no time is kept. All ones is
// Metal's for a timestamp it failed to take.
static void keep_time(measure *answered, const uint64_t *timestamps) {
    static cog_kept_metric gpu_time = {"cog.gpu", COG_METRIC_SECONDS, true};
    static double known;
    uint64_t start = timestamps[0], end = start;
    for (uint32_t i = 1; i <= answered->end; i++)
        if (timestamps[i] > end && timestamps[i] != UINT64_MAX) end = timestamps[i];
    bool stale = start == answered->start;
    answered->start = start;
    if (stale || end == start) return;
    double seconds = (double)(end - start) * tick;
    metric_count(&gpu_time, seconds - known);
    known = seconds;
}

// A measure whose device was lost fails, and is let go with it.
static void take_timestamps(WGPUMapAsyncStatus status, WGPUStringView, void *of, void *) {
    measure *answered = of;
    answered->state = MEASURE_FREE;
    if (status != WGPUMapAsyncStatus_Success) return;
    const uint64_t *timestamps =
        wgpuBufferGetConstMappedRange(answered->read, 0, (answered->end + 1) * sizeof(uint64_t));
    if (timestamps) keep_time(answered, timestamps);
    wgpuBufferUnmap(answered->read);
}

// Only marks the measure: the next frame's commands copy its timestamps.
static void finish_passes(WGPUQueueWorkDoneStatus, WGPUStringView, void *of, void *) {
    measure *finished = of;
    if (finished->state == MEASURE_SUBMITTED) finished->state = MEASURE_READY;
}

void cog_gfx_read_gpu_measure(void) {
    if (measuring && measuring->state == MEASURE_SUBMITTED)
        wgpuQueueOnSubmittedWorkDone(cog_gfx_queue(),
                                     (WGPUQueueWorkDoneCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous,
                                                                     .callback = finish_passes,
                                                                     .userdata1 = measuring});
    for (uint32_t i = 0; i < measure_count; i++) {
        measure *copied = &measures[(oldest + i) % measure_count];
        if (copied->state != MEASURE_COPIED) continue;
        copied->state = MEASURE_AWAITED;
        wgpuBufferMapAsync(copied->read, WGPUMapMode_Read, 0, (copied->end + 1) * sizeof(uint64_t),
                           (WGPUBufferMapCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous,
                                                       .callback = take_timestamps,
                                                       .userdata1 = copied});
    }
}
