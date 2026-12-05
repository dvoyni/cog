//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"fmt"
	"sync/atomic"
	"testing"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// HideHardwareAdapters has every request for a hardware adapter find none
// until t ends, as on a machine with no GPU, and answers how many requests
// for the software adapter have been made since, which still reach
// wgpu-native.
func HideHardwareAdapters(t *testing.T) (fallbackRequests func() int) {
	request := requestAdapter
	t.Cleanup(func() { requestAdapter = request })
	var count atomic.Int32
	requestAdapter = func(c *wgpu.Caller, instance wgpu.Instance, preference gfx.PowerPreference, backendType wgpu.BackendType, fallback bool) (wgpu.Adapter, error) {
		if !fallback {
			return 0, fmt.Errorf("%w: the test hides the hardware adapters", ErrNoAdapter)
		}
		count.Add(1)
		return request(c, instance, preference, backendType, fallback)
	}
	return func() int { return int(count.Load()) }
}
