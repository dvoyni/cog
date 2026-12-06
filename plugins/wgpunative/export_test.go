//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"fmt"
	"sync/atomic"
	"testing"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// The gogpu plugin's test shaders reflection_test.go holds, and the layout
// WebGPU's "auto" builds of BindingsWGSL's group 1.
const (
	BindingsWGSL = bindingsWGSL
	CoveringWGSL = coveringWGSL
	PickingWGSL  = pickingWGSL
	SharedWGSL   = sharedWGSL
)

var BindingsLayout = bindingsLayout

// HideHardwareAdapters has every request for a hardware adapter find none
// until t ends, as on a machine with no GPU, and answers how many requests
// for the software adapter have been made since, which still reach
// wgpu-native.
func HideHardwareAdapters(t *testing.T) (fallbackRequests func() int) {
	return countFallbackRequests(t, true)
}

// AnswerCPUAdapters has every adapter wgpu-native answers until t ends read
// as a CPU one, as on a machine whose only Vulkan device is lavapipe, which
// the request for a hardware adapter answers, and answers how many requests
// for the software adapter have been made since.
func AnswerCPUAdapters(t *testing.T) (fallbackRequests func() int) {
	info := adapterInfo
	t.Cleanup(func() { adapterInfo = info })
	adapterInfo = func(native *wgpu.AdapterInfo) gfx.AdapterInfo {
		answered := info(native)
		answered.DeviceType = gfx.DeviceTypeCPU
		return answered
	}
	return countFallbackRequests(t, false)
}

// countFallbackRequests counts the requests for the software adapter until t
// ends, and has every request for a hardware adapter find none if hide is
// set.
func countFallbackRequests(t *testing.T, hide bool) func() int {
	request := requestAdapter
	t.Cleanup(func() { requestAdapter = request })
	var count atomic.Int32
	requestAdapter = func(c *wgpu.Caller, instance wgpu.Instance, preference gfx.PowerPreference, backendType wgpu.BackendType, fallback bool) (wgpu.Adapter, error) {
		if fallback {
			count.Add(1)
		} else if hide {
			return 0, fmt.Errorf("%w: the test hides the hardware adapters", ErrNoAdapter)
		}
		return request(c, instance, preference, backendType, fallback)
	}
	return func() int { return int(count.Load()) }
}
