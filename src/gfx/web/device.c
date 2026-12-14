// gfx's device on the web: none until cog.js implements webgpu.h, so no window renders, every pass, draw, dispatch and
// readback is called outside the render callback, shaders and pipelines wait for a device, and so do the uploads of
// buffers, textures and samplers, and no texture format is supported (api.md, Handles and formats, Shaders, Pipelines,
// Passes, Drawing, Readback; gfx.h).

#include "core/core.h"
#include "gfx/gfx.h"
#include "cog.h"

// The web reports no occlusion: no canvas renders until #1616.
bool cog_gfx_window_occluded;

cog_gfx_format cog_gfx_get_screen_format(void) {
    return COG_GFX_FORMAT_NONE;
}

bool cog_gfx_is_format_supported(cog_gfx_format) {
    return false;
}

void cog_gfx_pass_begin(const cog_gfx_pass *) {
    cog_fail_at_call("cog_gfx_pass_begin", "valid only inside the render callback");
}

void cog_gfx_pass_end(void) {
    cog_fail_at_call("cog_gfx_pass_end", "valid only inside the render callback");
}

void cog_gfx_set_pipeline(cog_gfx_pipeline) {
    cog_fail_at_call("cog_gfx_set_pipeline", "valid only inside the render callback");
}

void cog_gfx_set_vertex_buffers(const cog_gfx_buffer *, uint32_t) {
    cog_fail_at_call("cog_gfx_set_vertex_buffers", "valid only inside the render callback");
}

void cog_gfx_set_binding(cog_gfx_slot, cog_gfx_bind) {
    cog_fail_at_call("cog_gfx_set_binding", "valid only inside the render callback");
}

void cog_gfx_set_viewport(cog_rect) {
    cog_fail_at_call("cog_gfx_set_viewport", "valid only inside the render callback");
}

void cog_gfx_set_scissor(cog_rect) {
    cog_fail_at_call("cog_gfx_set_scissor", "valid only inside the render callback");
}

void cog_gfx_set_group(uint32_t, const cog_gfx_bind *, uint32_t) {
    cog_fail_at_call("cog_gfx_set_group", "valid only inside the render callback");
}

void cog_gfx_set_index_buffer(cog_gfx_buffer, cog_gfx_index_format) {
    cog_fail_at_call("cog_gfx_set_index_buffer", "valid only inside the render callback");
}

void cog_gfx_draw(uint32_t, uint32_t, uint32_t) {
    cog_fail_at_call("cog_gfx_draw", "valid only inside the render callback");
}

void cog_gfx_draw_indexed(uint32_t, uint32_t, uint32_t) {
    cog_fail_at_call("cog_gfx_draw_indexed", "valid only inside the render callback");
}

void cog_gfx_draw_indirect(cog_gfx_buffer, uint64_t) {
    cog_fail_at_call("cog_gfx_draw_indirect", "valid only inside the render callback");
}

void cog_gfx_draw_indexed_indirect(cog_gfx_buffer, uint64_t) {
    cog_fail_at_call("cog_gfx_draw_indexed_indirect", "valid only inside the render callback");
}

void cog_gfx_dispatch(uint32_t, uint32_t, uint32_t) {
    cog_fail_at_call("cog_gfx_dispatch", "valid only inside the render callback");
}

void cog_gfx_dispatch_indirect(cog_gfx_buffer, uint64_t) {
    cog_fail_at_call("cog_gfx_dispatch_indirect", "valid only inside the render callback");
}

cog_gfx_readback cog_gfx_read_texture(cog_gfx_texture texture, const cog_gfx_texture_region *) {
    if (texture.id) cog_fail_at_call("cog_gfx_read_texture", "valid only inside the render callback");
    return (cog_gfx_readback){};
}

cog_gfx_readback cog_gfx_read_buffer(cog_gfx_buffer buffer, uint64_t, uint64_t) {
    if (buffer.id) cog_fail_at_call("cog_gfx_read_buffer", "valid only inside the render callback");
    return (cog_gfx_readback){};
}

cog_gfx_compiled cog_gfx_shader_compile(cog_bytes, const cog_wgsl_reflection *, cog_gfx_shader_gpu **,
                                        cog_gfx_refusal *) {
    return COG_GFX_NO_DEVICE;
}

void cog_gfx_shader_release(cog_gfx_shader_gpu *) {}

cog_gfx_compiled cog_gfx_pipeline_compile(const cog_gfx_pipeline_desc *, const cog_gfx_shader_gpu *,
                                          cog_gfx_pipeline_gpu **, char *, size_t) {
    return COG_GFX_NO_DEVICE;
}

void cog_gfx_pipeline_release(cog_gfx_pipeline_gpu *) {}

bool cog_gfx_has_device(void) {
    return false;
}

bool cog_gfx_rendering(void) {
    return false;
}

cog_gfx_targets cog_gfx_pass_targets(void) {
    return (cog_gfx_targets){};
}

cog_size cog_gfx_target_size(void) {
    return (cog_size){};
}

// Never called, with no device.
bool cog_gfx_make(cog_gfx_object *, char *) {
    return false;
}

void cog_gfx_unmake(cog_gfx_object *) {}

// Never called, with no device.
bool cog_gfx_write_texture(const cog_gfx_write *, char *) {
    return false;
}

// Never called, with no device.
bool cog_gfx_write_buffer(const cog_gfx_write *, char *) {
    return false;
}

// Never called, with no device.
bool cog_gfx_generate_mips(cog_gfx_object *, uint32_t, uint32_t, char *) {
    return false;
}

// Never called, with no device.
bool cog_gfx_grow_texture(cog_gfx_object *, char *) {
    return false;
}

// The web's adapter info comes with cog.js's webgpu.h.
const char *cog_gfx_adapter_vendor(void) {
    return "";
}

const char *cog_gfx_adapter_name(void) {
    return "";
}
