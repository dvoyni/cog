// Headless gfx's private header: the device it stands for, which makes nothing and takes everything base gives it, and
// what its api does itself, beside base's (architecture.md, Headless gfx; ../builtin/base/base.h).

#ifndef COG_GFX_HEADLESS_H
#define COG_GFX_HEADLESS_H

#include "gfx/builtin/base/base.h"

// ---- The device (device.c)

// The hooks' functions, which cog_gfx_headless_plugin fills cog_gfx_hooks with, as base.h says of each hook: every
// object is made at once and keeps none of its data, every write is taken and dropped, and every shader and pipeline
// base found right compiles. has_device is the api's too: the device is there from the start.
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

// The api's facts of the device: every format is supported, and its vendor and name are "". From any thread.
bool cog_gfx_headless_is_format_supported(cog_gfx_format format);
const char *cog_gfx_headless_adapter_vendor(void);
const char *cog_gfx_headless_adapter_name(void);

// The api's wait_for_gpu: nothing was given to a GPU, so it returns at once.
void cog_gfx_headless_wait_for_gpu(void);

// ---- Not implemented yet (stubs.c): the frames, what draws in them and their readbacks, each named for its field

cog_gfx_format cog_gfx_headless_get_screen_format(void);
void cog_gfx_headless_pass_begin(const cog_gfx_pass *pass);
void cog_gfx_headless_pass_end(void);
void cog_gfx_headless_set_pipeline(cog_gfx_pipeline pipeline);
void cog_gfx_headless_set_vertex_buffers(const cog_gfx_buffer *buffers, uint32_t count);
void cog_gfx_headless_set_index_buffer(cog_gfx_buffer buffer, cog_gfx_index_format format);
void cog_gfx_headless_set_binding(cog_gfx_slot slot, cog_gfx_bind bind);
void cog_gfx_headless_set_group(uint32_t group, const cog_gfx_bind *binds, uint32_t count);
void cog_gfx_headless_set_viewport(cog_rect rect);
void cog_gfx_headless_set_scissor(cog_rect rect);
void cog_gfx_headless_draw(uint32_t first_vertex, uint32_t vertex_count, uint32_t instance_count);
void cog_gfx_headless_draw_indexed(uint32_t first_index, uint32_t index_count, uint32_t instance_count);
void cog_gfx_headless_draw_indirect(cog_gfx_buffer buffer, uint64_t offset);
void cog_gfx_headless_draw_indexed_indirect(cog_gfx_buffer buffer, uint64_t offset);
void cog_gfx_headless_dispatch(uint32_t x, uint32_t y, uint32_t z);
void cog_gfx_headless_dispatch_indirect(cog_gfx_buffer buffer, uint64_t offset);
cog_gfx_readback cog_gfx_headless_read_texture(cog_gfx_texture texture, const cog_gfx_texture_region *region);
cog_gfx_readback cog_gfx_headless_read_buffer(cog_gfx_buffer buffer, uint64_t offset, uint64_t size);
cog_size cog_gfx_headless_target_size(void);
cog_gfx_targets cog_gfx_headless_pass_targets(void);
void cog_gfx_headless_open_window(const cog_gfx_window *window);
void cog_gfx_headless_drop_surface(void);
cog_gfx_texture cog_gfx_headless_acquire_window(void);
void cog_gfx_headless_present_window(void);
void cog_gfx_headless_open_offscreen(cog_size (*pixels)(void));
cog_gfx_texture cog_gfx_headless_acquire_offscreen(void);
void cog_gfx_headless_present_offscreen(void);

#endif // COG_GFX_HEADLESS_H
