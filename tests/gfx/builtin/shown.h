// A texture shown to a probe: one mip of one layer of it drawn over the 16 x 16 target, a pixel for each texel from the
// top left, once its pipeline is ready, for the tests of textures drawn from their data and from image files.

#pragma once

#include "cog.h"
#include "gfx/builtin/gfx.h"
#include "gfx/builtin/probe.h"
#include "test.h"

#include <stdio.h>

// Loads one mip of one layer of a texture, 2D or, with ARRAY, a 2D array, at each pixel of the target, the edge
// texels repeated past the mip's size.
static const char shown_wgsl[] = "#const LEVEL=0\n"
                                 "#const LAYER=0\n"
                                 "#if ARRAY\n"
                                 "@group(0) @binding(0) var picture: texture_2d_array<f32>;\n"
                                 "#else\n"
                                 "@group(0) @binding(0) var picture: texture_2d<f32>;\n"
                                 "#endif\n"
                                 "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {\n"
                                 "    return vec4f(f32(i & 1u) * 4.0 - 1.0, f32(i >> 1u) * 4.0 - 1.0, 0.0, 1.0);\n"
                                 "}\n"
                                 "@fragment fn fs(@builtin(position) at: vec4f) -> @location(0) vec4f {\n"
                                 "    let texel = min(vec2i(at.xy), vec2i(textureDimensions(picture, LEVEL)) - 1);\n"
                                 "#if ARRAY\n"
                                 "    return textureLoad(picture, texel, LAYER, LEVEL);\n"
                                 "#else\n"
                                 "    return textureLoad(picture, texel, LEVEL);\n"
                                 "#endif\n"
                                 "}\n";

// What the render callback draws: shown's texture through its pipeline once given, over a clear of magenta. A shader
// of a test's own may have a sampler at group 0, binding 1, the one given here.
static struct {
    cog_gfx_pipeline pipeline;
    cog_gfx_texture texture;
    cog_gfx_sampler sampler;
} shown;

static inline void render_shown(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 1, 1}}});
    if (shown.pipeline.id) {
        gfx_api->set_pipeline(shown.pipeline);
        gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.texture = shown.texture});
        if (shown.sampler.id)
            gfx_api->set_binding((cog_gfx_slot){0, 1}, (cog_gfx_bind){.sampler = shown.sampler});
        gfx_api->draw(0, 3, 0, 1);
    }
    gfx_api->pass_end();
    probe_read(target);
}

// Draws texture from now on through shader, whose vs covers the target: false if the engine quits before its pipeline
// is ready.
static inline bool show_through(cog_gfx_shader shader, cog_gfx_texture texture) {
    shown.texture = texture;
    shown.pipeline = gfx_api->pipeline_create(core_api->new_resource_id(), &(cog_gfx_pipeline_desc){
                                                                         .shader = shader,
                                                                         .vertex = "vs",
                                                                         .fragment = "fs",
                                                                         .color[0] = COG_GFX_FORMAT_BGRA8_SRGB,
                                                                     });
    while (gfx_api->pipeline_get_state(shown.pipeline) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return false;
    return gfx_api->pipeline_get_state(shown.pipeline) == COG_RESOURCE_READY;
}

// Draws mip of layer of texture from now on, a layer of an array or of 2D texture's 0: false as show_through is.
static inline bool show(cog_gfx_texture texture, uint32_t mip, uint32_t layer, bool array) {
    char level[24], at[24];
    snprintf(level, sizeof level, "LEVEL=%u", mip);
    snprintf(at, sizeof at, "LAYER=%u", layer);
    const char *defines[] = {level, at, "ARRAY"};
    return show_through(gfx_api->shader_create(core_api->new_resource_id(), shown_wgsl, defines, array ? 3 : 2), texture);
}

static inline bool step_until_settled(cog_gfx_texture texture) {
    while (gfx_api->texture_get_state(texture) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return false;
    return true;
}

// Runs body offscreen in a 16 by 16 target, drawing what is shown, failing the child if cog_test_run does.
static inline void run_shown(cog_test_fn body) {
    platform_api->on_render(render_shown, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {16, 16}}, body, nullptr));
}
