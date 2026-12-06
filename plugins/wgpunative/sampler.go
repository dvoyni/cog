//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// CreateSampler creates wgpu-native's sampler and stores it at sampler's
// index. A zero LodMaxClamp clamps nothing, 32 as WebGPU's default is, and a
// zero Anisotropy is one; wgpu-native takes a zero address mode as clamping
// to the edge, a zero filter as the nearest and a zero Compare as none.
func (d *device) CreateSampler(sampler gfx.Sampler, descriptor gfx.SamplerDescriptor) error {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	if d.lost.Load() {
		return gfx.ErrDeviceLost
	}
	c := &d.caller
	c.Reset()
	native := wgpu.New[wgpu.SamplerDescriptor](c)
	native.Label = c.String(descriptor.Label)
	native.AddressModeU = wgpu.AddressMode(descriptor.AddressModeU)
	native.AddressModeV = wgpu.AddressMode(descriptor.AddressModeV)
	native.AddressModeW = wgpu.AddressMode(descriptor.AddressModeW)
	native.MagFilter = wgpu.FilterMode(descriptor.MagFilter)
	native.MinFilter = wgpu.FilterMode(descriptor.MinFilter)
	native.MipmapFilter = wgpu.MipmapFilterMode(descriptor.MipmapFilter)
	native.LodMinClamp = descriptor.LodMinClamp
	native.LodMaxClamp = descriptor.LodMaxClamp
	if native.LodMaxClamp == 0 {
		native.LodMaxClamp = 32
	}
	native.Compare = wgpu.CompareFunction(descriptor.Compare)
	native.MaxAnisotropy = max(descriptor.Anisotropy, 1)
	*d.samplers.Grow(sampler.Index()) = c.DeviceCreateSampler(d.handle, native)
	return d.lossError()
}

// ReleaseSampler releases the sampler stored at sampler's index; wgpu-native
// keeps it while a bind group or a submit using it lives.
func (d *device) ReleaseSampler(sampler gfx.Sampler) {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	releaseAt(&d.samplers, sampler.Index(), d.caller.SamplerRelease)
}
