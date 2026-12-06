//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// computePass is wgpu-native's compute pass of encoder, as gfx's; its handle
// is zero for a pass that reached no compute pass, its encoder's error
// recorded. A command records nothing once the encoder has an error, and its
// calls go through the device's caller, under the device's mutex.
type computePass struct {
	encoder *commandEncoder
	handle  wgpu.ComputePassEncoder
}

// End ends and releases wgpu-native's compute pass.
func (p computePass) End() {
	if c := p.encoder.lockPass(uintptr(p.handle)); c != nil {
		defer p.encoder.device.mutex.Unlock()
		c.ComputePassEncoderEnd(p.handle)
		c.ComputePassEncoderRelease(p.handle)
	}
}

// SetPipeline sets the pipeline stored at pipeline's index.
func (p computePass) SetPipeline(pipeline gfx.ComputePipeline) {
	if c := p.encoder.lockPass(uintptr(p.handle)); c != nil {
		defer p.encoder.device.mutex.Unlock()
		if stored := recorded(p.encoder, &p.encoder.device.computePipelines, pipeline, "compute pipeline"); stored != 0 {
			c.ComputePassEncoderSetPipeline(p.handle, stored)
		}
	}
}

// SetBindGroup sets the bind group stored at group's index at index, with
// dynamicOffsets.
func (p computePass) SetBindGroup(index uint32, group gfx.BindGroup, dynamicOffsets []uint32) {
	if c := p.encoder.lockPass(uintptr(p.handle)); c != nil {
		defer p.encoder.device.mutex.Unlock()
		if stored := recorded(p.encoder, &p.encoder.device.bindGroups, group, "bind group"); stored != 0 {
			c.ComputePassEncoderSetBindGroup(p.handle, index, stored, offsets(c, dynamicOffsets))
		}
	}
}

func (p computePass) Dispatch(x, y, z uint32) {
	if c := p.encoder.lockPass(uintptr(p.handle)); c != nil {
		defer p.encoder.device.mutex.Unlock()
		if p.encoder.err == nil {
			c.ComputePassEncoderDispatchWorkgroups(p.handle, x, y, z)
		}
	}
}

// DispatchIndirect dispatches with the workgroup counts at offset in the
// buffer stored at buffer's index.
func (p computePass) DispatchIndirect(buffer gfx.Buffer, offset uint64) {
	if c := p.encoder.lockPass(uintptr(p.handle)); c != nil {
		defer p.encoder.device.mutex.Unlock()
		if stored := p.encoder.buffer(buffer); stored != 0 {
			c.ComputePassEncoderDispatchWorkgroupsIndirect(p.handle, stored, offset)
		}
	}
}
