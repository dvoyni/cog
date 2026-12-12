// gfx's device on the web: none until cog.js implements webgpu.h, so no window renders, every pass is called outside
// the render callback, and the uploads of buffers, textures and samplers wait for a device (api.md, Handles and
// formats, Passes; gfx.h).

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

bool cog_gfx_has_device(void) {
    return false;
}

bool cog_gfx_rendering(void) {
    return false;
}

// Never called, with no device.
bool cog_gfx_make(cog_gfx_object *, char *) {
    return false;
}

void cog_gfx_unmake(cog_gfx_object *) {}
