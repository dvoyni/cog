//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"fmt"

	"github.com/dvoyni/cog/kernel/container"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// CreateCommandEncoder answers wgpu-native's command encoder as gfx's. A
// device lost answers gfx.ErrDeviceLost.
func (d *device) CreateCommandEncoder(descriptor gfx.CommandEncoderDescriptor) (gfx.StandaloneCommandEncoder, error) {
	if d.lost.Load() {
		return nil, gfx.ErrDeviceLost
	}
	d.mutex.Lock()
	defer d.mutex.Unlock()
	c := &d.caller
	c.Reset()
	native := wgpu.New[wgpu.CommandEncoderDescriptor](c)
	native.Label = c.String(descriptor.Label)
	return &commandEncoder{device: d, handle: c.DeviceCreateCommandEncoder(d.handle, native)}, nil
}

// commandEncoder is wgpu-native's command encoder of device, as gfx's. It
// keeps the first error a command met in Go, which Finish answers: a handle
// holding no object, or a value wgpu-native aborts on. Once it has one, it
// records nothing more, and no pass it begins reaches wgpu-native. Its calls
// go through the device's caller, under the device's mutex.
type commandEncoder struct {
	device *device
	handle wgpu.CommandEncoder
	err    error
	// used is every buffer its commands use, for Submit to leave out the
	// command buffer while one of them is mapped.
	used usedBuffers
}

// fail keeps err, unless nil, as the encoder's error, unless it has one.
func (e *commandEncoder) fail(err error) {
	if e.err == nil {
		e.err = err
	}
}

// BeginRenderPass begins wgpu-native's render pass on the attachments' views
// stored at their indexes, writing its timestamps into the query set stored
// at its TimestampWrites' index. An attachment's view holding nothing, the
// zero color view among them, is an error, and so are what wgpu-native
// aborts on: a color attachment's load or store op undefined, and an op
// naming none.
func (e *commandEncoder) BeginRenderPass(descriptor gfx.RenderPassDescriptor) gfx.RenderPassEncoder {
	d := e.device
	d.mutex.Lock()
	defer d.mutex.Unlock()
	c := &d.caller
	c.Reset()
	cv := conversion{}
	attachments := wgpu.Slice[wgpu.RenderPassColorAttachment](c, len(descriptor.ColorAttachments))
	for index, attachment := range descriptor.ColorAttachments {
		if attachment.LoadOp == gfx.LoadOpUndefined || attachment.StoreOp == gfx.StoreOpUndefined {
			cv.failf("color attachment %d's load op %d or store op %d is undefined", index, attachment.LoadOp, attachment.StoreOp)
		}
		attachments[index] = wgpu.RenderPassColorAttachment{
			View:       recorded(e, &d.textureViews, attachment.View, "texture view"),
			DepthSlice: wgpu.DepthSliceUndefined,
			LoadOp:     numbered[wgpu.LoadOp](&cv, attachment.LoadOp, gfx.LoadOpClear, "load op"),
			StoreOp:    numbered[wgpu.StoreOp](&cv, attachment.StoreOp, gfx.StoreOpDiscard, "store op"),
			ClearValue: wgpu.Color{R: attachment.ClearValue.R, G: attachment.ClearValue.G, B: attachment.ClearValue.B, A: attachment.ClearValue.A},
		}
		if attachment.ResolveTarget != (gfx.TextureView{}) {
			attachments[index].ResolveTarget = recorded(e, &d.textureViews, attachment.ResolveTarget, "texture view")
		}
	}
	native := wgpu.New[wgpu.RenderPassDescriptor](c)
	native.Label = c.String(descriptor.Label)
	native.ColorAttachmentCount = uintptr(len(attachments))
	native.ColorAttachments = addressOf(attachments)
	if attachment := descriptor.DepthStencilAttachment; attachment.View != (gfx.TextureView{}) {
		native.DepthStencilAttachment = wgpu.New[wgpu.RenderPassDepthStencilAttachment](c)
		*native.DepthStencilAttachment = wgpu.RenderPassDepthStencilAttachment{
			View:              recorded(e, &d.textureViews, attachment.View, "texture view"),
			DepthLoadOp:       numbered[wgpu.LoadOp](&cv, attachment.DepthLoadOp, gfx.LoadOpClear, "load op"),
			DepthStoreOp:      numbered[wgpu.StoreOp](&cv, attachment.DepthStoreOp, gfx.StoreOpDiscard, "store op"),
			DepthClearValue:   attachment.DepthClearValue,
			DepthReadOnly:     boolean[wgpu.Bool](attachment.DepthReadOnly),
			StencilLoadOp:     numbered[wgpu.LoadOp](&cv, attachment.StencilLoadOp, gfx.LoadOpClear, "load op"),
			StencilStoreOp:    numbered[wgpu.StoreOp](&cv, attachment.StencilStoreOp, gfx.StoreOpDiscard, "store op"),
			StencilClearValue: attachment.StencilClearValue,
			StencilReadOnly:   boolean[wgpu.Bool](attachment.StencilReadOnly),
		}
	}
	native.TimestampWrites = e.timestampWrites(descriptor.TimestampWrites)
	e.fail(cv.err)
	if e.err != nil {
		return renderPass{encoder: e}
	}
	return renderPass{encoder: e, handle: c.CommandEncoderBeginRenderPass(e.handle, native)}
}

// BeginComputePass begins wgpu-native's compute pass, writing its timestamps
// into the query set stored at its TimestampWrites' index.
func (e *commandEncoder) BeginComputePass(descriptor gfx.ComputePassDescriptor) gfx.ComputePassEncoder {
	d := e.device
	d.mutex.Lock()
	defer d.mutex.Unlock()
	c := &d.caller
	c.Reset()
	native := wgpu.New[wgpu.ComputePassDescriptor](c)
	native.Label = c.String(descriptor.Label)
	native.TimestampWrites = e.timestampWrites(descriptor.TimestampWrites)
	if e.err != nil {
		return computePass{encoder: e}
	}
	return computePass{encoder: e, handle: c.CommandEncoderBeginComputePass(e.handle, native)}
}

// lockPass locks the encoder's device and answers its caller, for a command
// of the pass of handle, unless handle is zero, a pass that did not begin,
// for which it answers nil; the caller unlocks the device after the command.
func (e *commandEncoder) lockPass(handle uintptr) *wgpu.Caller {
	if handle == 0 {
		return nil
	}
	e.device.mutex.Lock()
	return &e.device.caller
}

// timestampWrites answers writes as wgpu-native's, in the caller's block, of
// the query set stored at its index; nil for none, a zero query set.
func (e *commandEncoder) timestampWrites(writes gfx.PassTimestampWrites) *wgpu.PassTimestampWrites {
	if writes.QuerySet == (gfx.QuerySet{}) {
		return nil
	}
	native := wgpu.New[wgpu.PassTimestampWrites](&e.device.caller)
	*native = wgpu.PassTimestampWrites{
		QuerySet:                  recorded(e, &e.device.querySets, writes.QuerySet, "query set"),
		BeginningOfPassWriteIndex: writes.BeginningOfPassWriteIndex,
		EndOfPassWriteIndex:       writes.EndOfPassWriteIndex,
	}
	return native
}

// ResolveQuerySet records wgpu-native's resolve of the query set stored at
// querySet's index into the buffer stored at destination's.
func (e *commandEncoder) ResolveQuerySet(querySet gfx.QuerySet, firstQuery, queryCount uint32, destination gfx.Buffer, destinationOffset uint64) {
	d := e.device
	d.mutex.Lock()
	defer d.mutex.Unlock()
	resolved := recorded(e, &d.querySets, querySet, "query set")
	written := e.buffer(destination)
	if e.err == nil {
		d.caller.CommandEncoderResolveQuerySet(e.handle, resolved, firstQuery, queryCount, written, destinationOffset)
	}
}

// CopyBufferToBuffer records wgpu-native's copy between the buffers stored at
// source's and destination's indexes.
func (e *commandEncoder) CopyBufferToBuffer(source gfx.Buffer, sourceOffset uint64, destination gfx.Buffer, destinationOffset uint64, size uint64) {
	d := e.device
	d.mutex.Lock()
	defer d.mutex.Unlock()
	copied := e.buffer(source)
	written := e.buffer(destination)
	if e.err == nil {
		d.caller.CommandEncoderCopyBufferToBuffer(e.handle, copied, sourceOffset, written, destinationOffset, size)
	}
}

// CopyBufferToTexture records wgpu-native's copy of each region of the buffer
// stored at source's index into the texture stored at destination's,
// whatever texture its TextureBase names. A zero bytes per row or rows per
// image is none given, and an aspect naming none is an error: wgpu-native
// aborts on one.
func (e *commandEncoder) CopyBufferToTexture(source gfx.Buffer, destination gfx.Texture, regions []gfx.BufferTextureCopy) {
	d := e.device
	d.mutex.Lock()
	defer d.mutex.Unlock()
	copied := e.buffer(source)
	written := recorded(e, &d.textures, destination, "texture")
	c := &d.caller
	for _, region := range regions {
		c.Reset()
		cv := conversion{}
		to := texelCopyTexture(c, &cv, written, region.TextureBase)
		if e.fail(cv.err); e.err != nil {
			return
		}
		c.CommandEncoderCopyBufferToTexture(e.handle, texelCopyBuffer(c, copied, region.BufferLayout), to, extent(c, region.Size))
	}
}

// CopyTextureToBuffer records wgpu-native's copy of each region of the
// texture stored at source's index, whatever texture its TextureBase names,
// into the buffer stored at destination's, as CopyBufferToTexture does.
func (e *commandEncoder) CopyTextureToBuffer(source gfx.Texture, destination gfx.Buffer, regions []gfx.BufferTextureCopy) {
	d := e.device
	d.mutex.Lock()
	defer d.mutex.Unlock()
	copied := recorded(e, &d.textures, source, "texture")
	written := e.buffer(destination)
	c := &d.caller
	for _, region := range regions {
		c.Reset()
		cv := conversion{}
		from := texelCopyTexture(c, &cv, copied, region.TextureBase)
		if e.fail(cv.err); e.err != nil {
			return
		}
		c.CommandEncoderCopyTextureToBuffer(e.handle, from, texelCopyBuffer(c, written, region.BufferLayout), extent(c, region.Size))
	}
}

// CopyTextureToTexture records wgpu-native's copy of each region from the
// texture stored at source's index into the one at destination's, whatever
// textures it names. An aspect naming none is an error: wgpu-native aborts
// on one.
func (e *commandEncoder) CopyTextureToTexture(source, destination gfx.Texture, regions []gfx.TextureCopy) {
	d := e.device
	d.mutex.Lock()
	defer d.mutex.Unlock()
	copied := recorded(e, &d.textures, source, "texture")
	written := recorded(e, &d.textures, destination, "texture")
	c := &d.caller
	for _, region := range regions {
		c.Reset()
		cv := conversion{}
		from := texelCopyTexture(c, &cv, copied, region.Source)
		to := texelCopyTexture(c, &cv, written, region.Destination)
		if e.fail(cv.err); e.err != nil {
			return
		}
		c.CommandEncoderCopyTextureToTexture(e.handle, from, to, extent(c, region.Size))
	}
}

// ClearBuffer records wgpu-native's clear of size bytes from offset of the
// buffer stored at buffer's index. A zero size clears nothing, and records
// nothing: wgpu-native aborts on one.
func (e *commandEncoder) ClearBuffer(buffer gfx.Buffer, offset, size uint64) {
	d := e.device
	d.mutex.Lock()
	defer d.mutex.Unlock()
	cleared := e.buffer(buffer)
	if e.err == nil && size != 0 {
		d.caller.CommandEncoderClearBuffer(e.handle, cleared, offset, size)
	}
}

// Finish answers the commands recorded as a command buffer, or the first
// error recorded, releasing the encoder either way. A command buffer whose
// finish wgpu-native reported an error for is invalid, its error logged:
// Submit leaves it out, since a submit of it aborts.
func (e *commandEncoder) Finish() (gfx.CommandBuffer, error) {
	d := e.device
	d.mutex.Lock()
	defer d.mutex.Unlock()
	defer d.caller.CommandEncoderRelease(e.handle)
	if e.err != nil {
		return nil, e.err
	}
	logged := d.errors.Load()
	handle := d.caller.CommandEncoderFinish(e.handle, nil)
	return commandBuffer{device: d, handle: handle, used: e.used, invalid: d.errors.Load() != logged}, nil
}

// DiscardEncoding releases the encoder, its commands unfinished.
func (e *commandEncoder) DiscardEncoding() {
	d := e.device
	d.mutex.Lock()
	defer d.mutex.Unlock()
	d.caller.CommandEncoderRelease(e.handle)
}

// buffer answers the buffer stored at handle's index for a command, and adds
// it to those the encoder uses, or zero once the encoder has an error,
// recording one when handle is zero or its slot holds none, under the
// device's mutex.
func (e *commandEncoder) buffer(handle gfx.Buffer) wgpu.Buffer {
	if handle == (gfx.Buffer{}) {
		e.fail(fmt.Errorf("wgpunative: %v holds no buffer", handle))
	}
	if e.err != nil {
		return 0
	}
	slot, err := e.device.storedBuffer(handle)
	if err != nil {
		e.fail(err)
		return 0
	}
	e.used.add(usedBuffer{handle: handle, native: slot.handle})
	return slot.handle
}

// recorded answers the object stored in objects at handle's index for a
// command, or zero once the encoder has an error, recording one naming the
// object when handle is zero or its slot holds none, under the device's
// mutex.
func recorded[T ~uintptr, H interface {
	comparable
	Index() uint32
}](e *commandEncoder, objects *container.ObjectTable[T], handle H, object string) T {
	var zero H
	if handle == zero {
		e.fail(fmt.Errorf("wgpunative: %v holds no %s", handle, object))
	}
	if e.err != nil {
		return 0
	}
	stored, err := stored(objects, handle, object)
	e.fail(err)
	return stored
}
