// Each frame's commands through webgpu.h on every system (api.md, Passes; architecture.md, Graphics, Passes and
// drawing): the render callback's frame, from its target's acquire to its present, with the command encoder its passes
// and compute dispatches are encoded into in turn, submitted after the uniform memory its data bindings wrote and the
// mips of the layers written; and the pass begun, checked as it begins, its attachments' textures held while it is
// encoded. All of it is the main thread's.

#include "core/api.h"
#include "gfx/gfx.h"
#include "gfx/gpu.h"
#include "cog.h"

static struct {
    WGPUCommandEncoder encoder; // the frame's, while rendering
    // The pass begun, if any: whether there is one, and while it is encoded, its encoder and what it draws into, its
    // textures held. One refused, or whose textures are not ready, draws nothing.
    bool in_pass;
    WGPURenderPassEncoder pass;
    cog_gfx_pass_plan plan;
} frame;

// The main thread's, from acquiring a target to presenting it: while the render callback runs.
static thread_local bool rendering;

bool cog_gfx_rendering(void) {
    return rendering;
}

WGPUCommandEncoder cog_gfx_frame_encoder(void) {
    return frame.encoder;
}

// ---- Frames

cog_gfx_texture cog_gfx_frame_begin(const cog_gfx_object *screen, cog_gfx_texture target) {
    cog_gfx_follow_screen(cog_gfx_mip_size(&screen->texture, 0));
    frame.encoder = wgpuDeviceCreateCommandEncoder(cog_gfx_device(), nullptr);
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
    frame.in_pass = false;
    if (!frame.pass) return;
    wgpuRenderPassEncoderEnd(frame.pass);
    wgpuRenderPassEncoderRelease(frame.pass);
    frame.pass = nullptr;
    hold_textures(&frame.plan, false);
    frame.plan = (cog_gfx_pass_plan){};
}

bool cog_gfx_frame_end(bool submit) {
    rendering = false;
    end_pass();
    if (submit) {
        WGPUCommandBuffer commands = wgpuCommandEncoderFinish(frame.encoder, nullptr);
        // Submitted at once, the mips of the layers written so far go before the frame's draws.
        cog_gfx_generate_written_mips();
        cog_gfx_uniforms_submit(cog_gfx_queue(), commands);
        wgpuCommandBufferRelease(commands);
    }
    wgpuCommandEncoderRelease(frame.encoder);
    frame.encoder = nullptr;
    if (!submit || cog_gfx_readbacks_held) return false;
    return cog_gfx_readbacks_map();
}

// ---- Passes

bool cog_gfx_may_draw(const char *call) {
    if (!rendering) core_api->fail_at_call(call, "valid only inside the render callback");
    return rendering;
}

bool cog_gfx_in_pass(void) {
    return frame.in_pass;
}

WGPURenderPassEncoder cog_gfx_pass_begun(void) {
    return frame.pass;
}

cog_gfx_targets cog_gfx_pass_targets(void) {
    return frame.plan.targets;
}

cog_size cog_gfx_pass_size(void) {
    return frame.plan.size;
}

bool cog_gfx_pass_renders_into(const cog_gfx_object *texture) {
    if (!texture) return false;
    for (int i = 0; i < 5; i++)
        if (frame.plan.attached[i].texture == texture || frame.plan.attached[i].resolve == texture) return true;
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
    if (frame.in_pass) {
        core_api->fail_at_call(call, "a pass is begun already: end it first");
        return;
    }
    // Refused or not ready, it is begun still, drawing nothing until it ends.
    frame.in_pass = true;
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
    frame.plan = plan;
    frame.pass = wgpuCommandEncoderBeginRenderPass(
        frame.encoder, &(WGPURenderPassDescriptor){.colorAttachmentCount = count,
                                                 .colorAttachments = colors,
                                                 .depthStencilAttachment = depth->texture ? &depth_stencil : nullptr});
    // The pass holds its views from here.
    for (uint32_t i = 0; i < viewed.count; i++) wgpuTextureViewRelease(viewed.views[i]);
    viewed.count = 0;
}

void cog_gfx_pass_end(void) {
    static const char call[] = "cog_gfx_pass_end";
    if (!cog_gfx_may_draw(call)) return;
    if (!frame.in_pass) {
        core_api->fail_at_call(call, "no pass is begun");
        return;
    }
    end_pass();
}

