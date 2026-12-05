//go:build amd64 || arm64

package wgpu

import "syscall"

// openLibrary loads the library at path.
func openLibrary(path string) (uintptr, error) {
	handle, err := syscall.LoadLibrary(path)
	return uintptr(handle), err
}

// findSymbol answers the address library exports name at.
func findSymbol(library uintptr, name string) (uintptr, error) {
	return syscall.GetProcAddress(syscall.Handle(library), name)
}

// closeLibrary unloads a library openLibrary loaded.
func closeLibrary(library uintptr) {
	_ = syscall.FreeLibrary(syscall.Handle(library))
}
