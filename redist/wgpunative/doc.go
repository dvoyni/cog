// Package wgpunative holds wgpu-native, the C API of Rust's wgpu, at
// v29.0.1.1, gzipped: wgpu_native.dll for Windows and libwgpu_native.so for
// Linux, each for amd64 and arm64, and libwgpu_native.dylib for macOS, one
// universal file for both. Their names are alike on both architectures, so
// each system's file is in a folder named for it, windows_amd64/wgpu_native.dll.gz
// and darwin/libwgpu_native.dylib.gz. A build embeds its own system's alone,
// and none when tagged nolibraries. Find answers where the library is, for
// wgpunative to load; on any other system the package holds this comment and
// nothing to call.
//
// The files are our fork's release files, from github.com/dvoyni/wgpu-native's
// release v29.0.1.1-cog.3: upstream's v29.0.1.1 with a lost device reported
// instead of aborting the process, a command buffer never submitted freed, and
// wgpuSurfaceUnconfigure releasing the surface's device, so a lost DX12 device
// can be replaced.
// The package's test names each asset and the SHA-256 of each file. The
// Windows DLLs are linked with the static C runtime, so they need no Visual
// C++ runtime installed.
package wgpunative
