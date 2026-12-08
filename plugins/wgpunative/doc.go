// Package wgpunative is the plugin that implements gfx's backend over
// wgpu-native, the C API of Rust's wgpu, on Windows, Linux, macOS and
// Android, called through purego, with no cgo but on Android. A game lists it beside host,
// configured with a *Config under PluginName.
//
// Its Init loads wgpu-native v29.0.1.1 from the lib folder of the plugin's
// redist tree, found through libs/plugin's plugin.Library, checks its version,
// and binds gfx's backend: the instance, the adapter and the device,
// submits and polls, buffers, textures, views, samplers and query sets, with
// writes and maps, shaders preprocessed by libs/wgsl/preprocessor and reflected by
// libs/wgsl/reflection, bind group and pipeline layouts, bind groups, render
// and compute pipelines, each window's surface, configured, acquired and
// presented, and command encoders: render and compute passes with their
// state, draws, dispatches and timestamps, copies, clears and query
// resolves, so gfx's capture runs on it. Its binding is internal/wgpu.
//
// go run and go test read the tree in the plugin's folder. A shipped game is
// built with go tool cogship, which lays the tree beside its executable, or
// wgpu-native in its .app's Contents/Frameworks, as docs/README.md shows.
//
// Its files build for Windows, Linux and macOS on amd64 and arm64, and for
// Android on arm64 with cgo, alone; elsewhere the package holds this comment.
// On Android it draws through Vulkan, into the activity's ANativeWindow, and
// an APK carries wgpu-native among its libraries.
//
// See docs/README.md for the guide and docs/design.md for the design.
package wgpunative
