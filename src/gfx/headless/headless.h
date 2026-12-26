// Headless gfx's private header: the device it stands for, which makes nothing and takes everything base gives it, and
// what its api does itself, beside base's (architecture.md, Headless gfx; ../builtin/base/base.h).

#ifndef COG_GFX_HEADLESS_H
#define COG_GFX_HEADLESS_H

#include "gfx/builtin/base/base.h"

// ---- The device (device.c)

// The hooks' functions, which headless's API constructor fills cog_gfx_hooks with, as base.h says of each hook: every
// object is made at once and keeps none of its data, every write is taken and dropped, every shader and pipeline base
// found right compiles, every pass, draw and dispatch base checked is dropped, and a read's bytes never come. has_device
// is the api's too: the device is there from the start.
bool cog_gfx_headless_has_device(void);
bool cog_gfx_headless_make(cog_gfx_object *object, char why[cog_gfx_why_size]);
void cog_gfx_headless_unmake(cog_gfx_object *object);
bool cog_gfx_headless_write_texture(const cog_gfx_write *write, char why[cog_gfx_why_size]);
bool cog_gfx_headless_write_buffer(const cog_gfx_write *write, char why[cog_gfx_why_size]);
bool cog_gfx_headless_generate_mips(cog_gfx_object *texture, uint32_t layer, uint32_t count,
                                    char why[cog_gfx_why_size]);
bool cog_gfx_headless_grow_texture(cog_gfx_object *texture, char why[cog_gfx_why_size]);
cog_gfx_compiled cog_gfx_headless_shader_compile(cog_bytes text, const cog_wgsl_reflection *reflection,
                                                 cog_gfx_shader_gpu **gpu, cog_gfx_refusal *refusal);
void cog_gfx_headless_shader_release(cog_gfx_shader_gpu *gpu);
cog_gfx_compiled cog_gfx_headless_pipeline_compile(const cog_gfx_pipeline_desc *desc, const cog_gfx_shader_gpu *shader,
                                                   cog_gfx_pipeline_gpu **gpu, char *why, size_t why_size);
void cog_gfx_headless_pipeline_release(cog_gfx_pipeline_gpu *gpu);
void cog_gfx_headless_encode_pass_begin(const cog_gfx_pass_plan *plan);
void cog_gfx_headless_encode_pass_end(void);
cog_gfx_uniform cog_gfx_headless_uniform_write(cog_bytes data);
void cog_gfx_headless_encode_draw(const cog_gfx_draw_plan *plan, const char *call);
void cog_gfx_headless_encode_dispatch(const cog_gfx_dispatch_plan *plan, const char *call);
void cog_gfx_headless_encode_viewport(cog_rect rect);
void cog_gfx_headless_encode_scissor(cog_rect rect);
void cog_gfx_headless_encode_texture_read(const cog_gfx_object *texture, const cog_gfx_read_plan *plan,
                                          cog_gfx_readback_object *readback, const char *call);
void cog_gfx_headless_encode_buffer_read(const cog_gfx_object *buffer, uint64_t offset, uint64_t size,
                                         cog_gfx_readback_object *readback, const char *call);

// The api's, failing its call, since there is no frame to read.
cog_gfx_readback cog_gfx_headless_read_frame(void);

// The api's facts of the device: every format is supported, and its vendor and name are "". From any thread.
bool cog_gfx_headless_is_format_supported(cog_gfx_format format);
const char *cog_gfx_headless_adapter_vendor(void);
const char *cog_gfx_headless_adapter_name(void);

// The api's: vsync reads on whatever is asked, since nothing is presented. From any thread.
void cog_gfx_headless_set_vsync(bool on);
bool cog_gfx_headless_is_vsync_on(void);

// The frames: the render callback runs from an acquire that gives a target to its present, as on builtin, and what it
// draws, once base has checked it, is dropped.
//
// Opening a window's target or a test's offscreen one makes one of the size the window last reported, in RGBA8_SRGB,
// which the screen format is from then on, NONE before; nothing is ever drawn into the window. Dropping the surface
// leaves no target until the next open. Acquiring gives the target, at the size reported then, which the textures
// following the screen take first; or 0, so that nothing renders, while there is none or it has no area, and in the
// frame that takes a loss lose_device asked for, which loses every resource made. Presenting ends a pass left begun and
// lands the frame's readbacks, FAILED; the window's returns false, since nothing was presented. All of it is the
// main thread's, but the screen format, which any thread reads.
cog_gfx_format cog_gfx_headless_get_screen_format(void);
void cog_gfx_headless_open_window(const cog_gfx_window *window);
void cog_gfx_headless_open_offscreen(cog_size (*pixels)(void));
void cog_gfx_headless_drop_surface(void);
cog_gfx_texture cog_gfx_headless_acquire(void); // the window's and the offscreen target's
void cog_gfx_headless_wait_for_surface(void); // waits for nothing
cog_gfx_texture cog_gfx_headless_acquire_unseen(void); // always 0, since no frame is asked for
bool cog_gfx_headless_present_window(void);
void cog_gfx_headless_present_offscreen(void);
cog_size cog_gfx_headless_target_size(void);

#endif // COG_GFX_HEADLESS_H
