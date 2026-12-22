// Headless gfx's functions not implemented yet: its frames, what draws in them and their readbacks (headless.h). Each
// is one line, which check-headers reads.

#include "gfx/headless/headless.h"

cog_gfx_format cog_gfx_headless_get_screen_format(void) { return COG_GFX_FORMAT_NONE; }
void cog_gfx_headless_pass_begin(const cog_gfx_pass *) {}
void cog_gfx_headless_pass_end(void) {}
void cog_gfx_headless_set_pipeline(cog_gfx_pipeline) {}
void cog_gfx_headless_set_vertex_buffers(const cog_gfx_buffer *, uint32_t) {}
void cog_gfx_headless_set_index_buffer(cog_gfx_buffer, cog_gfx_index_format) {}
void cog_gfx_headless_set_binding(cog_gfx_slot, cog_gfx_bind) {}
void cog_gfx_headless_set_group(uint32_t, const cog_gfx_bind *, uint32_t) {}
void cog_gfx_headless_set_viewport(cog_rect) {}
void cog_gfx_headless_set_scissor(cog_rect) {}
void cog_gfx_headless_draw(uint32_t, uint32_t, uint32_t) {}
void cog_gfx_headless_draw_indexed(uint32_t, uint32_t, uint32_t) {}
void cog_gfx_headless_draw_indirect(cog_gfx_buffer, uint64_t) {}
void cog_gfx_headless_draw_indexed_indirect(cog_gfx_buffer, uint64_t) {}
void cog_gfx_headless_dispatch(uint32_t, uint32_t, uint32_t) {}
void cog_gfx_headless_dispatch_indirect(cog_gfx_buffer, uint64_t) {}
cog_gfx_readback cog_gfx_headless_read_texture(cog_gfx_texture, const cog_gfx_texture_region *) { return (cog_gfx_readback){}; }
cog_gfx_readback cog_gfx_headless_read_buffer(cog_gfx_buffer, uint64_t, uint64_t) { return (cog_gfx_readback){}; }
cog_size cog_gfx_headless_target_size(void) { return (cog_size){}; }
cog_gfx_targets cog_gfx_headless_pass_targets(void) { return (cog_gfx_targets){}; }
void cog_gfx_headless_open_window(const cog_gfx_window *) {}
void cog_gfx_headless_drop_surface(void) {}
cog_gfx_texture cog_gfx_headless_acquire_window(void) { return (cog_gfx_texture){}; }
void cog_gfx_headless_present_window(void) {}
void cog_gfx_headless_open_offscreen(cog_size (*)(void)) {}
cog_gfx_texture cog_gfx_headless_acquire_offscreen(void) { return (cog_gfx_texture){}; }
void cog_gfx_headless_present_offscreen(void) {}
