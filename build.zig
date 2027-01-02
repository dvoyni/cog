const std = @import("std");
const builtin = @import("builtin");

/// The one Zig cog builds with. build.zig.zon's minimum is only advice, so
/// any other version stops here (architecture.md, Build).
const zig_version: std.SemanticVersion = .{ .major = 0, .minor = 17, .patch = 1 };

comptime {
    if (builtin.zig_version.order(zig_version) != .eq)
        @compileError(std.fmt.comptimePrint(
            "cog builds with Zig {f}, found {f}",
            .{ zig_version, builtin.zig_version },
        ));
}

/// cog's C sources, by directory under `src/`, grouped by module, then by
/// implementation: `<module>/<implementation>/` and the OS directories under
/// it, builtin's first (architecture.md, Repository). A directory named after
/// an `OsDir` compiles only for that OS or group; any other, for every target.
const sources = [_]Sources{
    // The registry, a stretch of frames' metrics and the tool that gives one, outside every implementation.
    .{ .dir = "core", .files = &.{ "builtin_mcp_tools.c", "builtins.c", "builtins_3d.c", "mcp.c", "metrics_stretch.c", "plugin.c", "traits.c" } },
    .{ .dir = "core/builtin", .files = &.{ "api.c", "arena.c", "data.c", "error.c", "handle.c", "job.c", "loader.c", "log.c", "memory.c", "metrics.c", "metrics_memory.c", "metrics_text.c", "random.c", "resource.c", "string.c", "sync.c" } },
    .{ .dir = "core/builtin/posix", .files = &.{ "folder.c", "thread.c", "time.c", "wait.c" } },
    .{ .dir = "core/builtin/apple", .files = &.{"wait.c"} },
    .{ .dir = "core/builtin/windows", .files = &.{ "folder.c", "thread.c", "time.c", "wait.c" } },
    .{ .dir = "core/builtin/android", .files = &.{"java.c"} },
    .{ .dir = "core/builtin/web", .files = &.{ "folder.c", "time.c", "wait.c" } },
    // cog_run and cog_test_run, and the tools for an agent, outside every implementation.
    .{ .dir = "platform", .files = &.{ "mcp.c", "run.c" } },
    .{ .dir = "platform/builtin", .files = &.{ "api.c", "device.c", "gamepad_family.c" } },
    // What reaches no device, for another implementation too: the loop with the tests' steps, the events, the input, the
    // window's records, the device calls' checks, the machine's info, the web's entry points, and the files with their packs and disks, native/disk.c's backend over each
    // system's calls, folders and names' case, and on Android the APK's assets too.
    .{ .dir = "platform/builtin/base", .files = &.{ "device.c", "events.c", "files.c", "fs.c", "info.c", "input.c", "library.c", "loop.c", "pack.c", "test.c", "text_input.c", "window.c" } },
    .{ .dir = "platform/builtin/base/native", .files = &.{ "disk.c", "registered.c", "sleep.c" } },
    // Loading libraries, which iOS links statically.
    .{ .dir = "platform/builtin/base/native", .files = &.{"library.c"}, .except = &.{.ios} },
    .{ .dir = "platform/builtin/base/posix", .files = &.{"library.c"}, .except = &.{.ios} },
    .{ .dir = "platform/builtin/base/posix", .files = &.{"disk.c"} },
    // /proc's fields.
    .{ .dir = "platform/builtin/base/posix", .files = &.{"proc.c"}, .only = &.{ .linux, .android } },
    .{ .dir = "platform/builtin/base/apple", .files = &.{ "disk.c", "info.c" } },
    .{ .dir = "platform/builtin/base/linux", .files = &.{ "disk.c", "info.c" } },
    .{ .dir = "platform/builtin/base/macos", .files = &.{"info.c"} },
    .{ .dir = "platform/builtin/base/ios", .files = &.{"info.m"} },
    .{ .dir = "platform/builtin/base/web", .files = &.{ "disk.c", "frame.c", "info.c", "run.c" } },
    .{ .dir = "platform/builtin/base/windows", .files = &.{ "disk.c", "info.c", "library.c" } },
    .{ .dir = "platform/builtin/base/android", .files = &.{ "assets.c", "disk.c", "info.c" } },
    // The keys of evdev codes, which Linux's keys and Android's scan codes are.
    .{ .dir = "platform/builtin/posix", .files = &.{"evdev_keys.c"}, .only = &.{ .linux, .android } },
    .{ .dir = "platform/builtin/apple", .files = &.{ "gamepads.m", "keys.c" } },
    .{ .dir = "platform/builtin/linux", .files = &.{ "bundle.c", "dbus.c", "device.c", "gamepads.c", "ibus.c", "keyboard.c", "run.c", "wayland.c", "wayland_cursor.c", "wayland_icon.c", "wayland_keys.c", "wayland_mouse.c", "wayland_window.c", "x11.c", "x11_cursor.c", "x11_display.c", "x11_keys.c", "x11_mouse.c", "x11_window.c" } },
    .{ .dir = "platform/builtin/macos", .files = &.{ "cursor.m", "device.c", "keys.m", "mouse.m", "nswindow.m", "run.m", "text.m", "url.m" } },
    .{ .dir = "platform/builtin/ios", .files = &.{ "device.m", "keyboard.m", "keys.c", "log.c", "run.m", "touches.c", "window.m" } },
    // SDL_GameControllerDB's mappings, embedded where gamepads are mapped through it, and Steam's file on the
    // pads behind its virtual ones.
    .{ .dir = "platform/builtin/native", .files = &.{ "gamepad_mappings.c", "steam_gamepads.c" }, .only = &gamepad_database_systems },
    .{ .dir = "platform/builtin/web", .files = &.{ "cursor.c", "device.c", "display.c", "gamepads.c", "keyboard.c", "pointer.c", "run.c", "window.c" } },
    .{ .dir = "platform/builtin/windows", .files = &.{ "cursor.c", "device.c", "dinput.c", "gamepads.c", "hwnd.c", "input_pane.c", "keys.c", "mouse.c", "run.c", "text.c" } },
    .{ .dir = "platform/builtin/android", .files = &.{ "activity.c", "app_files.c", "device.c", "gamepads.c", "input.c", "insets.c", "log.c", "run.c", "text.c", "window.c" } },
    .{ .dir = "platform/headless", .files = &.{ "api.c", "device.c", "run.c", "window.c" } },
    .{ .dir = "platform/headless/native", .files = &.{"run.c"} },
    .{ .dir = "platform/headless/posix", .files = &.{"signals.c"} },
    .{ .dir = "platform/headless/windows", .files = &.{"console.c"} },
    .{ .dir = "platform/headless/web", .files = &.{"run.c"} },
    // The decoders, no module, those that compile a vendored library in vendor_sources, and those over one of several
    // files in vendor_libraries.
    .{ .dir = "decoder", .files = &.{ "builtins.c", "decoder.c", "ktx2.c", "ogg.c" } },
    .{ .dir = "decoder/web", .files = &.{ "decode.c", "exact_png.c", "headers.c", "image.c", "jpeg.c", "mp3.c", "opus.c", "png.c", "sound.c", "stream.c", "vorbis.c", "wav.c", "wav_stream.c", "webp.c" } },
    // The JSON reader and writer, no module either.
    .{ .dir = "json", .files = &.{ "double.c", "json.c", "writer.c" } },
    // The loader of glTF models, no module either.
    .{ .dir = "gltf", .files = &.{ "artist_levels.c", "clips.c", "loader.c", "mesh_levels.c", "mesh_lods.c", "morph_mesh_lods.c", "settings.c", "skeletons.c", "structure.c", "targets.c" } }, // and meshopt.c, in vendor_libraries
    .{ .dir = "gfx/builtin/base", .files = &.{ "atlas.c", "buffer.c", "default_font.c", "draw.c", "embedded.c", "font.c", "image.c", "image_array.c", "image_memory.c", "includes.c", "loss.c", "packer.c", "pass.c", "pipeline.c", "plugin.c", "preprocessor.c", "readback.c", "reflect.c", "sampler.c", "screen.c", "sdf.c", "shader.c", "text.c", "texture.c", "upload.c" } },
    .{ .dir = "gfx/builtin", .files = &.{ "api.c", "error_scopes.c", "gpu_draw.c", "gpu_frame.c", "gpu_groups.c", "gpu_mips.c", "gpu_objects.c", "gpu_pipeline.c", "gpu_readback.c", "gpu_shader.c", "gpu_uniforms.c" } },
    .{ .dir = "gfx/builtin/native", .files = &.{ "device.c", "gpu_time.c" } },
    .{ .dir = "gfx/builtin/web", .files = &.{ "bitmap.c", "device.c", "webgpu.c" } },
    .{ .dir = "gfx/headless", .files = &.{ "api.c", "device.c" } },
    .{ .dir = "gfx", .files = &.{"mcp.c"} },
    .{ .dir = "network/builtin", .files = &.{"api.c"} },
    .{ .dir = "network/builtin/base", .files = &.{ "check.c", "lock.c", "redirect.c", "request.c", "websocket.c" } },
    // The WebSocket protocol, where the system's client has none.
    .{ .dir = "network/builtin/base", .files = &.{ "framing.c", "handshake.c" }, .only = &.{ .linux, .android } },
    .{ .dir = "network/builtin/linux", .files = &.{ "curl.c", "request.c", "websocket.c" } },
    .{ .dir = "network/builtin/windows", .files = &.{ "request.c", "session.c", "websocket.c" } },
    .{ .dir = "network/builtin/apple", .files = &.{ "request.m", "session.m", "websocket.m" } },
    .{ .dir = "network/builtin/android", .files = &.{ "java.c", "request.c", "websocket.c" } },
    .{ .dir = "network/builtin/web", .files = &.{ "request.c", "websocket.c" } },
    .{ .dir = "network/headless", .files = &.{"api.c"} },
    .{ .dir = "audio/builtin", .files = &.{ "api.c", "hold.c" } },
    .{ .dir = "audio/builtin/base", .files = &.{ "bus.c", "hooks.c", "loaders.c", "sound.c", "spatial.c", "stream.c", "voice.c" } },
    .{ .dir = "audio/builtin/android", .files = &.{"outputs.c"} },
    .{ .dir = "audio/builtin/ios", .files = &.{"session.m"} },
    .{ .dir = "audio/builtin/linux", .files = &.{"system.c"} },
    .{ .dir = "audio/builtin/macos", .files = &.{"outputs.c"} },
    .{ .dir = "audio/builtin/web", .files = &.{ "mix.c", "sound.c" } },
    .{ .dir = "audio/headless", .files = &.{ "api.c", "mix.c" } },
    .{ .dir = "audio", .files = &.{"mcp.c"} },
    .{ .dir = "ecs/builtin", .files = &.{ "api.c", "command.c", "component.c", "component_json.c", "component_write_json.c", "entity_read_json.c", "entity_write_json.c", "prefab.c", "prefab_file.c", "prefab_load.c", "prefab_serialize.c", "query.c", "storage.c", "string.c", "world.c", "world_read_json.c", "world_write_json.c" } },
    .{ .dir = "ecs", .files = &.{ "mcp.c", "world_tree.c" } },
    .{ .dir = "scene", .files = &.{ "material_form.c", "material_loader.c", "material_parts.c", "text_form.c" } },
    .{ .dir = "scene/builtin", .files = &.{ "animation.c", "api.c", "camera.c", "components.c", "debug.c", "detail.c", "detail_settings.c", "drawing.c", "embedded.c", "entity.c", "fog.c", "given.c", "glyphs.c", "levels.c", "light.c", "lods.c", "material.c", "mesh.c", "mirror.c", "moved.c", "pick.c", "render.c", "runs.c", "scene.c", "shadow_calls.c", "shadow_fit.c", "shadow_kept.c", "shadow_maps.c", "shadow_settings.c", "shadow_spots.c", "shadows.c", "sound.c", "sprite.c", "text.c", "transform.c", "tree.c", "variants.c" } },
    .{ .dir = "mesh_anim", .files = &.{"morph_extras.c"} },
    .{ .dir = "mesh_anim/builtin", .files = &.{ "api.c", "asked.c", "bind.c", "body_part.c", "box.c", "character.c", "components.c", "crowd.c", "draw.c", "embedded.c", "fade.c", "join.c", "joint.c", "kept_box.c", "kept_pose.c", "match.c", "mix.c", "morph_box.c", "morph_draw.c", "morph_mesh.c", "morph_play.c", "morph_weight.c", "motion.c", "playing.c", "pose.c", "settings.c", "skeleton.c", "skin.c", "skin_box.c", "turn.c", "world_query.c" } },
    .{ .dir = "terrain/builtin", .files = &.{ "api.c", "changes.c", "embedded.c", "given.c", "gpu_copy.c", "grounds.c", "holes.c", "loader.c", "normals.c", "patches.c", "questions.c", "settings.c", "terrain.c" } },
    .{ .dir = "ui/builtin", .files = &.{ "api.c", "clip.c", "components.c", "drag_scroll.c", "field.c", "focus.c", "layout.c", "pointer.c", "scroll.c", "ui.c" } },
    .{ .dir = "ui", .files = &.{"mcp.c"} },
    .{ .dir = "tween/builtin", .files = &.{ "api.c", "easing.c", "marker.c", "override.c", "path.c", "sequence.c", "timeline.c" } },
    .{ .dir = "storefront/standalone", .files = &.{"api.c"} },
    .{ .dir = "storefront/steam", .files = &.{ "api.c", "browser.c", "keyboard.c", "language.c", "open.c", "stats.c", "store_page.c" }, .except = &.{ .web, .ios, .android } },
    // Where there is no Steam, the plugin registers nothing.
    .{ .dir = "storefront/steam", .files = &.{"unsupported.c"}, .only = &.{ .web, .ios, .android } },
    .{ .dir = "localization/builtin", .files = &.{ "api.c", "closest_language.c", "format.c", "number.c", "plural.c", "string_table.c", "strings_file.c", "tag.c" } },
    .{ .dir = "mcp/builtin", .files = &.{ "arguments.c", "call.c", "json.c", "picture.c", "tool.c" } },
    // A page cannot listen, so the web has the api alone, whose tools are never called.
    .{ .dir = "mcp/builtin", .files = &.{ "api.c", "http.c", "protocol.c", "server.c" }, .except = &.{.web} },
    .{ .dir = "mcp/builtin/posix", .files = &.{"socket.c"} },
    .{ .dir = "mcp/builtin/windows", .files = &.{"socket.c"} },
    .{ .dir = "mcp/builtin/web", .files = &.{"api.c"} },
};

/// The WGSL cog's sources embed, by folder under `src/`, as `stripWgslSources`
/// writes it.
const wgsl_sources = [_]Sources{
    .{ .dir = "gfx/builtin/wgsl", .files = &.{"mips.wgsl"} },
    .{ .dir = "scene/builtin/wgsl", .files = &.{ "clear.wgsl", "debug.wgsl", "face_camera.wgsl", "fade.wgsl", "fog.wgsl", "fog_background.wgsl", "lighting.wgsl", "lit.wgsl", "material.wgsl", "morph.wgsl", "moved.wgsl", "no_shadows.wgsl", "packed_normal.wgsl", "scene.wgsl", "shadows.wgsl", "skin.wgsl", "sprite.wgsl", "sprite_shader.wgsl", "text.wgsl", "text_shader.wgsl", "unlit.wgsl" } },
    .{ .dir = "mesh_anim/builtin/wgsl", .files = &.{"morph_dispatch.wgsl"} },
    .{ .dir = "terrain/builtin/wgsl", .files = &.{ "ground.wgsl", "terrain.wgsl", "terrain_shader.wgsl" } },
};

/// The systems whose libraries embed SDL_GameControllerDB (architecture.md, Input).
const gamepad_database_systems = [_]OsDir{ .windows, .linux };

/// The include directories of cog's own sources.
const include_dirs = [_][]const u8{ "include", "src" };

/// The files under `src/` that each compile one vendored C library with
/// internal linkage (architecture.md, Libraries), and the vendor/ folders
/// they include.
const vendor_sources = [_]Sources{
    // miniaudio's engine and devices, which the web has none of.
    .{ .dir = "audio/builtin", .files = &.{"miniaudio.c"}, .except = &.{ .ios, .web } },
    // miniaudio's devices on iOS must compile as Objective-C (architecture.md, Platform code).
    .{ .dir = "audio/builtin/ios", .files = &.{"miniaudio.m"} },
    // The decoders, a library once for each format, so that a game links those it registers alone.
    .{ .dir = "decoder/native", .files = &.{ "exact_png.c", "jpeg.c", "mp3.c", "png.c", "vorbis.c", "wav.c" } },
    .{ .dir = "gfx/builtin/base", .files = &.{"stb_truetype.c"} },
    .{ .dir = "gfx", .files = &.{"stb_image_write.c"}, .except = &.{.web} },
    // The Wayland protocols' code, under names of cog's own rather than internal, since the window's several files
    // call it (wayland.h).
    .{ .dir = "platform/builtin/linux", .files = &.{"wayland_protocols.c"} },
};
const vendor_include_dirs = [_][]const u8{ "vendor/miniaudio", "vendor/stb", "vendor/webgpu" };

/// A vendored library of several files, which internal linkage cannot hide,
/// since they call each other: each is compiled as it is, its symbols under
/// names of cog's own (architecture.md, Libraries).
const VendorLibrary = struct {
    /// Its folder under `vendor/`.
    name: []const u8,
    /// The one file of cog's that calls it: a target or a part of cog's
    /// sources has the library where it has that file, and a game links it
    /// with that file, or not at all.
    caller: Sources,
    /// Its own include folders, in its folder, which its files and its caller
    /// alone see.
    include_dirs: []const []const u8 = &.{"."},
    /// Its licences, in its folder, for NOTICES.txt.
    licences: []const []const u8,
    /// Whether its files are C++, which must need no C++ library.
    is_cpp: bool = false,
    /// The header included ahead of each file, which names its symbols after
    /// cog, by its path in cog's folder.
    config: []const u8,
    files: []const []const u8,
    /// Of one CPU's SIMD: its files, which compile for no other, and the
    /// options that have every file use it.
    cpu_files: []const struct { arch: std.Target.Cpu.Arch, files: []const []const u8, flags: []const []const u8 } = &.{},
    /// Its own options, which check-vendor's copy under its own names has too.
    flags: []const []const u8,

    /// Adds its files to `mod` with `flags` beside its own.
    fn addFiles(l: VendorLibrary, b: *std.Build, mod: *std.Build.Module, flags: []const []const u8) void {
        var cpu_flags: []const []const u8 = &.{};
        var cpu_files: []const []const u8 = &.{};
        for (l.cpu_files) |c| if (c.arch == mod.resolved_target.?.result.cpu.arch) {
            cpu_flags = c.flags;
            cpu_files = c.files;
        };
        const all = std.mem.concat(b.allocator, []const u8, &.{ flags, l.flags, cpu_flags, l.includeFlags(b) }) catch @panic("OOM");
        const files = std.mem.concat(b.allocator, []const u8, &.{ l.files, cpu_files }) catch @panic("OOM");
        mod.addCSourceFiles(.{ .root = b.path(b.fmt("vendor/{s}", .{l.name})), .files = files, .flags = all });
    }

    /// Adds it to cog's `mod`, its symbols under cog's names, and its caller.
    /// Each function has a section, the caller's too, so that a linker drops
    /// those nothing calls on Linux and Windows, as Apple's does unasked.
    fn addToCog(l: VendorLibrary, b: *std.Build, mod: *std.Build.Module) void {
        const config = b.root.joinString(b.allocator, l.config) catch @panic("OOM");
        const own_flags: []const []const u8 = if (l.is_cpp) &.{"-fvisibility=hidden"} else &c_flags;
        l.addFiles(b, mod, std.mem.concat(b.allocator, []const u8, &.{ own_flags, &.{ "-ffunction-sections", "-fdata-sections", "-include", config } }) catch @panic("OOM"));
        const flags = std.mem.concat(b.allocator, []const u8, &.{ &c_flags, &.{"-ffunction-sections"}, l.includeFlags(b) }) catch @panic("OOM");
        mod.addCSourceFiles(.{ .root = b.path(b.fmt("src/{s}", .{l.caller.dir})), .files = l.caller.files, .flags = flags });
    }

    fn includeFlags(l: VendorLibrary, b: *std.Build) []const []const u8 {
        const flags = b.allocator.alloc([]const u8, l.include_dirs.len) catch @panic("OOM");
        for (flags, l.include_dirs) |*flag, dir|
            flag.* = b.fmt("-I{s}", .{b.root.joinString(b.allocator, b.fmt("vendor/{s}/{s}", .{ l.name, dir })) catch @panic("OOM")});
        return flags;
    }
};
const vendor_libraries = [_]VendorLibrary{
    .{
        .name = "libwebp",
        .caller = .{ .dir = "decoder/native", .files = &.{"webp.c"} },
        .licences = &.{ "COPYING", "PATENTS" },
        .config = "src/decoder/native/webp_config.h",
        .files = &.{
            "src/dec/alpha_dec.c",           "src/dec/buffer_dec.c",               "src/dec/frame_dec.c",
            "src/dec/io_dec.c",              "src/dec/quant_dec.c",                "src/dec/tree_dec.c",
            "src/dec/vp8_dec.c",             "src/dec/vp8l_dec.c",                 "src/dec/webp_dec.c",
            "src/dsp/alpha_processing.c",    "src/dsp/alpha_processing_neon.c",    "src/dsp/alpha_processing_sse2.c",
            "src/dsp/cpu.c",                 "src/dsp/dec.c",                      "src/dsp/dec_clip_tables.c",
            "src/dsp/dec_neon.c",            "src/dsp/dec_sse2.c",                 "src/dsp/filters.c",
            "src/dsp/filters_neon.c",        "src/dsp/filters_sse2.c",             "src/dsp/lossless.c",
            "src/dsp/lossless_neon.c",       "src/dsp/lossless_sse2.c",            "src/dsp/rescaler.c",
            "src/dsp/rescaler_neon.c",       "src/dsp/rescaler_sse2.c",            "src/dsp/upsampling.c",
            "src/dsp/upsampling_neon.c",     "src/dsp/upsampling_sse2.c",          "src/dsp/yuv.c",
            "src/dsp/yuv_neon.c",            "src/dsp/yuv_sse2.c",                 "src/utils/bit_reader_utils.c",
            "src/utils/color_cache_utils.c", "src/utils/filters_utils.c",          "src/utils/huffman_utils.c",
            "src/utils/palette.c",           "src/utils/quant_levels_dec_utils.c", "src/utils/random_utils.c",
            "src/utils/rescaler_utils.c",    "src/utils/thread_utils.c",           "src/utils/utils.c",
        },
        // RGBA alone, unscaled. A target's CPU that has SSE4.1 and AVX2, as the host's may, is taken for one of SSE2,
        // whose files alone are here (webp_config.h). Volatile accesses order the others of their thread, for the
        // functions libwebp picks at its first decode (webp.c).
        .flags = &.{ "-DWEBP_REDUCE_SIZE", "-DWEBP_REDUCE_CSP", "-DWEBP_DISABLE_STATS", "-U__SSE4_1__", "-U__AVX2__", "-fms-volatile" },
    },
    .{
        .name = "libopus",
        .caller = .{ .dir = "decoder/native", .files = &.{"opus.c"} },
        .include_dirs = &.{ ".", "include", "celt", "silk" },
        .licences = &.{"COPYING"},
        .config = "src/decoder/native/opus_config.h",
        .files = &.{
            "src/extensions.c",                "src/opus.c",                        "src/opus_decoder.c",
            "celt/bands.c",                    "celt/celt.c",                       "celt/celt_decoder.c",
            "celt/celt_lpc.c",                 "celt/cwrs.c",                       "celt/entcode.c",
            "celt/entdec.c",                   "celt/entenc.c",                     "celt/kiss_fft.c",
            "celt/laplace.c",                  "celt/mathops.c",                    "celt/mdct.c",
            "celt/modes.c",                    "celt/pitch.c",                      "celt/quant_bands.c",
            "celt/rate.c",                     "celt/vq.c",                         "silk/bwexpander.c",
            "silk/bwexpander_32.c",            "silk/CNG.c",                        "silk/code_signs.c",
            "silk/dec_API.c",                  "silk/decode_core.c",                "silk/decode_frame.c",
            "silk/decode_indices.c",           "silk/decode_parameters.c",          "silk/decode_pitch.c",
            "silk/decode_pulses.c",            "silk/decoder_set_fs.c",             "silk/gain_quant.c",
            "silk/init_decoder.c",             "silk/lin2log.c",                    "silk/log2lin.c",
            "silk/LPC_analysis_filter.c",      "silk/LPC_fit.c",                    "silk/LPC_inv_pred_gain.c",
            "silk/NLSF2A.c",                   "silk/NLSF_decode.c",                "silk/NLSF_stabilize.c",
            "silk/NLSF_unpack.c",              "silk/pitch_est_tables.c",           "silk/PLC.c",
            "silk/resampler.c",                "silk/resampler_down2.c",            "silk/resampler_down2_3.c",
            "silk/resampler_private_AR2.c",    "silk/resampler_private_down_FIR.c", "silk/resampler_private_IIR_FIR.c",
            "silk/resampler_private_up2_HQ.c", "silk/resampler_rom.c",              "silk/shell_coder.c",
            "silk/sort.c",                     "silk/stereo_decode_pred.c",         "silk/stereo_MS_to_LR.c",
            "silk/sum_sqr_shift.c",            "silk/table_LSF_cos.c",              "silk/tables_gain.c",
            "silk/tables_LTP.c",               "silk/tables_NLSF_CB_NB_MB.c",       "silk/tables_NLSF_CB_WB.c",
            "silk/tables_other.c",             "silk/tables_pitch_lag.c",           "silk/tables_pulses_per_block.c",
        },
        .cpu_files = &.{
            .{
                .arch = .aarch64,
                .files = &.{ "celt/arm/celt_neon_intr.c", "celt/arm/pitch_neon_intr.c", "silk/arm/LPC_inv_pred_gain_neon_intr.c" },
                .flags = &.{ "-DOPUS_ARM_MAY_HAVE_NEON", "-DOPUS_ARM_MAY_HAVE_NEON_INTR", "-DOPUS_ARM_PRESUME_NEON", "-DOPUS_ARM_PRESUME_NEON_INTR", "-DOPUS_ARM_PRESUME_AARCH64_NEON_INTR" },
            },
            .{ .arch = .x86_64, .files = &.{"celt/x86/pitch_sse.c"}, .flags = &.{ "-DOPUS_X86_MAY_HAVE_SSE", "-DOPUS_X86_PRESUME_SSE" } },
        },
        // Its scratch memory is on the stack, and it warns where it is built with no optimization, as Debug is.
        .flags = &.{ "-DOPUS_BUILD", "-DVAR_ARRAYS", "-DHAVE_LRINT", "-DHAVE_LRINTF", "-DOPUS_WILL_BE_SLOW" },
    },
    .{
        .name = "meshoptimizer",
        .caller = .{ .dir = "gltf", .files = &.{"meshopt.c"} },
        .licences = &.{"LICENSE.md"},
        .is_cpp = true,
        .config = "src/gltf/meshopt_config.h",
        .files = &.{ "src/indexcodec.cpp", "src/indexgenerator.cpp", "src/simplifier.cpp", "src/tangentspace.cpp", "src/vcacheoptimizer.cpp", "src/vertexcodec.cpp", "src/vertexfilter.cpp", "src/vfetchoptimizer.cpp" },
        // Exceptions and RTTI would need a C++ library. C++20 lets a negative number be shifted left, as the filter of
        // damaged rotations does, and Debug's checks trap that in an older one.
        .flags = &.{ "-std=c++20", "-fno-exceptions", "-fno-rtti" },
    },
};

/// wayland-scanner's private code in `vendor/wayland/protocols/`, one file per protocol.
const wayland_protocols = [_][]const u8{
    "wayland-protocol.c",
    "xdg-shell-protocol.c",
    "xdg-decoration-unstable-v1-protocol.c",
    "fifo-v1-protocol.c",
    "text-input-unstable-v3-protocol.c",
    "cursor-shape-v1-protocol.c",
    "tablet-v2-protocol.c",
    "relative-pointer-unstable-v1-protocol.c",
    "pointer-constraints-unstable-v1-protocol.c",
    "fractional-scale-v1-protocol.c",
    "viewporter-protocol.c",
    "idle-inhibit-unstable-v1-protocol.c",
    "xdg-toplevel-icon-v1-protocol.c",
};

/// cog's decoders, each the name of its file and of its register call
/// (architecture.md, Decoders).
const decoder_names = [_][]const u8{ "jpeg", "ktx2", "mp3", "opus", "png", "vorbis", "wav", "webp" };

/// The vendor/ folders of Linux's X11, xkbcommon, Wayland and libdecor headers, and of the Wayland protocols' code.
const linux_include_dirs = [_][]const u8{ "vendor/x11/include", "vendor/xkbcommon/include", "vendor/wayland/include", "vendor/libdecor/include", "vendor/wayland/protocols" };

/// The flags every cog source compiles with. Symbols are hidden unless
/// `COG_API` marks them, so the dynamic library exports cog's API only.
/// Objective-C files compile with ARC; C ignores the flag.
const c_flags = [_][]const u8{ "-std=c23", "-fvisibility=hidden", "-fobjc-arc" };

/// Each module's test program, by directory under `tests/`, its files those
/// of `tests/<module>/` and of its `builtin/` and `headless/`, and the release
/// game's, built with its files under `examples/`, as ui's is with the ui
/// example's. Every program is built
/// with the harness's `tests/test.c`, which holds its main (architecture.md,
/// Testing).
const test_programs = [_]Sources{
    .{ .dir = "harness", .files = &.{ "harness_tests.c", "web_tests.c" } },
    .{ .dir = "core", .files = &.{ "arena_tests.c", "handle_tests.c", "log_tests.c", "log_ndebug_tests.c", "memory_tests.c", "metrics_tests.c", "metrics_memory_tests.c", "random_tests.c", "string_tests.c", "time_tests.c", "builtin/error_tests.c", "builtin/job_tests.c", "builtin/loader_tests.c", "builtin/piece_tests.c", "builtin/plugin_tests.c", "builtin/read_tests.c", "builtin/resource_tests.c", "builtin/sync_tests.c" } },
    .{ .dir = "math", .files = &.{"math_tests.c"} },
    // On the web, its disks read what is served beside its page.
    .{ .dir = "platform", .windowed = true, .web_files = "platform/served", .library = "platform/builtin/library/carried.c", .files = &.{ "implementation_tests.c", "locale_browser_tests.c", "registry_tests.c", "web_disk_tests.c", "builtin/android_activity_tests.c", "builtin/android_assets_tests.c", "builtin/android_gamepad_tests.c", "builtin/android_input_tests.c", "builtin/android_insets_tests.c", "builtin/android_lifecycle_tests.c", "builtin/android_log_tests.c", "builtin/android_text_tests.c", "builtin/cog_test_tests.c", "builtin/compose_tests.c", "builtin/cursor_tests.c", "builtin/device_tests.c", "builtin/dinput_tests.c", "builtin/disk_tests.c", "builtin/display_tests.c", "builtin/evdev_tests.c", "builtin/event_tests.c", "builtin/files_tests.c", "builtin/gamecontroller_tests.c", "builtin/gamepad_family_tests.c", "builtin/gamepad_mapping_tests.c", "builtin/gamepad_tests.c", "builtin/ibus_tests.c", "builtin/input_tests.c", "builtin/ios_keys_tests.c", "builtin/ios_touch_tests.c", "builtin/ios_window_tests.c", "builtin/keys_tests.c", "builtin/library_tests.c", "builtin/lifecycle_tests.c", "builtin/loop_tests.c", "builtin/mouse_tests.c", "builtin/pack_disk_tests.c", "builtin/pack_tests.c", "builtin/text_tests.c", "builtin/wayland_keys_tests.c", "builtin/wayland_mouse_tests.c", "builtin/wayland_tests.c", "builtin/web_audio_tests.c", "builtin/web_device_tests.c", "builtin/web_gamepad_tests.c", "builtin/web_keyboard_tests.c", "builtin/web_pointer_tests.c", "builtin/web_window_tests.c", "builtin/win32_keys_tests.c", "builtin/win32_mouse_tests.c", "builtin/win32_tests.c", "builtin/win32_window_tests.c", "builtin/window_tests.c", "builtin/x11_keys_tests.c", "builtin/x11_mouse_tests.c", "builtin/x11_tests.c", "builtin/xinput_tests.c", "headless/metrics_tests.c", "headless/run_tests.c", "headless/window_tests.c" } },
    .{ .dir = "gfx", .windowed = true, .files = &.{ "design_size_tests.c", "implementation_tests.c", "builtin/atlas_loss_tests.c", "builtin/atlas_tests.c", "builtin/bindings_tests.c", "builtin/buffer_tests.c", "builtin/caret_tests.c", "builtin/compressed_tests.c", "builtin/compute_tests.c", "builtin/decoder_tests.c", "builtin/device_tests.c", "builtin/draw_tests.c", "builtin/font_run_tests.c", "builtin/font_tests.c", "builtin/frame_metrics_tests.c", "builtin/glyph_tests.c", "builtin/gpu_time_tests.c", "builtin/icon_tests.c", "builtin/image_array_tests.c", "builtin/image_memory_tests.c", "builtin/image_sdf_tests.c", "builtin/image_tests.c", "builtin/includes_tests.c", "builtin/indexed_tests.c", "builtin/ktx2_tests.c", "builtin/loaders_tests.c", "builtin/loss_tests.c", "builtin/metrics_tests.c", "builtin/pass_tests.c", "builtin/pipeline_tests.c", "builtin/prebaked_tests.c", "builtin/preprocessor_tests.c", "builtin/quit_tests.c", "builtin/readback_tests.c", "builtin/reflect_tests.c", "builtin/resources_tests.c", "builtin/sampler_tests.c", "builtin/screen_tests.c", "builtin/shader_tests.c", "builtin/sprite_tests.c", "builtin/text_tests.c", "builtin/texture_tests.c", "builtin/upload_budget_tests.c", "builtin/web_device_tests.c", "builtin/web_loss_tests.c", "headless/frames_tests.c", "headless/resources_tests.c" } },
    .{ .dir = "decoder", .files = &.{ "exact_png_tests.c", "header_tests.c", "image_tests.c", "ktx2_tests.c", "register_tests.c", "sound_register_tests.c", "sound_tests.c" } },
    .{ .dir = "json", .files = &.{ "json_tests.c", "writer_tests.c" } },
    .{ .dir = "gltf", .files = &.{ "artist_level_tests.c", "clip_tests.c", "fuzz_tests.c", "loader_tests.c", "made_level_tests.c", "mesh_lods_tests.c", "settings_tests.c", "skeleton_tests.c", "target_tests.c" } },
    .{ .dir = "ecs", .files = &.{ "component_write_tests.c", "description_tests.c", "layout_tests.c", "metrics_tests.c", "prefab_file_copy_tests.c", "prefab_file_tests.c", "prefab_load_tests.c", "prefab_part_tests.c", "prefab_resource_tests.c", "prefab_tests.c", "spawn_time_tests.c", "string_tests.c", "world_load_tests.c", "world_save_tests.c", "builtin/addition_tests.c", "builtin/change_tests.c", "builtin/command_tests.c", "builtin/command_thread_tests.c", "builtin/component_tests.c", "builtin/destroy_tests.c", "builtin/query_tests.c", "builtin/removal_tests.c", "builtin/stamp_tests.c", "builtin/storage_tests.c", "builtin/world_tests.c" } },
    .{ .dir = "scene", .shards = 2, .files = &.{ "component_tests.c", "lods_tests.c", "prefab_file_tests.c", "tree_tests.c", "builtin/animation_tests.c", "builtin/batch_tests.c", "builtin/camera_tests.c", "builtin/card_tests.c", "builtin/clip_tests.c", "builtin/clock_tests.c", "builtin/debug_tests.c", "builtin/debug_text_tests.c", "builtin/depth_tests.c", "builtin/design_size_tests.c", "builtin/detail_settings_tests.c", "builtin/detail_tests.c", "builtin/draw_tests.c", "builtin/drawing_tests.c", "builtin/fade_tests.c", "builtin/flipbook_tests.c", "builtin/fog_tests.c", "builtin/forward_tests.c", "builtin/hook_tests.c", "builtin/icon_tests.c", "builtin/level_tests.c", "builtin/light_tests.c", "builtin/lit_tests.c", "builtin/local_bounds_tests.c", "builtin/loss_tests.c", "builtin/material_file_tests.c", "builtin/material_tests.c", "builtin/material_texture_tests.c", "builtin/mesh_extra_tests.c", "builtin/morph_tests.c", "builtin/mesh_tests.c", "builtin/metrics_tests.c", "builtin/mirror_tests.c", "builtin/pass_tests.c", "builtin/pick_tests.c", "builtin/prebaked_tests.c", "builtin/shadow_fit_tests.c", "builtin/shadow_kept_tests.c", "builtin/shadow_maps_tests.c", "builtin/shadow_pipeline_tests.c", "builtin/shadow_settings_tests.c", "builtin/shadow_spot_tests.c", "builtin/shadow_tests.c", "builtin/shadow_variant_tests.c", "builtin/shared_mesh_tests.c", "builtin/skin_tests.c", "builtin/sound_tests.c", "builtin/sprite_slice_tests.c", "builtin/sprite_tests.c", "builtin/text_tests.c", "builtin/tint_tests.c", "builtin/unlit_tests.c", "builtin/update_tests.c", "builtin/var_tests.c", "builtin/variant_tests.c", "builtin/world_tests.c" } },
    .{ .dir = "mesh_anim", .files = &.{ "bind_tests.c", "body_part_tests.c", "box_tests.c", "fade_tests.c", "match_tests.c", "mix_tests.c", "morph_box_tests.c", "morph_mesh_tests.c", "morph_motion_tests.c", "morph_weight_tests.c", "motion_tests.c", "skeleton_tests.c", "skin_tests.c", "turn_tests.c", "builtin/crowd_tests.c", "builtin/draw_tests.c", "builtin/level_tests.c", "builtin/memory_tests.c", "builtin/morph_draw_tests.c", "builtin/morph_level_tests.c", "builtin/morph_pack_tests.c", "builtin/morph_skin_tests.c", "builtin/place_tests.c", "builtin/settings_tests.c", "builtin/shadow_tests.c", "builtin/shown_weight_tests.c" } },
    .{ .dir = "terrain", .files = &.{ "change_tests.c", "file_tests.c", "ground_tests.c", "point_tests.c", "ray_tests.c", "builtin/draw_tests.c", "builtin/fog_tests.c", "builtin/ground_tests.c", "builtin/patch_tests.c", "builtin/settings_tests.c", "builtin/shader_tests.c", "builtin/shadow_tests.c" } },
    .{ .dir = "ui", .shards = 3, .files = &.{ "component_tests.c", "example_tests.c", "metrics_tests.c", "prefab_file_tests.c", "builtin/adjust_tests.c", "builtin/caret_tests.c", "builtin/clip_tests.c", "builtin/composition_tests.c", "builtin/drag_scroll_tests.c", "builtin/draw_tests.c", "builtin/field_tests.c", "builtin/focus_tests.c", "builtin/keeper_tests.c", "builtin/layout_tests.c", "builtin/multiline_tests.c", "builtin/pointer_tests.c", "builtin/scroll_tests.c", "builtin/scrollbar_tests.c", "builtin/state_tests.c", "builtin/text_tests.c", "builtin/update_tests.c", "builtin/wheel_tests.c" }, .game = &.{ "example.c", "helpers.c" } },
    .{ .dir = "tween", .files = &.{ "easing_tests.c", "path_tests.c", "timeline_tests.c", "value_tests.c", "builtin/address_tests.c", "builtin/marker_tests.c", "builtin/override_tests.c", "builtin/sequence_tests.c" } },
    .{ .dir = "storefront", .files = &.{"standalone_tests.c"} },
    .{ .dir = "network", .server = "network/server.js", .files = &.{ "implementation_tests.c", "request_tests.c", "android_request_tests.c", "quit_tests.c", "web_request_tests.c", "web_websocket_tests.c", "websocket_tests.c", "builtin/android_websocket_tests.c", "builtin/curl_tests.c", "builtin/framing_tests.c", "builtin/redirect_tests.c", "builtin/request_tests.c", "builtin/session_tests.c", "builtin/websocket_tests.c", "builtin/winhttp_tests.c", "headless/request_tests.c", "headless/websocket_tests.c" } },
    .{ .dir = "localization", .files = &.{ "closest_language_tests.c", "format_tests.c", "number_tests.c", "plural_tests.c", "string_table_tests.c", "strings_file_tests.c" } },
    .{ .dir = "mcp", .files = &.{ "builtin/audio_tests.c", "builtin/capture_tests.c", "builtin/ecs_tests.c", "builtin/input_tests.c", "builtin/metrics_tests.c", "builtin/protocol_tests.c", "builtin/server_tests.c", "builtin/time_tests.c", "builtin/tool_tests.c", "builtin/ui_tests.c" } },
    // Its web tests play voices with no input, which needs the autoplay rule relaxed.
    .{ .dir = "audio", .files = &.{ "decoder_tests.c", "implementation_tests.c", "builtin/bus_tests.c", "builtin/decode_tests.c", "builtin/hold_tests.c", "builtin/output_tests.c", "builtin/render_tests.c", "builtin/sound_tests.c", "builtin/spatial_tests.c", "builtin/stream_tests.c", "builtin/voice_tests.c", "builtin/webaudio_tests.c", "headless/mix_tests.c", "headless/sound_tests.c" }, .chromium_args = &.{"--autoplay-policy=no-user-gesture-required"} },
    // The binding's tests, in Zig, for a game in Zig.
    .{ .dir = "zig", .files = &.{"zig_tests.c"}, .zig = "bindings/zig/cog_tests.zig" },
    .{ .dir = "wickwalk", .files = &.{"wickwalk_tests.c"}, .game = &wickwalk_files },
};

/// The release game's files but its `main.c`, under `examples/wickwalk/`.
const wickwalk_files = [_][]const u8{ "art.c", "controls.c", "game.c", "levels.c", "mcp.c", "menus.c", "sounds.c" };

/// cogtool's test program, built only for a desktop host, with cogtool's own
/// files but its main.
const cogtool_tests: Sources = .{ .dir = "cogtool", .files = &.{ "android_tests.c", "bundle_tests.c", "cogtool_tests.c", "drawn_landscape_tests.c", "folder_tests.c", "ios_tests.c", "landscape_tests.c", "macos_tests.c", "scratch.c", "traits_tests.c", "web_tests.c" } };

/// The desktop hosts cogtool is built for (architecture.md, Targets).
const tool_hosts = [_]std.Target.Query{
    .{ .cpu_arch = .aarch64, .os_tag = .macos },
    .{ .cpu_arch = .x86_64, .os_tag = .windows, .abi = .gnu },
    .{ .cpu_arch = .aarch64, .os_tag = .windows, .abi = .gnu },
    .{ .cpu_arch = .x86_64, .os_tag = .linux, .abi = .gnu },
    .{ .cpu_arch = .aarch64, .os_tag = .linux, .abi = .gnu },
};

/// Whether `t` is one of the desktop hosts cogtool is built for.
fn isToolHost(t: std.Target) bool {
    if (OsDir.android.builds(t)) return false;
    for (tool_hosts) |q| if (q.cpu_arch == t.cpu.arch and q.os_tag == t.os.tag) return true;
    return false;
}

const Sources = struct {
    dir: []const u8,
    files: []const []const u8,
    /// The OSes or groups whose own directories compile these files instead.
    except: []const OsDir = &.{},
    /// The OSes or groups alone that compile these files, of those their
    /// directory compiles for; empty for all of them.
    only: []const OsDir = &.{},
    /// A test program's game: the files under `examples/<dir>/` it is
    /// built with, all but the game's `main.c`, compiled as an example is.
    game: []const []const u8 = &.{},
    /// A Zig file a test program is built with, as a game in Zig is.
    zig: ?[]const u8 = null,
    /// Options added to Chromium's command line for a test program on the
    /// web, such as `--autoplay-policy=no-user-gesture-required`.
    chromium_args: []const []const u8 = &.{},
    /// A folder under `tests/` whose files are served beside a test
    /// program's page on the web, laid out as an example's (`addShipped`).
    web_files: ?[]const u8 = null,
    /// The server a test program talks to, a file under `tests/` that node
    /// runs, which runs the program on the host, or its device's or the web's
    /// runner, with its port in the environment.
    server: ?[]const u8 = null,
    /// A file under `tests/` that is built into a shared library, whose bytes
    /// a test program embeds as `<carried_library>`, to write out and load;
    /// not on the web and iOS, which load none.
    library: ?[]const u8 = null,
    /// Whether a test program opens windows, as platform's and gfx's do: it
    /// runs while no other windowed program does (`runAlongside`), whole.
    windowed: bool = false,
    /// The shards a test program's run on the host or the web is split
    /// into, run at once, each its own process, which `--shard` names.
    shards: usize = 1,

    /// Whether these files compile for t: any directory but an `OsDir`'s, or
    /// that OS's, unless one of `except` takes them or `only` leaves t out.
    fn buildsFor(s: Sources, t: std.Target) bool {
        if (std.meta.stringToEnum(OsDir, std.fs.path.basename(s.dir))) |os_dir|
            if (!os_dir.builds(t)) return false;
        for (s.except) |os_dir| if (os_dir.builds(t)) return false;
        return OsDir.anyBuilds(s.only, t);
    }
};

/// The directories that hold a module's code for one OS, or for several
/// (architecture.md, Repository).
const OsDir = enum {
    windows,
    linux,
    macos,
    ios,
    android,
    web,
    /// Linux, Android, macOS and iOS.
    posix,
    /// macOS and iOS.
    apple,
    /// Every target but the web.
    native,

    fn builds(dir: OsDir, t: std.Target) bool {
        const os = t.os.tag;
        return switch (dir) {
            .windows => os == .windows,
            .linux => os == .linux and !t.abi.isAndroid(),
            .macos => os == .macos,
            .ios => os == .ios,
            .android => t.abi.isAndroid(),
            .web => t.cpu.arch.isWasm(),
            .posix => os == .linux or os == .macos or os == .ios,
            .apple => os == .macos or os == .ios,
            .native => !t.cpu.arch.isWasm(),
        };
    }

    /// Whether any of `dirs` builds for t, or `dirs` is empty.
    fn anyBuilds(dirs: []const OsDir, t: std.Target) bool {
        for (dirs) |dir| if (dir.builds(t)) return true;
        return dirs.len == 0;
    }
};

pub fn build(b: *std.Build) !void {
    const target = b.resolveTargetQuery(withOldestOs(b.standardTargetOptionsQueryOnly(.{})));
    const optimize = b.standardOptimizeOption(.{});
    const single_thread = b.option(bool, "single-thread", "Build cog in single-thread mode, as the web always is") orelse false;
    const keep_function_names = b.option(bool, "keep-function-names", "Keep the function names in cog's release libraries, for perf and the other desktop profilers") orelse false;
    const update_api_diff = b.option(bool, "update-api-diff", "check-headers: write tests/headers/api.diff instead of checking it") orelse false;
    const ndk_path = b.option([]const u8, "ndk", "Android's NDK, whose sysroot the Android targets build against");
    const sdk_path = b.option([]const u8, "sdk", "Apple's SDK to build macOS or iOS against, instead of the one xcrun finds");
    const mcp = b.option(bool, "mcp", "examples: build the release game, wickwalk, with MCP and its tools, for an agent to play it") orelse false;
    const profiling = b.option(bool, "profiling", "examples: build the release game, wickwalk, and the characters example with profiling on") orelse false;
    const tests: TestOptions = .{
        .filter = b.option([]const u8, "test-filter", "Run only the tests whose names contain this text"),
        .kcov = b.option(bool, "kcov", "test: run each program under kcov, merging their coverage into zig-out/kcov/") orelse false,
        .fuzz_seconds = b.option(u32, "fuzz-seconds", "fuzz-gltf: for how many seconds it loads damaged models, 60 when left out") orelse 60,
        .android_folder = b.option([]const u8, "android-test-folder", "test on Android: the device's folder the test programs are pushed into, /data/local/tmp/cog when left out") orelse "/data/local/tmp/cog",
    };
    const t = target.result;

    const options: Options = .{
        .target = target,
        .optimize = optimize,
        .single_thread = single_thread or OsDir.web.builds(t),
        .keep_function_names = keep_function_names,
        .ndk = androidNdk(b, t, ndk_path),
        .wgpu = wgpuNative(b, t),
        .apple_sdk = appleSdk(b, t, sdk_path),
    };

    // libcog.a on every target: Zig's cog.lib on Windows is the DLL's import library's name.
    const cog = cogLibrary(b, options, .static);
    const static = staticLibcog(b, options, cog);
    b.getInstallStep().dependOn(&b.addInstallLibFile(static, "libcog.a").step);
    packages.put(b.allocator, b, .{ .options = options, .libcog = static }) catch @panic("OOM");

    // iOS takes a dynamic library only as a signed framework, and the web
    // links nothing dynamically, so only these get one. Android's OS is Linux.
    const dynamic = switch (t.os.tag) {
        .windows, .linux, .macos => cogLibrary(b, options, .dynamic),
        else => null,
    };
    if (dynamic) |lib| b.installArtifact(lib);
    // cogtool, on a desktop host.
    const cogtool = if (isToolHost(t)) cogtoolExe(b, target, optimize) else null;
    if (cogtool) |exe| b.installArtifact(exe);

    if (OsDir.web.builds(t)) b.getInstallStep().dependOn(&b.addInstallLibFile(getCogJs(b, optimize), "cog.js").step);
    addDex(b);
    // The rest read what cog's package leaves out, the tests' harness among
    // it, so a game's build has none of them (architecture.md, Repository). A
    // file tells, since a package Zig fetched may keep a left out folder, empty.
    if (b.root.access(b.graph.io, "tests/test.c", .{})) {
        addTests(b, options, tests, cog, static, dynamic, cogtool);
        addCheckModels(b, options, static);
        wgpuCheck(b, options, static, dynamic);
        addHeaderChecks(b, options, static, dynamic, update_api_diff);
        addVendorChecks(b, options, static, dynamic);
        addPluginsCheck(b, options, static);
        addZip(b, options, static, dynamic);
        addToolsZips(b);
        addMinifyJs(b);
        const package_copy = copyPackage(b);
        addWebSteps(b, options, package_copy);
        addExamples(b, options, static, cogtool, mcp, profiling, package_copy);
        addBench(b, options, tests.android_folder);
        addPackageCheck(b, options, package_copy);
    } else |_| {}
    // Last, since it reaches every compile step the ones above made.
    if (options.apple_sdk) |sdk| sdk.useInCompiles(b, t);
}

const Options = struct {
    target: std.Build.ResolvedTarget,
    optimize: std.builtin.Optimize,
    single_thread: bool,
    /// Whether scene has what no game may choose, each by a variable: to sort opaque things by mesh, for `bench-lods`,
    /// and to have things cast by their materials' own faces, for `bench-shadows`.
    bench_choices: bool = false,
    /// Whether the release libraries keep their function names, and with them their debug info.
    keep_function_names: bool = false,
    /// Android's NDK; null on every other target.
    ndk: ?Ndk,
    /// wgpu-native's release build for the target; null on the web.
    wgpu: ?Wgpu,
    /// Apple's SDK on macOS and iOS; null elsewhere.
    apple_sdk: ?AppleSdk,
};

/// The query with the oldest OS version in architecture.md's Targets filled
/// in where the triple gives none, since Zig's defaults are newer, and on the
/// web with SIMD, which Zig's default leaves out.
fn withOldestOs(query: std.Target.Query) std.Target.Query {
    var q = query;
    switch (q.os_tag orelse return q) {
        // Without an ABI Zig takes musl, which has no version to fill.
        .linux => if (q.abi) |abi| {
            if (abi.isGnu() and q.glibc_version == null) q.glibc_version = .{ .major = 2, .minor = 28, .patch = 0 };
            if (abi.isAndroid() and q.android_api_level == null) q.android_api_level = 29;
        },
        .windows => if (q.os_version_min == null) {
            q.os_version_min = .{ .windows = .win10 };
        },
        .macos => if (q.os_version_min == null) {
            q.os_version_min = .{ .semver = .{ .major = 13, .minor = 0, .patch = 0 } };
        },
        .ios => if (q.os_version_min == null) {
            q.os_version_min = .{ .semver = .{ .major = 15, .minor = 0, .patch = 0 } };
        },
        // Every browser with WebGPU has it.
        .wasi => q.cpu_features_add.addFeature(@backingInt(std.Target.wasm.Feature.simd128)),
        else => {},
    }
    return q;
}

/// What an Android target takes from the NDK: its sysroot alone.
const Ndk = struct {
    /// The NDK's own folder; null where none is found, and then making `libc_file` fails, saying what to install.
    root: ?[]const u8,
    /// Zig's libc file for the target's API level.
    libc_file: std.Build.LazyPath,
    /// The API level's start files and stub libraries, libandroid's among them.
    lib_dir: []const u8,

    /// The libc file's name, which `zig cc` takes through `ZIG_LIBC`.
    const libc_name = "libc.txt";
    /// The page size every LOAD segment is aligned to.
    const page_size = 16 * 1024;
};

/// Finds the NDK for an Android target through `option`, `-Dndk`, then
/// `ANDROID_NDK_HOME`, then `ANDROID_NDK_ROOT`, and writes Zig's libc file for
/// its sysroot (architecture.md, SDKs). Without one that file fails, and so
/// everything built with it, and the build is configured all the same:
/// `check-zig` passes there, saying it checks nothing.
fn androidNdk(b: *std.Build, t: std.Target, option: ?[]const u8) ?Ndk {
    if (!t.abi.isAndroid()) return null;
    const root = option orelse env: {
        // Zig's configure cache does not track the environment.
        b.graph.poisonCache();
        const env = &b.graph.environ_map;
        break :env env.get("ANDROID_NDK_HOME") orelse env.get("ANDROID_NDK_ROOT");
    } orelse {
        const missing = b.addWriteFiles();
        missing.step.dependOn(&b.addFail("Android targets need Android's NDK: install one and set ANDROID_NDK_HOME, or pass -Dndk=<path to the NDK>").step);
        return .{ .root = null, .libc_file = missing.add(Ndk.libc_name, ""), .lib_dir = "." };
    };
    // The NDK ships one host folder for macOS, Intel and Apple silicon alike.
    const host = switch (b.graph.host.result.os.tag) {
        .macos => "darwin-x86_64",
        .linux => "linux-x86_64",
        .windows => "windows-x86_64",
        else => |os| std.process.fatal("Android's NDK has no sysroot for a {t} host", .{os}),
    };
    const sysroot = b.pathJoin(&.{ root, "toolchains", "llvm", "prebuilt", host, "sysroot" });
    const triple = std.zig.target.linuxTriple(b.allocator, &t) catch @panic("OOM");
    const api = t.os.version_range.linux.android;
    const lib_dir = b.pathJoin(&.{ sysroot, "usr", "lib", triple, b.fmt("{d}", .{api}) });
    std.Io.Dir.cwd().access(b.graph.io, lib_dir, .{}) catch
        std.process.fatal("the NDK at {s} has no sysroot for {s} at API {d}: {s} is missing", .{ root, triple, api, lib_dir });
    // Zig has no Android libc of its own, and `zig libc` cannot write this
    // file; Zig 0.17 wants cc_dir, which on Android is crt_dir.
    const libc: std.zig.LibCInstallation = .{
        .include_dir = b.pathJoin(&.{ sysroot, "usr", "include" }),
        .sys_include_dir = b.pathJoin(&.{ sysroot, "usr", "include", triple }),
        .crt_dir = lib_dir,
        .cc_dir = lib_dir,
    };
    var file: std.Io.Writer.Allocating = .init(b.allocator);
    libc.render(&file.writer) catch @panic("OOM");
    return .{ .root = root, .libc_file = b.addWriteFiles().add(Ndk.libc_name, file.written()), .lib_dir = lib_dir };
}

/// Builds `compile` against the NDK's sysroot on Android. Android loads
/// position-independent code only, an executable links dynamically, as the
/// sysroot's start files expect, and every LOAD segment is aligned to 16 KB
/// pages, which Google Play requires.
fn useNdk(o: Options, compile: *std.Build.Step.Compile) void {
    const ndk = o.ndk orelse return;
    compile.setLibCFile(ndk.libc_file);
    compile.root_module.addLibraryPath(.{ .cwd_relative = ndk.lib_dir });
    compile.root_module.pic = true;
    if (compile.kind == .exe) compile.linkage = .dynamic;
    compile.link_z_max_page_size = Ndk.page_size;
}

/// What `useNdk` does, for a `zig cc` command linking an executable.
fn ndkCc(o: Options, cc: *std.Build.Step.Run) void {
    const ndk = o.ndk orelse return;
    // zig cc takes the libc file only through the environment, relative
    // here to the folder the build writes it in.
    cc.setCwd(ndk.libc_file.dirname());
    cc.setEnvironmentVariable("ZIG_LIBC", Ndk.libc_name);
    cc.addArgs(&.{ "-fPIC", "-dynamic", "-L", ndk.lib_dir, cc.step.owner.fmt("-Wl,-z,max-page-size={d}", .{Ndk.page_size}) });
}

/// `zig cc` as a game's toolchain, linking for the target: with Apple's SDK
/// on Apple targets and the NDK's sysroot on Android.
fn targetCc(b: *std.Build, o: Options) *std.Build.Step.Run {
    const cc = if (o.apple_sdk) |sdk| sdk.zigCc(b) else b.addSystemCommand(&.{ b.graph.zig_exe, "cc" });
    if (!o.target.query.isNative()) cc.addArgs(&.{ "-target", o.target.result.zigTriple(b.allocator) catch @panic("OOM") });
    ndkCc(o, cc);
    return cc;
}

/// A test or check program for the target, built from `mod`.
fn targetExe(b: *std.Build, o: Options, name: []const u8, mod: *std.Build.Module) *std.Build.Step.Compile {
    const exe = b.addExecutable(.{ .name = name, .root_module = mod });
    useNdk(o, exe);
    return exe;
}

/// `zig build test`'s options, which `build` declares.
const TestOptions = struct {
    /// `-Dtest-filter`: the text the names of the tests run contain; null runs them all.
    filter: ?[]const u8,
    /// `-Dkcov`.
    kcov: bool,
    /// `-Dfuzz-seconds`.
    fuzz_seconds: u32,
    /// `-Dandroid-test-folder`.
    android_folder: []const u8,
};

/// What a test program links.
const TestLibraries = struct {
    /// libcog.a with wgpu-native's members, or without them where `wgpu` is given.
    cog: std.Build.LazyPath,
    /// `sharedWgpu`'s library.
    wgpu: ?*std.Build.Step.Compile = null,
};

/// wgpu-native alone as a shared library, for Windows' and Linux's Debug
/// test programs to link in place of a copy each: Zig's cache keeps every
/// program it ever linked, so with a copy in each an edit costs it hundreds
/// of megabytes. The other modes' programs link libcog.a whole, as a game
/// does. Null for every other target and mode.
fn sharedWgpu(b: *std.Build, o: Options) ?*std.Build.Step.Compile {
    const t = o.target.result;
    const wgpu = o.wgpu orelse return null;
    if (o.optimize != .debug or !(OsDir.windows.builds(t) or OsDir.linux.builds(t))) return null;
    const mod = b.createModule(.{ .target = o.target, .optimize = o.optimize, .link_libc = true });
    mod.addObjectFile(wgpu.library);
    linkWgpuNeeds(mod, t);
    // An archive gives only the members something names: these, which Windows must also be told to export.
    const names = wgpuFunctions(b);
    const lib = b.addLibrary(.{
        .name = "wgpu_native",
        .linkage = .dynamic,
        .root_module = mod,
        .win32_module_definition = b.addWriteFiles().add("wgpu_native.def", b.fmt("EXPORTS\n{s}\n", .{std.mem.join(b.allocator, "\n", names) catch @panic("OOM")})),
    });
    for (names) |name| lib.forceUndefinedSymbol(name);
    return lib;
}

/// The functions `vendor/webgpu/`'s headers declare: each `wgpu` name a
/// parenthesis follows.
fn wgpuFunctions(b: *std.Build) []const []const u8 {
    var names: std.array_hash_map.String(void) = .empty;
    for ([_][]const u8{ webgpu_header, "vendor/webgpu/wgpu.h" }) |path| {
        const text = readRoot(b, path);
        var i: usize = 0;
        while (std.mem.indexOfPos(u8, text, i, " wgpu")) |space| {
            const start = space + 1;
            i = start + "wgpu".len;
            while (i < text.len and std.ascii.isAlphanumeric(text[i])) i += 1;
            if (i < text.len and text[i] == '(') names.put(b.allocator, text[start..i], {}) catch @panic("OOM");
        }
    }
    return names.keys();
}

/// `zig build test`: builds each module's test program against
/// `TestLibraries` and runs it, passing `-Dtest-filter` on as its first argument;
/// `zig build test-<module>` one program alone.
/// cogtool's runs on a desktop host only, given `cogtool` built for it, the
/// fixture folder and cog's own icon after the filter, then the game its
/// bundles are made of, linked statically and against `dynamic`, then
/// `dynamic` itself, then the game that uses Steam's plugin, linked the same
/// two ways. `-Dkcov` runs each one under kcov and merges the reports
/// into `zig-out/kcov/`, checked where no filter leaves tests out
/// (architecture.md, Testing). On the web,
/// `tests/web/runner.js` runs each in Playwright's Chromium. On Android,
/// `tests/android/runner.c` runs each on the device adb sees, through `adb
/// shell`, from a folder under `-Dandroid-test-folder`. For the Simulator,
/// `tests/ios/runner.c` runs each in the booted device, through `xcrun simctl
/// spawn`, or as an app the host's cogtool bundles, where a spawned process
/// gets no Metal.
fn addTests(b: *std.Build, o: Options, tests: TestOptions, cog: *std.Build.Step.Compile, libcog: std.Build.LazyPath, dynamic: ?*std.Build.Step.Compile, cogtool: ?*std.Build.Step.Compile) void {
    const step = b.step("test", "Build and run every module's test program");
    const merge = if (tests.kcov) kcovMerge(b, step, o.target.result, tests.filter == null) else null;
    const t = o.target.result;
    const libraries: TestLibraries = if (sharedWgpu(b, o)) |wgpu| .{ .cog = cog.getEmittedBin(), .wgpu = wgpu } else .{ .cog = libcog };
    // The web's served files pack their data with the host's cogtool.
    const packer = if (OsDir.web.builds(t)) cogtoolExe(b, b.graph.host, .fast) else null;
    const runner: ?DeviceRunner = if (OsDir.android.builds(t))
        .{ .exe = hostRunnerExe(b, "android"), .through = "adb", .folder = tests.android_folder }
    else if (t.os.tag == .ios and t.abi == .simulator)
        .{ .exe = hostRunnerExe(b, "ios"), .through = "simctl", .cogtool = cogtoolExe(b, b.graph.host, .fast) }
    else
        null;
    for (test_programs) |p| {
        const program_step = testProgramStep(b, p);
        for (testRuns(b, o, libraries, p, false, merge, packer, runner)) |run| {
            if (tests.filter) |f| run.addArg(f);
            step.dependOn(&run.step);
            program_step.dependOn(&run.step);
        }
        if (p.zig != null) addZigMainTest(b, o, libcog, &.{ step, program_step });
        if (std.mem.eql(u8, p.dir, "gltf")) addGltfFuzz(b, o, tests, libraries, p);
    }
    if (cogtool) |exe| {
        const program_step = testProgramStep(b, cogtool_tests);
        for (testRuns(b, o, libraries, cogtool_tests, true, merge, null, null)) |run| {
            run.addArg(tests.filter orelse "");
            run.addArtifactArg(exe);
            run.addDirectoryArg(b.path("tests/cogtool/fixture"));
            run.addFileArg(b.path(cog_icon));
            // On Windows, the exe links the resources the host's cogtool writes for it.
            const resources = if (o.target.result.os.tag == .windows)
                bundledGameResources(b, if (o.target.query.isNative()) exe else cogtoolExe(b, b.graph.host, .fast))
            else
                null;
            run.addArtifactArg(bundledGame(b, o, "bundled", .{ .static = libcog }, resources));
            run.addArtifactArg(bundledGame(b, o, "bundled", .{ .dynamic = dynamic.? }, resources));
            run.addArtifactArg(dynamic.?);
            run.addArtifactArg(bundledGame(b, o, "steam_game", .{ .static = libcog }, null));
            run.addArtifactArg(bundledGame(b, o, "steam_game", .{ .dynamic = dynamic.? }, null));
            run.addArtifactArg(buildWasmOptStandIn(b, o));
            step.dependOn(&run.step);
            program_step.dependOn(&run.step);
        }
    }
}

/// `zig build fuzz-gltf`: `p`, the loader of models' test program, running on
/// the host its child that loads damaged models, for `-Dfuzz-seconds`, which
/// keeps the files that broke it in `zig-out/fuzz-gltf/` (architecture.md,
/// Testing).
fn addGltfFuzz(b: *std.Build, o: Options, tests: TestOptions, libraries: TestLibraries, p: Sources) void {
    const step = b.step("fuzz-gltf", "Load damaged models on the host for -Dfuzz-seconds, keeping the file that breaks it in zig-out/fuzz-gltf");
    if (!runsNatively(b, o.target.result)) {
        step.dependOn(&b.addFail("fuzz-gltf runs on the host: leave out -Dtarget").step);
        return;
    }
    const run = b.addRunArtifact(testExe(b, o, libraries, "fuzz-gltf", p, false));
    run.addArgs(&.{ "--child", "loads_damaged_files" });
    run.setEnvironmentVariable("COG_FUZZ_SECONDS", b.fmt("{d}", .{tests.fuzz_seconds}));
    run.setEnvironmentVariable("COG_FUZZ_FOLDER", "zig-out/fuzz-gltf");
    run.setCwd(b.path("."));
    run.stdio = .inherit;
    step.dependOn(&run.step);
}

/// `zig build check-models`: `tests/gltf/check_models.c`, linked as a game
/// links against `libcog`, loading on the host every model that
/// `tests/gltf/fetch_models.sh` has fetched (architecture.md, Testing).
fn addCheckModels(b: *std.Build, o: Options, libcog: std.Build.LazyPath) void {
    const step = b.step("check-models", "Load on the host every sample model tests/gltf/fetch_models.sh fetched");
    if (!runsNatively(b, o.target.result)) {
        step.dependOn(&b.addFail("check-models runs on the host: leave out -Dtarget").step);
        return;
    }
    const run = b.addRunArtifact(targetExe(b, o, "check-models", gameModule(b, o, b.path("tests/gltf/check_models.c"), &c_flags, .{ .static = libcog })));
    run.addArg("tests/gltf/models");
    run.setCwd(b.path("."));
    run.stdio = .inherit;
    step.dependOn(&run.step);
}

/// `zig build test-<dir>`: `p`'s test program alone, as `test` runs it.
fn testProgramStep(b: *std.Build, p: Sources) *std.Build.Step {
    return b.step(b.fmt("test-{s}", .{p.dir}), b.fmt("Build and run {s}'s test program alone", .{p.dir}));
}

/// The resources `cogtool bundle windows --resources` writes for the game
/// cogtool's tests bundle, run by `cogtool`, the host's: the folder holding
/// `icon.ico` and `resources.rc`, named "Tom & Jerry" at version 1.2.3-beta,
/// with cog's own icon (architecture.md, Shipping: Windows).
fn bundledGameResources(b: *std.Build, cogtool: *std.Build.Step.Compile) std.Build.LazyPath {
    const cog = b.addWriteFiles();
    _ = cog.add("NOTICES.txt", "");
    const run = b.addRunArtifact(cogtool);
    run.addArgs(&.{ "bundle", "windows", "--out" });
    // Given --resources and no exe, it writes nothing there.
    _ = run.addOutputDirectoryArg("out");
    run.addArg("--cog");
    run.addDirectoryArg(cog.getDirectory());
    run.addArgs(&.{ "--name", "Tom & Jerry", "--version", "1.2.3-beta", "--resources" });
    return run.addOutputDirectoryArg("resources");
}

/// A game cogtool's tests bundle, `tests/cogtool/<name>.c`, linked as a
/// game links (architecture.md, Repository), statically or against the
/// dynamic library, which it finds beside it: on macOS and Linux by the rpath
/// of their zips' link lines. On Windows it links `resources`, the folder
/// `bundledGameResources` gives.
fn bundledGame(b: *std.Build, o: Options, name: []const u8, link: GameLink, resources: ?std.Build.LazyPath) *std.Build.Step.Compile {
    const mod = gameModule(b, o, b.path(b.fmt("tests/cogtool/{s}.c", .{name})), &example_flags, link);
    if (link == .dynamic) switch (o.target.result.os.tag) {
        .macos => mod.addRPathSpecial("@executable_path"),
        .linux => mod.addRPathSpecial("$ORIGIN"),
        else => {},
    };
    if (resources) |folder| mod.addWin32ResourceFile(.{ .file = folder.path(b, "resources.rc") });
    return targetExe(b, o, b.fmt("{s}-{t}", .{ name, link }), mod);
}

/// `tests/cogtool/wasm_opt.c`, which cogtool's tests give `--wasm-opt` in the place of Binaryen's.
fn buildWasmOptStandIn(b: *std.Build, o: Options) *std.Build.Step.Compile {
    const mod = b.createModule(.{ .target = o.target, .optimize = o.optimize, .link_libc = true });
    mod.addCSourceFile(.{ .file = b.path("tests/cogtool/wasm_opt.c"), .flags = &c_flags });
    return targetExe(b, o, "wasm-opt", mod);
}

/// The runs of the test program `p`, built against `libraries`, and
/// with cogtool's own files where `with_cogtool`, one per shard: on the host,
/// each under kcov when `merge` is given; on the web, by `tests/web/runner.js`
/// in Playwright's Chromium, beside its `web_files`, whose data `packer`, the
/// host's cogtool, packs. Where the host cannot run it, `runner` does on its
/// device, whole on Android's, in shards in the Simulator.
fn testRuns(b: *std.Build, o: Options, libraries: TestLibraries, p: Sources, with_cogtool: bool, merge: ?*std.Build.Step.Run, packer: ?*std.Build.Step.Compile, runner: ?DeviceRunner) []const *std.Build.Step.Run {
    const exe = testExe(b, o, libraries, b.fmt("test-{s}", .{p.dir}), p, with_cogtool);
    const web = OsDir.web.builds(o.target.result);
    // Built for a target the host cannot run, such as Windows on Linux, a program is built alone, its run skipped.
    const runs_here = web or runsNatively(b, o.target.result);
    const runs = b.allocator.alloc(*std.Build.Step.Run, if (runner) |r| (if (r.cogtool != null) p.shards else 1) else p.shards) catch @panic("OOM");
    for (runs, 0..) |*run, i| {
        run.* = if (runner) |r| deviceTestRun(b, exe, p, r) else if (web) webTestRun(b, o, exe, p, packer.?) else hostTestRun(b, exe, p, libraries.wgpu, merge);
        // An argument, not an environment variable, which would keep the
        // whole environment as it was when the build was configured.
        if (runs.len > 1) {
            run.*.setName(b.fmt("run {s} shard {d}/{d}", .{ exe.name, i, runs.len }));
            run.*.addArgs(&.{ "--shard", b.fmt("{d}/{d}", .{ i, runs.len }) });
        }
        // A web program's windows are pages, each in a browser of its own.
        // Simulator programs open none, and the runner lets apps there run one at a time.
        const alongside = if (runner) |r| r.cogtool != null else web or !p.windowed or !runs_here;
        if (alongside) runAlongside(run.*);
        run.*.skip_foreign_checks = true;
    }
    return runs;
}

/// The run on the host of a test program, `exe`, `p`'s, under kcov when
/// `merge` is given. Its server, where it has one, runs it, but where the host
/// cannot run it or has no node: there it runs alone, and its tests of the
/// server skip and say so. On Windows, where Zig's build puts `wgpu`, the
/// library `exe` links, on `PATH` only for a program it starts itself, the
/// server is given a copy of `exe` with the library beside it.
fn hostTestRun(b: *std.Build, exe: *std.Build.Step.Compile, p: Sources, wgpu: ?*std.Build.Step.Compile, merge: ?*std.Build.Step.Run) *std.Build.Step.Run {
    const server = if (runsNatively(b, exe.rootModuleTarget())) serverRun(b, exe, p) else null;
    const run = server orelse return if (merge) |m| kcovRun(b, exe, m, null) else b.addRunArtifact(exe);
    if (merge) |m| return kcovRun(b, exe, m, run);
    const beside = if (exe.rootModuleTarget().os.tag == .windows) wgpu else null;
    if (beside) |library| {
        const folder = b.addWriteFiles();
        _ = folder.addCopyFile(library.getEmittedBin(), library.out_filename);
        run.addFileArg(folder.addCopyFile(exe.getEmittedBin(), exe.out_filename));
    } else run.addArtifactArg(exe);
    return run;
}

/// The run of the server `exe`, `p`'s test program, talks to, by node, which
/// runs the command added after it; null where the program has none, or the
/// host has no node.
fn serverRun(b: *std.Build, exe: *std.Build.Step.Compile, p: Sources) ?*std.Build.Step.Run {
    const server = p.server orelse return null;
    const node = b.findProgram(.{ .names = &.{"node"} }) orelse return null;
    const run = std.Build.Step.Run.create(b, b.fmt("run {s} by its server", .{exe.name}));
    run.addArg(node);
    run.addFileArg(b.path(b.fmt("tests/{s}", .{server})));
    return run;
}

/// Lets `run`, a test program's, run beside the build's other steps, its
/// output captured, its stderr, where the harness reports, shown, and its exit
/// code checked. A run that inherits the terminal holds it, and with it every
/// other such run, until it ends: a windowed test program keeps it, as the
/// examples' runs do, so that no window covers another's or takes its input.
fn runAlongside(run: *std.Build.Step.Run) void {
    run.expectExitCode(0);
    run.has_side_effects = true;
}

/// The host's program that runs a test program built for a device the host
/// cannot run it on: Android's, on the device adb sees, or iOS's, in the
/// booted Simulator.
const DeviceRunner = struct {
    exe: *std.Build.Step.Compile,
    /// The system tool it runs the program through, which names the step.
    through: []const u8,
    /// Android's: the device's folder it pushes the test programs into.
    folder: ?[]const u8 = null,
    /// iOS's: the host's cogtool, which bundles a test program as a
    /// Simulator app where a spawned process gets no Metal.
    cogtool: ?*std.Build.Step.Compile = null,
};

/// A system's test runner, `tests/<os>/runner.c`, built for the host.
fn hostRunnerExe(b: *std.Build, os: []const u8) *std.Build.Step.Compile {
    const exe = b.addExecutable(.{
        .name = b.fmt("{s}-test-runner", .{os}),
        .root_module = b.createModule(.{ .target = b.graph.host, .link_libc = true }),
    });
    exe.root_module.addCSourceFile(.{ .file = b.path(b.fmt("tests/{s}/runner.c", .{os})), .flags = &c_flags });
    return exe;
}

/// The run of a test program, `exe`, by `runner` on its device, which fails
/// saying what to start, attach or boot where there is none (architecture.md,
/// Testing). `p`'s server, where it has one and the host has node, runs the
/// runner. The arguments added after it are the program's.
fn deviceTestRun(b: *std.Build, exe: *std.Build.Step.Compile, p: Sources, runner: DeviceRunner) *std.Build.Step.Run {
    const run = serverRun(b, exe, p) orelse std.Build.Step.Run.create(b, "");
    run.addArtifactArg(runner.exe);
    run.setName(b.fmt("run {s} through {s}", .{ exe.name, runner.through }));
    if (runner.folder) |folder| run.addArg(folder);
    if (runner.cogtool) |cogtool| {
        run.addArtifactArg(cogtool);
        // The notices a bundle takes: a test program's are none.
        const cog = b.addWriteFiles();
        _ = cog.add("NOTICES.txt", "");
        run.addDirectoryArg(cog.getDirectory());
    }
    run.addArtifactArg(exe);
    run.has_side_effects = true;
    return run;
}

/// The test program `p`, named `name`, built against `libraries`,
/// with cogtool's own files where `with_cogtool`; on the web, a reactor, as a
/// game is.
fn testExe(b: *std.Build, o: Options, libraries: TestLibraries, name: []const u8, p: Sources, with_cogtool: bool) *std.Build.Step.Compile {
    const mod = testModule(b, o, libraries, p);
    // Its tests include cogtool's own header.
    if (with_cogtool) {
        mod.addIncludePath(b.path("tools/cogtool"));
        addCogtool(b, mod, o.target.result, false);
    }
    const exe = targetExe(b, o, name, mod);
    if (OsDir.web.builds(o.target.result)) exe.wasi_exec_model = .reactor;
    return exe;
}

/// The module of the test program `p`, built with the harness's
/// `tests/test.c` against `libraries`. A web one, which runs as a
/// game does, takes a game's debug options (architecture.md, Build).
fn testModule(b: *std.Build, o: Options, libraries: TestLibraries, p: Sources) *std.Build.Module {
    const web = OsDir.web.builds(o.target.result);
    const mod = b.createModule(.{
        .target = o.target,
        .optimize = o.optimize,
        .link_libc = true,
        .sanitize_c = if (web and o.optimize == .debug) .trap else null,
        .stack_protector = if (web) false else null,
    });
    // Unit tests may include their module's private header, gfx's GPU one with the webgpu.h headers, and Linux's
    // X11 one with the vendored X11 headers.
    for (include_dirs) |dir| mod.addIncludePath(b.path(dir));
    mod.addIncludePath(b.path("vendor/webgpu"));
    if (OsDir.linux.builds(o.target.result)) for (linux_include_dirs) |dir| mod.addIncludePath(b.path(dir));
    mod.addIncludePath(b.path("tests"));
    if (o.single_thread) mod.addCMacro("COG_SINGLE_THREAD", "1");
    mod.addCSourceFile(.{ .file = b.path("tests/test.c"), .flags = &c_flags });
    if (OsDir.linux.builds(o.target.result)) mod.addCSourceFile(.{ .file = b.path("tests/fork.c"), .flags = &c_flags });
    mod.addCSourceFiles(.{ .root = b.path(b.fmt("tests/{s}", .{p.dir})), .files = p.files, .flags = &c_flags });
    if (p.game.len > 0) {
        mod.addIncludePath(b.path(b.fmt("examples/{s}", .{p.dir})));
        mod.addCMacro(game_mcp, "1");
        mod.addCSourceFiles(.{ .root = b.path(b.fmt("examples/{s}", .{p.dir})), .files = p.game, .flags = &example_flags });
    }
    if (p.library) |file| if (OsDir.native.builds(o.target.result) and !OsDir.ios.builds(o.target.result))
        mod.addEmbedPath(buildCarriedLibrary(b, o, file));
    if (p.zig) |file| mod.addObject(buildBindingObject(b, o, file));
    mod.addObjectFile(libraries.cog);
    if (libraries.wgpu) |wgpu| mod.linkLibrary(wgpu);
    linkWgpuNeeds(mod, o.target.result);
    return mod;
}

/// The folder holding `carried_library`, the shared library built for the
/// target from `file`, under `tests/`.
fn buildCarriedLibrary(b: *std.Build, o: Options, file: []const u8) std.Build.LazyPath {
    const mod = b.createModule(.{ .target = o.target, .optimize = o.optimize, .link_libc = true, .sanitize_c = .off, .strip = true });
    mod.addCSourceFile(.{ .file = b.path(b.fmt("tests/{s}", .{file})), .flags = &c_flags });
    const lib = b.addLibrary(.{ .name = "carried", .linkage = .dynamic, .root_module = mod });
    useNdk(o, lib);
    const folder = b.addWriteFiles();
    _ = folder.addCopyFile(lib.getEmittedBin(), "carried_library");
    return folder.getDirectory();
}

/// The run of a web test program, `exe`, `p`'s, by `tests/web/runner.js` in
/// Playwright's Chromium (architecture.md, Testing), from a folder with
/// cog.js, the harness's page and `p`'s `web_files`, whose data `packer`, the
/// host's cogtool, packs. The arguments added after it are the program's.
fn webTestRun(b: *std.Build, o: Options, exe: *std.Build.Step.Compile, p: Sources, packer: *std.Build.Step.Compile) *std.Build.Step.Run {
    const folder = b.addWriteFiles();
    addHarnessFiles(b, folder, "", exe, getCogJs(b, o.optimize));
    if (p.web_files) |files| addShipped(b, folder, b.fmt("tests/{s}", .{files}), "", null, packer);
    const run = b.addSystemCommand(&.{"node"});
    if (p.server) |server| {
        run.addFileArg(b.path(b.fmt("tests/{s}", .{server})));
        run.addArg("node");
    }
    run.addFileArg(b.path("tests/web/runner.js"));
    run.addArg(b.fmt("--name={s}", .{p.dir}));
    for (p.chromium_args) |arg| run.addArg(b.fmt("--chromium-arg={s}", .{arg}));
    run.addDirectoryArg(folder.getDirectory());
    run.has_side_effects = true;
    return run;
}

/// A web test program's folder, written into `files` under `name`: `exe` as
/// game.wasm, `cog_js`, and the harness's page, `tests/web/harness.html`
/// and its `harness.js`.
fn addHarnessFiles(b: *std.Build, files: *std.Build.Step.WriteFile, name: []const u8, exe: *std.Build.Step.Compile, cog_js: std.Build.LazyPath) void {
    _ = files.addCopyFile(exe.getEmittedBin(), b.pathJoin(&.{ name, "game.wasm" }));
    _ = files.addCopyFile(cog_js, b.pathJoin(&.{ name, "cog.js" }));
    _ = files.addCopyFile(b.path("tests/web/harness.html"), b.pathJoin(&.{ name, "harness.html" }));
    _ = files.addCopyFile(b.path("tests/web/harness.js"), b.pathJoin(&.{ name, "harness.js" }));
}

/// The kcov run merging the reports of those `kcovRun` adds to it, installed
/// into `zig-out/kcov/` by `step`, and with `check` checked by
/// tests/build/coverage.c: to hold the code of `kcov_folders` for `t` alone,
/// and to count the lines of `child_lines`.
fn kcovMerge(b: *std.Build, step: *std.Build.Step, t: std.Target, check: bool) *std.Build.Step.Run {
    const merge = b.addSystemCommand(&.{ "kcov", "--merge" });
    merge.has_side_effects = true;
    const merged = merge.addOutputDirectoryArg("kcov");
    step.dependOn(&b.addInstallDirectory(.{ .source_dir = merged, .install_dir = .prefix, .install_subdir = "kcov" }).step);
    if (!check) return merge;
    const checker = b.addExecutable(.{
        .name = "check-coverage",
        .root_module = b.createModule(.{ .target = b.graph.host, .link_libc = true }),
    });
    checker.root_module.addCSourceFile(.{ .file = b.path("tests/build/coverage.c"), .flags = &c_flags });
    const run = b.addRunArtifact(checker);
    run.has_side_effects = true;
    run.setCwd(b.path("."));
    run.addFileArg(merged.path(b, "kcov-merged/cobertura.xml"));
    run.addArg(kcov_folders);
    var others: []const u8 = "";
    for (std.enums.values(OsDir)) |dir| {
        if (!dir.builds(t)) others = b.fmt("{s}{t},", .{ others, dir });
    }
    run.addArg(others);
    for (child_lines) |l| run.addArgs(&.{ l.file, l.text });
    step.dependOn(&run.step);
    return merge;
}

/// The folders whose code kcov counts: cog's own.
const kcov_folders = "src,include,tools/cogtool";

/// The one of them it leaves out: the web's decoders, whose readers of
/// headers the decoders' tests run on every system.
const kcov_left_out = "src/decoder/web";

/// Lines only the tests' children run, on any machine, each told by text no
/// other line of its file holds: cog_run's loop, since it runs once per
/// process, and the fatal error that aborts a child.
const child_lines = [_]struct { file: []const u8, text: []const u8 }{
    .{ .file = "src/platform/builtin/linux/run.c", .text = "while (cog_loop_frame())" },
    .{ .file = "src/core/builtin/memory.c", .text = "core_log(COG_LOG_FATAL, \"%s: out of memory: %zu bytes\"" },
};

/// Runs `exe` under kcov on `kcov_folders`, less `kcov_left_out`, adding its report to `merge`.
/// Like any test run, it runs every time, from a clean report.
///
/// COG_TEST_FORK has the harness fork its children in place of starting
/// `exe` anew, since an exec drops the breakpoints kcov counts lines by, and a
/// fork keeps them (tests/fork.h).
///
/// `--skip-solibs` keeps kcov to `exe`'s own code, which holds all of cog it
/// runs, linked statically, and off the shared libraries it and its children
/// load. kcov keeps one table of breakpoints for every process it traces, and
/// with ASLR off, as kcov runs them, a library one child loads lies where
/// another process has other code: the lines of libcog.so, which the game
/// cogtool's tests bundle loads, fell in test-cogtool's libc, one of them
/// where kcov reads the first stop of the child its posix_spawn clones. kcov
/// took that stop for a hit of its breakpoint and wrote libcog.so's byte
/// there, into the libc the child shares with test-cogtool until it execs, so
/// test-cogtool's next posix_spawn crashed with SIGSEGV.
///
/// Given `server_run`, a run of the server that runs `exe`, kcov is run by it.
fn kcovRun(b: *std.Build, exe: *std.Build.Step.Compile, merge: *std.Build.Step.Run, server_run: ?*std.Build.Step.Run) *std.Build.Step.Run {
    const run = server_run orelse std.Build.Step.Run.create(b, b.fmt("run {s} under kcov", .{exe.name}));
    run.addArgs(&.{ "kcov", "--clean", "--skip-solibs", "--include-path=" ++ kcov_folders, "--exclude-path=" ++ kcov_left_out });
    run.has_side_effects = true;
    run.setCwd(b.path("."));
    run.setEnvironmentVariable("COG_TEST_FORK", "1");
    merge.addDirectoryArg(run.addOutputDirectoryArg(exe.name));
    run.addArtifactArg(exe);
    return run;
}

/// cog's sources for the target, as one kind of library.
fn cogLibrary(b: *std.Build, o: Options, linkage: std.builtin.LinkMode) *std.Build.Step.Compile {
    return cogPartLibrary(b, o, linkage, null);
}

/// A part of cog's sources, its vendored libraries' included: those under one
/// folder of `src/`, `"audio"` all of `src/audio/`, but those under `except`,
/// or the files of one name, in every folder.
const SourcesPart = struct {
    dir: []const u8 = "",
    except: ?[]const u8 = null,
    file: ?[]const u8 = null,

    /// Those of the part among the files of `s`.
    fn filesOf(part: SourcesPart, s: Sources) []const []const u8 {
        if (part.file) |file| {
            for (s.files, 0..) |f, i| if (std.mem.eql(u8, f, file)) return s.files[i..][0..1];
            return &.{};
        }
        if (part.except) |except| if (isWithin(s.dir, except)) return &.{};
        return if (isWithin(s.dir, part.dir)) s.files else &.{};
    }

    fn isWithin(dir: []const u8, parent: []const u8) bool {
        return std.mem.startsWith(u8, dir, parent) and (dir.len == parent.len or dir[parent.len] == '/');
    }
};

/// What `cogLibrary` builds, of `part` of the sources alone where it is given.
fn cogPartLibrary(b: *std.Build, o: Options, linkage: std.builtin.LinkMode, part: ?SourcesPart) *std.Build.Step.Compile {
    const t = o.target.result;
    const debug = o.optimize == .debug;
    const mod = b.createModule(.{
        .target = o.target,
        .optimize = o.optimize,
        .link_libc = true,
        .strip = !debug and !o.keep_function_names,
        // Trapping checks need no runtime in a library another toolchain links.
        .sanitize_c = if (debug) .trap else null,
        // The web's stack protector would import WASI for its guard's random value.
        .stack_protector = if (OsDir.web.builds(t)) false else null,
        // A game may link libcog.a into a shared library of its own.
        .pic = if (OsDir.web.builds(t)) null else true,
    });
    for (include_dirs ++ vendor_include_dirs) |dir| mod.addIncludePath(b.path(dir));
    mod.addEmbedPath(stripWgslSources(b));
    // Linux's window code compiles against the vendored X11 headers and loads the libraries at run time.
    if (OsDir.linux.builds(t)) for (linux_include_dirs) |dir| mod.addIncludePath(b.path(dir));
    if (o.single_thread) mod.addCMacro("COG_SINGLE_THREAD", "1");
    if (o.bench_choices) mod.addCMacro("COG_SCENE_BENCH_CHOICES", "1");
    // cog.h's COG_API exports what it marks while cog's dynamic library builds.
    if (linkage == .dynamic) mod.addCMacro("COG_EXPORTS", "1");
    for (sources ++ vendor_sources) |s| {
        if (!s.buildsFor(t)) continue;
        const files = if (part) |p| p.filesOf(s) else s.files;
        if (files.len == 0) continue;
        mod.addCSourceFiles(.{ .root = b.path(b.fmt("src/{s}", .{s.dir})), .files = files, .flags = &c_flags });
    }
    for (vendor_libraries) |l| {
        if (!l.caller.buildsFor(t)) continue;
        if (part) |p| if (p.filesOf(l.caller).len == 0) continue;
        l.addToCog(b, mod);
    }
    // The web's checks the layout cog.js reads webgpu.h at against the compiler's.
    if (part == null and OsDir.web.builds(t)) mod.addCSourceFile(.{ .file = makeWebgpuLayoutCheck(b), .flags = &c_flags });
    const name = if (part) |p| b.fmt("cog-{s}", .{std.mem.replaceOwned(u8, b.allocator, p.file orelse p.dir, "/", "-") catch @panic("OOM")}) else "cog";
    const lib = b.addLibrary(.{ .name = name, .linkage = linkage, .root_module = mod });
    useNdk(o, lib);
    if (linkage == .dynamic) if (o.wgpu) |wgpu| {
        mod.addObjectFile(wgpu.library);
        linkWgpuNeeds(mod, t);
        // The dynamic library exports cog's API only: a version script on
        // Linux and Android, where it exports the entry point NativeActivity
        // calls too; on Windows, COG_API's dllexport alone. Zig's Mach-O
        // linker ignores export lists, harmless under two-level namespaces.
        if (t.os.tag == .linux)
            lib.setVersionScript(b.addWriteFiles().add("cog.map", if (t.abi.isAndroid())
                "{ global: cog_*; ANativeActivity_onCreate; local: *; };\n"
            else
                "{ global: cog_*; local: *; };\n"));
    };
    return lib;
}

/// The folder cog's `#embed`s of WGSL are found in: `wgsl_sources` without
/// their comments, each at its path under `src/`.
fn stripWgslSources(b: *std.Build) std.Build.LazyPath {
    const folder = b.addWriteFiles();
    for (wgsl_sources) |s| for (s.files) |file| {
        const path = b.fmt("{s}/{s}", .{ s.dir, file });
        _ = folder.add(path, stripWgsl(b.allocator, readRoot(b, b.fmt("src/{s}", .{path}))));
    };
    return folder.getDirectory();
}

/// WGSL's text without its `//` comments and indentation, each line kept in
/// its place, so that an error's line is the source's. A `//#` opens a
/// directive of gfx's preprocessor, and stays. A `/*` comment is not looked
/// for: cog's sources have none.
fn stripWgsl(a: std.mem.Allocator, text: []const u8) []const u8 {
    var out: std.ArrayList(u8) = .empty;
    var lines = std.mem.splitScalar(u8, text, '\n');
    while (lines.next()) |line| {
        const code = std.mem.trim(u8, line, " \t\r");
        const end = if (std.mem.startsWith(u8, code, "//#")) code.len else std.mem.indexOf(u8, code, "//") orelse code.len;
        out.appendSlice(a, std.mem.trimEnd(u8, code[0..end], " \t")) catch @panic("OOM");
        if (lines.peek() != null) out.append(a, '\n') catch @panic("OOM");
    }
    return out.items;
}

/// libcog.a: cog's own archive with wgpu-native's members appended, since
/// linkers skip an archive nested in another.
fn staticLibcog(b: *std.Build, o: Options, cog: *std.Build.Step.Compile) std.Build.LazyPath {
    const wgpu = o.wgpu orelse return cog.getEmittedBin();
    const format = if (o.target.result.os.tag.isDarwin()) "--format=darwin" else "--format=gnu";
    // `L` adds an archive's members rather than the archive itself.
    const ar = b.addSystemCommand(&.{ b.graph.zig_exe, "ar", format, "qcL" });
    const libcog = ar.addOutputFileArg("libcog.a");
    ar.addFileArg(cog.getEmittedBin());
    ar.addFileArg(wgpu.library);
    return libcog;
}

/// The system frameworks and libraries wgpu-native needs in what links it,
/// and on Apple those of miniaudio, which links them rather than loading them
/// at run time, of platform's gamepads, GameController and CoreHaptics, and of
/// its AppKit, IOKit, CoreGraphics and Carbon code on macOS and its UIKit code
/// on iOS, and on Windows
/// those of its Win32 window code, IMM32's imm32 for text input among them,
/// and of platform's device calls, the registry's advapi32, COM's ole32 and
/// ShellExecuteW's shell32, and network's winhttp, and on Android platform's libandroid and liblog,
/// which come with the NDK's sysroot.
const WgpuNeeds = struct {
    frameworks: []const []const u8 = &.{},
    libs: []const []const u8 = &.{},
};

fn wgpuNeeds(t: std.Target) WgpuNeeds {
    return switch (t.os.tag) {
        .macos => .{ .frameworks = &.{ "Metal", "QuartzCore", "Foundation", "CoreAudio", "AudioToolbox", "AppKit", "CoreVideo", "IOKit", "CoreGraphics", "Carbon", "GameController", "CoreHaptics" } },
        // miniaudio's iOS build takes its audio session from AVFoundation.
        .ios => .{ .frameworks = &.{ "Metal", "QuartzCore", "Foundation", "CoreAudio", "AudioToolbox", "AVFoundation", "UIKit", "GameController", "CoreHaptics" } },
        // Zig builds LLVM's libunwind and links it statically. On glibc it
        // stands in for libgcc_s's unwinder, the name gcc and clang know, and
        // glibc before 2.34 keeps libpthread and libdl apart from libc.
        .linux => .{ .libs = if (t.abi.isAndroid()) &.{ "android", "log", "unwind" } else &.{ "gcc_s", "pthread", "dl" } },
        .windows => .{ .libs = &.{ "ws2_32", "userenv", "unwind", "advapi32", "ole32", "shell32", "user32", "imm32", "winhttp" } },
        else => .{},
    };
}

/// Links wgpu-native's needs into what links it.
fn linkWgpuNeeds(mod: *std.Build.Module, t: std.Target) void {
    const needs = wgpuNeeds(t);
    for (needs.frameworks) |f| mod.linkFramework(f, .{});
    // Zig's libc and MinGW provide these, so pkg-config, which a runner may
    // list on PATH without having it, is never asked.
    for (needs.libs) |l| mod.linkSystemLibrary(l, .{ .use_pkg_config = .no });
}

/// Apple's SDK for a macOS or iOS target. With a target given, Zig looks for
/// none itself, so the build passes its paths to everything it compiles for
/// the target (architecture.md, Build).
const AppleSdk = struct {
    path: []const u8,
    /// Zig's libc file for iOS, for which Zig ships no libc; null on macOS.
    libc_file: ?std.Build.LazyPath,

    fn sub(sdk: AppleSdk, b: *std.Build, dir: []const u8) std.Build.LazyPath {
        return .{ .cwd_relative = b.pathJoin(&.{ sdk.path, dir }) };
    }

    /// Gives every compile step for `t` the SDK: its frameworks and libraries
    /// to link, framework headers as system headers, UIKit's SubFrameworks,
    /// and after Zig's own libc headers the SDK's, which AppKit's umbrella
    /// header reaches beyond them.
    fn useInCompiles(sdk: AppleSdk, b: *std.Build, t: std.Target) void {
        var seen: std.AutoHashMapUnmanaged(*std.Build.Step, void) = .empty;
        for (b.top_level_steps.values()) |tls| sdk.useInStep(b, t, &tls.step, &seen);
    }

    fn useInStep(sdk: AppleSdk, b: *std.Build, t: std.Target, step: *std.Build.Step, seen: *std.AutoHashMapUnmanaged(*std.Build.Step, void)) void {
        if ((seen.fetchPut(b.allocator, step, {}) catch @panic("OOM")) != null) return;
        for (step.dependencies.items) |dep| sdk.useInStep(b, t, dep, seen);
        const compile = step.cast(std.Build.Step.Compile) orelse return;
        const mt = (compile.root_module.resolved_target orelse return).result;
        if (mt.os.tag == t.os.tag and mt.abi == t.abi) sdk.useInCompile(b, compile);
    }

    fn useInCompile(sdk: AppleSdk, b: *std.Build, compile: *std.Build.Step.Compile) void {
        const mod = compile.root_module;
        const frameworks = sdk.sub(b, "System/Library/Frameworks");
        mod.addFrameworkPath(frameworks);
        mod.addSystemFrameworkPath(frameworks);
        mod.addSystemFrameworkPath(sdk.sub(b, "System/Library/SubFrameworks"));
        mod.addLibraryPath(sdk.sub(b, "usr/lib"));
        mod.addAfterIncludePath(sdk.sub(b, "usr/include"));
        compile.setLibCFile(sdk.libc_file);
    }

    /// `zig cc`, a game's toolchain, linking against the SDK: iOS's libc
    /// file comes through `ZIG_LIBC`, as zig cc takes no flag for it.
    fn zigCc(sdk: AppleSdk, b: *std.Build) *std.Build.Step.Run {
        const cc = std.Build.Step.Run.create(b, "zig cc");
        if (sdk.libc_file) |libc| {
            cc.addArg("env");
            cc.addPrefixedFileArg("ZIG_LIBC=", libc);
        }
        cc.addArgs(&.{ b.graph.zig_exe, "cc" });
        cc.addPrefixedDirectoryArg("-F", sdk.sub(b, "System/Library/Frameworks"));
        cc.addPrefixedDirectoryArg("-L", sdk.sub(b, "usr/lib"));
        return cc;
    }
};

/// The SDK `option`, `-Dsdk`, names, else the one `xcrun` finds for the
/// target, on macOS and iOS; null elsewhere. With neither, an Apple target
/// stops here.
fn appleSdk(b: *std.Build, t: std.Target, option: ?[]const u8) ?AppleSdk {
    const name = switch (t.os.tag) {
        .macos => "macosx",
        .ios => if (t.abi == .simulator) "iphonesimulator" else "iphoneos",
        else => return null,
    };
    const path = option orelse xcrun: {
        // xcrun's answer follows the selected Xcode, which the configure
        // cache cannot track, so configuring runs again on every build.
        b.graph.poisonCache();
        var code: u8 = undefined;
        const out = b.runAllowFail(&.{ "xcrun", "--sdk", name, "--show-sdk-path" }, &code, .ignore) catch
            std.process.fatal("Apple targets need Apple's SDK, and xcrun found no {s} SDK: install Xcode, or pass -Dsdk=<path>", .{name});
        break :xcrun std.mem.trimEnd(u8, out, "\n");
    };
    // Zig's own libc file format, as `zig libc -target aarch64-ios` writes it.
    const libc_file = if (t.os.tag != .ios) null else b.addWriteFiles().add("libc.txt", b.fmt(
        \\include_dir={0s}/usr/include
        \\sys_include_dir={0s}/usr/include
        \\cc_dir=
        \\crt_dir={0s}/usr/lib
        \\msvc_lib_dir=
        \\kernel32_lib_dir=
        \\darwin_sdk_dir={0s}
        \\
    , .{path}));
    return .{ .path = path, .libc_file = libc_file };
}

/// `zig build check-wgpu`: a C program linked against libcog.a and the
/// system libraries alone gets the pinned wgpu-native, and the dynamic
/// library, where there is one, hides wgpu-native's symbols.
fn wgpuCheck(b: *std.Build, o: Options, static: std.Build.LazyPath, dynamic: ?*std.Build.Step.Compile) void {
    if (o.wgpu == null) return;
    const step = b.step("check-wgpu", "Check that libcog carries wgpu-native, and the dynamic one hides it");
    const mod = b.createModule(.{ .target = o.target, .optimize = o.optimize, .link_libc = true });
    mod.addCSourceFile(.{ .file = b.path("tests/build/wgpu.c"), .flags = &c_flags });
    mod.addObjectFile(static);
    linkWgpuNeeds(mod, o.target.result);
    const run = b.addRunArtifact(targetExe(b, o, "check-wgpu", mod));
    // libcog.dylib exports wgpu-native's symbols, which the docs accept.
    if (dynamic) |lib| if (!o.target.result.os.tag.isDarwin()) run.addArtifactArg(lib);
    run.expectExitCode(0);
    step.dependOn(&run.step);
}

/// wgpu-native for a native target, from our fork's release zip for it.
const Wgpu = struct {
    /// Its static library.
    library: std.Build.LazyPath,
    /// The zip's NOTICES.txt: wgpu-native's licences, webgpu.h's and those of
    /// the Rust crates in the target's library, which cog's NOTICES.txt
    /// carries last (architecture.md, Shipping).
    notices: []const u8,
};

/// wgpu-native's release build for the target, fetched from its zip on first
/// use. Debug cog takes it too. The web needs none: cog.js stands in. A zip
/// without NOTICES.txt stops the build, so that no zip of cog ships without
/// its notices.
fn wgpuNative(b: *std.Build, t: std.Target) ?Wgpu {
    if (OsDir.web.builds(t)) return null;
    const zip = wgpuZip(t) orelse
        std.process.fatal("wgpu-native has no release zip for {t}-{t}-{t}", .{ t.cpu.arch, t.os.tag, t.abi });
    // Where it is not fetched yet, Zig fetches it once this configure ends, throws away what it made and configures
    // again. So it goes on over a stand-in that nothing builds, since a game's build, which has no error to catch here,
    // goes on to `addGame`.
    const dep = b.dependencyLazy(zip, .{}) catch return .{ .library = b.path("build.zig"), .notices = "" };
    const io = b.graph.io;
    var root = dep.builder.root.openDir(io, ".", .{}) catch |err| std.process.fatal("{s}: {t}", .{ zip, err });
    defer root.close(io);
    const zip_notices = root.readFileAlloc(io, "NOTICES.txt", b.allocator, .unlimited) catch |err| {
        const url = dependencyUrl(zip);
        const release = std.fs.path.basenamePosix(std.fs.path.dirnamePosix(url).?);
        std.process.fatal("wgpu-native {s}: {s} has no NOTICES.txt ({t}), the notices cog's NOTICES.txt needs: {s}", .{ release, std.fs.path.basenamePosix(url), err, url });
    };
    b.dependOnFileContents(dep.path("NOTICES.txt"));
    return .{ .library = dep.path("lib/libwgpu_native.a"), .notices = zip_notices };
}

/// The URL build.zig.zon fetches the dependency `name` from.
fn dependencyUrl(name: []const u8) []const u8 {
    const dependencies = @import("build.zig.zon").dependencies;
    inline for (@typeInfo(@TypeOf(dependencies)).@"struct".field_names) |field|
        if (std.mem.eql(u8, field, name)) return @field(dependencies, field).url;
    unreachable;
}

/// The build.zig.zon name of the target's wgpu-native zip. Each matches its
/// target exactly: CPU, OS and, on Windows, the GNU ABI.
fn wgpuZip(t: std.Target) ?[]const u8 {
    const arch = t.cpu.arch;
    return switch (t.os.tag) {
        .windows => if (t.abi != .gnu) null else switch (arch) {
            .aarch64 => "wgpu_windows_aarch64",
            .x86_64 => "wgpu_windows_x86_64",
            else => null,
        },
        .linux => if (t.abi.isAndroid()) switch (arch) {
            .aarch64 => "wgpu_android_aarch64",
            .x86_64 => "wgpu_android_x86_64",
            else => null,
        } else switch (arch) {
            .aarch64 => "wgpu_linux_aarch64",
            .x86_64 => "wgpu_linux_x86_64",
            else => null,
        },
        .macos => if (arch == .aarch64) "wgpu_macos_aarch64" else null,
        .ios => if (arch != .aarch64) null else if (t.abi == .simulator) "wgpu_ios_aarch64_simulator" else "wgpu_ios_aarch64",
        else => null,
    };
}

/// The rows tests/headers/field_refused.c is built with, one of each check the COG_FIELD_ macros make, and how the
/// compiler's error ends.
const refused_rows = [_]struct { row: []const u8, c_error: []const u8, cxx_error: []const u8 }{
    .{
        .row = "COG_FIELD_FLOAT(refused, entity)",
        .c_error = "not compatible with any generic association type",
        .cxx_error = "the field is not of the type its COG_FIELD_ macro takes, nor an array of it",
    },
    .{
        .row = "COG_FIELD_ENUM(refused, number, \"none\")",
        .c_error = "not compatible with any generic association type",
        .cxx_error = "the field is no enum or integer, nor an array of them",
    },
    .{
        .row = "COG_FIELD_STRING_REF(refused, own)",
        .c_error = "not compatible with any generic association type",
        .cxx_error = "the field is not of the type its COG_FIELD_ macro takes, nor an array of it",
    },
    .{
        .row = "COG_FIELD_STRING_COPY(refused, shared)",
        .c_error = "not compatible with any generic association type",
        .cxx_error = "the field is not of the type its COG_FIELD_ macro takes, nor an array of it",
    },
    .{
        .row = "COG_FIELD_RESOURCE(refused, entity)",
        .c_error = "with an expression of incompatible type 'cog_field_is_no_resource' (aka 'struct cog_field_is_no_resource')",
        .cxx_error = "the field is no resource's handle, nor an array of them",
    },
    .{
        .row = "COG_FIELD_RESOURCE(refused, prefab)",
        .c_error = "with an expression of incompatible type 'cog_field_is_no_resource' (aka 'struct cog_field_is_no_resource')",
        .cxx_error = "the field is no resource's handle, nor an array of them",
    },
};

/// The components of tests/headers/component_refused.zig, and how the Zig binding refuses each, but for the struct's name,
/// which Zig makes.
const refused_components = [_]struct { name: []const u8, zig_error: []const u8 }{
    .{ .name = "automatic_layout", .zig_error = " is not laid out as C's structs are: declare it an extern struct" },
    .{ .name = "pointer", .zig_error = ".next cannot be described, being of type ?*u32: name it in the options' skipped" },
    .{ .name = "nested_pointer", .zig_error = ".next cannot be described, being of type ?*u32: name it in the options' skipped" },
    .{ .name = "array_of_arrays", .zig_error = ".rows cannot be described, being of type [2][3]f32: name it in the options' skipped" },
    .{ .name = "voice", .zig_error = ".voice is a handle, but of no resource of cog's: name it in the options' resources or skipped" },
    .{ .name = "unknown_field", .zig_error = " has no field inner.nubmer" },
    .{ .name = "parent", .zig_error = ".above is not one entity, as the parent is" },
    .{ .name = "next_sibling", .zig_error = ".beside is not one entity, as the next sibling is" },
    .{ .name = "spawn_time", .zig_error = ".spawned is not an f32, as a spawn time is" },
    .{ .name = "resource", .zig_error = ".bullet is no resource's handle, a struct of one u64, id" },
    .{ .name = "enum_default", .zig_error = ".aim needs a default, since none of its enum's values is 0" },
};

/// `zig build check-headers`: the public headers against api.md, compiled as C11, alone and as C++, math's
/// bodies as C++, and against the libraries, which must export exactly their functions, whose composed builtins
/// and other implementations fill every field of every api at its header's version, and whose stubs return zero values
/// while they are stubs, and translated to Zig, the Zig binding compiled over them.
fn addHeaderChecks(b: *std.Build, o: Options, static: std.Build.LazyPath, dynamic: ?*std.Build.Step.Compile, update_api_diff: bool) void {
    const step = b.step("check-headers", "Check the public headers against api.md, C11, C++, Zig and the libraries");
    const api_check = apiCheck(b);

    // api.md's code blocks and the headers differ only as tests/headers/api.diff records.
    const diff = b.addRunArtifact(api_check);
    diff.addArg("diff");
    diff.addFileArg(b.path("docs/api.md"));
    diff.addDirectoryArg(b.path("include"));
    diff.addFileArg(b.path("tests/headers/api.diff"));
    if (update_api_diff) diff.addArg("--update");
    step.dependOn(&diff.step);

    // The headers compile as a C11 game's, alone for math, and as a C++ game's, math alone with every body called.
    const strict = [_][]const u8{ "-Wall", "-Wextra", "-Wpedantic", "-Werror" };
    // Each header compiles alone, the first one c11.c and cxx.cpp include, as C11 and as C++.
    for (module_headers) |h| {
        const alone = b.fmt("-DCOG_ALONE=\"{s}\"", .{h});
        const name = std.fs.path.stem(h);
        step.dependOn(&headerObject(b, o, b.fmt("c11_{s}", .{name}), b.path("tests/headers/c11.c"), &(.{ "-std=c11", alone } ++ strict)).step);
        step.dependOn(&headerObject(b, o, b.fmt("cxx_{s}", .{name}), b.path("tests/headers/cxx.cpp"), &(.{ "-std=c++11", alone } ++ strict)).step);
    }
    step.dependOn(headerProgram(b, o, "c11", b.path("tests/headers/c11.c"), &(.{"-std=c11"} ++ strict), .{ .static = static }));
    step.dependOn(headerProgram(b, o, "math_alone", b.path("tests/headers/math_alone.c"), &(.{"-std=c11"} ++ strict), .none));
    step.dependOn(headerProgram(b, o, "cxx", b.path("tests/headers/cxx.cpp"), &(.{"-std=c++11"} ++ strict), .{ .static = static }));
    step.dependOn(headerProgram(b, o, "math_cxx", b.path("tests/headers/math_cxx.cpp"), &(.{"-std=c++11"} ++ strict), .none));

    // A COG_FIELD_ macro refuses a field of another type, in C and in C++, and says so.
    for (refused_rows) |row| for ([_]std.Build.Module.CSourceLanguage{ .c, .cpp }) |language| {
        const mod = b.createModule(.{ .target = o.target, .optimize = o.optimize, .link_libc = true });
        mod.addIncludePath(b.path("include"));
        const standard = if (language == .c) "-std=c11" else "-std=c++11";
        mod.addCSourceFile(.{ .file = b.path("tests/headers/field_refused.c"), .language = language, .flags = &.{ standard, b.fmt("-DREFUSED_ROW={s}", .{row.row}) } });
        const object = b.addObject(.{ .name = "field_refused", .root_module = mod });
        useNdk(o, object);
        object.expect_errors = .{ .contains = if (language == .c) row.c_error else row.cxx_error };
        step.dependOn(&object.step);
    };

    // cog.h translates to Zig, and every declaration of cog's in it compiles, but those Zig cannot use.
    step.dependOn(&makeTranslationObject(b, o).step);
    // The Zig binding's every function compiles against it: its tests, which leave none out, and exportMain's program.
    for ([_][]const u8{ "bindings/zig/cog_tests.zig", zig_main_test }) |file| step.dependOn(&buildBindingObject(b, o, file).step);
    // Which refuses a component it cannot describe, naming the field.
    for (refused_components) |component| {
        const object = buildBindingObject(b, o, "tests/headers/component_refused.zig");
        const options = b.addOptions();
        options.addOption([]const u8, "component", component.name);
        object.root_module.addOptions("options", options);
        object.expect_errors = .{ .contains = component.zig_error };
        step.dependOn(&object.step);
    }

    // Every function's address links against each library, every api is composed at its header's version with every
    // field filled, and every stub returns its zero value.
    const calls = b.addRunArtifact(api_check);
    calls.addArg("calls");
    calls.addDirectoryArg(b.path("include"));
    const calls_c = calls.addOutputFileArg("calls.c");
    // An implementation's stubs.c, or an OS directory's, holds its functions not yet implemented, while it has any;
    // each is given with its <module>/<implementation>, whose api's fields it may fill.
    for (sources) |s| for (s.files) |f| if (std.mem.eql(u8, f, "stubs.c") and s.buildsFor(o.target.result)) {
        const implementation = std.mem.indexOfScalar(u8, s.dir, '/').? + 1;
        calls.addArg(s.dir[0 .. std.mem.indexOfScalarPos(u8, s.dir, implementation, '/') orelse s.dir.len]);
        calls.addFileArg(b.path(b.fmt("src/{s}/{s}", .{ s.dir, f })));
    };
    for (public_headers) |h| calls.addFileInput(b.path(h));
    addCallsRuns(b, o, step, "calls_static", calls_c, .{ .static = static });

    // A game registering its components in main() gets the ids after scene's, which keep theirs, with each library.
    const components = b.path("tests/headers/components.c");
    step.dependOn(headerProgram(b, o, "components_static", components, &(.{"-std=c11"} ++ strict), .{ .static = static }));
    const lib = dynamic orelse return;
    addCallsRuns(b, o, step, "calls_dynamic", calls_c, .{ .dynamic = lib });
    step.dependOn(headerProgram(b, o, "components_dynamic", components, &(.{"-std=c11"} ++ strict), .{ .dynamic = lib }));

    // The dynamic library exports exactly the headers' functions, and on
    // Android the entry point NativeActivity calls. Windows' DLL exports are
    // left to its CI job.
    const nm_args: []const []const u8 = switch (o.target.result.os.tag) {
        .macos => &.{ "nm", "-gU" },
        // Android, whose OS is Linux, too.
        .linux => &.{ "nm", "-D", "--defined-only" },
        else => return,
    };
    const nm = b.addSystemCommand(nm_args);
    nm.addArtifactArg(lib);
    const exports = b.addRunArtifact(api_check);
    exports.addArg("exports");
    exports.addFileArg(nm.captureStdOut(.{}));
    exports.addDirectoryArg(b.path("include"));
    if (o.target.result.abi.isAndroid()) exports.addArgs(&.{ "--entry", "ANativeActivity_onCreate" });
    // Zig's Mach-O linker ignores export lists, so libcog.dylib exports wgpu-native's symbols too.
    if (o.target.result.os.tag == .macos) if (o.wgpu) |wgpu| {
        exports.addArg("--macho");
        const wgpu_nm = b.addSystemCommand(&.{ "nm", "-gU" });
        wgpu_nm.addFileArg(wgpu.library);
        // nm says on stderr when a member has no symbols at all.
        _ = wgpu_nm.captureStdErr(.{});
        exports.addFileArg(wgpu_nm.captureStdOut(.{}));
    };
    step.dependOn(&exports.step);
}

/// cog.h translated to Zig for the target, the module `c` of a game in Zig (architecture.md, A game in Zig).
fn translateHeaders(b: *std.Build, o: Options) *std.Build.Module {
    // The translator takes no libc file, so without Android's headers it reads the host's. cog.h is the same over the
    // same CPU's Linux, whose headers Zig carries.
    const target = if (o.target.result.abi.isAndroid())
        b.resolveTargetQuery(.{ .cpu_arch = o.target.result.cpu.arch, .os_tag = .linux, .abi = .gnu })
    else
        o.target;
    const translation = b.addTranslateC(.{ .root_source_file = b.path("include/cog.h"), .target = target, .optimize = o.optimize });
    translation.addIncludePath(b.path("include"));
    // iOS's headers Zig does not carry either.
    if (o.target.result.os.tag == .ios) translation.addSystemIncludePath(o.apple_sdk.?.sub(b, "usr/include"));
    return b.createModule(.{ .root_source_file = translation.getOutput(), .target = o.target, .optimize = o.optimize, .link_libc = true });
}

/// The module `cog` a game in Zig imports, for the target: the binding over cog.h's translation (architecture.md, A game
/// in Zig).
fn makeBindingModule(b: *std.Build, o: Options) *std.Build.Module {
    const mod = b.createModule(makeZigOptions(o, b.path("bindings/zig/cog.zig")));
    mod.addImport("c", translateHeaders(b, o));
    return mod;
}

/// The options of a game's Zig module, `root_source_file` its root. On the web the stack protector would import WASI, as
/// cogLibrary's.
fn makeZigOptions(o: Options, root_source_file: std.Build.LazyPath) std.Build.Module.CreateOptions {
    return .{
        .root_source_file = root_source_file,
        .target = o.target,
        .optimize = o.optimize,
        .link_libc = true,
        .stack_protector = if (OsDir.web.builds(o.target.result)) false else null,
    };
}

/// A Zig source over `binding`, the module `cog`, compiled to an object, linked as a C game's are, so Zig puts no start
/// code of its own around its main.
fn buildZigObject(b: *std.Build, o: Options, name: []const u8, root_source_file: std.Build.LazyPath, binding: *std.Build.Module) *std.Build.Step.Compile {
    const mod = b.createModule(makeZigOptions(o, root_source_file));
    mod.addImport("cog", binding);
    const object = b.addObject(.{ .name = name, .root_module = mod });
    useNdk(o, object);
    return object;
}

/// One of the binding's own Zig files, `file`, compiled as a game's source is.
fn buildBindingObject(b: *std.Build, o: Options, file: []const u8) *std.Build.Step.Compile {
    return buildZigObject(b, o, std.fs.path.stem(file), b.path(file), makeBindingModule(b, o));
}

/// The program a game in Zig is (`addGameProgram`), named as its `object`, which is linked against `libcog` as an example
/// is. `b` is the game's build, and `cog` cog's own, the same for cog's own programs.
fn linkZigObject(b: *std.Build, cog: *std.Build, o: Options, libcog: std.Build.LazyPath, object: *std.Build.Step.Compile) *std.Build.Step.Compile {
    const mod = exampleModule(cog, o, libcog, "", &.{});
    mod.addObject(object);
    return addGameProgram(b, o, object.name, mod);
}

/// What a game ships for the target, built from `mod` (architecture.md, Libraries): a shared library on Android, a
/// reactor module on the web, else an executable.
fn addGameProgram(b: *std.Build, o: Options, name: []const u8, mod: *std.Build.Module) *std.Build.Step.Compile {
    const t = o.target.result;
    const program = if (OsDir.android.builds(t))
        b.addLibrary(.{ .name = name, .linkage = .dynamic, .root_module = mod })
    else
        b.addExecutable(.{ .name = name, .root_module = mod });
    useNdk(o, program);
    if (OsDir.web.builds(t)) program.wasi_exec_model = .reactor;
    return program;
}

/// What `addGame` needs of a cog a game depends on.
const Package = struct {
    options: Options,
    libcog: std.Build.LazyPath,
};

/// What `build` made of each cog a game depends on, by its builder: Zig makes one for each target and mode asked for.
var packages: std.AutoHashMapUnmanaged(*std.Build, Package) = .empty;

/// What `addGame` is told of a game.
pub const GameOptions = struct {
    /// The program's file name, without Windows' `.exe`, and Android's `lib` and `.so`. On the web the program is
    /// `game.wasm`, and this is the title cog's page has until the game sets the window's.
    name: []const u8,
    /// The game's root file, which names its main, its panic and its log (bindings/zig/cog.zig).
    root_source_file: std.Build.LazyPath,
    /// A folder whose files ship beside the program as they are.
    files: ?std.Build.LazyPath = null,
    /// A folder packed into `data.pack`, which ships beside the program.
    data: ?std.Build.LazyPath = null,
    /// The resource set `data` is packed with, as "web": its version of a file, `song.@web.ogg`, in the original's place
    /// (architecture.md, Pack files). Without one the originals are packed.
    resource_set: ?[]const u8 = null,
    /// On the web, the game's own `index.html` in place of cog's, which runs `game.wasm` with `cog.js` beside it.
    page: ?std.Build.LazyPath = null,
};

/// A game in Zig, as `addGame` gives it back.
pub const Game = struct {
    /// The game's own module, to add imports to.
    module: *std.Build.Module,
    /// The finished program.
    program: *std.Build.Step.Compile,
    /// What ships beside the program: `files` as they are and `data.pack`; empty where the game gave neither.
    files: std.Build.LazyPath,
    /// The folder the game ships in: the program with those files, and on the web `cog.js` and `index.html`, with cog's
    /// `favicon.png` beside cog's page. It is run from there, on the web served from there.
    folder: std.Build.LazyPath,
};

/// Builds a game in Zig for the target and the mode its build gave `dependency`, cog's (architecture.md, A game in Zig):
///
///     const cog = @import("cog");
///     const game = cog.addGame(b, b.dependency("cog", .{ .target = target, .optimize = optimize }), .{
///         .name = "pop",
///         .root_source_file = b.path("src/main.zig"),
///     });
pub fn addGame(b: *std.Build, dependency: *std.Build.Dependency, options: GameOptions) Game {
    const cog = dependency.builder;
    const package = packages.get(cog) orelse std.process.fatal("cog.addGame: the dependency given is not cog", .{});
    const o = package.options;
    const web = OsDir.web.builds(o.target.result);
    const object = buildZigObject(b, o, if (web) "game" else options.name, options.root_source_file, makeBindingModule(cog, o));
    const program = linkZigObject(b, cog, o, package.libcog, object);
    // cog's build gives Apple's SDK to its own steps alone, which are made before the game's.
    if (o.apple_sdk) |sdk| for ([_]*std.Build.Step.Compile{ object, program }) |compile| sdk.useInCompile(cog, compile);
    const files = b.addWriteFiles();
    if (options.files) |folder| _ = files.addCopyDirectory(folder, "", .{});
    if (options.data) |folder| _ = files.addCopyFile(packData(b, folder, options.resource_set, cogtoolExe(cog, b.graph.host, .fast)), "data.pack");
    const folder = b.addWriteFiles();
    _ = folder.addCopyDirectory(files.getDirectory(), "", .{});
    _ = folder.addCopyFile(program.getEmittedBin(), program.out_filename);
    if (web) {
        _ = folder.addCopyFile(getCogJs(cog, o.optimize), "cog.js");
        if (options.page) |page| _ = folder.addCopyFile(page, "index.html") else addWebPage(cog, folder, options.name);
    }
    return .{ .module = object.root_module, .program = program, .files = files.getDirectory(), .folder = folder.getDirectory() };
}

/// Adds to `folder` cog's page for a web game, `index.html`, the one `cogtool bundle web` writes, titled `name`, and the
/// icon it links, cog's own. `cog` is cog's build.
fn addWebPage(cog: *std.Build, folder: *std.Build.Step.WriteFile, name: []const u8) void {
    // Unescaped: a file's name holds no slash, so none ends the title's element.
    const page = std.mem.replaceOwned(u8, cog.allocator, readRoot(cog, "tools/cogtool/index.html"), "{{name}}", name) catch @panic("OOM");
    _ = folder.add("index.html", page);
    _ = folder.addCopyFile(cog.path("tools/cogtool/cog-icon.png"), "favicon.png");
}

/// An argument of `cogtool bundle`'s, as `addBundle` hands it on.
pub const BundleArgument = union(enum) {
    /// A flag or a value as it is. A relative path in one is read from the game's root, and is not watched.
    text: []const u8,
    /// A file, which the build watches: a change in it bundles again.
    file: std.Build.LazyPath,
    /// A folder, watched as a file is. `cogtool` is given a copy of it.
    folder: std.Build.LazyPath,
};

/// What `addBundle` is told of a bundle.
pub const BundleOptions = struct {
    /// The game, as `addGame` gives it; several builds of it only where the platform bundles them together, as an APK
    /// does one for each ABI.
    games: []const Game,
    /// `cogtool bundle`'s other flags with their values, as `cogtool` documents them: all but the platform, the
    /// binaries, `--out`, `--cog` and Windows' `--resources`, which are filled in.
    arguments: []const BundleArgument,
};

/// Makes what a game ships to players by running `cogtool bundle`, built for the host, and gives back the folder the
/// bundle is in (architecture.md, A game in Zig):
///
///     const bundle = cog.addBundle(b, .{
///         .games = &.{game},
///         .arguments = &.{
///             .{ .text = "--name" },  .{ .text = "Pop" },
///             .{ .text = "--icon" },  .{ .file = b.path("icon.png") },
///             .{ .text = "--files" }, .{ .folder = game.files },
///         },
///     });
///
/// The files the game ships are bundled only where `--files` gives them: without it the bundle holds the program and
/// none of `game.files`, and nothing says so. On Windows it links the icon and the version, made from the same
/// arguments, into the game's own program, which holds one of each: there a game bundled twice does not link.
pub fn addBundle(b: *std.Build, options: BundleOptions) std.Build.LazyPath {
    if (options.games.len == 0) std.process.fatal("cog.addBundle: no game is given", .{});
    // The build that owns the game's module `cog`, the binding, is the cog it was built over.
    const cog = options.games[0].module.import_table.get("cog").?.owner;
    const o = packages.get(cog).?.options;
    const platform = getBundlePlatform(o.target.result);
    if (options.games.len > 1 and platform != .android)
        std.process.fatal("cog.addBundle: a bundle for {t} takes one build of the game, given {d}", .{ platform, options.games.len });

    const cogtool = cogtoolExe(cog, b.graph.host, .fast);
    const cog_folder = makeCogFolder(cog, o);
    if (platform == .windows) {
        // An exe's icon and version are linked into it, so they are written first (architecture.md, Shipping).
        const run = addCogtoolBundle(b, cogtool, platform, cog_folder, options.arguments).run;
        run.addArg("--resources");
        const resources = run.addOutputDirectoryArg("resources");
        options.games[0].program.root_module.addWin32ResourceFile(.{ .file = resources.path(b, "resources.rc") });
    }
    const bundle = addCogtoolBundle(b, cogtool, platform, cog_folder, options.arguments);
    for (options.games) |game| bundle.run.addArtifactArg(game.program);
    return bundle.folder;
}

/// Adds a run of `cogtool bundle` for `platform` in the root of `b`, the game's build, with `arguments` and no binary
/// yet, and gives it with the folder it writes the bundle into.
fn addCogtoolBundle(b: *std.Build, cogtool: *std.Build.Step.Compile, platform: OsDir, cog_folder: std.Build.LazyPath, arguments: []const BundleArgument) struct { run: *std.Build.Step.Run, folder: std.Build.LazyPath } {
    const run = b.addRunArtifact(cogtool);
    run.setCwd(b.path(""));
    run.addArgs(&.{ "bundle", @tagName(platform), "--out" });
    const folder = run.addOutputDirectoryArg("bundle");
    run.addArg("--cog");
    run.addDirectoryArg(cog_folder);
    for (arguments) |argument| switch (argument) {
        .text => |text| run.addArg(text),
        .file => |file| run.addFileArg(file),
        // A copy, whose path changes with what it holds (packData).
        .folder => |source| run.addDirectoryArg(b.addWriteFiles().addCopyDirectory(source, "", .{})),
    };
    return .{ .run = run, .folder = folder };
}

/// The platform `cogtool bundle` packages a program for `t` for, which it names as the folder of `t`'s code is.
fn getBundlePlatform(t: std.Target) OsDir {
    for ([_]OsDir{ .windows, .linux, .macos, .ios, .android, .web }) |platform| if (platform.builds(t)) return platform;
    unreachable;
}

/// The folder `cogtool bundle` takes as `--cog` for a game linked against libcog.a: what it reads of `o`'s target's
/// zip, NOTICES.txt, the web's cog.js and Android's classes.dex. `b` is cog's build.
fn makeCogFolder(b: *std.Build, o: Options) std.Build.LazyPath {
    const t = o.target.result;
    const folder = b.addWriteFiles();
    _ = folder.add("NOTICES.txt", noticesText(b, cogNotices(b, t), t, o.wgpu));
    if (OsDir.web.builds(t)) _ = folder.addCopyFile(getCogJs(b, o.optimize), "cog.js");
    if (OsDir.android.builds(t)) _ = folder.addCopyFile(b.path(classes_dex), "classes.dex");
    return folder.getDirectory();
}

/// The Zig binding's program with a main of its own, exportMain's.
const zig_main_test = "bindings/zig/main_test.zig";

/// `zig_main_test`, linked against `libcog` as a game is.
fn buildZigMainTest(b: *std.Build, o: Options, libcog: std.Build.LazyPath) *std.Build.Step.Compile {
    return linkZigObject(b, b, o, libcog, buildBindingObject(b, o, zig_main_test));
}

/// The run of `zig_main_test`, which `steps` depend on, on the host alone: elsewhere it is built, its run skipped.
fn addZigMainTest(b: *std.Build, o: Options, libcog: std.Build.LazyPath, steps: []const *std.Build.Step) void {
    const program = buildZigMainTest(b, o, libcog);
    // Android's is a shared library, which does not run by itself.
    if (program.kind == .lib) {
        for (steps) |step| step.dependOn(&program.step);
        return;
    }
    const run = b.addRunArtifact(program);
    run.expectExitCode(0);
    // With no line endings, which Windows writes its own way.
    run.expectStdErrMatch("INFO: started");
    run.expectStdErrMatch("WARN: game: update 1");
    for (steps) |step| step.dependOn(skipForeignRun(run, program));
}

/// The program translation_check writes of every declaration of cog's in cog.h's translation, compiled for the target
/// to an object that nothing links.
fn makeTranslationObject(b: *std.Build, o: Options) *std.Build.Step.Compile {
    const translation = translateHeaders(b, o);
    const check = b.addRunArtifact(b.addExecutable(.{
        .name = "translation_check",
        .root_module = b.createModule(.{ .root_source_file = b.path("tests/headers/translation_check.zig"), .target = b.graph.host, .optimize = .Debug }),
    }));
    check.addFileArg(translation.root_source_file.?);
    const program = check.addOutputFileArg("translation.zig");
    const module = b.createModule(.{ .root_source_file = program, .target = o.target, .optimize = o.optimize });
    module.addImport("c", translation);
    const object = b.addObject(.{ .name = "translation", .root_module = module });
    useNdk(o, object);
    return object;
}

/// The headers under include/cog/, each api's but core's in plugins/, by their paths under include/, in cog.h's order,
/// each a section of api.md's.
const module_headers = [_][]const u8{
    "cog/plugin.h",             "cog/core.h",            "cog/math.h",                 "cog/plugins/platform.h",
    "cog/plugins/fs.h",         "cog/plugins/locale.h",  "cog/plugins/browser.h",      "cog/plugins/text_input.h",
    "cog/plugins/gfx.h",        "cog/plugins/audio.h",   "cog/decoder.h",              "cog/json.h",
    "cog/gltf.h",               "cog/plugins/ecs.h",     "cog/plugins/scene.h",        "cog/plugins/mesh_anim.h",
    "cog/plugins/terrain.h",    "cog/plugins/ui.h",
    "cog/plugins/tween.h",      "cog/plugins/storefront.h",
    "cog/plugins/network.h",    "cog/plugins/localization.h",
    "cog/plugins/mcp.h",        "cog/test.h",
};

/// cog.h and the headers it includes, which the zips carry.
const public_headers = blk: {
    var paths: [module_headers.len + 1][]const u8 = undefined;
    paths[0] = "include/cog.h";
    for (module_headers, paths[1..]) |h, *p| p.* = "include/" ++ h;
    break :blk paths;
};

/// tests/headers/api_check.c, built for the host.
fn apiCheck(b: *std.Build) *std.Build.Step.Compile {
    const exe = b.addExecutable(.{
        .name = "api_check",
        .root_module = b.createModule(.{ .target = b.graph.host, .optimize = .Debug, .link_libc = true }),
    });
    exe.root_module.addCSourceFile(.{ .file = b.path("tests/headers/api_check.c"), .flags = &.{"-std=c23"} });
    return exe;
}

/// The cog library a program built as a game links, if any.
const GameLink = union(enum) {
    none,
    /// libcog.a, with wgpu-native's members.
    static: std.Build.LazyPath,
    dynamic: *std.Build.Step.Compile,
};

/// The module of a program built from `file` as a game builds, with the public
/// headers alone, linked against a cog library if one is given.
fn gameModule(b: *std.Build, o: Options, file: std.Build.LazyPath, flags: []const []const u8, link: GameLink) *std.Build.Module {
    const mod = b.createModule(.{ .target = o.target, .optimize = o.optimize, .link_libc = true });
    mod.addIncludePath(b.path("include"));
    mod.addCSourceFile(.{ .file = file, .flags = flags });
    switch (link) {
        .none => {},
        .static => |a| {
            mod.addObjectFile(a);
            linkWgpuNeeds(mod, o.target.result);
        },
        .dynamic => |l| mod.linkLibrary(l),
    }
    return mod;
}

/// Compiles a check program's file against the headers alone, to an object that nothing links.
fn headerObject(b: *std.Build, o: Options, name: []const u8, file: std.Build.LazyPath, flags: []const []const u8) *std.Build.Step.Compile {
    const object = b.addObject(.{ .name = name, .root_module = gameModule(b, o, file, flags, .none) });
    useNdk(o, object);
    return object;
}

/// Builds a check program against the headers, linked against a cog library if one is given, and runs it on the
/// host, where it must succeed and print nothing.
fn headerProgram(b: *std.Build, o: Options, name: []const u8, file: std.Build.LazyPath, flags: []const []const u8, link: GameLink) *std.Build.Step {
    return silentRun(b, targetExe(b, o, name, gameModule(b, o, file, flags, link)), &.{});
}

/// api_check's calls program, run twice, the builtins and MCP composed and then each other implementation with no
/// builtin there, but for a plugin that takes parameters.
fn addCallsRuns(b: *std.Build, o: Options, step: *std.Build.Step, name: []const u8, file: std.Build.LazyPath, link: GameLink) void {
    const exe = targetExe(b, o, name, gameModule(b, o, file, &.{"-std=c23"}, link));
    for ([_][]const []const u8{ &.{}, &.{"others"} }) |arguments| step.dependOn(silentRun(b, exe, arguments));
}

/// A run of exe with `arguments` that must exit with 0 and print nothing, skipped where the host cannot run it.
fn silentRun(b: *std.Build, exe: *std.Build.Step.Compile, arguments: []const []const u8) *std.Build.Step {
    const run = b.addRunArtifact(exe);
    run.addArgs(arguments);
    run.expectExitCode(0);
    run.expectStdOutEqual("");
    run.expectStdErrEqual("");
    return skipForeignRun(run, exe);
}

/// The step of `run`, `exe`'s, its run skipped where the host cannot run it. For iOS that is the program's own step, since
/// macOS starts an iOS program, which dyld then ends, so Zig does not take it for one the host cannot run.
fn skipForeignRun(run: *std.Build.Step.Run, exe: *std.Build.Step.Compile) *std.Build.Step {
    run.skip_foreign_checks = true;
    return if (OsDir.ios.builds(exe.rootModuleTarget())) &exe.step else &run.step;
}

/// `zig build check-vendor`: the vendored libraries leave no global symbol
/// in cog's libraries for `-Dtarget` and need no C++ library, a program with its own copies links
/// against all of `libcog.a`, SDL_GameControllerDB is in Windows' and Linux's
/// `libcog.a` and in no other system's library, on Linux neither that program
/// nor the dynamic library needs an X11, xkbcommon, Wayland or D-Bus library, and the
/// Linux headers and Wayland protocols compile for both Linux CPUs. Needs
/// llvm-nm or binutils' nm.
fn addVendorChecks(b: *std.Build, o: Options, static: std.Build.LazyPath, dynamic: ?*std.Build.Step.Compile) void {
    const step = b.step("check-vendor", "Check the vendored libraries' linkage, the Linux headers, and that Linux binaries need no X11, Wayland or D-Bus library");
    const t = o.target.result;

    const checker = b.addExecutable(.{
        .name = "vendor-symbols",
        .root_module = b.createModule(.{ .target = b.graph.host, .link_libc = true }),
    });
    checker.root_module.addCSourceFile(.{ .file = b.path("tests/vendor/symbols.c"), .flags = &c_flags });
    const nm = b.findProgramLazy(.{ .names = &.{ "llvm-nm", "nm" } });

    // The libraries build() installs: libcog.a with wgpu-native's members, and the dynamic one.
    const globals = [_][]const u8{ "--extern-only", "--defined-only" };
    addSymbolCheck(b, step, checker, nm, static, &globals, &.{});
    // A stripped ELF library keeps its exports only in the dynamic table.
    if (dynamic) |lib| addSymbolCheck(b, step, checker, nm, lib.getEmittedBin(), if (t.ofmt == .elf) &(globals ++ .{"--dynamic"}) else &globals, &.{});

    // The vendored libraries allocate through cog's allocator, so their
    // members in libcog.a call no malloc, calloc, realloc or free, nor
    // anything of a C++ library.
    var members: std.ArrayList([]const u8) = .empty;
    var renamed: std.ArrayList([]const u8) = .empty;
    members.append(b.allocator, "allocations") catch @panic("OOM");
    renamed.append(b.allocator, "renamed") catch @panic("OOM");
    for (vendor_sources) |s| for (s.files) |f| members.append(b.allocator, std.fs.path.stem(f)) catch @panic("OOM");
    for (vendor_libraries) |l| {
        for (l.files) |f| renamed.append(b.allocator, std.fs.path.stem(f)) catch @panic("OOM");
        for (l.cpu_files) |c| for (c.files) |f| renamed.append(b.allocator, std.fs.path.stem(f)) catch @panic("OOM");
    }
    members.appendSlice(b.allocator, renamed.items[1..]) catch @panic("OOM");
    addSymbolCheck(b, step, checker, nm, static, &.{"--undefined-only"}, members.items);
    // Those of several files have every symbol under a name of cog's.
    addSymbolCheck(b, step, checker, nm, static, &globals, renamed.items);

    // SDL_GameControllerDB is in Windows' and Linux's libcog.a, and in no
    // other library. Their dynamic one may drop it while no backend calls it.
    const database = b.addExecutable(.{
        .name = "vendor-database",
        .root_module = b.createModule(.{ .target = b.graph.host, .link_libc = true }),
    });
    database.root_module.addCSourceFile(.{ .file = b.path("tests/vendor/database.c"), .flags = &c_flags });
    const embeds = OsDir.anyBuilds(&gamepad_database_systems, t);
    addDatabaseCheck(b, step, database, static, embeds);
    if (!embeds) if (dynamic) |lib| addDatabaseCheck(b, step, database, lib.getEmittedBin(), false);

    // The game's own copies compile apart, so an edit to cog only relinks them.
    const game = b.addObject(.{
        .name = "clash",
        .root_module = b.createModule(.{ .target = o.target, .optimize = o.optimize, .link_libc = true }),
    });
    for (vendor_include_dirs) |dir| game.root_module.addIncludePath(b.path(dir));
    // Its miniaudio compiles as Objective-C on iOS, as cog's does.
    game.root_module.addCSourceFile(.{ .file = b.path("tests/vendor/clash.c"), .language = if (t.os.tag == .ios) .objective_c else null });
    useNdk(o, game);
    // Those of several files, under their own names, all of them linked, so that one cog's copy has too clashes.
    const game_libraries = b.addLibrary(.{
        .name = "clash-libraries",
        .linkage = .static,
        .root_module = b.createModule(.{ .target = o.target, .optimize = o.optimize, .link_libc = true, .sanitize_c = .off }),
    });
    for (vendor_libraries) |l| l.addFiles(b, game_libraries.root_module, &.{});
    // What the C++ ones take from the game's C++ library, without linking one, which would hide that cog's needs it.
    game_libraries.root_module.addCSourceFile(.{ .file = b.path("tests/vendor/clash_cxx.cpp"), .flags = &.{"-fno-exceptions"} });
    useNdk(o, game_libraries);

    // The game's toolchain is zig cc here.
    const clash = targetCc(b, o);
    clash.addFileArg(game.getEmittedBin());
    // wgpu-native's Windows archive repeats its raw-dylib import members, so it
    // cannot be forced in whole even alone: there only cog's own part of
    // libcog.a is, which holds the vendored code.
    const whole = if (t.os.tag == .windows) cogLibrary(b, o, .static).getEmittedBin() else static;
    if (t.os.tag.isDarwin()) {
        clash.addPrefixedFileArg("-Wl,-force_load,", whole);
        clash.addPrefixedFileArg("-Wl,-force_load,", game_libraries.getEmittedBin());
    } else {
        clash.addArg("-Wl,--whole-archive");
        clash.addFileArg(whole);
        clash.addFileArg(game_libraries.getEmittedBin());
        clash.addArg("-Wl,--no-whole-archive");
    }
    // There cog's part calls into wgpu-native, taken from its archive as usual.
    if (t.os.tag == .windows) if (o.wgpu) |wgpu| clash.addFileArg(wgpu.library);
    // All of libcog.a brings all of wgpu-native, and so its system libraries.
    const needs = wgpuNeeds(t);
    for (needs.frameworks) |f| clash.addArgs(&.{ "-framework", f });
    for (needs.libs) |l| clash.addArg(b.fmt("-l{s}", .{l}));
    clash.addArg("-o");
    const clash_program = clash.addOutputFileArg("clash");
    step.dependOn(&clash.step);

    // Linux's binaries need glibc's libraries alone, as `readelf -d` would list them, since cog loads the rest at run
    // time: both the dynamic library and a program linked against all of libcog.a (tests/vendor/needed.c).
    if (OsDir.linux.builds(t)) {
        const needed = b.addExecutable(.{
            .name = "vendor-needed",
            .root_module = b.createModule(.{ .target = b.graph.host, .link_libc = true }),
        });
        needed.root_module.addCSourceFile(.{ .file = b.path("tests/vendor/needed.c"), .flags = &c_flags });
        const check = b.addRunArtifact(needed);
        if (dynamic) |lib| check.addFileArg(lib.getEmittedBin());
        check.addFileArg(clash_program);
        step.dependOn(&check.step);
    }

    for ([_]std.Target.Cpu.Arch{ .x86_64, .aarch64 }) |arch| {
        const mod = b.createModule(.{
            .target = b.resolveTargetQuery(.{ .cpu_arch = arch, .os_tag = .linux, .abi = .gnu }),
            .link_libc = true,
        });
        for (linux_include_dirs) |dir| mod.addIncludePath(b.path(dir));
        mod.addCSourceFile(.{ .file = b.path("tests/vendor/linux_headers.c"), .flags = &c_flags });
        mod.addCSourceFiles(.{ .root = b.path("vendor/wayland/protocols"), .files = &wayland_protocols, .flags = &c_flags });
        const lib = b.addLibrary(.{ .name = b.fmt("vendor-linux-{t}", .{arch}), .root_module = mod });
        step.dependOn(&lib.step);
    }
}

/// `zig build check-plugins`: what a game leaves out of its composition is
/// never linked into it (tests/build/plugins.c; architecture.md, Plugins and
/// Headless). A program composed without audio, storefront, network, localization and MCP,
/// `tests/build/no_audio.c`, holds none of the symbols their sources for the
/// target define globally, audio's vendored libraries' included. One composed
/// of headless platform, gfx, network and audio, `tests/build/headless.c`,
/// holds none of those the four builtins' files outside `base/` define, nor
/// any of MCP's or wgpu-native's, and where the target is the host it runs, with no
/// display. Neither holds a module's tools for an agent, its `mcp.c`, nor the
/// PNG encoder gfx's brings. Nor does
/// the release game, built as `examples` builds it without `-Dmcp` and
/// `-Dprofiling`. None of the three turns profiling on, so none holds what
/// counts, core's `metrics.c` and `metrics_memory.c`, or what makes its text.
/// The game registers the loader of prefabs' files, and holds neither the
/// writing nor the reading of a world's save.
/// The first two, which register no decoder, hold none, and a program for each,
/// `tests/build/decoder.c`, which registers it alone, holds none of the
/// others', nor the JSON reader, which gfx's and audio's readers of traits
/// call and nothing in it does, ecs among it. Nor does any of those hold the
/// loader of prefabs' files, its reading of a component or what writes such a
/// file, nor the loader of models, that of materials' files, skeletal animation,
/// shadows and the 3D call that registers them, nor terrain, nor the first two gfx's default font, which
/// they do not register. One more, `tests/build/models.c`, registers the loader
/// of models and holds neither the loader of prefabs' files nor what writes
/// one, nor that of materials' files, nor skeletal animation's builtin, nor
/// shadows, nor terrain. Another, `tests/build/mesh_anim.c`, registers skeletal animation and
/// holds neither the loader of models, what makes levels of detail nor shadows. None
/// reads a PNG exactly, so none holds that code, but on Linux those with builtin platform, whose window's icon it reads. None of those with scene holds the text of shadows' shader.
/// The web's libcog.a holds no libwebp, libopus, stb_vorbis or miniaudio, so none of them may. On Windows neither imports winhttp.dll,
/// network's client; ws2_32.dll, MCP's sockets, they may, since Rust's runtime
/// does.
fn addPluginsCheck(b: *std.Build, o: Options, static: std.Build.LazyPath) void {
    const step = b.step("check-plugins", "Check that a program holds no code of what it leaves out: audio, storefront, network, localization and MCP, platform's, gfx's, network's and audio's devices, a decoder, the exact reading of a PNG, the JSON reader, the loader of models, that of materials' files, skeletal animation, shadows, terrain, or gfx's default font");
    const checker = b.addExecutable(.{
        .name = "plugins-symbols",
        .root_module = b.createModule(.{ .target = b.graph.host, .link_libc = true }),
    });
    checker.root_module.addCSourceFile(.{ .file = b.path("tests/build/plugins.c"), .flags = &c_flags });

    const no_audio = PluginsProgram.add(b, o, static, checker, "no_audio", "tests/build", &.{"no_audio.c"});
    no_audio.checkPart(.{ .dir = "audio" }, "audio's", "cog_audio_builtin_register");
    no_audio.checkPart(.{ .dir = "storefront" }, "storefront's", "cog_storefront_standalone_register");
    no_audio.checkPart(.{ .dir = "network" }, "network's", "cog_network_builtin_register");
    no_audio.checkPart(.{ .dir = "localization" }, "localization's", "cog_localization_builtin_register");
    step.dependOn(&no_audio.check.step);

    const headless = PluginsProgram.add(b, o, static, checker, "headless", "tests/build", &.{"headless.c"});
    for ([_][]const u8{ "platform", "gfx", "network", "audio" }) |module| {
        const dir = b.fmt("{s}/builtin", .{module});
        headless.checkPart(.{ .dir = dir, .except = b.fmt("{s}/base", .{dir}) }, b.fmt("builtin {s}'s", .{module}), b.fmt("cog_{s}_builtin_register", .{module}));
    }
    // A real game that has MCP and profiling each under a flag, built without them.
    const game = PluginsProgram.add(b, o, static, checker, "wickwalk", "examples/wickwalk", &(wickwalk_files ++ .{"main.c"}));
    // It registers the loader of prefabs' files, whose reader a save's shares.
    game.checkWorldSave();
    step.dependOn(&game.check.step);
    for ([_]PluginsProgram{ no_audio, headless, game }) |program| {
        program.check3d();
        program.checkPart(.{ .dir = "mcp" }, "MCP's", "cog_mcp_builtin_register");
        program.checkPart(.{ .file = "mcp.c" }, "the modules' tools'", "cog_platform_mcp_register");
        // gfx's tool brings it, but on the web, which has none.
        if (!OsDir.web.builds(o.target.result)) program.checkPart(.{ .file = "stb_image_write.c" }, "the PNG encoder's", "cog_gfx_encode_png");
        // None of them turns profiling on.
        program.checkPart(.{ .file = "metrics.c" }, "the metrics'", "cog_core_metrics_register");
        program.checkPart(.{ .file = "metrics_memory.c" }, "the counting allocation's", "core_metrics_count_memory");
        program.checkPart(.{ .file = "metrics_text.c" }, "the metrics' text's", "core_metrics_format");
        program.checkPart(.{ .file = "metrics_stretch.c" }, "the metrics' stretch's", "core_metrics_stretch_add_frame");
    }
    for ([_]PluginsProgram{ no_audio, headless }) |program| program.checkPrefabFiles();
    // The first two register no decoder, and one more for each registers it alone.
    var decoder_programs: [decoder_names.len]PluginsProgram = undefined;
    for (decoder_names, &decoder_programs) |name, *program| {
        program.* = PluginsProgram.add(b, o, static, checker, b.fmt("decoder_{s}", .{name}), "tests/build", &.{"decoder.c"});
        program.program.root_module.addCMacro("DECODER", b.fmt("cog_decoder_register_{s}", .{name}));
        // Without gfx and audio, whose readers of traits call it, and with ecs, but without its loader of prefabs' files.
        program.checkPart(.{ .dir = "json" }, "the JSON reader's", "cog_json_open");
        program.checkPrefabFiles();
        program.check3d();
        step.dependOn(&program.check.step);
    }
    // The loader of models reads a component as a prefab's file writes it, and brings no more of that file's code.
    const models = PluginsProgram.add(b, o, static, checker, "models", "tests/build", &.{"models.c"});
    models.checkPrefabFileLoader();
    // It packs morph targets by code of mesh_anim's outside its builtin.
    models.checkPart(.{ .dir = "mesh_anim/builtin" }, "skeletal animation's", "cog_mesh_anim_builtin_register");
    models.checkTerrain();
    models.checkMaterialLoader();
    models.checkShadows();
    step.dependOn(&models.check.step);
    // mesh_anim alone makes no levels of detail, so what makes them, meshoptimizer among it, stays out.
    const mesh_anim = PluginsProgram.add(b, o, static, checker, "mesh_anim", "tests/build", &.{"mesh_anim.c"});
    mesh_anim.checkModelLoader();
    mesh_anim.checkShadows();
    step.dependOn(&mesh_anim.check.step);
    // Those with scene, whose shaders have either no_shadows.wgsl or, once shadows are registered, shadows.wgsl.
    for ([_]PluginsProgram{ no_audio, headless, game, models, mesh_anim }) |program| program.checkShadowsText(step);
    for (decoder_names, 0..) |name, i| {
        const part: SourcesPart = .{ .file = b.fmt("{s}.c", .{name}) };
        const owner = b.fmt("the {s} decoder's", .{name});
        const marker = b.fmt("cog_decoder_register_{s}", .{name});
        for ([_]PluginsProgram{ no_audio, headless }) |program| program.checkPart(part, owner, marker);
        for (decoder_programs, 0..) |program, j| if (i != j) program.checkPart(part, owner, marker);
    }
    // None reads a PNG exactly, which no register call brings but builtin platform's on Linux, for its window's icon:
    // there the two with it, the first and the game, hold that code. The first two hold none of its file's folder.
    const has_window_icon = OsDir.linux.builds(o.target.result);
    const exact_png: SourcesPart = .{ .file = "exact_png.c" };
    for ([_]PluginsProgram{models} ++ decoder_programs) |program|
        program.checkPart(exact_png, "the exact reading of a PNG's", "cog_decoder_read_exact_png");
    if (!has_window_icon) game.checkPart(exact_png, "the exact reading of a PNG's", "cog_decoder_read_exact_png");
    // And what several decoders share, each of which is checked alone above.
    const decoders_dir = if (OsDir.web.builds(o.target.result)) "decoder/web" else "decoder/native";
    headless.checkPart(.{ .dir = decoders_dir }, "the decoders'", "cog_decoder_register_png");
    if (!has_window_icon) no_audio.checkPart(.{ .dir = decoders_dir }, "the decoders'", "cog_decoder_register_png");
    for ([_]PluginsProgram{ no_audio, headless }) |program|
        program.checkPart(.{ .file = "ogg.c" }, "the Ogg reader's", "cog_decoder_read_ogg_packet");
    // Neither registers gfx's default font, whose file lies beside its register call.
    for ([_]PluginsProgram{ no_audio, headless }) |program|
        program.checkPart(.{ .file = "default_font.c" }, "gfx's default font's", "cog_gfx_default_font_register");
    // Its C API, the only way into it, and its own crates name wgpu. The rest of its archive is Rust's runtime, which
    // any program may hold, since a linker takes C's math functions from it.
    if (o.wgpu) |wgpu| headless.checkLibrary(wgpu.library, "wgpu-native's", "wgpuCreateInstance", "wgpu");
    step.dependOn(&headless.check.step);
    // On the web the browser decodes images and sounds, whichever decoders a program registers, and mixes them: the
    // library they link has none of the libraries that do natively.
    if (OsDir.web.builds(o.target.result))
        for ([_][]const u8{ "cog_webp_", "cog_opus_", "stb_vorbis", "ma_dr_", "ma_engine_" }) |library|
            addSymbolCheck(b, step, checker, headless.nm, static, &.{"--defined-only"}, &.{ "without", "libcog.a", library });
    if (o.target.result.os.tag == .windows) {
        no_audio.checkImport(step, "winhttp.dll");
        headless.checkImport(step, "winhttp.dll");
    }
    if (runsNatively(b, o.target.result)) {
        const run = b.addRunArtifact(headless.program);
        run.removeEnvironmentVariable("DISPLAY");
        run.removeEnvironmentVariable("WAYLAND_DISPLAY");
        run.expectExitCode(0);
        run.expectStdOutEqual("");
        run.expectStdErrEqual("");
        step.dependOn(&run.step);
    }
}

/// A program of check-plugins, `name`, of `files` under `root`, and the run of
/// tests/build/plugins.c over its symbols and those it may not hold. llvm-nm,
/// else nm, reads them; on the web llvm-nm 19 or later is found first, since
/// only it reads a linked module's name section; on Windows, where Zig's
/// linker writes no symbol table into the program, llvm-pdbutil reads the
/// publics of the PDB beside it.
const PluginsProgram = struct {
    b: *std.Build,
    o: Options,
    nm: std.Build.LazyPath,
    checker: *std.Build.Step.Compile,
    program: *std.Build.Step.Compile,
    check: *std.Build.Step.Run,

    /// Builds the program as an example is, unstripped, so its symbols can be read.
    fn add(b: *std.Build, o: Options, static: std.Build.LazyPath, checker: *std.Build.Step.Compile, name: []const u8, root: []const u8, files: []const []const u8) PluginsProgram {
        const t = o.target.result;
        const web = OsDir.web.builds(t);
        const nm = b.findProgramLazy(.{ .names = if (web) &.{ "llvm-nm-19", "llvm-nm", "nm" } else &.{ "llvm-nm", "nm" } });
        const mod = exampleModule(b, o, static, root, files);
        mod.strip = false;
        const program = if (t.abi.isAndroid())
            b.addLibrary(.{ .name = name, .linkage = .dynamic, .root_module = mod })
        else
            b.addExecutable(.{ .name = name, .root_module = mod });
        useNdk(o, program);
        if (web) program.wasi_exec_model = .reactor;
        const symbols = if (t.os.tag == .windows) symbols: {
            const pdbutil = b.findProgramLazy(.{ .names = &.{ "llvm-pdbutil", "llvm-pdbutil-19" } });
            const publics = b.addRunFile(pdbutil);
            publics.addArgs(&.{ "dump", "-publics" });
            publics.addFileArg(program.getEmittedPdb());
            break :symbols publics;
        } else symbols: {
            const list = b.addRunFile(nm);
            list.addArg("--defined-only");
            list.addFileArg(program.getEmittedBin());
            break :symbols list;
        };
        _ = symbols.captureStdErr(.{});
        const check = b.addRunArtifact(checker);
        check.addArg(name);
        check.addFileArg(symbols.captureStdOut(.{}));
        return .{ .b = b, .o = o, .nm = nm, .checker = checker, .program = program, .check = check };
    }

    /// Checks the program against the globals of `part` of cog's sources,
    /// compiled alone as libcog.a's are. `marker` is one it must define.
    fn checkPart(p: PluginsProgram, part: SourcesPart, owner: []const u8, marker: []const u8) void {
        p.checkLibrary(cogPartLibrary(p.b, p.o, .static, part).getEmittedBin(), owner, marker, "");
    }

    /// Checks the program against ecs's code of prefabs' files, which none of cog's register functions brings but its
    /// own, and of a world's save, which none brings.
    fn checkPrefabFiles(p: PluginsProgram) void {
        p.checkPrefabFileLoader();
        p.checkPart(.{ .file = "component_json.c" }, "the reading of one component's", "cog_component_read_json");
    }

    /// The same, but for the reading of one component, which a loader of another format calls.
    fn checkPrefabFileLoader(p: PluginsProgram) void {
        p.checkPart(.{ .file = "prefab_file.c" }, "the loader of prefabs' files'", "cog_prefab_loader_register");
        p.checkPart(.{ .file = "prefab_serialize.c" }, "the writing of a prefab's file's", "cog_prefab_serialize");
        p.checkPart(.{ .file = "entity_read_json.c" }, "the reading of a file's entities'", "ecs_entities_begin");
        p.checkWorldSave();
    }

    /// Checks the program against the writing and the reading of a world's save, and the writing of one component, which
    /// shares its code.
    fn checkWorldSave(p: PluginsProgram) void {
        p.checkPart(.{ .file = "component_write_json.c" }, "the writing of one component's", "cog_component_write_json");
        p.checkPart(.{ .file = "world_write_json.c" }, "the writing of a world's save's", "cog_world_write_json");
        p.checkPart(.{ .file = "entity_write_json.c" }, "the writing of an entity's", "ecs_entity_write_json");
        p.checkPart(.{ .file = "world_tree.c" }, "the tree of a world's save's", "ecs_world_tree_read");
        p.checkPart(.{ .file = "world_read_json.c" }, "the reading of a world's save's", "cog_world_read_json");
    }

    /// Checks the program against what a 3D game alone needs, which cog_plugin_register_builtins does not register: the
    /// loader of models, that of materials' files with the reading of their keys, skeletal animation, shadows, the call
    /// that registers them, and terrain, which has a call of its own.
    fn check3d(p: PluginsProgram) void {
        p.checkPart(.{ .dir = "mesh_anim" }, "skeletal animation's", "cog_mesh_anim_builtin_register");
        p.checkTerrain();
        p.checkMaterialLoader();
        p.checkPart(.{ .file = "material_form.c" }, "the reading of a material's keys", "scene_material_form_read");
        p.checkPart(.{ .file = "material_parts.c" }, "the loading of what a material's keys name", "scene_material_form_load_parts");
        p.checkModelLoader();
        p.checkShadows();
        p.checkPart(.{ .file = "builtins_3d.c" }, "the 3D call's", "cog_plugin_register_builtins_3d");
    }

    /// Checks the program against the loader of models and what makes levels of detail, with meshoptimizer.
    fn checkModelLoader(p: PluginsProgram) void {
        p.checkPart(.{ .dir = "gltf" }, "the loader of models'", "cog_gltf_loader_register");
    }

    /// Checks the program against the loader of materials' files, which the loader of models does without.
    fn checkMaterialLoader(p: PluginsProgram) void {
        p.checkPart(.{ .file = "material_loader.c" }, "the loader of materials' files'", "cog_material_loader_register");
    }

    /// Checks the program against shadows, of which scene names nothing.
    fn checkShadows(p: PluginsProgram) void {
        p.checkPart(.{ .file = "shadows.c" }, "shadows'", "cog_shadows_register");
        p.checkPart(.{ .file = "shadow_settings.c" }, "the settings of shadows'", "scene_store_shadow_settings");
        p.checkPart(.{ .file = "shadow_fit.c" }, "the fitting of shadow maps'", "scene_fit_sun_view");
        p.checkPart(.{ .file = "shadow_maps.c" }, "the textures of shadow maps'", "scene_get_maps");
        p.checkPart(.{ .file = "shadow_kept.c" }, "the keeping of shadow maps'", "scene_hold_map");
        p.checkPart(.{ .file = "shadow_spots.c" }, "the spot lights' shadows'", "scene_draw_spot_maps");
    }

    /// Has `step` check that the program, which has scene, does not hold the text of shadows' shader, whose symbol is
    /// shadows.c's own, so that another file that embedded it would be found by nothing else.
    fn checkShadowsText(p: PluginsProgram, step: *std.Build.Step) void {
        const wgsl = stripWgslSources(p.b);
        const texts = p.b.addRunArtifact(p.checker);
        texts.addArgs(&.{ "texts", p.program.name });
        texts.addFileArg(p.program.getEmittedBin());
        texts.addFileArg(wgsl.path(p.b, "scene/builtin/wgsl/no_shadows.wgsl"));
        texts.addFileArg(wgsl.path(p.b, "scene/builtin/wgsl/shadows.wgsl"));
        texts.expectExitCode(0);
        step.dependOn(&texts.step);
    }

    /// Checks the program against terrain, which no call but its own registers.
    fn checkTerrain(p: PluginsProgram) void {
        p.checkPart(.{ .dir = "terrain" }, "terrain's", "cog_terrain_builtin_register");
    }

    /// Has `step` check that the program, a Windows one, does not import `dll`.
    fn checkImport(p: PluginsProgram, step: *std.Build.Step, dll: []const u8) void {
        const imports = p.b.addRunArtifact(p.checker);
        imports.addArgs(&.{ "imports", p.program.name });
        imports.addFileArg(p.program.getEmittedBin());
        imports.addArg(dll);
        imports.expectExitCode(0);
        step.dependOn(&imports.step);
    }

    /// Checks the program against the globals of `library` that hold `text`.
    fn checkLibrary(p: PluginsProgram, library: std.Build.LazyPath, owner: []const u8, marker: []const u8, text: []const u8) void {
        const list = p.b.addRunFile(p.nm);
        list.addArgs(&.{ "--extern-only", "--defined-only" });
        list.addFileArg(library);
        _ = list.captureStdErr(.{});
        p.check.addArgs(&.{ owner, marker, text });
        p.check.addFileArg(list.captureStdOut(.{}));
    }
};

/// Runs `checker` on `lib`, failing `step` unless `lib` holds
/// SDL_GameControllerDB exactly when `held` (tests/vendor/database.c).
fn addDatabaseCheck(b: *std.Build, step: *std.Build.Step, checker: *std.Build.Step.Compile, lib: std.Build.LazyPath, held: bool) void {
    const check = b.addRunArtifact(checker);
    check.addArg(if (held) "held" else "absent");
    check.addFileArg(b.path("vendor/gamecontrollerdb/gamecontrollerdb.txt"));
    check.addFileArg(lib);
    step.dependOn(&check.step);
}

/// Runs `checker` with `checker_args` and nm's output for `lib` with
/// `nm_args`, failing `step` where it fails (tests/vendor/symbols.c).
fn addSymbolCheck(b: *std.Build, step: *std.Build.Step, checker: *std.Build.Step.Compile, nm: std.Build.LazyPath, lib: std.Build.LazyPath, nm_args: []const []const u8, checker_args: []const []const u8) void {
    const list = b.addRunFile(nm);
    list.addArgs(nm_args);
    list.addFileArg(lib);
    // nm says on stderr when a library has no such symbols at all.
    _ = list.captureStdErr(.{});
    const check = b.addRunArtifact(checker);
    check.addArgs(checker_args);
    check.addFileArg(list.captureStdOut(.{}));
    step.dependOn(&check.step);
}

/// NOTICES.txt's third-party part (architecture.md, Shipping): the licence
/// of each piece cog's libraries compile or embed, and where it is in them.
/// A change that compiles or embeds another adds it here, but for those of
/// `vendor_libraries`, which `cogNotices` adds. wgpu-native's, webgpu.h's
/// included, come last, from its own zip (`Wgpu.notices`).
const notices = [_]Notice{
    .{ .name = "miniaudio", .files = &.{"vendor/miniaudio/LICENSE"}, .only = &.{.native} },
    // stb_vorbis and stb_image come with the native decoders, stb_truetype and stb_image_write with gfx.
    .{ .name = "stb", .files = &.{"vendor/stb/LICENSE"} },
    .{ .name = "JetBrains Mono, the default font", .files = &.{"vendor/jetbrains_mono/OFL.txt"} },
    .{ .name = "Unicode CLDR, the plural rules and number styles of localization", .files = &.{"src/localization/builtin/LICENSE.cldr"} },
    .{ .name = "SDL_GameControllerDB, the gamepad mappings", .files = &.{"vendor/gamecontrollerdb/LICENSE"}, .only = &gamepad_database_systems },
};

/// `notices` and those of the `vendor_libraries` that cog has for `t`.
fn cogNotices(b: *std.Build, t: std.Target) []const Notice {
    var all: std.ArrayList(Notice) = .empty;
    all.appendSlice(b.allocator, &notices) catch @panic("OOM");
    for (vendor_libraries) |l| {
        if (!l.caller.buildsFor(t)) continue;
        const files = b.allocator.alloc([]const u8, l.licences.len) catch @panic("OOM");
        for (files, l.licences) |*file, licence| file.* = b.fmt("vendor/{s}/{s}", .{ l.name, licence });
        all.append(b.allocator, .{ .name = l.name, .files = files }) catch @panic("OOM");
    }
    return all.items;
}

/// The third-party notices inside cogtool, beside cog's licence, which also
/// covers cog's own icon: the stb libraries its icons are made with.
const tool_notices = [_]Notice{
    .{ .name = "stb_image and stb_image_write", .files = &.{"vendor/stb/LICENSE"} },
    .{ .name = "stb_image_resize2", .files = &.{"vendor/stb_image_resize2/LICENSE"} },
};

const Notice = struct {
    name: []const u8,
    files: []const []const u8,
    /// The OSes or groups whose libraries alone hold it; empty for every one.
    only: []const OsDir = &.{},
};

/// `zig build zip`: packs `-Dtarget` and `-Doptimize` into
/// `cog-<version>-<target>-<debug|release>.zip` in the install prefix
/// (architecture.md, Libraries). `zig build check-zip` checks the zip holds
/// exactly what it should, and that a C program links against it with
/// `zig cc` and each of its README's lines, and runs where the host can.
/// Needs the host's zip and unzip.
fn addZip(b: *std.Build, o: Options, static: std.Build.LazyPath, dynamic: ?*std.Build.Step.Compile) void {
    const step = b.step("zip", "Pack the headers, libraries, NOTICES.txt and README for -Dtarget and -Doptimize");
    const check = b.step("check-zip", "Check the zip's contents, and link and run a program with its README's lines");
    const t = o.target.result;
    const failure: ?[]const u8 = failure: {
        // The host's own target is its OS version and CPU, not the oldest and the baseline.
        if (o.target.query.isNative()) break :failure "a zip needs -Dtarget, such as -Dtarget=aarch64-macos";
        const target = zipTarget(b, t) orelse break :failure b.fmt("cog publishes no zip for {t}-{t}-{t}", .{ t.cpu.arch, t.os.tag, t.abi });
        if (o.optimize != .debug and o.optimize != releaseMode(t))
            break :failure b.fmt("{s}'s zips are Debug and {t}, not {t}", .{ target, releaseMode(t), o.optimize });
        break :failure null;
    };
    if (failure) |message| {
        const fail = b.addFail(message);
        step.dependOn(&fail.step);
        check.dependOn(&fail.step);
        return;
    }
    const target = zipTarget(b, t).?;
    const build_name = if (o.optimize == .debug) "debug" else "release";
    const version = cogVersion(b);
    const name = b.fmt("cog-{s}-{s}-{s}.zip", .{ version, target, build_name });

    // The zip's files, by their paths in it.
    const a = b.allocator;
    var files: std.ArrayList(struct { path: []const u8, source: std.Build.LazyPath }) = .empty;
    for (public_headers) |h| files.append(a, .{ .path = h, .source = b.path(h) }) catch @panic("OOM");
    files.append(a, .{ .path = "lib/libcog.a", .source = static }) catch @panic("OOM");
    var lines: std.ArrayList(LinkLine) = .empty;
    lines.append(a, linkLine(b, t, .cc, "lib/libcog.a", null)) catch @panic("OOM");
    const bin = if (dynamic) |lib| b.fmt("lib/{s}", .{lib.out_filename}) else null;
    if (dynamic) |lib| {
        const path = bin.?;
        files.append(a, .{ .path = path, .source = lib.getEmittedBin() }) catch @panic("OOM");
        if (t.os.tag == .windows) {
            // A DLL links through its import library, MSVC's only way in,
            // since libcog.a has the GNU ABI (architecture.md, Build).
            const implib = "lib/cog.lib";
            files.append(a, .{ .path = implib, .source = lib.getEmittedImplib() }) catch @panic("OOM");
            lines.append(a, linkLine(b, t, .cc, implib, path)) catch @panic("OOM");
            lines.append(a, linkLine(b, t, .cl, implib, path)) catch @panic("OOM");
        } else lines.append(a, linkLine(b, t, .cc, path, path)) catch @panic("OOM");
    }
    // A game links for macOS on any host with zig cc: against the dylib alone,
    // or against libcog.a with our framework stubs, one for each framework its
    // line names, listing what libcog.a takes from it (architecture.md, Build).
    if (t.os.tag == .macos) {
        for (wgpuNeeds(t).frameworks) |f| files.append(a, .{
            .path = b.fmt("{0s}/{1s}.framework/{1s}.tbd", .{ stubs_dir, f }),
            .source = b.path(b.fmt("stubs/macos/{0s}.framework/{0s}.tbd", .{f})),
        }) catch @panic("OOM");
        lines.append(a, linkLine(b, t, .zig_cc, "lib/libcog.a", null)) catch @panic("OOM");
        if (bin) |path| lines.append(a, linkLine(b, t, .zig_cc, path, path)) catch @panic("OOM");
    }
    if (OsDir.web.builds(t)) files.append(a, .{ .path = "cog.js", .source = getCogJs(b, o.optimize) }) catch @panic("OOM");
    // CogActivity's compiled class, which a game's APK holds at its root.
    if (t.abi.isAndroid()) files.append(a, .{ .path = "classes.dex", .source = b.path(classes_dex) }) catch @panic("OOM");
    const text = b.addWriteFiles();
    files.appendSlice(a, &.{
        .{ .path = "NOTICES.txt", .source = text.add("NOTICES.txt", noticesText(b, cogNotices(b, t), t, o.wgpu)) },
        .{ .path = "README.md", .source = text.add("README.md", readme(b, t, version, target, build_name, lines.items)) },
    }) catch @panic("OOM");
    const stage = b.addWriteFiles();
    var paths: std.ArrayList([]const u8) = .empty;
    for (files.items) |f| {
        _ = stage.addCopyFile(f.source, f.path);
        paths.append(a, f.path) catch @panic("OOM");
    }
    const unzipped = packZip(b, stage.getDirectory(), name, paths.items, step, check);
    // The zip's NOTICES.txt holds wgpu-native's byte for byte.
    if (o.wgpu) |wgpu| check.dependOn(&b.addCheckFile(unzipped.path(b, "NOTICES.txt"), .{ .expected_matches = &.{wgpu.notices} }).step);
    // Its classes.dex is the committed one, byte for byte, which the listing
    // above leaves unchecked on a Windows host.
    if (t.abi.isAndroid()) check.dependOn(&b.addCheckFile(unzipped.path(b, "classes.dex"), .{ .expected_exact = readRoot(b, classes_dex) }).step);
    const runs = runsNatively(b, t);
    for (lines.items) |line| {
        // MSVC's line links in CI's windows-msvc job.
        if (line.toolchain == .cl) continue;
        // The stubs' line again, with every member of libcog.a forced in, so
        // that a symbol the stubs lack fails here whichever member needs it.
        const static_stubs = line.toolchain == .zig_cc and line.beside == null;
        const wholes: []const bool = if (static_stubs) &.{ false, true } else &.{false};
        for (wholes) |whole| {
            const link = zipLink(b, o, line, unzipped, whole);
            if (!runs) {
                check.dependOn(&link.cc.step);
                continue;
            }
            // A dynamically linked game ships with its library beside it.
            const folder = b.addWriteFiles();
            const game = folder.addCopyFile(link.program, line.output);
            if (line.beside) |lib| _ = folder.addCopyFile(unzipped.path(b, lib), std.fs.path.basename(lib));
            const run = std.Build.Step.Run.create(b, b.fmt("run zip-{t}-{s}{s}", .{
                line.toolchain,
                if (line.beside == null) "static" else "dynamic",
                if (whole) "-whole" else "",
            }));
            run.addFileArg(game);
            run.expectExitCode(0);
            run.expectStdOutEqual("");
            run.expectStdErrEqual("");
            check.dependOn(&run.step);
        }
    }
}

/// Packs `paths` from the folder `stage` into the zip `name`, which `step`
/// installs into the prefix, with only the listed files, without directory
/// entries or extra attributes. `check` checks it holds exactly those, except
/// on a Windows host, whose unzip ends its lines in CRLF; CI's Linux job checks
/// the same zips. Gives the folder it unzips into.
fn packZip(b: *std.Build, stage: std.Build.LazyPath, name: []const u8, paths: []const []const u8, step: *std.Build.Step, check: *std.Build.Step) std.Build.LazyPath {
    const pack = b.addSystemCommand(&.{ "zip", "-q", "-X", "-D" });
    pack.setCwd(stage);
    const zip = pack.addOutputFileArg(name);
    pack.addArgs(paths);
    step.dependOn(&b.addInstallFile(zip, name).step);

    if (b.graph.host.result.os.tag != .windows) {
        const listing = b.addSystemCommand(&.{ "unzip", "-Z1" });
        listing.addFileArg(zip);
        listing.expectStdOutEqual(b.fmt("{s}\n", .{std.mem.join(b.allocator, "\n", paths) catch @panic("OOM")}));
        check.dependOn(&listing.step);
    }

    // Overwriting without asking: Windows' unzip finds its files there already.
    const unzip = b.addSystemCommand(&.{ "unzip", "-q", "-o" });
    unzip.addFileArg(zip);
    unzip.addArg("-d");
    return unzip.addOutputDirectoryArg("zip");
}

/// Whether the host this builds on runs `t`'s programs itself.
fn runsNatively(b: *std.Build, t: std.Target) bool {
    return std.zig.system.getExternalExecutor(b.graph.io, &t, .{
        .host_cpu_arch = b.graph.host.result.cpu.arch,
        .host_os_tag = b.graph.host.result.os.tag,
        .link_mode = .dynamic,
        .link_libc = true,
    }) == .native;
}

/// Where the macOS zip holds the framework stubs.
const stubs_dir = "stubs";

/// Links tests/build/zip.c against the unzipped zip with `line`, as a game
/// does: its own `cc` is `zig cc` for the target, and `zig cc` stays as the
/// line has it, without Apple's SDK. `whole` forces in all of libcog.a.
fn zipLink(b: *std.Build, o: Options, line: LinkLine, unzipped: std.Build.LazyPath, whole: bool) struct { cc: *std.Build.Step.Run, program: std.Build.LazyPath } {
    const cc = switch (line.toolchain) {
        .cc => targetCc(b, o),
        .zig_cc => zig_cc: {
            const run = std.Build.Step.Run.create(b, "zig cc");
            run.addArgs(&.{ b.graph.zig_exe, "cc" });
            break :zig_cc run;
        },
        .cl => unreachable,
    };
    // The program reaches wgpu-native through libcog.a, so that its
    // system libraries are needed. The web has no wgpu-native: it draws
    // through the browser's WebGPU, whose calls cog.js answers.
    if (line.beside == null and !OsDir.web.builds(o.target.result)) cc.addArg("-DCHECK_WGPU");
    for (line.args) |arg| {
        if (std.mem.eql(u8, arg, game_c))
            cc.addFileArg(b.path("tests/build/zip.c"))
        else if (std.mem.startsWith(u8, arg, "-I") or std.mem.startsWith(u8, arg, "-F"))
            cc.addPrefixedDirectoryArg(arg[0..2], unzipped.path(b, arg[2..]))
        else if (std.mem.startsWith(u8, arg, "lib/"))
            cc.addPrefixedFileArg(if (whole) "-Wl,-force_load," else "", unzipped.path(b, arg))
        else
            cc.addArg(arg);
    }
    cc.addArg("-o");
    return .{ .cc = cc, .program = cc.addOutputFileArg(line.output) };
}

/// The game's source in a README's line.
const game_c = "game.c";

/// The toolchains a README's lines name.
const Toolchain = enum {
    /// The game's own C compiler: gcc, clang, Apple clang or zig cc.
    cc,
    /// `zig cc` linking for macOS from any host, without Apple's SDK.
    zig_cc,
    /// MSVC, against the DLL's import library.
    cl,

    /// The command the line starts with.
    fn command(toolchain: Toolchain) []const u8 {
        return switch (toolchain) {
            .cc => "cc",
            .zig_cc => "zig cc",
            .cl => "cl",
        };
    }
};

/// A README's line, linking a game against one of the zip's libraries.
const LinkLine = struct {
    toolchain: Toolchain,
    /// The dynamic library the game ships beside it, by its path in the zip;
    /// null for the static line.
    beside: ?[]const u8,
    /// What follows the command, up to the output: flags, `game.c`,
    /// `-Iinclude`, `-Fstubs` and the library by their paths in the zip.
    args: []const []const u8,
    /// What it writes.
    output: []const u8,
};

/// The line linking `game.c` against `library` for `t` with `toolchain`, the
/// static one unless the game ships the dynamic library `beside` it: the
/// library, then for the static one wgpu-native's and miniaudio's needs, then
/// libm on Linux and Android, where cog/math.h calls it.
fn linkLine(b: *std.Build, t: std.Target, toolchain: Toolchain, library: []const u8, beside: ?[]const u8) LinkLine {
    const static = beside == null;
    var args: std.ArrayList([]const u8) = .empty;
    const a = b.allocator;
    // cog.h is C11, which MSVC takes only when asked.
    if (toolchain == .cl) return .{
        .toolchain = toolchain,
        .beside = beside,
        .args = b.dupeStrings(&.{ "/std:c11", "/Iinclude", game_c, library }),
        .output = "game.exe",
    };
    const web = OsDir.web.builds(t);
    // A web game is a reactor, and its debug build may import nothing from
    // WASI either (architecture.md, Build).
    if (web) args.appendSlice(a, &.{ "-mexec-model=reactor", "-fsanitize-trap=undefined", "-fno-stack-protector" }) catch @panic("OOM");
    // An Android game is a shared library, its LOAD segments aligned to the
    // pages Google Play requires.
    if (t.abi.isAndroid()) args.appendSlice(a, &.{ "-shared", "-fPIC", b.fmt("-Wl,-z,max-page-size={d}", .{Ndk.page_size}) }) catch @panic("OOM");
    if (toolchain == .zig_cc) args.appendSlice(a, &.{ "-target", b.fmt("{t}-macos", .{t.cpu.arch}) }) catch @panic("OOM");
    args.appendSlice(a, &.{ "-Iinclude", game_c, library }) catch @panic("OOM");
    if (static) {
        if (toolchain == .zig_cc) args.append(a, "-F" ++ stubs_dir) catch @panic("OOM");
        const needs = wgpuNeeds(t);
        for (needs.frameworks) |f| args.appendSlice(a, &.{ "-framework", f }) catch @panic("OOM");
        for (needs.libs) |l| args.append(a, b.fmt("-l{s}", .{l})) catch @panic("OOM");
    }
    if (t.os.tag == .linux) args.append(a, "-lm") catch @panic("OOM");
    // A dynamically linked game finds its library beside it.
    if (!static) switch (t.os.tag) {
        .macos => args.append(a, "-Wl,-rpath,@executable_path") catch @panic("OOM"),
        .linux => if (!t.abi.isAndroid()) args.append(a, "-Wl,-rpath,$ORIGIN") catch @panic("OOM"),
        else => {},
    };
    const output = if (web) "game.wasm" else if (t.abi.isAndroid()) "libgame.so" else if (t.os.tag == .windows) "game.exe" else "game";
    return .{ .toolchain = toolchain, .beside = beside, .args = args.items, .output = output };
}

/// Each zip's README: what it holds, and its lines.
fn readme(b: *std.Build, t: std.Target, version: []const u8, target: []const u8, build_name: []const u8, lines: []const LinkLine) []const u8 {
    var text: std.ArrayList(u8) = .empty;
    const a = b.allocator;
    text.print(a,
        \\# cog {s} for {s}, {s} build
        \\
        \\- `include/`: `cog.h`, which includes every header under `include/cog/` and `include/cog/plugins/`; a game may include any of them alone.
        \\- `lib/`: the libraries, each holding cog and its vendored libraries{s}.
        \\- `NOTICES.txt`: the licences of everything inside them, which a game ships beside its files.
        \\{s}{s}
        \\A game links one library with its own toolchain, adding the system libraries and frameworks below.
        \\
    , .{
        version,
        target,
        build_name,
        if (OsDir.web.builds(t)) "" else ", with wgpu-native",
        if (OsDir.web.builds(t)) "- `cog.js`: the glue `game.wasm` runs with, served beside it.\n" else if (t.abi.isAndroid()) "- `classes.dex`: cog's activity, `com.dvoyni.cog.CogActivity`, which the game's APK holds at its root and its manifest names.\n" else "",
        if (t.os.tag == .macos) "- `" ++ stubs_dir ++ "/`: the framework stubs, text files listing what `libcog.a` takes from Apple's frameworks.\n" else "",
    }) catch @panic("OOM");
    for (lines) |line| {
        switch (line.toolchain) {
            // libcog.so cannot link an Android game's main, so it finds it at run
            // time in the game's library (architecture.md, Entry points).
            .cc => if (line.beside) |lib|
                text.print(a, "\n## Dynamic linking\n\nThe game ships with `{s}` beside it.{s}\n\n", .{
                    std.fs.path.basename(lib),
                    if (t.abi.isAndroid()) " Its library exports `main`, which `libcog.so` finds there at run time." else "",
                }) catch @panic("OOM")
            else
                text.appendSlice(a, "\n## Static linking\n\n") catch @panic("OOM"),
            .zig_cc => if (line.beside == null) text.appendSlice(a,
                \\
                \\## Linking from another host
                \\
                \\Without a Mac, `zig cc` links the game against either library with no SDK, `libcog.a` with the framework stubs.
                \\
                \\
            ) catch @panic("OOM"),
            .cl => text.appendSlice(a,
                \\
                \\## MSVC
                \\
                \\MSVC links the DLL through its import library: `libcog.a` has the GNU ABI, for MinGW-ABI toolchains only.
                \\
                \\
            ) catch @panic("OOM"),
        }
        text.print(a, "    {s}", .{line.toolchain.command()}) catch @panic("OOM");
        for (line.args) |arg| {
            const quote = if (std.mem.indexOfScalar(u8, arg, '$') != null) "'" else "";
            text.print(a, " {s}{s}{s}", .{ quote, arg, quote }) catch @panic("OOM");
        }
        if (line.toolchain == .cl)
            text.print(a, " /Fe{s}\n", .{line.output}) catch @panic("OOM")
        else
            text.print(a, " -o {s}\n", .{line.output}) catch @panic("OOM");
    }
    if (OsDir.web.builds(t)) text.appendSlice(a,
        \\
        \\## A smaller game
        \\
        \\`cogtool bundle web`, from cog's tools zip, makes the game about 4 % smaller to download, no slower, where `--wasm-opt <path>` gives it Binaryen's `wasm-opt`, which you install yourself, such as by `brew install binaryen`.
        \\
    ) catch @panic("OOM");
    return text.items;
}

/// cogtool for `target`, a command-line program in C that links libc alone.
fn cogtoolExe(b: *std.Build, target: std.Build.ResolvedTarget, optimize: std.builtin.Optimize) *std.Build.Step.Compile {
    const mod = b.createModule(.{ .target = target, .optimize = optimize, .link_libc = true, .strip = optimize != .debug });
    addCogtool(b, mod, target.result, true);
    return b.addExecutable(.{ .name = "cogtool", .root_module = mod });
}

/// Adds cogtool's files for `t` to `mod`, its main.c only `with_main`.
fn addCogtool(b: *std.Build, mod: *std.Build.Module, t: std.Target, with_main: bool) void {
    // The pack format's path rules, shared with platform's reader, the mark of
    // Steam's plugin (src/storefront/steam/mark.h), and the
    // stb libraries its icons and its PNGs are made with (icons.c, png.c).
    mod.addIncludePath(b.path("src"));
    mod.addIncludePath(b.path("include"));
    mod.addIncludePath(b.path("vendor/stb"));
    mod.addIncludePath(b.path("vendor/stb_image_resize2"));
    // Its commands, and the system's own file.
    const system = if (OsDir.windows.builds(t)) "windows.c" else "posix.c";
    mod.addCSourceFiles(.{ .root = b.path("tools/cogtool"), .files = &.{ "android.c", "apple.c", "bundle.c", "cogtool.c", "folder.c", "ios.c", "landscape.c", "macos.c", "traits.c", "web.c", system }, .flags = &cogtool_flags });
    // What it reads a model, its images' traits (traits.c) and a landscape's file (landscape.c) with, the loader's own,
    // which its tests have from libcog.a.
    if (with_main) mod.addCSourceFiles(.{ .root = b.path("src"), .files = &.{ "gltf/structure.c", "json/json.c" }, .flags = &c_flags });
    // Optimized in Debug too, where scaling cog's icon to an app's sizes would take each bundle a third of a second.
    mod.addCSourceFiles(.{ .root = b.path("tools/cogtool"), .files = &.{ "icons.c", "png.c" }, .flags = &(cogtool_flags ++ .{"-O2"}) });
    if (with_main) mod.addCSourceFile(.{ .file = b.path("tools/cogtool/main.c"), .flags = &cogtool_flags });
    // CommandLineToArgvW, which gives the arguments in UTF-16.
    if (OsDir.windows.builds(t)) mod.linkSystemLibrary("shell32", .{ .use_pkg_config = .no });
}

/// cog's own icon, which cogtool embeds for bundles given none
/// (architecture.md, Repository).
const cog_icon = "tools/cogtool/cog-icon.png";

/// The flags cogtool compiles with, held to no warnings.
const cogtool_flags = [_][]const u8{ "-std=c23", "-Wall", "-Wextra", "-Werror" };

/// Android's Java class and the dex compiled from it, committed beside it
/// (architecture.md, Platform code).
const cog_activity_java = "src/platform/builtin/android/CogActivity.java";
const classes_dex = "src/platform/builtin/android/classes.dex";

/// `zig build dex`: rebuilds `classes_dex` from `cog_activity_java` with
/// `tools/dex/dex.c`, built for the host, which refuses any JDK, `android.jar`
/// and d8 but the pinned ones, and says what to install where they are
/// missing (architecture.md, Platform code). It runs each time, since the JDK
/// it finds is no input the cache sees. CI's Linux job runs it and fails where
/// the dex differs from the committed one.
fn addDex(b: *std.Build) void {
    const step = b.step("dex", "Rebuild Android's classes.dex from CogActivity.java with the pinned JDK, android.jar and d8");
    const exe = b.addExecutable(.{
        .name = "dex",
        .root_module = b.createModule(.{ .target = b.graph.host, .link_libc = true }),
    });
    exe.root_module.addCSourceFile(.{ .file = b.path("tools/dex/dex.c"), .flags = &cogtool_flags });
    const run = b.addRunArtifact(exe);
    run.addFileArg(b.path(cog_activity_java));
    _ = run.addOutputDirectoryArg("classes");
    const dex = run.addOutputDirectoryArg("dex");
    run.has_side_effects = true;
    const update = b.addUpdateSourceFiles();
    update.addCopyFileToSource(dex.path(b, "classes.dex"), classes_dex);
    step.dependOn(&update.step);
}

/// `zig build tools-zip`: packs cogtool, built in ReleaseFast for each
/// desktop host whatever `-Dtarget` and `-Doptimize` say, into
/// `cog-tools-<version>-<host>.zip` in the install prefix, beside
/// NOTICES.txt: cog's licence and the stb notices (architecture.md,
/// Libraries). `zig build
/// check-tools-zip` checks each zip holds exactly those, its program built for
/// its host's OS and CPU, and runs the one for the host this builds on.
/// Needs the host's zip and unzip.
fn addToolsZips(b: *std.Build) void {
    const step = b.step("tools-zip", "Pack cogtool for each desktop host into its tools zip");
    const check = b.step("check-tools-zip", "Check each tools zip's contents and its program's host, and run the host's own");
    const version = cogVersion(b);
    const checker = b.addExecutable(.{
        .name = "check-tools",
        .root_module = b.createModule(.{ .target = b.graph.host, .link_libc = true }),
    });
    checker.root_module.addCSourceFile(.{ .file = b.path("tests/build/tools.c"), .flags = &c_flags });
    for (tool_hosts) |query| {
        const target = b.resolveTargetQuery(withOldestOs(query));
        const notices_txt = b.addWriteFiles().add("NOTICES.txt", noticesText(b, &tool_notices, target.result, null));
        const host = targetName(b, target.result);
        const exe = cogtoolExe(b, target, .fast);
        const program = exe.out_filename;
        const stage = b.addWriteFiles();
        _ = stage.addCopyFile(exe.getEmittedBin(), program);
        _ = stage.addCopyFile(notices_txt, "NOTICES.txt");
        const name = b.fmt("cog-tools-{s}-{s}.zip", .{ version, host });
        const unzipped = packZip(b, stage.getDirectory(), name, &.{ program, "NOTICES.txt" }, step, check);

        const kind = b.addRunArtifact(checker);
        kind.addFileArg(unzipped.path(b, program));
        kind.addArg(host);
        kind.expectExitCode(0);
        check.dependOn(&kind.step);

        // The host's own runs: with no arguments it prints its usage and exits with 2.
        if (runsNatively(b, target.result)) {
            const run = std.Build.Step.Run.create(b, b.fmt("run {s}", .{name}));
            run.addFileArg(unzipped.path(b, program));
            run.expectExitCode(2);
            run.expectStdErrMatch("cogtool: usage: ");
            check.dependOn(&run.step);
        }
    }
}

/// The line between NOTICES.txt's parts.
const notice_rule = "------------------------------------------------------------------------";

/// NOTICES.txt for `t`: cog's licence, then each of `list` that `t`'s
/// builds hold, then `wgpu`'s notices as its zip has them, where given.
fn noticesText(b: *std.Build, list: []const Notice, t: std.Target, wgpu: ?Wgpu) []const u8 {
    var text: std.ArrayList(u8) = .empty;
    const a = b.allocator;
    text.appendSlice(a, readRoot(b, "LICENSE")) catch @panic("OOM");
    for (list) |n| {
        if (!OsDir.anyBuilds(n.only, t)) continue;
        for (n.files) |f| text.print(a, "\n{s}\n\n{s} ({s}):\n\n{s}", .{ notice_rule, n.name, std.fs.path.basename(f), readRoot(b, f) }) catch @panic("OOM");
    }
    if (wgpu) |w| text.print(a, "\n{s}\n\n{s}", .{ notice_rule, w.notices }) catch @panic("OOM");
    return text.items;
}

/// The name of `t` in its zips' names; null for a target cog publishes none for.
fn zipTarget(b: *std.Build, t: std.Target) ?[]const u8 {
    if (wgpuZip(t) == null and !OsDir.web.builds(t)) return null;
    if (t.os.tag == .linux and !t.abi.isAndroid() and t.abi != .gnu) return null;
    return targetName(b, t);
}

/// The name of `t` in cog's zips, the tools zips' too: its OS and CPU, as
/// wgpu-native's release zips name theirs.
fn targetName(b: *std.Build, t: std.Target) []const u8 {
    if (t.cpu.arch == .wasm32 and t.os.tag == .wasi) return "web-wasm32";
    const os = if (t.abi.isAndroid()) "android" else @tagName(t.os.tag);
    return b.fmt("{s}-{t}{s}", .{ os, t.cpu.arch, if (t.abi == .simulator) "-simulator" else "" });
}

/// The release mode of `t`'s libraries: ReleaseSmall on the web, where
/// download size counts, and ReleaseFast elsewhere (architecture.md, Libraries).
fn releaseMode(t: std.Target) std.builtin.Optimize {
    return if (OsDir.web.builds(t)) .small else .fast;
}

/// cog's version, as cog/core.h's `COG_VERSION_*` give it.
fn cogVersion(b: *std.Build) []const u8 {
    const header = readRoot(b, "include/cog/core.h");
    var parts: [3][]const u8 = undefined;
    inline for (.{ "MAJOR", "MINOR", "PATCH" }, &parts) |part, *number| {
        const define = "#define COG_VERSION_" ++ part ++ " ";
        const at = std.mem.indexOf(u8, header, define) orelse
            std.process.fatal("include/cog/core.h defines no COG_VERSION_{s}", .{part});
        const rest = header[at + define.len ..];
        number.* = std.mem.trim(u8, rest[0 .. std.mem.indexOfScalar(u8, rest, '\n') orelse rest.len], " ");
    }
    return b.fmt("{s}.{s}.{s}", .{ parts[0], parts[1], parts[2] });
}

/// A file of the repository's, read while configuring, which Zig repeats
/// when it changes.
fn readRoot(b: *std.Build, path: []const u8) []const u8 {
    const io = b.graph.io;
    b.dependOnFileContents(b.path(path));
    var dir = b.root.openDir(io, std.fs.path.dirname(path) orelse ".", .{}) catch |err|
        std.process.fatal("{s}: {t}", .{ path, err });
    defer dir.close(io);
    return dir.readFileAlloc(io, std.fs.path.basename(path), b.allocator, .unlimited) catch |err|
        std.process.fatal("{s}: {t}", .{ path, err });
}

/// `zig build check-web` and `zig build test-web`.
fn addWebSteps(b: *std.Build, o: Options, package_copy: std.Build.LazyPath) void {
    const checker = b.addExecutable(.{
        .name = "check-web",
        .root_module = b.createModule(.{ .target = b.graph.host, .link_libc = true }),
    });
    checker.root_module.addCSourceFile(.{ .file = b.path("tests/build/web.c"), .flags = &c_flags });
    addWebChecks(b, checker);
    addWebTests(b, o.optimize, checker, package_copy);
}

/// `zig build test-web`, the web's smoke run (architecture.md, Testing), for
/// wasm32-wasi at `-Doptimize` whatever `-Dtarget` says: each game in
/// `tests/web/` and each example, built as a game links game.wasm and
/// checked to import nothing from WASI, and none of network's JavaScript where
/// it leaves network out, goes into a folder of its own with
/// cog.js and the test page, and an example's with the files it ships
/// (`addShipped`), installed as `zig-out/web-tests/<name>/`, and
/// each test program in `tests/web/programs/`, built as `zig build test`
/// builds them, into `zig-out/web-tests/program-<name>/` with the harness's
/// page, and the minimal example and the `window` game bundled by the host's
/// `cogtool bundle web` into `zig-out/web-tests/bundle-<name>/`; then
/// `tests/web/smoke.js` runs the games, the examples, named to it, Pop, the
/// example in Zig, built over `package_copy`, `copyPackage`'s, into
/// `zig-out/web-tests/pop/`, with its own bundle in `bundle-pop/`, and the
/// bundles in Playwright's Chromium, and the programs through
/// `tests/web/runner.js`. Needs node, and Playwright where smoke.js says it
/// finds it.
fn addWebTests(b: *std.Build, optimize: std.builtin.Optimize, checker: *std.Build.Step.Compile, package_copy: std.Build.LazyPath) void {
    const step = b.step("test-web", "Run the web's smoke run in Playwright's Chromium (needs node and Playwright)");
    const target = b.resolveTargetQuery(withOldestOs(.{ .cpu_arch = .wasm32, .os_tag = .wasi }));
    const o: Options = .{ .target = target, .optimize = optimize, .single_thread = true, .ndk = null, .wgpu = null, .apple_sdk = null };
    const libcog = staticLibcog(b, o, cogLibrary(b, o, .static));
    const cog_js = getCogJs(b, optimize);
    const folders = b.addWriteFiles();

    const WebGame = struct { name: []const u8, root: []const u8, files: []const []const u8, example: bool = false };
    var games: std.ArrayList(WebGame) = .empty;
    for (cFiles(b, "tests/web")) |file|
        games.append(b.allocator, .{ .name = file[0 .. file.len - 2], .root = "tests/web", .files = b.dupeStrings(&.{file}) }) catch @panic("OOM");
    const examples = exampleNames(b);
    for (examples) |name| {
        const root = b.fmt("examples/{s}", .{name});
        games.append(b.allocator, .{ .name = name, .root = root, .files = cFiles(b, root), .example = true }) catch @panic("OOM");
    }

    const cog_folder = makeCogFolder(b, o);
    const cogtool = cogtoolExe(b, b.graph.host, .fast);
    for (games.items) |game| {
        const compile = b.addExecutable(.{ .name = game.name, .root_module = exampleModule(b, o, libcog, game.root, game.files) });
        compile.wasi_exec_model = .reactor;
        const imports = b.addRunArtifact(checker);
        imports.addArg("imports");
        imports.addFileArg(compile.getEmittedBin());
        // cog.js's part of network's, which a game that leaves network out
        // imports none of: the headless game does, and the updates game not.
        if (std.mem.eql(u8, game.name, "headless")) imports.addArgs(&.{ "without", "network_" });
        if (std.mem.eql(u8, game.name, "updates")) imports.addArgs(&.{ "with", "network_" });
        step.dependOn(&imports.step);
        _ = folders.addCopyFile(compile.getEmittedBin(), b.fmt("{s}/game.wasm", .{game.name}));
        _ = folders.addCopyFile(cog_js, b.fmt("{s}/cog.js", .{game.name}));
        _ = folders.addCopyFile(b.path("tests/web/index.html"), b.fmt("{s}/index.html", .{game.name}));
        if (game.example) addShipped(b, folders, game.root, game.name, web_resource_set, cogtool);
        // The minimal example and the game asking for a window, bundled
        // with cogtool's fixture folder as their files.
        if (std.mem.eql(u8, game.name, "minimal") or std.mem.eql(u8, game.name, "window")) {
            const folder = b.fmt("bundle-{s}", .{game.name});
            const bundle = b.addRunArtifact(cogtool);
            bundle.addArgs(&.{ "bundle", "web", "--out" });
            const out = bundle.addOutputDirectoryArg(folder);
            bundle.addArg("--cog");
            bundle.addDirectoryArg(cog_folder);
            bundle.addArgs(&.{ "--name", b.fmt("cog's {s} & co", .{game.name}), "--files" });
            // A copy, whose path changes with what it holds (exampleFolder).
            bundle.addDirectoryArg(b.addWriteFiles().addCopyDirectory(b.path("tests/cogtool/fixture"), "", .{}));
            bundle.addFileArg(compile.getEmittedBin());
            _ = folders.addCopyDirectory(out, folder, .{});
        }
    }
    for (cFiles(b, "tests/web/programs")) |file| {
        const name = file[0 .. file.len - 2];
        const program: Sources = .{ .dir = "web/programs", .files = b.dupeStrings(&.{file}) };
        const exe = testExe(b, o, .{ .cog = libcog }, b.fmt("program-{s}", .{name}), program, false);
        addHarnessFiles(b, folders, b.fmt("program-{s}", .{name}), exe, cog_js);
    }
    // The folder addGame makes, its page cog's, and the bundle addBundle does.
    const pop = addPopBuild(b, o, package_copy, b.fmt("pop-web-{t}", .{optimize}));
    folders.step.dependOn(&pop.build.step);
    _ = folders.addCopyDirectory(pop.folder, "pop", .{});
    _ = folders.addCopyDirectory(pop.bundle, "bundle-pop", .{});
    const pop_imports = b.addRunArtifact(checker);
    pop_imports.addArg("imports");
    pop_imports.addFileArg(folders.getDirectory().path(b, "pop/game.wasm"));
    step.dependOn(&pop_imports.step);
    const install = b.addInstallDirectory(.{ .source_dir = folders.getDirectory(), .install_dir = .prefix, .install_subdir = "web-tests" });
    step.dependOn(&install.step);

    const smoke = b.addSystemCommand(&.{"node"});
    smoke.addFileArg(b.path("tests/web/smoke.js"));
    smoke.addDirectoryArg(folders.getDirectory());
    smoke.addArgs(examples);
    smoke.has_side_effects = true;
    step.dependOn(&smoke.step);
}

/// cog.js as a web build at `optimize` ships it: Debug's the readable one,
/// joined, and any other's the committed `minified_cog_js`, so no build of
/// cog's or of a game's needs node.
fn getCogJs(b: *std.Build, optimize: std.builtin.Optimize) std.Build.LazyPath {
    return if (optimize == .debug) joinCogJs(b, "src") else b.path(minified_cog_js);
}

/// cog.js minified, committed (architecture.md, Repository).
const minified_cog_js = "src/cog.min.js";

/// `zig build minify-js`: rebuilds `minified_cog_js` from the joined cog.js
/// with `tools/minify/minify.js`, which refuses any terser but the pinned one
/// and says what to install where it is missing. It runs each time, since the
/// terser node finds is no input the cache sees. CI's Linux job runs it and
/// fails where the file differs from the committed one.
fn addMinifyJs(b: *std.Build) void {
    const step = b.step("minify-js", "Rebuild the committed minified cog.js from its scripts with the pinned terser (needs node)");
    const run = b.addSystemCommand(&.{"node"});
    run.addFileArg(b.path("tools/minify/minify.js"));
    run.addFileArg(joinCogJs(b, "src"));
    const minified = run.addOutputFileArg("cog.min.js");
    run.has_side_effects = true;
    const update = b.addUpdateSourceFiles();
    update.addCopyFileToSource(minified, minified_cog_js);
    step.dependOn(&update.step);
}

/// The readable cog.js: the scripts of each `sources` folder named `web`, `<root>/<folder>/*.js`,
/// joined in `sources`' order and by name within one, with no bundler (architecture.md,
/// Repository), after the layout of the webgpu.h structs and enums they name,
/// if any (`makeWebgpuLayout`). They are read while configuring, which Zig
/// repeats when a script is added, removed or changed, so a new script needs
/// no change here.
fn joinCogJs(b: *std.Build, root: []const u8) std.Build.LazyPath {
    var js: std.ArrayList(u8) = .empty;
    js.appendSlice(b.allocator, "// cog.js, joined by cog's build from the *.js of each src/ folder named web.\n") catch @panic("OOM");
    const scripts = readCogJsScripts(b, root);
    const layout = makeWebgpuLayout(b, scripts);
    if (layout.js.len > 0) js.print(b.allocator, "\n// {s}, generated from it\n{s}", .{ webgpu_header, layout.js }) catch @panic("OOM");
    for (scripts) |script|
        js.print(b.allocator, "\n// {s}\n{s}{s}", .{ script.path, script.text, if (std.mem.endsWith(u8, script.text, "\n")) "" else "\n" }) catch @panic("OOM");
    return b.addWriteFiles().add("cog.js", js.items);
}

/// One of cog.js's scripts: its path from the build root, and its text.
const CogJsScript = struct { path: []const u8, text: []const u8 };

/// The scripts of each `sources` folder named `web`, `<root>/<folder>/*.js`,
/// in `sources`' order and by name within one, read while configuring.
fn readCogJsScripts(b: *std.Build, root: []const u8) []const CogJsScript {
    const io = b.graph.io;
    var scripts: std.ArrayList(CogJsScript) = .empty;
    for (sources, 0..) |s, i| if (std.mem.eql(u8, std.fs.path.basename(s.dir), "web")) {
        // `sources` may name a folder more than once; it is read at its first.
        for (sources[0..i]) |earlier| {
            if (std.mem.eql(u8, earlier.dir, s.dir)) break;
        } else readCogJsFolder(b, io, b.fmt("{s}/{s}", .{ root, s.dir }), &scripts);
    };
    return scripts.items;
}

/// The scripts of `web`, a folder from the build root, by name, appended to
/// `scripts`, read while configuring.
fn readCogJsFolder(b: *std.Build, io: std.Io, web: []const u8, scripts: *std.ArrayList(CogJsScript)) void {
    var dir = b.root.openDir(io, web, .{ .iterate = true }) catch |err| switch (err) {
        error.FileNotFound => {
            // Zig tracks only paths that exist, so the nearest one that does
            // notices the folder being made.
            var parent = std.fs.path.dirname(web);
            while (parent) |p| : (parent = std.fs.path.dirname(p))
                if (b.root.access(io, p, .{})) {
                    b.dependOnDirectoryContents(b.path(p));
                    break;
                } else |_| {};
            return;
        },
        else => std.process.fatal("{s}: {t}", .{ web, err }),
    };
    defer dir.close(io);
    b.dependOnDirectoryContents(b.path(web));

    var names: std.ArrayList([]const u8) = .empty;
    var it = dir.iterate();
    while (it.next(io) catch |err| std.process.fatal("{s}: {t}", .{ web, err })) |entry|
        if (entry.kind == .file and std.mem.endsWith(u8, entry.name, ".js"))
            names.append(b.allocator, b.dupe(entry.name)) catch @panic("OOM");
    std.mem.sort([]const u8, names.items, {}, lessThan);

    for (names.items) |name| {
        const file = b.fmt("{s}/{s}", .{ web, name });
        b.dependOnFileContents(b.path(file));
        const text = dir.readFileAlloc(io, name, b.allocator, .unlimited) catch |err|
            std.process.fatal("{s}: {t}", .{ file, err });
        scripts.append(b.allocator, .{ .path = file, .text = text }) catch @panic("OOM");
    }
}

/// The header cog.js implements part of on the web, used by every target.
const webgpu_header = "vendor/webgpu/webgpu.h";

/// The layout cog.js reads webgpu.h's structs at and the values it maps its
/// enums by (architecture.md, Repository), generated from `webgpu_header` while
/// configuring for the structs and enums `scripts` name, so nothing is typed
/// by hand: each struct laid_fields out as clang lays it out on wasm32, and the
/// structs nested in one by value with it.
const WebgpuLayout = struct {
    /// `wgpuStructs`, each struct's size and its fields' offsets and types, a
    /// scalar's named as `u32` or `ptr`, a nested struct's by its name; and
    /// `wgpuEnums`, each enum's values by their WebGPU strings. Empty when
    /// the scripts name none.
    js: []const u8,
    /// C asserting each of them against the compiler's own, which the web's
    /// libraries compile, so a layout that differs fails their build.
    c: []const u8,
};

fn makeWebgpuLayout(b: *std.Build, scripts: []const CogJsScript) WebgpuLayout {
    const a = b.allocator;
    var names_in_scripts: std.StringHashMapUnmanaged(void) = .empty;
    for (scripts) |script| {
        var i: usize = 0;
        while (std.mem.indexOfPos(u8, script.text, i, "WGPU")) |at| {
            var end = at + 4;
            while (end < script.text.len and (std.ascii.isAlphanumeric(script.text[end]) or script.text[end] == '_')) end += 1;
            if (end > at + 4 and std.ascii.isUpper(script.text[at + 4])) names_in_scripts.put(a, script.text[at..end], {}) catch @panic("OOM");
            i = end;
        }
    }
    if (names_in_scripts.count() == 0) return .{ .js = "", .c = "" };

    const header = WebgpuHeader.parse(a, readRoot(b, webgpu_header));

    // The structs named, and those nested in them by value, which reading their fields needs.
    var structs: std.StringHashMapUnmanaged(void) = .empty;
    var structs_to_read: std.ArrayList([]const u8) = .empty;
    var names = names_in_scripts.keyIterator();
    while (names.next()) |name| if (header.structs.contains(name.*)) structs_to_read.append(a, name.*) catch @panic("OOM");
    while (structs_to_read.pop()) |name| {
        if ((structs.fetchPut(a, name, {}) catch @panic("OOM")) != null) continue;
        for (header.structs.get(name).?) |field|
            if (!field.pointer and header.structs.contains(field.type_name)) structs_to_read.append(a, field.type_name) catch @panic("OOM");
    }

    var js: std.ArrayList(u8) = .empty;
    var c: std.ArrayList(u8) = .empty;
    c.print(a, "// The layout cog.js reads " ++ webgpu_header ++ "'s structs at and the values it maps its enums by,\n" ++
        "// generated by cog's build, each asserted against the compiler's on wasm32.\n\n" ++
        "#include \"webgpu.h\"\n\n#include <stddef.h>\n", .{}) catch @panic("OOM");
    js.appendSlice(a, "const wgpuStructs = {\n") catch @panic("OOM");
    for (header.structs.keys()) |name| if (structs.contains(name)) {
        const layout = header.structLayout(a, name);
        js.print(a, "  {s}: {{ size: {d}, fields: {{", .{ name, layout.size }) catch @panic("OOM");
        c.print(a, "\nstatic_assert(sizeof({s}) == {d});\n", .{ name, layout.size }) catch @panic("OOM");
        for (layout.fields, 0..) |field, i| {
            js.print(a, "{s} {s}: [{d}, \"{s}\"]", .{ if (i == 0) "" else ",", field.name, field.offset, field.type }) catch @panic("OOM");
            c.print(a, "static_assert(offsetof({s}, {s}) == {d});\n", .{ name, field.name, field.offset }) catch @panic("OOM");
        }
        js.appendSlice(a, " } },\n") catch @panic("OOM");
    };
    js.appendSlice(a, "};\nconst wgpuEnums = {\n") catch @panic("OOM");
    for (header.enums.keys(), header.enums.values()) |name, entries| if (names_in_scripts.contains(name)) {
        js.print(a, "  {s}: {{", .{name}) catch @panic("OOM");
        c.print(a, "\n", .{}) catch @panic("OOM");
        // Undefined is the absence of a value, which WebGPU leaves out.
        var first = true;
        for (entries) |entry| if (!std.mem.eql(u8, entry.name, "Undefined")) {
            js.print(a, "{s} \"{s}\": {d}", .{ if (first) "" else ",", makeWebgpuString(a, entry.name), entry.value }) catch @panic("OOM");
            c.print(a, "static_assert({s}_{s} == {d});\n", .{ name, entry.name, entry.value }) catch @panic("OOM");
            first = false;
        };
        js.appendSlice(a, " },\n") catch @panic("OOM");
    };
    js.appendSlice(a, "};\n") catch @panic("OOM");
    return .{ .js = js.items, .c = c.items };
}

/// The C checking the layout cog.js reads webgpu.h at, for the web's
/// libraries to compile (`WebgpuLayout`).
fn makeWebgpuLayoutCheck(b: *std.Build) std.Build.LazyPath {
    return b.addWriteFiles().add("webgpu_layout.c", makeWebgpuLayout(b, readCogJsScripts(b, "src")).c);
}

/// What `makeWebgpuLayout` reads of webgpu.h: its enums and structs in the
/// header's order, and its other typedefs.
const WebgpuHeader = struct {
    /// Each typedef's name: the type it names, or "*" for a handle or a
    /// function pointer.
    aliases: std.StringHashMapUnmanaged([]const u8) = .empty,
    /// Each enum's entries, their names without the enum's and its `_`.
    enums: std.StringArrayHashMapUnmanaged([]const Entry) = .empty,
    structs: std.StringArrayHashMapUnmanaged([]const Field) = .empty,

    const Entry = struct { name: []const u8, value: u32 };
    const Field = struct { name: []const u8, type_name: []const u8, pointer: bool };

    /// A struct as laid_fields out on wasm32: its size and alignment, and each
    /// field's offset and type, as `wgpuStructs` names them.
    const Layout = struct { size: u32, alignment: u32, fields: []const LaidField };
    const LaidField = struct { name: []const u8, offset: u32, type: []const u8 };

    fn parse(a: std.mem.Allocator, text: []const u8) WebgpuHeader {
        var header: WebgpuHeader = .{};
        var lines = std.mem.splitScalar(u8, stripComments(a, text), '\n');
        while (lines.next()) |raw| {
            const line = std.mem.trim(u8, raw, " \t\r");
            const is_enum = std.mem.startsWith(u8, line, "typedef enum ");
            if ((is_enum or std.mem.startsWith(u8, line, "typedef struct ")) and std.mem.endsWith(u8, line, "{")) {
                const name = std.mem.trim(u8, line[if (is_enum) "typedef enum ".len else "typedef struct ".len .. line.len - 1], " ");
                var entries: std.ArrayList(Entry) = .empty;
                var fields: std.ArrayList(Field) = .empty;
                while (lines.next()) |body_raw| {
                    const body = std.mem.trim(u8, body_raw, " \t\r");
                    if (std.mem.startsWith(u8, body, "}")) break;
                    if (body.len == 0) continue;
                    if (is_enum) {
                        const equals = std.mem.indexOfScalar(u8, body, '=') orelse std.process.fatal("{s}: no value in {s}", .{ webgpu_header, body });
                        const entry = std.mem.trim(u8, body[0..equals], " ");
                        if (!std.mem.startsWith(u8, entry, name) or entry.len <= name.len + 1 or entry[name.len] != '_')
                            std.process.fatal("{s}: {s} in enum {s}", .{ webgpu_header, entry, name });
                        if (std.mem.eql(u8, entry[name.len + 1 ..], "Force32")) continue;
                        const value = std.fmt.parseInt(u32, std.mem.trim(u8, body[equals + 1 ..], " ,"), 0) catch
                            std.process.fatal("{s}: the value of {s}", .{ webgpu_header, entry });
                        entries.append(a, .{ .name = entry[name.len + 1 ..], .value = value }) catch @panic("OOM");
                    } else fields.append(a, parseField(body)) catch @panic("OOM");
                }
                if (is_enum)
                    header.enums.put(a, name, entries.items) catch @panic("OOM")
                else
                    header.structs.put(a, name, fields.items) catch @panic("OOM");
            } else if (std.mem.startsWith(u8, line, "typedef ")) {
                if (!std.mem.endsWith(u8, line, ";")) std.process.fatal("{s}: a typedef past its line: {s}", .{ webgpu_header, line });
                if (std.mem.indexOf(u8, line, "(*")) |at| {
                    const name_end = std.mem.indexOfScalarPos(u8, line, at, ')') orelse std.process.fatal("{s}: {s}", .{ webgpu_header, line });
                    header.aliases.put(a, line[at + 2 .. name_end], "*") catch @panic("OOM");
                    continue;
                }
                var tokens: std.ArrayList([]const u8) = .empty;
                var it = std.mem.tokenizeAny(u8, line["typedef ".len .. line.len - 1], " \t");
                // Attributes are webgpu.h's macros, such as WGPU_OBJECT_ATTRIBUTE.
                while (it.next()) |token| if (!std.mem.startsWith(u8, token, "WGPU_")) tokens.append(a, token) catch @panic("OOM");
                if (tokens.items.len < 2) std.process.fatal("{s}: {s}", .{ webgpu_header, line });
                const target = if (std.mem.indexOfScalar(u8, line, '*') != null) "*" else tokens.items[tokens.items.len - 2];
                header.aliases.put(a, tokens.items[tokens.items.len - 1], target) catch @panic("OOM");
            }
        }
        return header;
    }

    /// A field's line, such as `WGPU_NULLABLE WGPULimits const * requiredLimits;`.
    fn parseField(line: []const u8) Field {
        if (std.mem.indexOfScalar(u8, line, '[') != null) std.process.fatal("{s}: an array field: {s}", .{ webgpu_header, line });
        var words: [2][]const u8 = undefined;
        var count: usize = 0;
        var it = std.mem.tokenizeAny(u8, line, " \t*;");
        while (it.next()) |token| {
            if (std.mem.eql(u8, token, "const") or std.mem.eql(u8, token, "struct") or std.mem.startsWith(u8, token, "WGPU_")) continue;
            if (count == words.len) std.process.fatal("{s}: a field of more than one type word: {s}", .{ webgpu_header, line });
            words[count] = token;
            count += 1;
        }
        if (count != 2) std.process.fatal("{s}: {s}", .{ webgpu_header, line });
        return .{ .type_name = words[0], .name = words[1], .pointer = std.mem.indexOfScalar(u8, line, '*') != null };
    }

    const WasmType = struct { size: u32, alignment: u32, type: []const u8 };

    /// What clang makes of a field's type on wasm32, where pointers and size_t
    /// take 4 bytes and enums a uint32_t's.
    fn wasmType(header: WebgpuHeader, a: std.mem.Allocator, type_name: []const u8, pointer: bool) WasmType {
        if (pointer) return .{ .size = 4, .alignment = 4, .type = "ptr" };
        const scalars = [_]struct { []const u8, WasmType }{
            .{ "char", .{ .size = 1, .alignment = 1, .type = "i8" } },
            .{ "uint8_t", .{ .size = 1, .alignment = 1, .type = "u8" } },
            .{ "uint16_t", .{ .size = 2, .alignment = 2, .type = "u16" } },
            .{ "int32_t", .{ .size = 4, .alignment = 4, .type = "i32" } },
            .{ "uint32_t", .{ .size = 4, .alignment = 4, .type = "u32" } },
            .{ "size_t", .{ .size = 4, .alignment = 4, .type = "u32" } },
            .{ "float", .{ .size = 4, .alignment = 4, .type = "f32" } },
            .{ "uint64_t", .{ .size = 8, .alignment = 8, .type = "u64" } },
            .{ "double", .{ .size = 8, .alignment = 8, .type = "f64" } },
        };
        for (scalars) |scalar| if (std.mem.eql(u8, scalar[0], type_name)) return scalar[1];
        if (header.enums.contains(type_name)) return .{ .size = 4, .alignment = 4, .type = "u32" };
        if (header.aliases.get(type_name)) |target| return header.wasmType(a, target, std.mem.eql(u8, target, "*"));
        if (header.structs.contains(type_name)) {
            const layout = header.structLayout(a, type_name);
            return .{ .size = layout.size, .alignment = layout.alignment, .type = type_name };
        }
        std.process.fatal("{s}: no wasm32 layout for {s}", .{ webgpu_header, type_name });
    }

    fn structLayout(header: WebgpuHeader, a: std.mem.Allocator, name: []const u8) Layout {
        const fields = header.structs.get(name).?;
        const laid_fields = a.alloc(LaidField, fields.len) catch @panic("OOM");
        var offset: u32 = 0;
        var alignment: u32 = 1;
        for (fields, laid_fields) |field, *out| {
            const wasm = header.wasmType(a, field.type_name, field.pointer);
            offset = std.mem.alignForward(u32, offset, wasm.alignment);
            out.* = .{ .name = field.name, .offset = offset, .type = wasm.type };
            offset += wasm.size;
            alignment = @max(alignment, wasm.alignment);
        }
        return .{ .size = std.mem.alignForward(u32, offset, alignment), .alignment = alignment, .fields = laid_fields };
    }
};

/// C's text without its comments, each line kept where it ends.
fn stripComments(a: std.mem.Allocator, text: []const u8) []const u8 {
    var out: std.ArrayList(u8) = .empty;
    var i: usize = 0;
    while (i < text.len) {
        if (std.mem.startsWith(u8, text[i..], "/*")) {
            const end = std.mem.indexOfPos(u8, text, i + 2, "*/") orelse text.len;
            for (text[i..end]) |char| if (char == '\n') out.append(a, '\n') catch @panic("OOM");
            i = end + 2;
        } else if (std.mem.startsWith(u8, text[i..], "//")) {
            i = std.mem.indexOfScalarPos(u8, text, i, '\n') orelse text.len;
        } else {
            out.append(a, text[i]) catch @panic("OOM");
            i += 1;
        }
    }
    return out.items;
}

/// The WebGPU string of an enum entry's name, such as "rgba8unorm-srgb" for
/// RGBA8UnormSrgb: its words in lower case, joined by `-`. A word starts at an
/// `_`, which is dropped; at a capital after a lower-case letter; at a capital
/// that a lower-case letter follows, after a capital (`2DArray`), or after a
/// digit, unless it starts a texture format's component type (`Src1Alpha`,
/// but `Depth24Plus` and `RGBA8Unorm`); at a capital after a size such as
/// `4x4`; and at a digit after a lower-case letter that starts a dimension
/// such as `3D` (`Sliced3D`). A compressed texture format's family, BC1 to
/// BC7 and BC6H, ETC2, EAC or ASTC, is a word of its own at the start.
fn makeWebgpuString(a: std.mem.Allocator, entry: []const u8) []const u8 {
    const component_types = [_][]const u8{ "Unorm", "Snorm", "Uint", "Sint", "Float", "Ufloat", "Plus" };
    var out: std.ArrayList(u8) = .empty;
    var start: usize = 0;
    for ([_][]const u8{ "ETC2", "EAC", "ASTC" }) |family| {
        if (std.mem.startsWith(u8, entry, family) and entry.len > family.len) start = family.len;
    }
    if (start == 0 and std.mem.startsWith(u8, entry, "BC") and entry.len > 2 and std.ascii.isDigit(entry[2])) {
        start = 2;
        while (start < entry.len and std.ascii.isDigit(entry[start])) start += 1;
        if (start < entry.len and entry[start] == 'H') start += 1;
        if (start == entry.len) start = 0;
    }
    for (entry[0..start]) |char| out.append(a, std.ascii.toLower(char)) catch @panic("OOM");
    var word_start = start;
    for (entry[start..], start..) |char, i| {
        if (char == '_') {
            word_start = i + 1;
            out.append(a, '-') catch @panic("OOM");
            continue;
        }
        const previous: u8 = if (i > start) entry[i - 1] else 0;
        const following: u8 = if (i + 1 < entry.len) entry[i + 1] else 0;
        const splits = if (previous == 0 or previous == '_') i == start and start > 0 else if (std.ascii.isUpper(char)) split: {
            if (std.ascii.isLower(previous)) break :split true;
            if (std.ascii.isUpper(previous)) break :split std.ascii.isLower(following);
            // After a digit: a size such as 4x4 ends here, or a word such as Alpha starts that is no component type.
            if (endsWithSize(entry[word_start..i])) break :split true;
            var end = i + 1;
            while (end < entry.len and std.ascii.isLower(entry[end])) end += 1;
            if (end == i + 1) break :split false;
            for (component_types) |component| if (std.mem.eql(u8, entry[i..end], component)) break :split false;
            break :split true;
        } else if (std.ascii.isDigit(char) and std.ascii.isLower(previous)) split: {
            var end = i;
            while (end < entry.len and std.ascii.isDigit(entry[end])) end += 1;
            break :split end < entry.len and entry[end] == 'D' and (end + 1 == entry.len or std.ascii.isUpper(entry[end + 1]));
        } else false;
        if (splits) {
            out.append(a, '-') catch @panic("OOM");
            word_start = i;
        }
        out.append(a, std.ascii.toLower(char)) catch @panic("OOM");
    }
    return out.items;
}

/// Whether word ends with a size, digits, `x` and digits.
fn endsWithSize(word: []const u8) bool {
    var i = word.len;
    while (i > 0 and std.ascii.isDigit(word[i - 1])) i -= 1;
    return i < word.len and i >= 2 and word[i - 1] == 'x' and std.ascii.isDigit(word[i - 2]);
}

fn lessThan(_: void, a: []const u8, b: []const u8) bool {
    return std.mem.lessThan(u8, a, b);
}

/// `zig build check-web`, for wasm32-wasi in Debug and ReleaseSmall whatever
/// `-Dtarget` and `-Doptimize` say: a reactor linked from libcog.a as a game
/// links game.wasm imports nothing from WASI, nor does a game over the Zig binding, libcog.a leaves out the vendored
/// code the browser stands in for, and cog.js joins a test tree's scripts in
/// order. Needs llvm-nm or an nm that reads wasm.
fn addWebChecks(b: *std.Build, checker: *std.Build.Step.Compile) void {
    const step = b.step("check-web", "Check the web's libcog.a for WASI imports and left-out code, and cog.js's join");
    const nm = b.findProgramLazy(.{ .names = &.{ "llvm-nm", "nm" } });

    // The table of every function in the headers, with no main, so the
    // reactor's own code imports nothing.
    const table = b.addRunArtifact(apiCheck(b));
    table.addArg("table");
    table.addDirectoryArg(b.path("include"));
    const table_c = table.addOutputFileArg("table.c");
    for (public_headers) |h| table.addFileInput(b.path(h));

    const target = b.resolveTargetQuery(withOldestOs(.{ .cpu_arch = .wasm32, .os_tag = .wasi }));
    for ([_]std.builtin.Optimize{ .debug, .small }) |optimize| {
        const o: Options = .{ .target = target, .optimize = optimize, .single_thread = true, .ndk = null, .wgpu = null, .apple_sdk = null };
        const libcog = staticLibcog(b, o, cogLibrary(b, o, .static));

        // The game's toolchain is zig cc, with the flags a game's debug build needs.
        const cc = b.addSystemCommand(&.{ b.graph.zig_exe, "cc", "-target", "wasm32-wasi", "-mexec-model=reactor", "-std=c23" });
        cc.addArgs(if (optimize == .debug) &.{ "-O0", "-fsanitize-trap=undefined", "-fno-stack-protector" } else &.{"-Os"});
        cc.addPrefixedDirectoryArg("-I", b.path("include"));
        cc.addFileArg(b.path("tests/build/web_reactor.c"));
        cc.addFileArg(table_c);
        cc.addFileArg(libcog);
        cc.addArg("-o");
        const imports = b.addRunArtifact(checker);
        imports.addArg("imports");
        imports.addFileArg(cc.addOutputFileArg(b.fmt("reactor-{t}.wasm", .{optimize})));
        step.dependOn(&imports.step);
        // Nor does a game in Zig, whose log and panics go through the binding.
        const zig_imports = b.addRunArtifact(checker);
        zig_imports.addArg("imports");
        zig_imports.addFileArg(buildZigMainTest(b, o, libcog).getEmittedBin());
        step.dependOn(&zig_imports.step);

        // Symbols, local ones included: vendored code links
        // internally. Only Debug's unstripped library keeps local names; both
        // modes compile the vendored code with the same switches.
        const symbols = b.addRunFile(nm);
        symbols.addArg("--defined-only");
        symbols.addFileArg(libcog);
        // nm says on stderr when a member has no symbols at all.
        _ = symbols.captureStdErr(.{});
        const left_out = b.addRunArtifact(checker);
        left_out.addArg("left-out");
        left_out.addFileArg(symbols.captureStdOut(.{}));
        step.dependOn(&left_out.step);
    }

    // tests/build/cogjs/src: two scripts in core's builtin, joined by name; gfx's with no
    // final newline and a .txt beside it; platform, audio and scene with none.
    const joined = b.addCheckFile(joinCogJs(b, "tests/build/cogjs/src"), .{ .expected_exact =
        \\// cog.js, joined by cog's build from the *.js of each src/ folder named web.
        \\
        \\// tests/build/cogjs/src/core/builtin/web/a.js
        \\const a = 1;
        \\
        \\// tests/build/cogjs/src/core/builtin/web/b.js
        \\const b = a + 1;
        \\
        \\// tests/build/cogjs/src/gfx/builtin/web/gfx.js
        \\const gfx = b + 1;
        \\
    });
    step.dependOn(&joined.step);
}

/// The flag a game registers MCP under, its own (examples/wickwalk/main.c).
const game_mcp = "GAME_MCP";

/// The flag a game turns profiling on under, its own (examples/wickwalk/main.c).
const game_profiling = "GAME_PROFILING";

/// The resource set the examples' data is packed with for the web (architecture.md, Pack files).
const web_resource_set = "web";

/// The flags an example compiles with: a game's, held to no warnings.
const example_flags = [_][]const u8{ "-std=c23", "-Wall", "-Wextra", "-Werror" };

/// `zig build examples` and `zig build run-<name>`: each folder under
/// `examples/` is an example of its name, made of its C files and built for
/// `-Dtarget` as a game links (architecture.md, Repository), into
/// `zig-out/examples/<name>/` with the files it ships (`exampleFolder`).
/// Folders are read while configuring, which Zig repeats when one is added or
/// its files change, so a new example needs no change here. `mcp`, `-Dmcp`,
/// sets `game_mcp`, and `profiling`, `-Dprofiling`, `game_profiling`: wickwalk's
/// own flags, the second the characters example's too, which no other reads.
fn addExamples(b: *std.Build, o: Options, libcog: std.Build.LazyPath, cogtool: ?*std.Build.Step.Compile, mcp: bool, profiling: bool, package_copy: std.Build.LazyPath) void {
    const t = o.target.result;
    const web = OsDir.web.builds(t);
    const step = b.step("examples", "Build every example for -Dtarget into zig-out/examples");
    const dest: std.Build.InstallDir = .{ .custom = "examples" };
    const cog_js = if (web) getCogJs(b, o.optimize) else null;
    // The host's cogtool packs the examples' data: the build's own when it is for the host.
    const packer = (if (o.target.query.isNative()) cogtool else null) orelse cogtoolExe(b, b.graph.host, .fast);
    var libraries: std.ArrayList(*std.Build.Step.Compile) = .empty;

    for (exampleNames(b)) |name| {
        const path = b.fmt("examples/{s}", .{name});
        const files = cFiles(b, path);

        const mod = exampleModule(b, o, libcog, path, files);
        if (mcp) mod.addCMacro(game_mcp, "1");
        if (profiling) mod.addCMacro(game_profiling, "1");

        const compile = addGameProgram(b, o, name, mod);
        const folder = exampleFolder(b, path, compile, cog_js, packer);
        step.dependOn(&b.addInstallDirectory(.{ .source_dir = folder, .install_dir = dest, .install_subdir = name }).step);
        libraries.append(b.allocator, compile) catch @panic("OOM");

        const run_step = b.step(b.fmt("run-{s}", .{name}), b.fmt("Build the {s} example for the host and run it", .{name}));
        if (compile.kind == .exe and !web) {
            run_step.dependOn(&exampleRun(b, compile, folder, path).step);
        } else {
            run_step.dependOn(&b.addFail(b.fmt("run-{s} runs the example on the host: leave out -Dtarget", .{name})).step);
        }
    }
    addApkTest(b, o, libraries.items, packer, package_copy);
}

/// A copy of the files build.zig.zon's `.paths` names, those a game's build has of cog, and no others.
fn copyPackage(b: *std.Build) std.Build.LazyPath {
    const files = b.addWriteFiles();
    inline for (@import("build.zig.zon").paths) |path| addPackagePath(b, files, path);
    return files.getDirectory();
}

/// Why run-pop fails for a target it does not run on.
const run_pop_problem = "run-pop runs Pop on a Linux, macOS or Windows host, or in the Simulator: leave out -Dtarget, or give aarch64-ios-simulator";

/// `zig build check-zig` and `zig build run-pop`, over `copy`, `copyPackage`'s (architecture.md, Testing). The first
/// builds from it libcog.a for `-Dtarget` at `-Doptimize`, Pop and its bundle, and cogtool for the host. The second builds
/// Pop and its bundle there, Pop told to quit once it has drawn everything it loads, and runs it from each. For the
/// Simulator, tests/build/simulator_start.sh starts the bundle in a device of its own, until Pop logs that it has drawn.
///
/// For an Android target with no NDK the first checks nothing, and says so.
fn addPackageCheck(b: *std.Build, o: Options, copy: std.Build.LazyPath) void {
    const step = b.step("check-zig", "Check that cog, and a game in Zig that depends on it, build and bundle from a copy holding cog's package's files alone");
    const run_step = b.step("run-pop", "Build and bundle Pop, the example in Zig, from cog's package's files alone and run it until it has drawn");
    const t = o.target.result;
    if (o.ndk) |ndk| if (ndk.root == null) {
        std.log.warn("check-zig checks nothing for {s}: there is no Android NDK, which -Dndk or ANDROID_NDK_HOME would name", .{targetName(b, t)});
        run_step.dependOn(&b.addFail(run_pop_problem).step);
        return;
    };

    const build_target = addPackageBuild(b, copy, b.fmt("cog's package for {s}", .{targetName(b, t)}), "out");
    addTargetArgs(b, o, build_target);
    step.dependOn(&build_target.step);

    const pop_check = addPopBuild(b, o, copy, "out");
    pop_check.build.step.dependOn(&build_target.step);
    step.dependOn(&pop_check.build.step);
    if (OsDir.windows.builds(t)) {
        // The bundled exe holds the resources addBundle writes: a key of the version's, which the icon comes with.
        const key = std.unicode.utf8ToUtf16LeStringLiteral("ProductVersion");
        const resources = b.addCheckFile(pop_check.bundle.path(b, "pop.exe"), .{ .expected_matches = &.{std.mem.sliceAsBytes(key)} });
        resources.setName("check the bundled pop.exe's version");
        resources.step.dependOn(&pop_check.build.step);
        step.dependOn(&resources.step);
    }
    if (isToolHost(t)) {
        const pop = addPopBuild(b, o, copy, b.fmt("pop-{t}", .{o.optimize}));
        pop.build.addArg("-Dsmoke");
        // On macOS the bundle holds the app, and the app its program.
        const bundled = if (OsDir.macos.builds(t)) pop.bundle.path(b, "Pop.app/Contents/MacOS") else pop.bundle;
        for ([_]std.Build.LazyPath{ pop.folder, bundled }, [_][]const u8{ "run pop", "run pop, bundled" }) |folder, name| {
            const run = std.Build.Step.Run.create(b, name);
            run.addFileArg(folder.path(b, b.fmt("pop{s}", .{t.exeFileExt()})));
            useExamplesHome(run);
            run.step.dependOn(&pop.build.step);
            run_step.dependOn(&run.step);
        }
    } else if (OsDir.ios.builds(t) and t.abi == .simulator) {
        const pop = addPopBuild(b, o, copy, b.fmt("pop-simulator-{t}", .{o.optimize}));
        pop.build.addArg("-Dsmoke");
        const run = std.Build.Step.Run.create(b, "run pop, bundled, in the Simulator");
        run.addFileArg(b.path("tests/build/simulator_start.sh"));
        run.addDirectoryArg(pop.bundle.path(b, "Pop.app"));
        // Pop's own line, once a frame has shown everything it loads. An app on iOS does not quit itself.
        run.addArg("^INFO: everything is drawn$");
        run.has_side_effects = true;
        run.step.dependOn(&pop.build.step);
        run_step.dependOn(&run.step);
    } else {
        run_step.dependOn(&b.addFail(run_pop_problem).step);
    }

    // cogtool comes with a desktop host's build.
    if (isToolHost(t) and runsNatively(b, t)) return;
    const build_host = addPackageBuild(b, copy, "cog's package for the host", "out");
    build_host.step.dependOn(&build_target.step);
    step.dependOn(&build_host.step);
}

/// Adds a build of Pop, the example in Zig, for `o`'s target and mode, with `copy`, cog's package's, as its cog, and
/// gives it with the folder Pop ships in and its bundle's, under the build's `prefix` (`addPackageBuild`).
fn addPopBuild(b: *std.Build, o: Options, copy: std.Build.LazyPath, prefix: []const u8) struct { build: *std.Build.Step.Run, folder: std.Build.LazyPath, bundle: std.Build.LazyPath } {
    const build_pop = addPackageBuild(b, copy.path(b, "bindings/zig/example"), b.fmt("Pop over cog's package for {s}", .{targetName(b, o.target.result)}), prefix);
    addTargetArgs(b, o, build_pop);
    build_pop.addArgs(&.{ "install", "bundle" });
    if (OsDir.android.builds(o.target.result)) {
        // Never the debug key, which would be made in the user's home.
        build_pop.addPrefixedFileArg("-Dkeystore=", makeTestKeystore(b));
        build_pop.setEnvironmentVariable("POP_KEYSTORE_PASSWORD", test_keystore_password);
    }
    const cache: std.Build.LazyPath = .cache_root;
    return .{
        .build = build_pop,
        .folder = cache.path(b, b.fmt("check-zig/{s}/pop", .{prefix})),
        .bundle = cache.path(b, b.fmt("check-zig/{s}/pop-bundle", .{prefix})),
    };
}

/// Adds the file or the folder at `path` to `copy`, a copy of cog's package, but for what a build run in a folder of it
/// leaves there, as one run in `bindings/zig/example/` does. Configuring watches the folders for new files.
fn addPackagePath(b: *std.Build, copy: *std.Build.Step.WriteFile, path: []const u8) void {
    const io = b.graph.io;
    const stat = b.root.statFile(io, path) catch |err| switch (err) {
        // Passed over, as Zig does when it fetches a package, until it is made.
        error.FileNotFound => return b.dependOnDirectoryContents(b.path("")),
        else => std.process.fatal("{s}: {t}", .{ path, err }),
    };
    if (stat.kind != .directory) {
        _ = copy.addCopyFile(b.path(path), path);
        return;
    }
    b.dependOnDirectoryContents(b.path(path));
    var dir = b.root.openDir(io, path, .{ .iterate = true }) catch |err| std.process.fatal("{s}: {t}", .{ path, err });
    defer dir.close(io);
    var it = dir.iterate();
    next: while (it.next(io) catch |err| std.process.fatal("{s}: {t}", .{ path, err })) |entry| {
        for ([_][]const u8{ ".zig-cache", "zig-out", "zig-pkg" }) |made| if (std.mem.eql(u8, entry.name, made)) continue :next;
        addPackagePath(b, copy, b.fmt("{s}/{s}", .{ path, entry.name }));
    }
}

/// Gives `run`, a `zig build` of a copy, this build's `-Dtarget`, `-Doptimize`, and Apple's SDK or the NDK.
fn addTargetArgs(b: *std.Build, o: Options, run: *std.Build.Step.Run) void {
    if (!o.target.query.isNative()) run.addArg(b.fmt("-Dtarget={s}", .{o.target.query.zigTriple(b.allocator) catch @panic("OOM")}));
    run.addArg(b.fmt("-Doptimize={t}", .{o.optimize}));
    if (o.apple_sdk) |sdk| run.addArg(b.fmt("-Dsdk={s}", .{sdk.path}));
    if (o.ndk) |ndk| if (ndk.root) |root| run.addArg(b.fmt("-Dndk={s}", .{root}));
}

/// Adds a run of `zig build` in `folder`, of a copy of cog's package, named for
/// `what` it builds. It takes wgpu-native from this checkout's `zig-pkg/`, and
/// writes nothing into the copy: its cache, and what it installs, in the folder
/// `prefix`, are in `check-zig/` in this build's cache, which
/// tests/prune_cache.sh empties with the rest. They are kept from run to run,
/// so that a changed copy builds only what changed, and apart from the
/// checkout's, so that none of its files answers for one the copy lacks.
fn addPackageBuild(b: *std.Build, folder: std.Build.LazyPath, what: []const u8, prefix: []const u8) *std.Build.Step.Run {
    const run = b.addSystemCommand(&.{ b.graph.zig_exe, "build", "--pkg-dir" });
    run.addDirectoryArg(b.path("zig-pkg"));
    const cache: std.Build.LazyPath = .cache_root;
    run.addArg("--cache-dir");
    run.addDirectoryArg(cache.path(b, "check-zig/cache"));
    run.addArg("--prefix");
    run.addDirectoryArg(cache.path(b, b.fmt("check-zig/{s}", .{prefix})));
    run.setName(b.fmt("build {s}", .{what}));
    run.setCwd(folder);
    run.expectExitCode(0);
    run.has_side_effects = true;
    return run;
}

/// The proofs' benchmarks (spec-v0.2.0.md, The proof), outside the suite,
/// built for the host in ReleaseFast against this tree's libcog.a, which they
/// share: `bench-sprites`, `bench-ui`, `bench-prefabs`, `bench-characters`,
/// whose library is in single-thread mode, as what it measures is held to one
/// thread, `bench-faces`, `bench-terrain`, `bench-lods` and `bench-shadows`. The
/// last six run on the web too, in ReleaseSmall, as a game ships there, and the
/// last four on Android, from a folder under `android_folder`, `-Dandroid-test-folder`.
fn addBench(b: *std.Build, o: Options, android_folder: []const u8) void {
    const sprites = b.step("bench-sprites", "Build the sprites benchmark for the host and run it, on the world and on v0.1.0, from C and Go");
    const ui = b.step("bench-ui", "Build the UI benchmark for the host and run it, from C and Go");
    const prefabs = b.step("bench-prefabs", "Build the prefabs benchmark for the host, or the web, and run it");
    const characters = b.step("bench-characters", "Build the characters benchmark for the host, or the web, and run it");
    const faces = b.step("bench-faces", "Build the faces benchmark for the host, the web or Android, and run it");
    const terrain = b.step("bench-terrain", "Build the terrain benchmark for the host, the web or Android, and run it");
    const lods = b.step("bench-lods", "Build the levels of detail benchmark for the host, the web or Android, and run it");
    const shadows = b.step("bench-shadows", "Build the shadows benchmark for the host, the web or Android, and run it");
    const lods_parts = partsOption(b, "lods-parts", "The parts bench-lods runs alone, apart by commas: props, crowd, order, copies, search, first-fade, loading, choosing");
    const shadows_parts = partsOption(b, "shadows-parts", "The parts bench-shadows runs alone, apart by commas: props, faces, settings, lamps, lights, first-light, phone, phone-settings");
    const terrain_parts = partsOption(b, "terrain-parts", "The parts bench-terrain runs alone, apart by commas: land, fog-start, fog-land, fog-sprites");
    const web = OsDir.web.builds(o.target.result);
    if (web) {
        var small = o;
        small.optimize = .small;
        const libcog = staticLibcog(b, small, cogLibrary(b, small, .static));
        addWebBench(b, small, prefabs, prefabs_bench, &.{}, libcog);
        addWebBench(b, small, characters, characters_bench, &.{}, libcog);
        addWebBench(b, small, faces, faces_bench, &.{}, libcog);
        addWebBench(b, small, terrain, terrain_bench, terrain_parts, libcog);
        addChoosingBench(b, small, lods, lods_bench, lods_parts, android_folder);
        addChoosingBench(b, small, shadows, shadows_bench, shadows_parts, android_folder);
    } else if (!o.target.query.isNative()) {
        prefabs.dependOn(&b.addFail("bench-prefabs runs on the host and on wasm32-wasi: leave out another -Dtarget").step);
        characters.dependOn(&b.addFail("bench-characters runs on the host and on wasm32-wasi: leave out another -Dtarget").step);
        if (OsDir.android.builds(o.target.result)) {
            addAndroidBenches(b, o, &.{ .{ .step = faces, .bench = faces_bench }, .{ .step = terrain, .bench = terrain_bench, .parts = terrain_parts } }, android_folder);
            var fast = o;
            fast.optimize = .fast;
            addChoosingBench(b, fast, lods, lods_bench, lods_parts, android_folder);
            addChoosingBench(b, fast, shadows, shadows_bench, shadows_parts, android_folder);
        } else {
            faces.dependOn(&b.addFail("bench-faces runs on the host, on wasm32-wasi and on Android: leave out another -Dtarget").step);
            terrain.dependOn(&b.addFail("bench-terrain runs on the host, on wasm32-wasi and on Android: leave out another -Dtarget").step);
            lods.dependOn(&b.addFail("bench-lods runs on the host, on wasm32-wasi and on Android: leave out another -Dtarget").step);
            shadows.dependOn(&b.addFail("bench-shadows runs on the host, on wasm32-wasi and on Android: leave out another -Dtarget").step);
        }
    }
    if (!o.target.query.isNative()) {
        sprites.dependOn(&b.addFail("bench-sprites runs on the host: leave out -Dtarget").step);
        ui.dependOn(&b.addFail("bench-ui runs on the host: leave out -Dtarget").step);
        return;
    }
    var fast = o;
    fast.optimize = .fast;
    const libcog = staticLibcog(b, fast, cogLibrary(b, fast, .static));
    addSpritesBench(b, fast, sprites, libcog);
    addUiBench(b, fast, ui, libcog);
    addWebBench(b, fast, prefabs, prefabs_bench, &.{}, libcog);
    addWebBench(b, fast, faces, faces_bench, &.{}, libcog);
    addWebBench(b, fast, terrain, terrain_bench, terrain_parts, libcog);
    addChoosingBench(b, fast, lods, lods_bench, lods_parts, android_folder);
    addChoosingBench(b, fast, shadows, shadows_bench, shadows_parts, android_folder);
    var one_thread = fast;
    one_thread.single_thread = true;
    addWebBench(b, one_thread, characters, characters_bench, &.{}, staticLibcog(b, one_thread, cogLibrary(b, one_thread, .static)));
}

/// A benchmark that runs on the web too: `bench/<name>/`, in C alone, with the
/// arguments its run there gives `tests/web/runner.js`, and whether it reads
/// cog's private headers and its WGSL. `lods_files` are of `bench/lods/`, whose
/// props and turns it has; `has_one_thread` has it run once more with cog in
/// single-thread mode, where there are threads.
const WebBench = struct {
    name: []const u8,
    files: []const []const u8,
    lods_files: []const []const u8 = &.{},
    runner_args: []const []const u8 = &.{},
    is_reading_src: bool = false,
    has_one_thread: bool = false,
};

/// `zig build bench-prefabs`: prefabs' proof, and a world's save.
const prefabs_bench: WebBench = .{ .name = "prefabs", .files = &.{ "bench.c", "saves.c" } };

/// `zig build bench-characters`: skeletal animation's proof, and the
/// processor's part of morph targets'.
const characters_bench: WebBench = .{ .name = "characters", .files = &.{ "bench.c", "models.c", "packing.c", "targets.c" } };

/// What has Chromium draw on the machine's GPU, where the tests' runs draw by
/// the processor.
const machine_gpu_args = [_][]const u8{ "--chromium-arg=--use-webgpu-adapter=default", "--chromium-arg=--ignore-gpu-blocklist" };

/// `zig build bench-faces`: morph targets' proof on the machine's GPU.
const faces_bench: WebBench = .{ .name = "faces", .files = &.{ "bench.c", "models.c" }, .runner_args = &(.{"--test-timeout=300"} ++ machine_gpu_args) };

/// `zig build bench-terrain`: terrain's proof, on the machine's GPU.
const terrain_bench: WebBench = .{
    .name = "terrain",
    .files = &.{ "bench.c", "fog.c", "fog_start.c", "grounds.c", "land.c" },
    .runner_args = &(.{"--test-timeout=900"} ++ machine_gpu_args),
    .is_reading_src = true,
};

/// `zig build bench-lods`: levels of detail's proof, on the machine's GPU.
const lods_bench: WebBench = .{
    .name = "lods",
    .files = &.{ "bench.c", "internals.c", "loading.c", "models.c", "program.c", "stage.c", "turns.c" },
    .runner_args = &(.{"--test-timeout=900"} ++ machine_gpu_args),
    .is_reading_src = true,
    .has_one_thread = true, // what choosing levels takes is held to one thread
};

/// `zig build bench-shadows`: shadows' proof, on the machine's GPU.
const shadows_bench: WebBench = .{
    .name = "shadows",
    .files = &.{ "bench.c", "first_light.c" },
    .lods_files = &.{ "internals.c", "models.c", "program.c", "stage.c", "turns.c" },
    .runner_args = &(.{"--test-timeout=900"} ++ machine_gpu_args),
    .is_reading_src = true,
};

/// The names a benchmark's `-D<name>` gives, apart by commas.
fn partsOption(b: *std.Build, name: []const u8, description: []const u8) []const []const u8 {
    var parts: std.ArrayList([]const u8) = .empty;
    var each = std.mem.tokenizeScalar(u8, b.option([]const u8, name, description) orelse "", ',');
    while (each.next()) |part| parts.append(b.allocator, part) catch @panic("OOM");
    return parts.items;
}

/// Has `step` run `bench` with `parts` its arguments, over a library of its
/// own, which has `Options.bench_choices`. One with `has_one_thread` is two
/// programs where there are threads, one after the other.
fn addChoosingBench(b: *std.Build, o: Options, step: *std.Build.Step, bench: WebBench, parts: []const []const u8, android_folder: []const u8) void {
    var last: ?*std.Build.Step = null;
    for ([_]bool{ false, true }) |is_on_one_thread| {
        var own = o;
        own.bench_choices = true;
        own.single_thread = o.single_thread or is_on_one_thread;
        const exe = benchProgram(b, own, bench, staticLibcog(b, own, cogLibrary(b, own, .static)));
        const run = if (OsDir.web.builds(o.target.result))
            runWebBench(b, own, bench, exe)
        else if (OsDir.android.builds(o.target.result))
            runAndroidBench(b, bench, exe, android_folder)
        else host: {
            const own_run = std.Build.Step.Run.create(b, b.fmt("run the {s} benchmark", .{bench.name}));
            own_run.addFileArg(exe.getEmittedBin());
            break :host own_run;
        };
        run.stdio = .inherit;
        run.addArgs(parts);
        if (last) |before| run.step.dependOn(before);
        last = &run.step;
        if (o.single_thread or !bench.has_one_thread) break;
    }
    step.dependOn(last.?);
}

/// `bench`'s module over `libcog`, for any target.
fn benchModule(b: *std.Build, o: Options, bench: WebBench, libcog: std.Build.LazyPath) *std.Build.Module {
    const web = OsDir.web.builds(o.target.result);
    const mod = b.createModule(.{ .target = o.target, .optimize = o.optimize, .link_libc = true, .stack_protector = if (web) false else null });
    mod.addIncludePath(b.path("include"));
    mod.addIncludePath(b.path("vendor/stb"));
    if (bench.is_reading_src) {
        mod.addIncludePath(b.path("src"));
        mod.addEmbedPath(stripWgslSources(b));
        if (o.single_thread or web) mod.addCMacro("COG_SINGLE_THREAD", "1");
    }
    mod.addCSourceFiles(.{ .root = b.path(b.fmt("bench/{s}", .{bench.name})), .files = bench.files, .flags = &example_flags });
    mod.addCSourceFiles(.{ .root = b.path("bench/lods"), .files = bench.lods_files, .flags = &example_flags });
    mod.addObjectFile(libcog);
    linkWgpuNeeds(mod, o.target.result);
    return mod;
}

/// Builds each benchmark for Android in ReleaseFast and has its step run it
/// there with its `parts`, from a folder of its own under `folder`.
fn addAndroidBenches(b: *std.Build, o: Options, benches: []const struct { step: *std.Build.Step, bench: WebBench, parts: []const []const u8 = &.{} }, folder: []const u8) void {
    var fast = o;
    fast.optimize = .fast;
    const libcog = staticLibcog(b, fast, cogLibrary(b, fast, .static));
    for (benches) |each| {
        const run = runAndroidBench(b, each.bench, benchProgram(b, fast, each.bench, libcog), folder);
        run.addArgs(each.parts);
        each.step.dependOn(&run.step);
    }
}

/// `bench`'s program over `libcog`.
fn benchProgram(b: *std.Build, o: Options, bench: WebBench, libcog: std.Build.LazyPath) *std.Build.Step.Compile {
    const mod = benchModule(b, o, bench, libcog);
    if (o.target.result.abi.isAndroid()) return targetExe(b, o, bench.name, mod);
    return b.addExecutable(.{ .name = bench.name, .root_module = mod });
}

/// Runs `exe`, `bench`'s, on the device adb sees.
fn runAndroidBench(b: *std.Build, bench: WebBench, exe: *std.Build.Step.Compile, folder: []const u8) *std.Build.Step.Run {
    const run = b.addRunArtifact(hostRunnerExe(b, "android"));
    run.setName(b.fmt("run the {s} benchmark through adb", .{bench.name}));
    run.addArg(folder);
    run.addArtifactArg(exe);
    run.stdio = .inherit;
    return run;
}

/// Builds `bench` over `libcog` and runs it with `parts` its arguments.
fn addWebBench(b: *std.Build, o: Options, step: *std.Build.Step, bench: WebBench, parts: []const []const u8, libcog: std.Build.LazyPath) void {
    const exe = benchProgram(b, o, bench, libcog);
    const run = if (OsDir.web.builds(o.target.result)) runWebBench(b, o, bench, exe) else host: {
        const own_run = std.Build.Step.Run.create(b, b.fmt("run the {s} benchmark", .{bench.name}));
        own_run.addFileArg(exe.getEmittedBin());
        own_run.stdio = .inherit;
        break :host own_run;
    };
    run.addArgs(parts);
    step.dependOn(&run.step);
}

/// Runs `exe`, `bench`'s, as a test program runs on the web, in
/// `tests/web/runner.js`, its page isolated for the finer clock.
fn runWebBench(b: *std.Build, o: Options, bench: WebBench, exe: *std.Build.Step.Compile) *std.Build.Step.Run {
    exe.wasi_exec_model = .reactor;
    const folder = b.addWriteFiles();
    addHarnessFiles(b, folder, "", exe, getCogJs(b, o.optimize));
    const run = b.addSystemCommand(&.{"node"});
    run.setName(b.fmt("run the {s} benchmark", .{bench.name}));
    run.addFileArg(b.path("tests/web/runner.js"));
    run.addArgs(&.{ b.fmt("--name={s}", .{bench.name}), "--isolated" });
    run.addArgs(bench.runner_args);
    run.addDirectoryArg(folder.getDirectory());
    run.stdio = .inherit;
    return run;
}

/// `zig build bench-sprites`: v0.2.0's proof. `bench/sprites/` from C and
/// from Go through cgo, each on the world, against this tree's `libcog`, and
/// on v0.1.0's node API, against the library its tag builds: `git archive`
/// takes the tag's tree from this repository and its own build builds it.
/// The four run one after another, so none times another's work, each
/// printing a row a count of sprites. Go comes from PATH.
fn addSpritesBench(b: *std.Build, fast: Options, step: *std.Build.Step, libcog: std.Build.LazyPath) void {
    const archive = b.addSystemCommand(&.{ "git", "archive", "--format=tar" });
    archive.setCwd(b.path("."));
    const tar = archive.addPrefixedOutputFileArg("--output=", "v0.1.0.tar");
    archive.addArg("v0.1.0");
    const extract = b.addSystemCommand(&.{ "tar", "-xf" });
    extract.addFileArg(tar);
    extract.addArg("-C");
    const tree = extract.addOutputDirectoryArg("v0.1.0");
    const build_v010 = b.addSystemCommand(&.{ b.graph.zig_exe, "build", "-Doptimize=ReleaseFast", "--prefix" });
    build_v010.setCwd(tree);
    const prefix = build_v010.addOutputDirectoryArg("zig-out");
    build_v010.addArg("--cache-dir");
    _ = build_v010.addOutputDirectoryArg("zig-cache");
    const libcog_v010 = prefix.path(b, "lib/libcog.a");

    const programs = [_]std.Build.LazyPath{
        benchExe(b, fast, "world", b.path("include"), libcog),
        benchExe(b, fast, "nodes", tree.path(b, "include"), libcog_v010),
        goBench(b, "sprites", "world", b.path("include"), &.{.{ .name = "libcog.a", .path = libcog }}),
        goBench(b, "sprites", "nodes", tree.path(b, "include"), &.{.{ .name = "libcog.a", .path = libcog_v010 }}),
    };
    runInTurn(b, step, &programs, "run the sprites benchmark");
}

/// `zig build bench-ui`: UI's proof. `bench/ui/` from C and from Go through
/// cgo, one after the other, each printing a row a scenario. Both link the
/// probes, `uploads.c`, which reads what a frame uploads through scene's
/// private header, and `layout.c`, which times layout alone through ui's, as
/// a static library of their own before `libcog`. Go comes from PATH.
fn addUiBench(b: *std.Build, fast: Options, step: *std.Build.Step, libcog: std.Build.LazyPath) void {
    const probes_mod = b.createModule(.{ .target = fast.target, .optimize = fast.optimize, .link_libc = true });
    for (include_dirs) |dir| probes_mod.addIncludePath(b.path(dir));
    probes_mod.addCSourceFiles(.{ .root = b.path("bench/ui"), .files = &.{ "uploads.c", "layout.c" }, .flags = &example_flags });
    const probes = b.addLibrary(.{ .name = "probes", .linkage = .static, .root_module = probes_mod }).getEmittedBin();

    const mod = b.createModule(.{ .target = fast.target, .optimize = fast.optimize, .link_libc = true });
    mod.addIncludePath(b.path("include"));
    mod.addCSourceFile(.{ .file = b.path("bench/ui/bench.c"), .flags = &example_flags });
    mod.addObjectFile(probes);
    mod.addObjectFile(libcog);
    linkWgpuNeeds(mod, fast.target.result);
    const programs = [_]std.Build.LazyPath{
        b.addExecutable(.{ .name = "ui", .root_module = mod }).getEmittedBin(),
        goBench(b, "ui", null, b.path("include"), &.{ .{ .name = "libprobes.a", .path = probes }, .{ .name = "libcog.a", .path = libcog } }),
    };
    runInTurn(b, step, &programs, "run the UI benchmark");
}

/// Runs programs one after another under step, so none times another's work.
fn runInTurn(b: *std.Build, step: *std.Build.Step, programs: []const std.Build.LazyPath, name: []const u8) void {
    var last: ?*std.Build.Step = null;
    for (programs) |program| {
        const run = std.Build.Step.Run.create(b, name);
        run.addFileArg(program);
        run.stdio = .inherit;
        if (last) |before| run.step.dependOn(before);
        last = &run.step;
    }
    step.dependOn(last.?);
}

/// The C side of the sprites benchmark, `bench.c` with `<side>.c`, against
/// `include`'s headers and the static library `libcog`.
fn benchExe(b: *std.Build, o: Options, side: []const u8, include: std.Build.LazyPath, libcog: std.Build.LazyPath) std.Build.LazyPath {
    const mod = b.createModule(.{ .target = o.target, .optimize = o.optimize, .link_libc = true });
    mod.addIncludePath(include);
    mod.addCSourceFiles(.{ .root = b.path("bench/sprites"), .files = &.{ "bench.c", b.fmt("{s}.c", .{side}) }, .flags = &example_flags });
    mod.addObjectFile(libcog);
    linkWgpuNeeds(mod, o.target.result);
    return b.addExecutable(.{ .name = b.fmt("sprites-{s}", .{side}), .root_module = mod }).getEmittedBin();
}

/// A static library a Go benchmark links: its file's name in `lib/`, which
/// the benchmark's cgo lines name, and the file.
const GoLibrary = struct { name: []const u8, path: std.Build.LazyPath };

/// The Go side of benchmark `name`, built by `go build` from a copy of
/// `bench/<name>/go/` beside `include` and `libraries` in `lib/`, with `tag`,
/// where there is one, its build tag: the sprites' `nodes` builds v0.1.0's.
fn goBench(b: *std.Build, name: []const u8, tag: ?[]const u8, include: std.Build.LazyPath, libraries: []const GoLibrary) std.Build.LazyPath {
    const folder = b.addWriteFiles();
    _ = folder.addCopyDirectory(b.path(b.fmt("bench/{s}/go", .{name})), "", .{});
    _ = folder.addCopyDirectory(include, "include", .{});
    for (libraries) |library| _ = folder.addCopyFile(library.path, b.fmt("lib/{s}", .{library.name}));
    const go = b.addSystemCommand(&.{ "go", "build" });
    if (tag) |build_tag| go.addArg(b.fmt("-tags={s}", .{build_tag}));
    go.addArg("-o");
    go.setCwd(folder.getDirectory());
    return go.addOutputFileArg(if (tag) |build_tag| b.fmt("{s}-go-{s}", .{ name, build_tag }) else b.fmt("{s}-go", .{name}));
}

/// The examples: the folders under `examples/` with C files, by name, read
/// while configuring, which Zig repeats when one is added or its files change.
fn exampleNames(b: *std.Build) []const []const u8 {
    const io = b.graph.io;
    var dir = b.root.openDir(io, "examples", .{ .iterate = true }) catch |err| std.process.fatal("examples: {t}", .{err});
    defer dir.close(io);
    b.dependOnDirectoryContents(b.path("examples"));
    var names: std.ArrayList([]const u8) = .empty;
    var it = dir.iterate();
    while (it.next(io) catch |err| std.process.fatal("examples: {t}", .{err})) |entry| {
        if (entry.kind != .directory) continue;
        if (cFiles(b, b.fmt("examples/{s}", .{entry.name})).len == 0) continue;
        names.append(b.allocator, b.dupe(entry.name)) catch @panic("OOM");
    }
    std.mem.sort([]const u8, names.items, {}, lessThan);
    return names.items;
}

/// `zig build test-apk` for an Android target: each example's library in
/// `libraries`, named as its example, bundled as an APK,
/// `com.dvoyni.cog.test.<name>`, by `cogtool`, the host's, with the files the
/// example ships (`addShipped`), cog's launcher icons and the `VIBRATE`
/// permission, and `INTERNET` for the network example, locked to landscape
/// and signed with `makeTestKeystore`'s key, with the home folder in the
/// cache, so no key of the user's is touched; and Pop, the example in Zig,
/// built and bundled for both ABIs from `package_copy`, `copyPackage`'s; then
/// `tests/android/runner.c` takes the APKs in turn on the device adb sees:
/// installs one, starts it, waits for cog's start line in logcat, stops it,
/// fails on any error it logged but those the runner declares for its example,
/// and uninstalls it (architecture.md, Testing).
fn addApkTest(b: *std.Build, o: Options, libraries: []const *std.Build.Step.Compile, cogtool: *std.Build.Step.Compile, package_copy: std.Build.LazyPath) void {
    const step = b.step("test-apk", "Bundle each example as an APK, then install and start each on the device adb sees");
    if (!o.target.result.abi.isAndroid()) {
        step.dependOn(&b.addFail("test-apk installs an APK: give an Android -Dtarget, such as x86_64-linux-android").step);
        return;
    }
    const cog = b.addWriteFiles();
    _ = cog.add("NOTICES.txt", "");
    _ = cog.addCopyFile(b.path("src/platform/builtin/android/classes.dex"), "classes.dex");
    const password_variable = "COG_TEST_APK_KEYSTORE_PASSWORD";
    const keystore = makeTestKeystore(b);
    const run = b.addRunArtifact(hostRunnerExe(b, "android"));
    run.setName("install and start the examples' APKs through adb");
    run.addArg("--apk");
    for (libraries) |library| {
        const name = library.name;
        const files = b.addWriteFiles();
        addShipped(b, files, b.fmt("examples/{s}", .{name}), "", null, cogtool);
        const package = b.fmt("com.dvoyni.cog.test.{s}", .{name});
        const bundle = b.addRunArtifact(cogtool);
        bundle.setName(b.fmt("bundle {s}.apk", .{name}));
        bundle.setCwd(.cache_root);
        bundle.setEnvironmentVariable("HOME", "test-apk-home");
        // Windows' home.
        bundle.setEnvironmentVariable("USERPROFILE", "test-apk-home");
        bundle.addArgs(&.{ "bundle", "android", "--out" });
        const out = bundle.addOutputDirectoryArg("apk");
        bundle.addArg("--cog");
        bundle.addDirectoryArg(cog.getDirectory());
        bundle.addArg("--files");
        bundle.addDirectoryArg(files.getDirectory());
        bundle.addArgs(&.{ "--name", name, "--id", package, "--version", cogVersion(b), "--orientation", "landscape", "--permission", "android.permission.VIBRATE", "--keystore" });
        bundle.addFileArg(keystore);
        if (std.mem.eql(u8, name, "network")) bundle.addArgs(&.{ "--permission", "android.permission.INTERNET" });
        bundle.addArgs(&.{ "--key-alias", "release", "--keystore-password", "env:" ++ password_variable });
        bundle.setEnvironmentVariable(password_variable, test_keystore_password);
        bundle.addArtifactArg(library);
        run.addFileArg(out.path(b, b.fmt("{s}.apk", .{name})));
        run.addArg(package);
    }
    const pop = addPopBuild(b, o, package_copy, b.fmt("pop-apk-{t}", .{o.optimize}));
    run.addFileArg(pop.bundle.path(b, "Pop.apk"));
    run.addArg("com.dvoyni.cog.pop");
    run.step.dependOn(&pop.build.step);
    run.has_side_effects = true;
    step.dependOn(&run.step);
}

/// The password of the keystore `makeTestKeystore` makes, and of its key.
const test_keystore_password = "test-apk-release";

/// A keystore with a release key named `release`, which the JDK's `keytool` makes in the build's cache, its password
/// passed through the environment, to sign the APKs cog's checks bundle, so no key of the user's is touched.
fn makeTestKeystore(b: *std.Build) std.Build.LazyPath {
    const password_variable = "COG_TEST_APK_KEYSTORE_PASSWORD";
    const keytool = b.addSystemCommand(&.{ jdkProgram(b, "keytool"), "-genkeypair", "-storetype", "PKCS12", "-storepass:env", password_variable, "-alias", "release", "-keyalg", "RSA", "-keysize", "2048", "-validity", "10950", "-dname", "CN=cog test-apk,O=cog,C=US", "-keystore" });
    keytool.setName("make the checked APKs' release key with keytool");
    keytool.setEnvironmentVariable(password_variable, test_keystore_password);
    return keytool.addOutputFileArg("release.p12");
}

/// The JDK's program named `name`: in `JAVA_HOME`'s `bin` where it names
/// one, else the one on `PATH`, as `cogtool bundle android` finds them.
fn jdkProgram(b: *std.Build, name: []const u8) []const u8 {
    // Zig's configure cache does not track the environment.
    b.graph.poisonCache();
    const jdk = b.graph.environ_map.get("JAVA_HOME") orelse return name;
    if (jdk.len == 0) return name;
    const suffix = if (b.graph.host.result.os.tag == .windows) ".exe" else "";
    return b.pathJoin(&.{ jdk, "bin", b.fmt("{s}{s}", .{ name, suffix }) });
}

/// The module of a game built as the examples are, of `files` under `root`
/// for `o`'s target, with the public headers alone, so a private one fails to
/// build, and held to no warnings, linking `libcog` as a game links it.
fn exampleModule(b: *std.Build, o: Options, libcog: std.Build.LazyPath, root: []const u8, files: []const []const u8) *std.Build.Module {
    const web = OsDir.web.builds(o.target.result);
    const mod = b.createModule(.{
        .target = o.target,
        .optimize = o.optimize,
        .link_libc = true,
        // A web game's debug build must import nothing from WASI, as
        // cogLibrary's (architecture.md, Build).
        .sanitize_c = if (web and o.optimize == .debug) .trap else null,
        .stack_protector = if (web) false else null,
    });
    mod.addIncludePath(b.path("include"));
    mod.addCSourceFiles(.{ .root = b.path(root), .files = files, .flags = &example_flags });
    mod.addObjectFile(libcog);
    linkWgpuNeeds(mod, o.target.result);
    return mod;
}

/// The folder an example ships as, which a bundle's `--files` would take with
/// its program (architecture.md, Shipping): its program, what `addShipped`
/// adds from the example's folder, and cog.js on the web. Its program finds
/// the rest beside it, where the read-only disk root is when not bundled
/// (architecture.md, Files).
fn exampleFolder(b: *std.Build, path: []const u8, compile: *std.Build.Step.Compile, cog_js: ?std.Build.LazyPath, packer: *std.Build.Step.Compile) std.Build.LazyPath {
    const out = b.addWriteFiles();
    _ = out.addCopyFile(compile.getEmittedBin(), compile.out_filename);
    if (cog_js) |js| _ = out.addCopyFile(js, "cog.js");
    addShipped(b, out, path, "", if (cog_js != null) web_resource_set else null, packer);
    return out.getDirectory();
}

/// Adds to `out`, in its folder `subfolder`, the files shipped from the folder
/// `path`: its `files/` as they are, and its `data/`, with the land of its
/// `landscape/` (`addLandscape`), packed into `data.pack` by `packer`, the
/// host's cogtool, with `resource_set`'s versions where given.
fn addShipped(b: *std.Build, out: *std.Build.Step.WriteFile, path: []const u8, subfolder: []const u8, resource_set: ?[]const u8, packer: *std.Build.Step.Compile) void {
    const io = b.graph.io;
    const files = b.fmt("{s}/files", .{path});
    if (b.root.access(io, files, .{})) {
        _ = out.addCopyDirectory(b.path(files), subfolder, .{});
    } else |_| {}
    const data = b.fmt("{s}/data", .{path});
    if (b.root.access(io, data, .{})) {
        const packed_files = b.addWriteFiles();
        _ = packed_files.addCopyDirectory(b.path(data), "", .{});
        addLandscape(b, packed_files, b.fmt("{s}/landscape", .{path}), packer);
        _ = out.addCopyFile(packData(b, packed_files.getDirectory(), resource_set, packer), b.pathJoin(&.{ subfolder, "data.pack" }));
    } else |_| {}
}

/// Adds to `out` the terrains that `cogtool`, the host's, cuts from the
/// landscape in the folder `path`, `<name>.landscape.json`, where there is
/// one: in the folder `<name>`, which is what that file's `folder` says.
fn addLandscape(b: *std.Build, out: *std.Build.Step.WriteFile, path: []const u8, cogtool: *std.Build.Step.Compile) void {
    const io = b.graph.io;
    const ending = ".landscape.json";
    var dir = b.root.openDir(io, path, .{ .iterate = true }) catch return;
    defer dir.close(io);
    // A copy, whose path changes with what it holds (packData).
    const land = b.addWriteFiles().addCopyDirectory(b.path(path), "", .{});
    var it = dir.iterate();
    while (it.next(io) catch |err| std.process.fatal("{s}: {t}", .{ path, err })) |entry| {
        if (!std.mem.endsWith(u8, entry.name, ending)) continue;
        const name = b.dupe(entry.name[0 .. entry.name.len - ending.len]);
        const cut = b.addRunArtifact(cogtool);
        cut.addArg("cut-landscape");
        cut.addFileArg(land.path(b, b.fmt("{s}{s}", .{ name, ending })));
        _ = out.addCopyDirectory(cut.addOutputDirectoryArg(name), name, .{});
    }
}

/// The folder `data` packed into a `data.pack` by `packer`, the host's cogtool, with `resource_set`'s versions of its
/// files where a set is given.
fn packData(b: *std.Build, data: std.Build.LazyPath, resource_set: ?[]const u8, packer: *std.Build.Step.Compile) std.Build.LazyPath {
    const pack = b.addRunArtifact(packer);
    pack.addArg("pack");
    if (resource_set) |set| pack.addArgs(&.{ "--resource-set", set });
    // A copy, whose path changes with what it holds: the folder's own, as
    // an argument, would leave the pack as it was when a file changes.
    pack.addDirectoryArg(b.addWriteFiles().addCopyDirectory(data, "", .{}));
    return pack.addOutputFileArg("data.pack");
}

/// Runs an example's program from its folder, which every run repeats, its
/// saves in the build's cache (`useExamplesHome`). The storefront example,
/// which saves nothing, runs as a game under development does, in its source folder
/// `path`, where its `plugin-files/` and `steam_appid.txt` are, and with the
/// user's home, in which Steam's library finds the running Steam. The models
/// example is given the folder of Khronos' models, which it shows where they
/// were fetched.
fn exampleRun(b: *std.Build, compile: *std.Build.Step.Compile, folder: std.Build.LazyPath, path: []const u8) *std.Build.Step.Run {
    const run = std.Build.Step.Run.create(b, b.fmt("run {s}", .{compile.name}));
    run.addFileArg(folder.path(b, compile.out_filename));
    if (std.mem.eql(u8, compile.name, "storefront")) {
        run.setCwd(b.path(path));
        return run;
    }
    // There or not: nothing need be fetched.
    if (std.mem.eql(u8, compile.name, "models")) run.addDirectoryArg(b.path("tests/gltf/models"));
    useExamplesHome(run);
    return run;
}

/// Gives an example's run a home of the build's own in its cache,
/// `examples-home`, so that its saves are kept there from run to run, never in
/// the user's.
fn useExamplesHome(run: *std.Build.Step.Run) void {
    run.setCwd(.cache_root);
    run.setEnvironmentVariable("HOME", "examples-home");
    // Windows' user data folder.
    run.setEnvironmentVariable("LOCALAPPDATA", "examples-home");
    // Linux's user data folder, else under HOME.
    run.removeEnvironmentVariable("XDG_DATA_HOME");
}

/// The C files in `path`, by name, which configuring watches for new ones.
fn cFiles(b: *std.Build, path: []const u8) []const []const u8 {
    const io = b.graph.io;
    b.dependOnDirectoryContents(b.path(path));
    var dir = b.root.openDir(io, path, .{ .iterate = true }) catch |err| std.process.fatal("{s}: {t}", .{ path, err });
    defer dir.close(io);
    var files: std.ArrayList([]const u8) = .empty;
    var it = dir.iterate();
    while (it.next(io) catch |err| std.process.fatal("{s}: {t}", .{ path, err })) |entry|
        if (entry.kind == .file and std.mem.endsWith(u8, entry.name, ".c"))
            files.append(b.allocator, b.dupe(entry.name)) catch @panic("OOM");
    std.mem.sort([]const u8, files.items, {}, lessThan);
    return files.items;
}
