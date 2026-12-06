package wgpu

import "github.com/ebitengine/purego"

// NewLogCallback answers a C function that calls f, for SetLogCallback.
// Windows on amd64 passes its WGPUStringView as a pointer to a copy, the rule
// internal/generate's callbackArgs lowers the generated callbacks by. Each
// call makes one that is never freed: make one.
func NewLogCallback(f LogCallback) uintptr {
	return purego.NewCallback(func(level uintptr, message *StringView, userdata uintptr) uintptr {
		f(LogLevel(level), *message, userdata)
		return 0
	})
}
