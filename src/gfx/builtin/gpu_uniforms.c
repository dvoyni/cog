// The frame's uniform memory through webgpu.h on every system (architecture.md, Graphics, Bindings): blocks of uniform
// buffers, each kept with a copy on the CPU that data bindings are written into, each at a multiple of WebGPU's offset
// alignment, and that is written to its buffer as the frame is submitted, before the frame's commands run. A block a
// frame wrote is not written again until the GPU has finished that frame, as sokol_gfx's per-frame uniform blocks, so a
// draw reads the bytes it was given. The memory grows by a block whenever a frame needs more than the blocks free. All
// of it is the main thread's.

#include "gfx/builtin/gfx.h"
#include "gfx/builtin/gpu.h"
#include "core/api.h"

#include <string.h>

typedef struct block {
    WGPUBuffer buffer;
    uint8_t *bytes; // the frame's writes, until submitted
    uint32_t used;  // the frame's bytes, 0 once submitted
    uint64_t frame; // the last frame that wrote it, from 1: the GPU may read it until that frame has finished
} block;

static struct {
    block **blocks;
    uint32_t count, capacity;
    block *current;    // the block the frame writes into, NULL before its first write
    uint64_t frame;    // the frames submitted that wrote any
    uint64_t finished; // the last of them the GPU has finished, atomically
} uniforms;

uint32_t cog_gfx_uniform_block_count(void) {
    return uniforms.count;
}

// A block the frame may write into: one no frame in flight reads, or a new one.
static block *free_block(void) {
    uint64_t finished = __atomic_load_n(&uniforms.finished, __ATOMIC_ACQUIRE);
    for (uint32_t i = 0; i < uniforms.count; i++) {
        block *b = uniforms.blocks[i];
        if (!b->used && b->frame <= finished) return b;
    }
    if (uniforms.count == uniforms.capacity) {
        uniforms.capacity = uniforms.capacity ? uniforms.capacity * 2 : 4;
        uniforms.blocks = core_api->realloc(uniforms.blocks, uniforms.capacity * sizeof *uniforms.blocks);
    }
    block *b = core_api->alloc(sizeof *b);
    *b = (block){
        .buffer = cog_gfx_make_gpu_buffer(
            cog_gfx_device(), &(WGPUBufferDescriptor){.usage = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst,
                                                      .size = cog_gfx_uniform_block_size}),
        .bytes = core_api->alloc(cog_gfx_uniform_block_size),
    };
    uniforms.blocks[uniforms.count++] = b;
    return b;
}

cog_gfx_uniform cog_gfx_uniform_write(cog_bytes data) {
    block *b = uniforms.current;
    if (!b || b->used + data.size > cog_gfx_uniform_block_size) b = uniforms.current = free_block();
    uint32_t offset = b->used;
    memcpy(b->bytes + offset, data.ptr, data.size);
    // The block's size is a multiple of the alignment, so this stays within it.
    b->used = (uint32_t)(offset + data.size + cog_gfx_uniform_alignment - 1) / cog_gfx_uniform_alignment *
              cog_gfx_uniform_alignment;
    b->frame = uniforms.frame + 1;
    return (cog_gfx_uniform){b->buffer, offset};
}

static void frame_done(WGPUQueueWorkDoneStatus, WGPUStringView, void *frame, void *) {
    // Called for each frame in order, or for every one at once when the device goes.
    uint64_t done = (uintptr_t)frame;
    if (done > __atomic_load_n(&uniforms.finished, __ATOMIC_ACQUIRE))
        __atomic_store_n(&uniforms.finished, done, __ATOMIC_RELEASE);
}

void cog_gfx_uniforms_submit(WGPUQueue queue, WGPUCommandBuffer commands) {
    // Queue writes land before the commands submitted after them.
    for (uint32_t i = 0; i < uniforms.count; i++) {
        block *b = uniforms.blocks[i];
        if (!b->used) continue;
        wgpuQueueWriteBuffer(queue, b->buffer, 0, b->bytes, b->used);
        cog_gfx_count_write(b->used);
        b->used = 0;
    }
    wgpuQueueSubmit(queue, 1, &commands);
    if (!uniforms.current) return;
    uniforms.current = nullptr;
    uniforms.frame++;
    wgpuQueueOnSubmittedWorkDone(queue, (WGPUQueueWorkDoneCallbackInfo){
                                            .mode = WGPUCallbackMode_AllowSpontaneous,
                                            .callback = frame_done,
                                            .userdata1 = (void *)(uintptr_t)uniforms.frame,
                                        });
}

void cog_gfx_uniforms_lose(void) {
    for (uint32_t i = 0; i < uniforms.count; i++) {
        cog_gfx_release_gpu_buffer(uniforms.blocks[i]->buffer, cog_gfx_uniform_block_size);
        core_api->free(uniforms.blocks[i]->bytes);
        core_api->free(uniforms.blocks[i]);
    }
    uniforms.count = 0;
    uniforms.current = nullptr;
    __atomic_store_n(&uniforms.finished, uniforms.frame, __ATOMIC_RELEASE);
}
