// Package wgpunative holds wgpu-native, the C API of Rust's wgpu, at
// v29.0.1.1, gzipped: wgpu_native.dll for Windows, libwgpu_native.so for Linux
// and libwgpu_native.dylib for macOS, each for amd64 and arm64. Their names
// are alike on both architectures, so each system's file is in a folder named
// for it, windows_amd64/wgpu_native.dll.gz. A build embeds its own system's
// alone, and none when tagged nolibraries. Find answers where the library is,
// for wgpunative to load; on any other system the package holds this comment
// and nothing to call.
//
// The files are upstream's release files, from github.com/gfx-rs/wgpu-native's
// release v29.0.1.1, until our fork's release of the same version replaces
// them (cog#1236); the package's test names each asset and the SHA-256 of
// each file. Until then, the Windows DLLs, upstream's MSVC builds, need the
// Visual C++ runtime's VCRUNTIME140.dll, which a player who has no Visual C++
// redistributable installed lacks. The fork's, linked with the static C
// runtime, need none. The macOS files are one for each architecture, not a
// universal one, until the fork's.
package wgpunative
