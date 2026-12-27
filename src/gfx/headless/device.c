// The device headless gfx stands for: none, so an object is made as soon as base has laid it out, its data freed by
// base as after any upload, and what is written into it dropped; a shader compiles once base has preprocessed and
// reflected it, and a pipeline once base has checked it, so only what a GPU alone would refuse passes; and the frames,
// drawing into a target with nothing behind it, whose draws base checks and hands here to be dropped, and whose
// readbacks fail as the frame ends (architecture.md, Headless gfx; headless.h).

#include "gfx/headless/headless.h"
#include "cog.h"
#include "core/api.h"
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
    // The target's, as a game destroying the one it was given cannot take it away.
    if (object->screen) return;
    object->gpu = nullptr;
}

bool cog_gfx_headless_write_texture(const cog_gfx_write *, char[cog_gfx_why_size]) {
    // Base keeps each texture whose layers were written until a frame generates their mips, and a server with no
    // window renders none: the ones written before are let go of here.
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

// ---- what base checked, dropped

void cog_gfx_headless_encode_pass_begin(const cog_gfx_pass_plan *) {}

void cog_gfx_headless_encode_pass_end(void) {}

cog_gfx_uniform cog_gfx_headless_uniform_write(cog_bytes) {
    return (cog_gfx_uniform){.buffer = &made};
}

bool cog_gfx_headless_encode_draw(const cog_gfx_draw_plan *, const char *) {
    return true;
}

bool cog_gfx_headless_encode_dispatch(const cog_gfx_dispatch_plan *, const char *) {
    return true;
}

void cog_gfx_headless_encode_viewport(cog_rect) {}

void cog_gfx_headless_encode_scissor(cog_rect) {}

// ---- readbacks

// The frame's readbacks, pending until its present.
static struct {
    cog_gfx_readback_object **items;
    uint32_t count, capacity;
} pending_reads;

static void add_pending_read(cog_gfx_readback_object *readback) {
    if (pending_reads.count == pending_reads.capacity) {
        pending_reads.capacity = pending_reads.capacity ? pending_reads.capacity * 2 : 4;
        pending_reads.items = core_api->realloc(pending_reads.items, pending_reads.capacity * sizeof *pending_reads.items);
    }
    pending_reads.items[pending_reads.count++] = readback;
}

void cog_gfx_headless_encode_texture_read(const cog_gfx_object *, const cog_gfx_read_plan *,
                                          cog_gfx_readback_object *readback, const char *) {
    add_pending_read(readback);
}

void cog_gfx_headless_encode_buffer_read(const cog_gfx_object *, uint64_t, uint64_t, cog_gfx_readback_object *readback,
                                         const char *) {
    add_pending_read(readback);
}

cog_gfx_readback cog_gfx_headless_read_frame(void) {
    core_api->fail_at_call("gfx_api->read_frame", "headless gfx draws nothing, so there is no frame to read");
    return (cog_gfx_readback){};
}

// ---- frames

static struct {
    bool is_open;           // not before the first open, nor from a drop of the surface to the next
    cog_gfx_object *screen; // the target, kept once opened
    cog_gfx_texture handle;
} target;

// A cog_gfx_format, which updates read, atomically.
static uint32_t screen_format;

cog_gfx_format cog_gfx_headless_get_screen_format(void) {
    return (cog_gfx_format)__atomic_load_n(&screen_format, __ATOMIC_ACQUIRE);
}

static void open_target(void) {
    target.is_open = true;
    if (target.screen) return;
    target.screen =
        cog_gfx_screen_create(COG_GFX_FORMAT_RGBA8_SRGB, platform_api->window_reported_size(), &target.handle);
    target.screen->gpu = &made;
    __atomic_store_n(&screen_format, COG_GFX_FORMAT_RGBA8_SRGB, __ATOMIC_RELEASE);
}

void cog_gfx_headless_open_window(const cog_gfx_window *) {
    open_target();
}

void cog_gfx_headless_open_offscreen(cog_size (*)(void)) {
    open_target();
}

void cog_gfx_headless_drop_surface(void) {
    target.is_open = false;
}

void cog_gfx_headless_wait_for_surface(void) {}

cog_gfx_texture cog_gfx_headless_acquire(void) {
    if (!target.is_open) return (cog_gfx_texture){};
    if (cog_gfx_loss_asked()) {
        cog_gfx_lose_made();
        return (cog_gfx_texture){};
    }
    cog_size size = platform_api->window_reported_size();
    if (size.w <= 0 || size.h <= 0) return (cog_gfx_texture){};
    cog_gfx_set_screen_size(target.screen, size);
    cog_gfx_follow_screen(size);
    cog_gfx_set_rendering(true);
    return target.handle;
}

cog_gfx_texture cog_gfx_headless_acquire_unseen(void) {
    return (cog_gfx_texture){};
}

void cog_gfx_headless_present_offscreen(void) {
    if (!cog_gfx_rendering()) return;
    cog_gfx_set_rendering(false);
    cog_gfx_end_open_pass();
    cog_gfx_generate_written_mips();
    for (uint32_t i = 0; i < pending_reads.count; i++)
        cog_gfx_readback_land(pending_reads.items[i], (cog_bytes){});
    pending_reads.count = 0;
}

bool cog_gfx_headless_present_window(void) {
    cog_gfx_headless_present_offscreen();
    return false;
}

cog_size cog_gfx_headless_target_size(void) {
    return cog_gfx_rendering() ? cog_gfx_shape_size_get(&target.screen->texture) : (cog_size){};
}

// ---- facts

bool cog_gfx_headless_is_format_supported(cog_gfx_format format) {
    return format > COG_GFX_FORMAT_NONE && format <= cog_gfx_last_format;
}

const char *cog_gfx_headless_adapter_vendor(void) {
    return "";
}

const char *cog_gfx_headless_adapter_name(void) {
    return "";
}

void cog_gfx_headless_set_vsync(bool) {}

bool cog_gfx_headless_is_vsync_on(void) {
    return true;
}
