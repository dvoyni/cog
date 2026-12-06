//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"fmt"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// bufferBindingTypes, samplerBindingTypes, textureSampleTypes and
// storageTextureAccesses are wgpu-native's binding types by gfx's: gfx's zero
// is webgpu.h's BindingNotUsed, and webgpu.h numbers the others one past
// gfx, after its own Undefined.
var (
	bufferBindingTypes = map[gfx.BufferBindingType]wgpu.BufferBindingType{
		gfx.BufferBindingTypeUndefined:       wgpu.BufferBindingTypeBindingNotUsed,
		gfx.BufferBindingTypeUniform:         wgpu.BufferBindingTypeUniform,
		gfx.BufferBindingTypeStorage:         wgpu.BufferBindingTypeStorage,
		gfx.BufferBindingTypeReadOnlyStorage: wgpu.BufferBindingTypeReadOnlyStorage,
	}
	samplerBindingTypes = map[gfx.SamplerBindingType]wgpu.SamplerBindingType{
		gfx.SamplerBindingTypeUndefined:    wgpu.SamplerBindingTypeBindingNotUsed,
		gfx.SamplerBindingTypeFiltering:    wgpu.SamplerBindingTypeFiltering,
		gfx.SamplerBindingTypeNonFiltering: wgpu.SamplerBindingTypeNonFiltering,
		gfx.SamplerBindingTypeComparison:   wgpu.SamplerBindingTypeComparison,
	}
	textureSampleTypes = map[gfx.TextureSampleType]wgpu.TextureSampleType{
		gfx.TextureSampleTypeUndefined:         wgpu.TextureSampleTypeBindingNotUsed,
		gfx.TextureSampleTypeFloat:             wgpu.TextureSampleTypeFloat,
		gfx.TextureSampleTypeUnfilterableFloat: wgpu.TextureSampleTypeUnfilterableFloat,
		gfx.TextureSampleTypeDepth:             wgpu.TextureSampleTypeDepth,
		gfx.TextureSampleTypeSint:              wgpu.TextureSampleTypeSint,
		gfx.TextureSampleTypeUint:              wgpu.TextureSampleTypeUint,
	}
	storageTextureAccesses = map[gfx.StorageTextureAccess]wgpu.StorageTextureAccess{
		gfx.StorageTextureAccessUndefined: wgpu.StorageTextureAccessBindingNotUsed,
		gfx.StorageTextureAccessWriteOnly: wgpu.StorageTextureAccessWriteOnly,
		gfx.StorageTextureAccessReadOnly:  wgpu.StorageTextureAccessReadOnly,
		gfx.StorageTextureAccessReadWrite: wgpu.StorageTextureAccessReadWrite,
	}
)

// CreateBindGroupLayout creates wgpu-native's layout and stores it at
// layout's index. An entry's binding of a zero type is none, and a zero view
// dimension is 2D, as WebGPU's default is. What wgpu-native aborts on
// answers an error instead: an entry binding nothing, a visibility beyond
// the three stages, a value of an enum that names none, a storage texture of
// no format, and a minimum binding size of math.MaxUint64.
func (d *device) CreateBindGroupLayout(layout gfx.BindGroupLayout, descriptor gfx.BindGroupLayoutDescriptor) error {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	if d.lost.Load() {
		return gfx.ErrDeviceLost
	}
	c := &d.caller
	c.Reset()
	var cv conversion
	entries := wgpu.Slice[wgpu.BindGroupLayoutEntry](c, len(descriptor.Entries))
	for index, entry := range descriptor.Entries {
		entries[index] = bindGroupLayoutEntry(&cv, entry)
	}
	if cv.err != nil {
		return cv.err
	}
	native := wgpu.New[wgpu.BindGroupLayoutDescriptor](c)
	native.Label = c.String(descriptor.Label)
	native.EntryCount = uintptr(len(entries))
	native.Entries = addressOf(entries)
	*d.bindGroupLayouts.Grow(layout.Index()) = c.DeviceCreateBindGroupLayout(d.handle, native)
	return d.lossError()
}

// bindGroupLayoutEntry answers gfx's layout entry as wgpu-native's, failing
// cv on what wgpu-native aborts on.
func bindGroupLayoutEntry(cv *conversion, entry gfx.BindGroupLayoutEntry) wgpu.BindGroupLayoutEntry {
	if entry.Visibility&^(gfx.ShaderStageFlagVertex|gfx.ShaderStageFlagFragment|gfx.ShaderStageFlagCompute) != 0 {
		cv.failf("binding %d is visible to the stages %#x, beyond the vertex, fragment and compute ones", entry.Binding, entry.Visibility)
	}
	if entry.Buffer.MinBindingSize == wgpu.WholeSize {
		cv.failf("binding %d's minimum size is math.MaxUint64, which wgpu-native refuses", entry.Binding)
	}
	native := wgpu.BindGroupLayoutEntry{
		Binding:    entry.Binding,
		Visibility: wgpu.ShaderStage(entry.Visibility),
		Buffer: wgpu.BufferBindingLayout{
			Type:             tabled(cv, bufferBindingTypes, entry.Buffer.Type, "buffer binding type"),
			HasDynamicOffset: boolean[wgpu.Bool](entry.Buffer.HasDynamicOffset),
			MinBindingSize:   entry.Buffer.MinBindingSize,
		},
		Sampler: wgpu.SamplerBindingLayout{Type: tabled(cv, samplerBindingTypes, entry.Sampler.Type, "sampler binding type")},
		Texture: wgpu.TextureBindingLayout{
			SampleType:    tabled(cv, textureSampleTypes, entry.Texture.SampleType, "texture sample type"),
			ViewDimension: bindingViewDimension(cv, entry.Texture.ViewDimension),
			Multisampled:  boolean[wgpu.Bool](entry.Texture.Multisampled),
		},
		StorageTexture: wgpu.StorageTextureBindingLayout{
			Access:        tabled(cv, storageTextureAccesses, entry.StorageTexture.Access, "storage texture access"),
			Format:        wgpu.TextureFormat(entry.StorageTexture.Format),
			ViewDimension: bindingViewDimension(cv, entry.StorageTexture.ViewDimension),
		},
	}
	if native.StorageTexture.Access != wgpu.StorageTextureAccessBindingNotUsed && !knownFormat(entry.StorageTexture.Format) {
		cv.failf("binding %d is a storage texture of the format %d, which names none", entry.Binding, entry.StorageTexture.Format)
	}
	if native.Buffer.Type == wgpu.BufferBindingTypeBindingNotUsed && native.Sampler.Type == wgpu.SamplerBindingTypeBindingNotUsed &&
		native.Texture.SampleType == wgpu.TextureSampleTypeBindingNotUsed && native.StorageTexture.Access == wgpu.StorageTextureAccessBindingNotUsed {
		cv.failf("binding %d binds nothing: its buffer, sampler, texture and storage texture are all zero", entry.Binding)
	}
	return native
}

// bindingViewDimension answers a binding's view dimension as wgpu-native's,
// zero being 2D, WebGPU's default, since wgpu-native aborts on none.
func bindingViewDimension(cv *conversion, dimension gfx.TextureViewDimension) wgpu.TextureViewDimension {
	if dimension == gfx.TextureViewDimensionUndefined {
		return wgpu.TextureViewDimension2D
	}
	return numbered[wgpu.TextureViewDimension](cv, dimension, gfx.TextureViewDimension3D, "texture view dimension")
}

// ReleaseBindGroupLayout releases the layout stored at layout's index;
// wgpu-native keeps it while a bind group or pipeline layout of it lives.
func (d *device) ReleaseBindGroupLayout(layout gfx.BindGroupLayout) {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	releaseAt(&d.bindGroupLayouts, layout.Index(), d.caller.BindGroupLayoutRelease)
}

// CreateBindGroup creates wgpu-native's bind group over the layout, and of
// the buffers, samplers and views, stored at the descriptor's indexes, and
// stores it at group's index. A zero Size is the rest of the buffer. An entry
// binding nothing answers an error: wgpu-native aborts on one.
func (d *device) CreateBindGroup(group gfx.BindGroup, descriptor gfx.BindGroupDescriptor) error {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	if d.lost.Load() {
		return gfx.ErrDeviceLost
	}
	layout, err := stored(&d.bindGroupLayouts, descriptor.Layout, "bind group layout")
	if err != nil {
		return err
	}
	c := &d.caller
	c.Reset()
	entries := wgpu.Slice[wgpu.BindGroupEntry](c, len(descriptor.Entries))
	var buffers []usedBuffer
	for index, entry := range descriptor.Entries {
		if entries[index], err = d.bindGroupEntry(entry); err != nil {
			return err
		}
		if entries[index].Buffer != 0 {
			buffers = append(buffers, usedBuffer{handle: entry.Buffer, native: entries[index].Buffer})
		}
	}
	native := wgpu.New[wgpu.BindGroupDescriptor](c)
	native.Label = c.String(descriptor.Label)
	native.Layout = layout
	native.EntryCount = uintptr(len(entries))
	native.Entries = addressOf(entries)
	*d.bindGroups.Grow(group.Index()) = c.DeviceCreateBindGroup(d.handle, native)
	*d.bindGroupBuffers.Grow(group.Index()) = buffers
	return d.lossError()
}

// bindGroupEntry answers gfx's bind group entry as wgpu-native's, of the
// objects stored at its indexes, under the device's mutex.
func (d *device) bindGroupEntry(entry gfx.BindGroupEntry) (wgpu.BindGroupEntry, error) {
	native := wgpu.BindGroupEntry{Binding: entry.Binding}
	var err error
	switch {
	case entry.Buffer != (gfx.Buffer{}):
		var slot *buffer
		if slot, err = d.storedBuffer(entry.Buffer); err == nil {
			native.Buffer, native.Offset, native.Size = slot.handle, entry.Offset, entry.Size
			if native.Size == 0 {
				native.Size = wgpu.WholeSize
			}
		}
	case entry.Sampler != (gfx.Sampler{}):
		native.Sampler, err = stored(&d.samplers, entry.Sampler, "sampler")
	case entry.TextureView != (gfx.TextureView{}):
		native.TextureView, err = stored(&d.textureViews, entry.TextureView, "texture view")
	default:
		err = fmt.Errorf("wgpunative: binding %d of the bind group binds nothing", entry.Binding)
	}
	return native, err
}

// ReleaseBindGroup releases the bind group stored at group's index;
// wgpu-native keeps it while a submit using it lives.
func (d *device) ReleaseBindGroup(group gfx.BindGroup) {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	releaseAt(&d.bindGroups, group.Index(), d.caller.BindGroupRelease)
	if slot := d.bindGroupBuffers.At(group.Index()); slot != nil {
		*slot = nil
	}
}

// CreatePipelineLayout creates wgpu-native's layout of the bind group layouts
// stored at the descriptor's indexes, and stores it at layout's index.
func (d *device) CreatePipelineLayout(layout gfx.PipelineLayout, descriptor gfx.PipelineLayoutDescriptor) error {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	if d.lost.Load() {
		return gfx.ErrDeviceLost
	}
	c := &d.caller
	c.Reset()
	groupLayouts := wgpu.Slice[wgpu.BindGroupLayout](c, len(descriptor.BindGroupLayouts))
	for group, groupLayout := range descriptor.BindGroupLayouts {
		var err error
		if groupLayouts[group], err = stored(&d.bindGroupLayouts, groupLayout, "bind group layout"); err != nil {
			return err
		}
	}
	native := wgpu.New[wgpu.PipelineLayoutDescriptor](c)
	native.Label = c.String(descriptor.Label)
	native.BindGroupLayoutCount = uintptr(len(groupLayouts))
	native.BindGroupLayouts = addressOf(groupLayouts)
	*d.pipelineLayouts.Grow(layout.Index()) = c.DeviceCreatePipelineLayout(d.handle, native)
	return d.lossError()
}

// ReleasePipelineLayout releases the layout stored at layout's index;
// wgpu-native keeps it while a pipeline over it lives.
func (d *device) ReleasePipelineLayout(layout gfx.PipelineLayout) {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	releaseAt(&d.pipelineLayouts, layout.Index(), d.caller.PipelineLayoutRelease)
}
