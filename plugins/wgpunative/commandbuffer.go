//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import "github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"

// commandBuffer is a finished wgpu-native command buffer of device, as gfx's,
// which Submit releases once submitted.
type commandBuffer struct {
	device *device
	handle wgpu.CommandBuffer
}

// Release releases a command buffer that will not be submitted.
func (b commandBuffer) Release() {
	b.device.mutex.Lock()
	defer b.device.mutex.Unlock()
	b.device.caller.CommandBufferRelease(b.handle)
}
