// gfx's web private header: what its web sources share, and what its tests reach.

#ifndef COG_GFX_WEB_H
#define COG_GFX_WEB_H

#include "gfx/builtin/gfx.h"
#include "webgpu.h"

// Declares a function cog.js gives game.wasm, as the "cog" module's import of name.
#define COG_JS(name) [[clang::import_module("cog"), clang::import_name(name)]]

// The page's canvas's surface, made from its WebGPU context, which webgpu.h has no source for: NULL where the canvas
// gives none. The format the browser prefers the canvas in, navigator.gpu.getPreferredCanvasFormat()'s, plain.
WGPUSurface cog_gfx_web_canvas_surface(WGPUInstance instance);
WGPUTextureFormat cog_gfx_web_preferred_canvas_format(void);

// For a test's offscreen frames: suspends the game through JSPI until every buffer map asked for so far has its result
// queued for wgpuInstanceProcessEvents.
void cog_gfx_web_wait_for_maps(void);

// As natively wgpuDevicePoll(device, true): waits for every buffer map asked for so far, as cog_gfx_web_wait_for_maps,
// then delivers the results queued, as a test's offscreen frames do and a test reading a texture itself does.
void cog_gfx_web_poll(void);

// For tests: the handles cog.js's webgpu.h holds now, each from its creation until the release of its last reference.
uint32_t cog_gfx_web_handle_count(void);

#endif // COG_GFX_WEB_H
