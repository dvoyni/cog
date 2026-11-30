//go:build linux || darwin

package storefrontsteam

import "github.com/ebitengine/purego"

// openLibrary loads the library at path, resolving every symbol at once.
func openLibrary(path string) (uintptr, error) {
	return purego.Dlopen(path, purego.RTLD_NOW|purego.RTLD_GLOBAL)
}

// findSymbol answers the address library exports name at.
func findSymbol(library uintptr, name string) (uintptr, error) {
	return purego.Dlsym(library, name)
}
