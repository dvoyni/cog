//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"testing"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

func TestEachAcquireStatusIsGfxsOfTheSameNameAndOccludedATimeoutWithNoError(t *testing.T) {
	for native, want := range map[wgpu.SurfaceGetCurrentTextureStatus]gfx.AcquireStatus{
		wgpu.SurfaceGetCurrentTextureStatusSuccessOptimal:    gfx.AcquireStatusAcquired,
		wgpu.SurfaceGetCurrentTextureStatusSuccessSuboptimal: gfx.AcquireStatusSuboptimal,
		wgpu.SurfaceGetCurrentTextureStatusOutdated:          gfx.AcquireStatusOutdated,
		wgpu.SurfaceGetCurrentTextureStatusLost:              gfx.AcquireStatusLost,
		wgpu.SurfaceGetCurrentTextureStatusTimeout:           gfx.AcquireStatusTimeout,
		wgpu.SurfaceGetCurrentTextureStatusOccluded:          gfx.AcquireStatusTimeout,
	} {
		if status, err := acquireStatus(native); status != want || err != nil {
			t.Errorf("wgpu-native's status %#x maps to %v, %v, want %v and no error", uint32(native), status, err, want)
		}
	}
	for _, native := range []wgpu.SurfaceGetCurrentTextureStatus{wgpu.SurfaceGetCurrentTextureStatusError, 0x7} {
		if _, err := acquireStatus(native); err == nil {
			t.Errorf("wgpu-native's status %#x maps to no error", uint32(native))
		}
	}
}
