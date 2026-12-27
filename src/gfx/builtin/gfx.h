// Builtin gfx's private header: what its own files share of the device and the drawing, and what its tests read, with
// all of base's.

#ifndef COG_GFX_H
#define COG_GFX_H

#include "gfx/builtin/base/base.h"

// The device's side of base, which builtin's API constructor fills cog_gfx_hooks with, as base.h says of each hook.
bool cog_gfx_has_device(void);
bool cog_gfx_make(cog_gfx_object *object, char why[cog_gfx_why_size]);
void cog_gfx_unmake(cog_gfx_object *object);
bool cog_gfx_write_texture(const cog_gfx_write *write, char why[cog_gfx_why_size]);
bool cog_gfx_write_buffer(const cog_gfx_write *write, char why[cog_gfx_why_size]);
bool cog_gfx_generate_mips(cog_gfx_object *texture, uint32_t layer, uint32_t count, char why[cog_gfx_why_size]);
bool cog_gfx_grow_texture(cog_gfx_object *texture, char why[cog_gfx_why_size]);
cog_gfx_compiled cog_gfx_shader_compile(cog_bytes text, const cog_wgsl_reflection *reflection, cog_gfx_shader_gpu **gpu,
                                        cog_gfx_refusal *refusal);
void cog_gfx_shader_release(cog_gfx_shader_gpu *gpu);
cog_gfx_compiled cog_gfx_pipeline_compile(const cog_gfx_pipeline_desc *desc, const cog_gfx_shader_gpu *shader,
                                          cog_gfx_pipeline_gpu **gpu, char *why, size_t why_size);
void cog_gfx_pipeline_release(cog_gfx_pipeline_gpu *gpu);
void cog_gfx_encode_pass_begin(const cog_gfx_pass_plan *plan);
void cog_gfx_encode_pass_end(void);
cog_gfx_uniform cog_gfx_uniform_write(cog_bytes data);
void cog_gfx_encode_draw(const cog_gfx_draw_plan *plan, const char *call);
void cog_gfx_encode_dispatch(const cog_gfx_dispatch_plan *plan, const char *call);
void cog_gfx_encode_viewport(cog_rect rect);
void cog_gfx_encode_scissor(cog_rect rect);
void cog_gfx_encode_texture_read(const cog_gfx_object *texture, const cog_gfx_read_plan *plan,
                                 cog_gfx_readback_object *readback, const char *call);
void cog_gfx_encode_buffer_read(const cog_gfx_object *buffer, uint64_t offset, uint64_t size,
                                cog_gfx_readback_object *readback, const char *call);

// The device and the window's surface or a test's offscreen target (architecture.md, Graphics, Main loop, Window,
// Errors and Testing). On the web, cog.js's webgpu.h gives the device some frames after the window or a test's offscreen
// run asks for it, as each acquire delivers its answers, and an offscreen cog_test_run waits for it before its body;
// the window's surface is the canvas's, in the browser's preferred format drawn through its sRGB variant, each frame's
// target at the canvas's size then, and the offscreen target is a BGRA8_SRGB texture of the test's size, as on
// desktops. All of it is the main thread's.

// cog_gfx_window, what the system's window gives gfx, is cog/plugins/gfx.h's, for gfx_api->open_window.

// Called by the system's window code once the window has opened: makes the GPU instance, adapter and device, and the
// window's surface, configured opaque where it offers that, else in the first alpha mode it offers, as a copy source,
// at the window's size, in its first sRGB format, BGRA8_SRGB before RGBA8_SRGB, or in a plain format drawn through an
// sRGB view where it offers none. If any of them cannot be made, the engine cannot go on: logs the reason at
// COG_LOG_ERROR and exits the process with code 1. The device's uncaptured errors are logged at COG_LOG_ERROR. Called
// again after cog_gfx_drop_surface, it makes only the new surface, on the same device, in the same format and alpha
// mode, configured at the next acquire.
void cog_gfx_open_window(const cog_gfx_window *window);

// Lets go of the window's surface, its swapchain ended, keeping the device, as Android takes the native window back:
// acquiring renders nothing until cog_gfx_open_window gives a new one. Nothing without a surface, and on the web.
void cog_gfx_drop_surface(void);

// Waits for the GPU to finish the work submitted to it, in gfx's shutdown, as cog_run and cog_test_run end, so the
// process can exit with the driver's threads idle, as lavapipe's crashed at exit while it still compiled a frame's
// shaders. Nothing without a device or once it is lost, whose work may never finish; nothing on the web, whose browser
// finishes it.
void cog_gfx_wait_for_gpu(void);

// gfx_api's wait_for_surface, which cog_run's frames call before they read input: waits until the window's surface has
// a texture for the next frame, as a FIFO present makes it wait for the display, and holds it for the next acquire,
// which then waits for nothing. Nothing where one is held already, without a surface, while the window has no area,
// once the device is lost, and on the web, whose browser waits between frames.
void cog_gfx_wait_for_surface(void);

// gfx_api's acquire_window and present_window, which cog_run's frames call. Acquiring gives the frame's target, the
// window's texture, or 0 to render nothing: before the window opens, while it has no area, and when its texture cannot
// be acquired. Where the system gives none to draw into, as macOS while the window is covered, it gives what
// cog_gfx_acquire_unseen does. A surface outdated, or no longer the window's size, is configured again at the window's
// size, a texture held from before let go, and the textures following the screen are made again at it, as
// cog_gfx_follow_screen makes them. Presenting ends a pass the render left open, submits the frame's commands and
// presents the target. It returns whether the surface took it: natively true once it has presented, and false where
// nothing was presented, as when the device was lost during the frame or the frame was an unseen one; on the web false,
// since the browser shows the canvas itself.
cog_gfx_texture cog_gfx_acquire_window(void);
bool cog_gfx_present_window(void);

// gfx_api's acquire_unseen, which a frame calls in place of the window's or the offscreen target's acquire while the
// window is minimised, its present following as after those: where gfx_api->read_frame asked for a frame, an offscreen
// target of the window's size, let go as it is presented, or the offscreen test's own, and else 0. The window's surface
// is left as it is. Natively it lands the readbacks whose copies are mapped by now too, since no frame may follow.
cog_gfx_texture cog_gfx_acquire_unseen(void);

// For cog_test_run offscreen, in place of the window's: makes the GPU instance, adapter and device with no surface,
// and a render target of pixels' size now in the screen format, BGRA8_SRGB, which the screen format then gives, and
// which can be copied from and sampled. If any of them cannot be made, logs the reason and exits as
// cog_gfx_open_window does.
void cog_gfx_open_offscreen(cog_size (*pixels)(void));

// gfx_api's acquire_offscreen and present_offscreen, which an offscreen cog_test_run's steps call. Acquiring gives
// the offscreen target, or 0 before it is made, made again under the same handle once pixels gives another size, as
// the textures following the screen are; presenting ends a pass the render left open and submits the frame's commands, and where the frame started readbacks, waits for the GPU
// to finish them, so they have landed once it returns.
cog_gfx_texture cog_gfx_acquire_offscreen(void);
void cog_gfx_present_offscreen(void);

// The size of the target the render callback draws into, the window's texture or the offscreen one, for scene's cameras
// and for tests; {0, 0} outside the render callback.
cog_size cog_gfx_target_size(void);

// The GPU adapter's vendor and name, for platform_api->get_platform_info: "" until the device exists, then fixed. From
// any thread.
const char *cog_gfx_adapter_vendor(void);
const char *cog_gfx_adapter_name(void);

// For tests: while set, making the device, or the window's surface, fails, giving this reason.
extern const char *cog_gfx_device_failure;
extern const char *cog_gfx_surface_failure;

// Whether the window's last acquire found it occluded, as behind other windows or on a locked screen, where macOS gives
// no frame to draw; tests read it too. The main thread's.
extern bool cog_gfx_window_occluded;

// For tests: while set, the device is made without the texture compression features the adapter has, so
// gfx_api->is_format_supported is false for every compressed format, and a compressed texture fails.
extern bool cog_gfx_without_compression;

// For tests: while set, the window's surface counts as offering no way to present but FIFO, so vsync stays on.
extern bool cog_gfx_only_vsync_offered;

// For tests: while set, the frames' readbacks' copies are not mapped, so their readbacks stay pending, as a window's do
// until the GPU has finished their frame. The main thread's.
extern bool cog_gfx_readbacks_held;

// ---- The api (architecture.md, Plugins): the functions of gfx's api that builtin's own files implement, base.h's
// beside them, each named gfx_ and its field, in the struct's order, which cog_gfx_builtin_register puts in the api.
bool gfx_is_format_supported(cog_gfx_format format);
cog_gfx_format gfx_get_screen_format(void);
cog_gfx_readback gfx_read_frame(void);
void gfx_set_vsync(bool on);
bool gfx_is_vsync_on(void);

#endif // COG_GFX_H
