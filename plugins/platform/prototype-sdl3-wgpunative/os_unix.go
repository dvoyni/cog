//go:build linux || darwin

package main

import (
	"fmt"
	"unsafe"

	"github.com/ebitengine/purego"
)

func openLib(path string) uintptr {
	h, err := purego.Dlopen(path, purego.RTLD_NOW|purego.RTLD_GLOBAL)
	if err != nil {
		fail("dlopen %s: %v", path, err)
	}
	return h
}

// Error messages: on System V and AArch64 the 16-byte WGPUStringView arrives in
// two integer registers, so it is declared as its two words.
var (
	onLost = purego.NewCallback(func(device, reason, data, length uintptr) uintptr {
		errorsSeen = append(errorsSeen, fmt.Sprintf("lost %d: %s", reason, viewString(stringView{data, length})))
		return 0
	})
	onError = purego.NewCallback(func(device, typ, data, length uintptr) uintptr {
		errorsSeen = append(errorsSeen, fmt.Sprintf("error %d: %s", typ, viewString(stringView{data, length})))
		return 0
	})
)

// No modal loops off Windows: macOS's live resize is driven by hand.
func startModalResize(uintptr) {}
func reportModal()             {}

var _ = unsafe.Pointer(nil)
