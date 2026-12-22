// The device headless gfx stands for: none, so an object is made as soon as base has laid it out, its data freed by
// base as after any upload, and what is written into it dropped; a shader compiles once base has preprocessed and
// reflected it, and a pipeline once base has checked it, so only what a GPU alone would refuse passes (architecture.md,
// Headless gfx; headless.h).

#include "gfx/headless/headless.h"
#include "cog.h"
#include "platform/api.h"

// What stands for every GPU object made: base tells one made from one that is not by its pointer alone.
static char made;

bool cog_gfx_headless_has_device(void) {
    return true;
}

// ---- buffers, textures and samplers

bool cog_gfx_headless_make(cog_gfx_object *object, char[cog_gfx_why_size]) {
    if (cog_gfx_screen_sized(object)) {
        cog_size screen = platform_api->window_reported_size();
        // Made all the same with no screen, which builtin's device, opened with the window, never has to.
        if (screen.w <= 0 || screen.h <= 0) cog_gfx_set_screen_size(object, (cog_size){});
    }
    object->gpu = &made;
    return true;
}

void cog_gfx_headless_unmake(cog_gfx_object *object) {
    object->gpu = nullptr;
}

bool cog_gfx_headless_write_texture(const cog_gfx_write *, char[cog_gfx_why_size]) {
    // Base keeps each texture whose layers were written until a frame generates their mips, and a server renders none:
    // the ones written before are let go of here.
    cog_gfx_generate_written_mips();
    return true;
}

bool cog_gfx_headless_write_buffer(const cog_gfx_write *, char[cog_gfx_why_size]) {
    return true;
}

bool cog_gfx_headless_generate_mips(cog_gfx_object *, uint32_t, uint32_t, char[cog_gfx_why_size]) {
    return true;
}

bool cog_gfx_headless_grow_texture(cog_gfx_object *, char[cog_gfx_why_size]) {
    return true;
}

// ---- shaders and pipelines

cog_gfx_compiled cog_gfx_headless_shader_compile(cog_bytes, const cog_wgsl_reflection *, cog_gfx_shader_gpu **gpu,
                                                 cog_gfx_refusal *) {
    *gpu = (cog_gfx_shader_gpu *)&made;
    return COG_GFX_COMPILED;
}

void cog_gfx_headless_shader_release(cog_gfx_shader_gpu *) {}

cog_gfx_compiled cog_gfx_headless_pipeline_compile(const cog_gfx_pipeline_desc *, const cog_gfx_shader_gpu *,
                                                   cog_gfx_pipeline_gpu **gpu, char *, size_t) {
    *gpu = (cog_gfx_pipeline_gpu *)&made;
    return COG_GFX_COMPILED;
}

void cog_gfx_headless_pipeline_release(cog_gfx_pipeline_gpu *) {}

// ---- facts

bool cog_gfx_headless_is_format_supported(cog_gfx_format format) {
    return format > COG_GFX_FORMAT_NONE && format <= COG_GFX_FORMAT_ASTC_4X4;
}

const char *cog_gfx_headless_adapter_vendor(void) {
    return "";
}

const char *cog_gfx_headless_adapter_name(void) {
    return "";
}

void cog_gfx_headless_wait_for_gpu(void) {}
