//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"testing"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// TestEachAdaptersBackendAndTypeIsGfxsOfTheSameName checks the adapter's
// information as gfx reads it, wgpu-native numbering its backends and
// adapter types otherwise than gfx: one gfx does not name is gfx's empty
// backend or other device type.
func TestEachAdaptersBackendAndTypeIsGfxsOfTheSameName(t *testing.T) {
	for native, want := range map[wgpu.BackendType]gfx.Backend{
		wgpu.BackendTypeUndefined: gfx.BackendEmpty,
		wgpu.BackendTypeNull:      gfx.BackendEmpty,
		wgpu.BackendTypeWebGPU:    gfx.BackendBrowserWebGPU,
		wgpu.BackendTypeD3D11:     gfx.BackendEmpty,
		wgpu.BackendTypeD3D12:     gfx.BackendDX12,
		wgpu.BackendTypeMetal:     gfx.BackendMetal,
		wgpu.BackendTypeVulkan:    gfx.BackendVulkan,
		wgpu.BackendTypeOpenGL:    gfx.BackendGL,
		wgpu.BackendTypeOpenGLES:  gfx.BackendGL,
	} {
		if backend := adapterInfo(&wgpu.AdapterInfo{BackendType: native}).Backend; backend != want {
			t.Errorf("wgpu-native's backend %#x is gfx's %v, want %v", uint32(native), backend, want)
		}
	}
	for native, want := range map[wgpu.AdapterType]gfx.DeviceType{
		wgpu.AdapterTypeDiscreteGPU:   gfx.DeviceTypeDiscreteGPU,
		wgpu.AdapterTypeIntegratedGPU: gfx.DeviceTypeIntegratedGPU,
		wgpu.AdapterTypeCPU:           gfx.DeviceTypeCPU,
		wgpu.AdapterTypeUnknown:       gfx.DeviceTypeOther,
	} {
		if deviceType := adapterInfo(&wgpu.AdapterInfo{AdapterType: native}).DeviceType; deviceType != want {
			t.Errorf("wgpu-native's adapter type %#x is gfx's %v, want %v", uint32(native), deviceType, want)
		}
	}
}
