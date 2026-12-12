// gfx's device on the web: none until cog.js implements webgpu.h, so no window renders, every pass is called outside
// the render callback and shaders wait for a device (api.md, Handles and formats, Shaders, Passes).

#include "core/core.h"
#include "gfx/gfx.h"
#include "cog.h"

cog_gfx_format cog_gfx_get_screen_format(void) {
    return COG_GFX_FORMAT_NONE;
}

void cog_gfx_pass_begin(const cog_gfx_pass *) {
    cog_fail_at_call("cog_gfx_pass_begin", "valid only inside the render callback");
}

void cog_gfx_pass_end(void) {
    cog_fail_at_call("cog_gfx_pass_end", "valid only inside the render callback");
}

cog_gfx_compiled cog_gfx_shader_compile(cog_bytes, const cog_wgsl_reflection *, cog_gfx_shader_gpu **, char *, size_t) {
    return COG_GFX_NO_DEVICE;
}

void cog_gfx_shader_release(cog_gfx_shader_gpu *) {}
