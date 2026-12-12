// gfx's functions as stubs: each does nothing and returns its zero value until its ticket implements it,
// moving it out of this file.

#include "core/core.h"
#include "cog.h"

// Handles and formats
bool cog_gfx_is_format_supported(cog_gfx_format) { return false; }
cog_gfx_format cog_gfx_get_screen_format(void) { return 0; }
void cog_on_gfx_lost(cog_event_fn, void *) {}

// Buffers
cog_gfx_buffer cog_gfx_buffer_create(cog_resource, uint32_t, cog_bytes) { return (cog_gfx_buffer){}; }
void cog_gfx_buffer_update(cog_gfx_buffer, uint64_t, cog_bytes) {}
cog_gfx_buffer cog_gfx_buffer_get(const char *) { return (cog_gfx_buffer){}; }
void cog_gfx_buffer_destroy(cog_gfx_buffer) {}

// Textures
cog_gfx_texture cog_gfx_texture_create(cog_resource, const cog_gfx_texture_desc *) { return (cog_gfx_texture){}; }
cog_gfx_texture cog_gfx_texture_create_image(cog_resource, cog_bytes, bool) { return (cog_gfx_texture){}; }
void cog_gfx_texture_update(cog_gfx_texture, const cog_gfx_texture_region *, cog_bytes) {}
void cog_gfx_texture_generate_mips(cog_gfx_texture) {}
cog_size cog_gfx_texture_get_size(cog_gfx_texture) { return (cog_size){}; }
cog_resource_state cog_gfx_texture_get_state(cog_gfx_texture) { return 0; }
cog_gfx_texture cog_gfx_texture_get(const char *) { return (cog_gfx_texture){}; }
void cog_gfx_texture_destroy(cog_gfx_texture) {}

// Samplers
cog_gfx_sampler cog_gfx_sampler_create(cog_resource, const cog_gfx_sampler_desc *) { return (cog_gfx_sampler){}; }
cog_gfx_sampler cog_gfx_sampler_get(const char *) { return (cog_gfx_sampler){}; }
void cog_gfx_sampler_destroy(cog_gfx_sampler) {}

// Atlases
cog_gfx_atlas cog_gfx_atlas_create(cog_resource, const cog_gfx_atlas_desc *) { return (cog_gfx_atlas){}; }
cog_gfx_texture cog_gfx_atlas_get_texture(cog_gfx_atlas) { return (cog_gfx_texture){}; }
cog_gfx_atlas cog_gfx_atlas_get(const char *) { return (cog_gfx_atlas){}; }
void cog_gfx_atlas_destroy(cog_gfx_atlas) {}
cog_gfx_sprite cog_gfx_atlas_insert(cog_resource, cog_gfx_atlas, cog_bytes, cog_size, const cog_gfx_sprite_desc *) { return (cog_gfx_sprite){}; }
cog_gfx_sprite cog_gfx_atlas_insert_image(cog_resource, cog_gfx_atlas, cog_bytes, const cog_gfx_sprite_desc *) { return (cog_gfx_sprite){}; }
cog_gfx_sprite cog_gfx_sprite_get(const char *) { return (cog_gfx_sprite){}; }
void cog_gfx_sprite_update(cog_gfx_sprite, cog_bytes) {}
void cog_gfx_sprite_destroy(cog_gfx_sprite) {}
cog_gfx_sprite_info cog_gfx_sprite_get_info(cog_gfx_sprite) { return (cog_gfx_sprite_info){}; }
cog_resource_state cog_gfx_sprite_get_state(cog_gfx_sprite) { return 0; }

// Fonts
cog_gfx_font cog_gfx_font_create(cog_resource, cog_bytes, const cog_gfx_font_desc *) { return (cog_gfx_font){}; }
cog_gfx_font cog_gfx_font_get(const char *) { return (cog_gfx_font){}; }
void cog_gfx_font_destroy(cog_gfx_font) {}
void cog_gfx_font_set_fallback(cog_gfx_font, cog_gfx_font) {}
cog_gfx_atlas cog_gfx_font_get_atlas(cog_gfx_font) { return (cog_gfx_atlas){}; }
cog_resource_state cog_gfx_font_get_state(cog_gfx_font) { return 0; }
void cog_gfx_font_preload(cog_gfx_font, const char *) {}
cog_gfx_font_metrics cog_gfx_font_get_metrics(cog_gfx_font) { return (cog_gfx_font_metrics){}; }
cog_vec2 cog_gfx_font_measure_text(cog_gfx_font, const char *, const cog_gfx_text_style *) { return (cog_vec2){}; }
uint32_t cog_gfx_font_layout_text(cog_gfx_font, const char *, const cog_gfx_text_style *, cog_gfx_text_glyph *, uint32_t) { return 0; }

// Shaders
cog_gfx_shader cog_gfx_shader_create(cog_resource, const char *, const char *const *, uint32_t) { return (cog_gfx_shader){}; }
cog_gfx_shader cog_gfx_shader_get(const char *) { return (cog_gfx_shader){}; }
cog_resource_state cog_gfx_shader_get_state(cog_gfx_shader) { return 0; }
void cog_gfx_shader_destroy(cog_gfx_shader) {}

// Pipelines
cog_gfx_pipeline cog_gfx_pipeline_create(cog_resource, const cog_gfx_pipeline_desc *) { return (cog_gfx_pipeline){}; }
cog_gfx_pipeline cog_gfx_pipeline_get(const char *) { return (cog_gfx_pipeline){}; }
cog_resource_state cog_gfx_pipeline_get_state(cog_gfx_pipeline) { return 0; }
void cog_gfx_pipeline_destroy(cog_gfx_pipeline) {}

// Passes
void cog_gfx_pass_begin(const cog_gfx_pass *) {}
void cog_gfx_pass_end(void) {}

// Drawing
void cog_gfx_set_pipeline(cog_gfx_pipeline) {}
void cog_gfx_set_vertex_buffers(const cog_gfx_buffer *, uint32_t) {}
void cog_gfx_set_index_buffer(cog_gfx_buffer, cog_gfx_index_format) {}
void cog_gfx_set_binding(cog_gfx_slot, cog_gfx_bind) {}
void cog_gfx_set_group(uint32_t, const cog_gfx_bind *, uint32_t) {}
void cog_gfx_set_viewport(cog_rect) {}
void cog_gfx_set_scissor(cog_rect) {}
void cog_gfx_draw(uint32_t, uint32_t, uint32_t) {}
void cog_gfx_draw_indexed(uint32_t, uint32_t, uint32_t) {}
void cog_gfx_draw_indirect(cog_gfx_buffer, uint64_t) {}
void cog_gfx_draw_indexed_indirect(cog_gfx_buffer, uint64_t) {}
void cog_gfx_dispatch(uint32_t, uint32_t, uint32_t) {}
void cog_gfx_dispatch_indirect(cog_gfx_buffer, uint64_t) {}

// Readback
cog_gfx_readback cog_gfx_read_texture(cog_gfx_texture, const cog_gfx_texture_region *) { return (cog_gfx_readback){}; }
cog_gfx_readback cog_gfx_read_buffer(cog_gfx_buffer, uint64_t, uint64_t) { return (cog_gfx_readback){}; }
cog_gfx_readback_state cog_gfx_readback_poll(cog_gfx_readback) { return 0; }
cog_bytes cog_gfx_readback_get_data(cog_gfx_readback) { return (cog_bytes){}; }
void cog_gfx_readback_close(cog_gfx_readback) {}
