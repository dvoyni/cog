//go:build amd64 || arm64

package wgpu

// LibraryFile is wgpu-native's library on Linux and Android, under the lib
// folder of the plugin's redist tree.
const LibraryFile = "libwgpu_native.so"
