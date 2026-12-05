//go:build (windows || linux) && (amd64 || arm64)

package sdl3_test

// isMetalLayer answers false: only macOS has Objective-C objects.
func isMetalLayer(uintptr) bool { return false }
