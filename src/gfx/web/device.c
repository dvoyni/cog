// gfx's device on the web: none until cog.js implements webgpu.h, so no window renders and every pass is called
// outside the render callback (api.md, Handles and formats, Passes).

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

// The web's adapter info comes with cog.js's webgpu.h.
const char *cog_gfx_adapter_vendor(void) {
    return "";
}

const char *cog_gfx_adapter_name(void) {
    return "";
}
