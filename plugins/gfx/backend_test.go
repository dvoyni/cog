package gfx_test

import (
	"testing"

	"github.com/dvoyni/cog/plugins/gfx"
)

func TestBackendUnmarshalsItsName(t *testing.T) {
	for name, want := range map[string]gfx.Backend{
		"empty":         gfx.BackendEmpty,
		"vulkan":        gfx.BackendVulkan,
		"metal":         gfx.BackendMetal,
		"dx12":          gfx.BackendDX12,
		"gl":            gfx.BackendGL,
		"browserwebgpu": gfx.BackendBrowserWebGPU,
		"software":      gfx.BackendSoftware,
	} {
		backend := gfx.BackendSoftware + 1
		if err := backend.UnmarshalText([]byte(name)); err != nil || backend != want {
			t.Errorf("%s unmarshalled to %v, %v, want %v", name, backend, err, want)
		}
	}
	backend := gfx.BackendVulkan
	if err := backend.UnmarshalText([]byte("Vulkan")); err == nil || backend != gfx.BackendVulkan {
		t.Errorf("Vulkan unmarshalled to %v, %v, want it refused and the backend kept", backend, err)
	}
}
