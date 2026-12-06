// Package wgpunative is the plugin that is to implement gfx's backend over
// wgpu-native, the C API of Rust's wgpu, on Windows, Linux and macOS, called
// through purego with no cgo. A game lists it in place of the gogpu plugin,
// configured with a *Config under PluginName.
//
// Being built: its Init loads wgpu-native v29.0.1.1, found in
// Config.LibraryDir, beside the executable or in a .app's
// Contents/Frameworks, or else the copy the redist module embeds, checks its
// version, and binds gfx's backend: the instance, the adapter and the device,
// submits and polls, buffers, textures, views, samplers and query sets, with
// writes and maps, shaders preprocessed by libs/shader and reflected by
// libs/shaderreflection, bind group and pipeline layouts, bind groups, render
// and compute pipelines, each window's surface, configured, acquired and
// presented, and command encoders: render and compute passes with their
// state, draws, dispatches and timestamps, copies, clears and query
// resolves, so gfx's capture runs on it. Its binding is internal/wgpu.
//
// Its files build for Windows, Linux and macOS on amd64 and arm64 alone;
// elsewhere the package holds this comment.
//
// See docs/design.md.
package wgpunative
