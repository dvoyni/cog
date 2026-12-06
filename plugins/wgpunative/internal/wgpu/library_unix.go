//go:build (linux || darwin) && (amd64 || arm64)

package wgpu

import "github.com/ebitengine/purego"

// openLibrary loads the library at path, resolving every symbol at once.
func openLibrary(path string) (uintptr, error) {
	return purego.Dlopen(path, purego.RTLD_NOW|purego.RTLD_LOCAL)
}

// findSymbol answers the address library exports name at.
func findSymbol(library uintptr, name string) (uintptr, error) {
	return purego.Dlsym(library, name)
}

// closeLibrary unloads a library openLibrary loaded.
func closeLibrary(library uintptr) {
	_ = purego.Dlclose(library)
}
