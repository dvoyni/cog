package gfx

import (
	"fmt"
	"slices"
	"strings"
)

// backendNames is each Backend's name, by its value, as UnmarshalText reads
// it.
var backendNames = [...]string{
	BackendEmpty:         "empty",
	BackendVulkan:        "vulkan",
	BackendMetal:         "metal",
	BackendDX12:          "dx12",
	BackendGL:            "gl",
	BackendBrowserWebGPU: "browserwebgpu",
	BackendSoftware:      "software",
}

// UnmarshalText reads a Backend from its name, failing on a name no Backend
// has. A --config argument so names a backend:
// --config wgpunative/Backend=vulkan.
func (b *Backend) UnmarshalText(text []byte) error {
	index := slices.Index(backendNames[:], string(text))
	if index < 0 {
		return fmt.Errorf("gfx: no backend is named %q, want one of %s", text, strings.Join(backendNames[:], ", "))
	}
	*b = Backend(index)
	return nil
}
