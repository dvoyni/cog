// Each frame's commands through webgpu.h on every system (api.md, Passes; architecture.md, Graphics, Passes and
// drawing): the render callback's frame, from its target's acquire to its present, with the command encoder its passes
// and compute dispatches are encoded into in turn, submitted after the uniform memory its data bindings wrote and the
// mips of the layers written; and the passes base checked encoded into it. All of it is the main thread's.

#include "gfx/builtin/gfx.h"
#include "gfx/builtin/gpu.h"
#include "cog.h"

static struct {
    WGPUCommandEncoder encoder;     // the frame's, while rendering
    const cog_gfx_object *screen;   // the frame's target
    WGPURenderPassEncoder pass;     // the pass encoded's, NULL outside one
    cog_gfx_attached unresolved[4]; // what Metal resolves of that pass only once something is drawn in it
    uint32_t unresolved_count;
} frame;

WGPUCommandEncoder cog_gfx_frame_encoder(void) {
    return frame.encoder;
}

// ---- Frames

cog_gfx_texture cog_gfx_frame_begin(const cog_gfx_object *screen, cog_gfx_texture target) {
    cog_gfx_follow_screen(cog_gfx_mip_size(&screen->texture, 0));
    frame.screen = screen;
    frame.encoder = wgpuDeviceCreateCommandEncoder(cog_gfx_device(), nullptr);
    cog_gfx_begin_gpu_measure();
    cog_gfx_set_rendering(true);
    return target;
}

bool cog_gfx_frame_end(bool submit) {
    cog_gfx_set_rendering(false);
    cog_gfx_end_open_pass();
    if (submit) {
        // All of the frame is drawn.
        cog_gfx_encode_frame_reads(frame.screen);
        cog_gfx_encode_gpu_measure(frame.encoder);
        WGPUCommandBuffer commands = wgpuCommandEncoderFinish(frame.encoder, nullptr);
        // Submitted at once, the mips of the layers written so far go before the frame's draws.
        cog_gfx_generate_written_mips();
        cog_gfx_uniforms_submit(cog_gfx_queue(), commands);
        wgpuCommandBufferRelease(commands);
        cog_gfx_read_gpu_measure();
    }
    wgpuCommandEncoderRelease(frame.encoder);
    frame.encoder = nullptr;
    if (!submit || cog_gfx_readbacks_held) return false;
    return cog_gfx_readbacks_map();
}

// ---- Passes

WGPURenderPassEncoder cog_gfx_pass_begun(void) {
    return frame.pass;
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

// Lists what Metal leaves unresolved of plan's pass if nothing is drawn in it: the colours kept, where it clears
// another attachment. With every attachment kept, or that colour cleared, Metal resolves it.
static void list_unresolved(const cog_gfx_pass_plan *plan) {
    frame.unresolved_count = 0;
    bool clears = false;
    for (int i = 0; i < 5; i++) clears |= plan->attached[i].texture && !plan->attached[i].keep;
    for (int i = 0; clears && i < cog_gfx_depth_attached; i++) {
        const cog_gfx_attached *at = &plan->attached[i];
        if (at->resolve && at->keep) frame.unresolved[frame.unresolved_count++] = *at;
    }
}

void cog_gfx_tell_drawn(void) {
    frame.unresolved_count = 0;
}

// Lets go of the views a pass begun was made with, which it holds from there.
static void release_views(void) {
    for (uint32_t i = 0; i < viewed.count; i++) wgpuTextureViewRelease(viewed.views[i]);
    viewed.count = 0;
}

void cog_gfx_encode_pass_begin(const cog_gfx_pass_plan *plan) {
    list_unresolved(plan);
    WGPURenderPassColorAttachment colors[4];
    size_t count = 0;
    for (size_t i = 0; i < 4; i++) {
        const cog_gfx_attached *at = &plan->attached[i];
        colors[i] = at->texture ? color_attachment(at)
                            : (WGPURenderPassColorAttachment){.depthSlice = WGPU_DEPTH_SLICE_UNDEFINED};
        if (at->texture) count = i + 1;
    }
    const cog_gfx_attached *depth = &plan->attached[cog_gfx_depth_attached];
    WGPURenderPassDepthStencilAttachment depth_stencil;
    if (depth->texture) depth_stencil = depth_attachment(depth);
    frame.pass = wgpuCommandEncoderBeginRenderPass(
        frame.encoder, &(WGPURenderPassDescriptor){.colorAttachmentCount = count,
                                             .colorAttachments = colors,
                                             .depthStencilAttachment = depth->texture ? &depth_stencil : nullptr,
                                             .timestampWrites = cog_gfx_measure_pass()});
    cog_gfx_forget_pass_state();
    release_views();
}

// Resolves what is unresolved in a pass that keeps all it has, which Metal does with no draw too. It is the same on
// every system, as such a pass is rare.
static void resolve_undrawn(void) {
    WGPURenderPassColorAttachment colors[4];
    for (uint32_t i = 0; i < frame.unresolved_count; i++) colors[i] = color_attachment(&frame.unresolved[i]);
    WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(
        frame.encoder,
        &(WGPURenderPassDescriptor){.colorAttachmentCount = frame.unresolved_count, .colorAttachments = colors});
    release_views();
    wgpuRenderPassEncoderEnd(pass);
    wgpuRenderPassEncoderRelease(pass);
    frame.unresolved_count = 0;
}

void cog_gfx_encode_pass_end(void) {
    wgpuRenderPassEncoderEnd(frame.pass);
    wgpuRenderPassEncoderRelease(frame.pass);
    frame.pass = nullptr;
    if (frame.unresolved_count) resolve_undrawn();
}
