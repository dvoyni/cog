//go:build windows

package storefrontsteam

import "syscall"

// steamLibrary is the 64-bit Windows Steam library.
const steamLibrary = "steam_api64.dll"

// openLibrary loads the library at path.
func openLibrary(path string) (uintptr, error) {
	handle, err := syscall.LoadLibrary(path)
	if err != nil {
		return 0, err
	}
	return uintptr(handle), nil
}

// findSymbol answers the address library exports name at.
func findSymbol(library uintptr, name string) (uintptr, error) {
	return syscall.GetProcAddress(syscall.Handle(library), name)
}
