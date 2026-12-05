//go:build (windows && arm64) || ((linux || darwin) && (amd64 || arm64))

package wgpu

import (
	"unsafe"

	"github.com/ebitengine/purego"
)

// NewLogCallback answers a C function that calls f, for SetLogCallback.
// These targets pass its WGPUStringView as two words, the rule
// internal/generate's callbackArgs lowers the generated callbacks by. Each
// call makes one that is never freed: make one.
func NewLogCallback(f LogCallback) uintptr {
	return purego.NewCallback(func(level uintptr, messageData unsafe.Pointer, messageLength uintptr, userdata uintptr) uintptr {
		f(LogLevel(level), StringView{Data: messageData, Length: messageLength}, userdata)
		return 0
	})
}
