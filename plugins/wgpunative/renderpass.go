//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"fmt"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// renderPass is wgpu-native's render pass of encoder, as gfx's; its handle
// is zero for a pass that reached no render pass, its encoder's error
// recorded. A command records nothing once the encoder has an error, and its
// calls go through the device's caller, under the device's mutex.
type renderPass struct {
	encoder *commandEncoder
	handle  wgpu.RenderPassEncoder
}

// End ends and releases wgpu-native's render pass.
func (p renderPass) End() {
	if c := p.encoder.lockPass(uintptr(p.handle)); c != nil {
		defer p.encoder.device.mutex.Unlock()
		c.RenderPassEncoderEnd(p.handle)
		c.RenderPassEncoderRelease(p.handle)
	}
}

// SetPipeline sets the pipeline stored at pipeline's index.
func (p renderPass) SetPipeline(pipeline gfx.RenderPipeline) {
	if c := p.encoder.lockPass(uintptr(p.handle)); c != nil {
		defer p.encoder.device.mutex.Unlock()
		if stored := recorded(p.encoder, &p.encoder.device.renderPipelines, pipeline, "render pipeline"); stored != 0 {
			c.RenderPassEncoderSetPipeline(p.handle, stored)
		}
	}
}

// SetBindGroup sets the bind group stored at group's index at index, with
// dynamicOffsets.
func (p renderPass) SetBindGroup(index uint32, group gfx.BindGroup, dynamicOffsets []uint32) {
	if c := p.encoder.lockPass(uintptr(p.handle)); c != nil {
		defer p.encoder.device.mutex.Unlock()
		if stored := p.encoder.bindGroup(group); stored != 0 {
			c.RenderPassEncoderSetBindGroup(p.handle, index, stored, offsets(c, dynamicOffsets))
		}
	}
}

// SetVertexBuffer sets the rest of the buffer stored at buffer's index, from
// offset, in slot.
func (p renderPass) SetVertexBuffer(slot uint32, buffer gfx.Buffer, offset uint64) {
	if c := p.encoder.lockPass(uintptr(p.handle)); c != nil {
		defer p.encoder.device.mutex.Unlock()
		if stored := p.encoder.buffer(buffer); stored != 0 {
			c.RenderPassEncoderSetVertexBuffer(p.handle, slot, stored, offset, wgpu.WholeSize)
		}
	}
}

// SetIndexBuffer sets the rest of the buffer stored at buffer's index, from
// offset, as the index buffer of format. A format naming neither width is an
// error: wgpu-native aborts on one.
func (p renderPass) SetIndexBuffer(buffer gfx.Buffer, format gfx.IndexFormat, offset uint64) {
	if c := p.encoder.lockPass(uintptr(p.handle)); c != nil {
		defer p.encoder.device.mutex.Unlock()
		if format != gfx.IndexFormatUint16 && format != gfx.IndexFormatUint32 {
			p.encoder.fail(fmt.Errorf("wgpunative: the index format %d names neither width", format))
		}
		if stored := p.encoder.buffer(buffer); stored != 0 {
			c.RenderPassEncoderSetIndexBuffer(p.handle, stored, wgpu.IndexFormat(format), offset, wgpu.WholeSize)
		}
	}
}

func (p renderPass) SetViewport(viewport gfx.Viewport) {
	if c := p.encoder.lockPass(uintptr(p.handle)); c != nil {
		defer p.encoder.device.mutex.Unlock()
		if p.encoder.err == nil {
			c.RenderPassEncoderSetViewport(p.handle, viewport.X, viewport.Y, viewport.Width, viewport.Height, viewport.MinDepth, viewport.MaxDepth)
		}
	}
}

func (p renderPass) SetScissorRect(rectangle gfx.ScissorRect) {
	if c := p.encoder.lockPass(uintptr(p.handle)); c != nil {
		defer p.encoder.device.mutex.Unlock()
		if p.encoder.err == nil {
			c.RenderPassEncoderSetScissorRect(p.handle, rectangle.X, rectangle.Y, rectangle.Width, rectangle.Height)
		}
	}
}

func (p renderPass) SetBlendConstant(color gfx.Color) {
	if c := p.encoder.lockPass(uintptr(p.handle)); c != nil {
		defer p.encoder.device.mutex.Unlock()
		if p.encoder.err == nil {
			c.Reset()
			native := wgpu.New[wgpu.Color](c)
			*native = wgpu.Color{R: color.R, G: color.G, B: color.B, A: color.A}
			c.RenderPassEncoderSetBlendConstant(p.handle, native)
		}
	}
}

func (p renderPass) SetStencilReference(reference uint32) {
	if c := p.encoder.lockPass(uintptr(p.handle)); c != nil {
		defer p.encoder.device.mutex.Unlock()
		if p.encoder.err == nil {
			c.RenderPassEncoderSetStencilReference(p.handle, reference)
		}
	}
}

func (p renderPass) Draw(arguments gfx.DrawArgs) {
	if c := p.encoder.lockPass(uintptr(p.handle)); c != nil {
		defer p.encoder.device.mutex.Unlock()
		if p.encoder.err == nil {
			c.RenderPassEncoderDraw(p.handle, arguments.VertexCount, arguments.InstanceCount, arguments.FirstVertex, arguments.FirstInstance)
		}
	}
}

func (p renderPass) DrawIndexed(arguments gfx.DrawIndexedArgs) {
	if c := p.encoder.lockPass(uintptr(p.handle)); c != nil {
		defer p.encoder.device.mutex.Unlock()
		if p.encoder.err == nil {
			c.RenderPassEncoderDrawIndexed(p.handle, arguments.IndexCount, arguments.InstanceCount, arguments.FirstIndex, arguments.BaseVertex, arguments.FirstInstance)
		}
	}
}

// DrawIndirect draws with the arguments at offset in the buffer stored at
// buffer's index, as the other indirect draws do.
func (p renderPass) DrawIndirect(buffer gfx.Buffer, offset uint64) {
	if c := p.encoder.lockPass(uintptr(p.handle)); c != nil {
		defer p.encoder.device.mutex.Unlock()
		if stored := p.encoder.buffer(buffer); stored != 0 {
			c.RenderPassEncoderDrawIndirect(p.handle, stored, offset)
		}
	}
}

func (p renderPass) DrawIndexedIndirect(buffer gfx.Buffer, offset uint64) {
	if c := p.encoder.lockPass(uintptr(p.handle)); c != nil {
		defer p.encoder.device.mutex.Unlock()
		if stored := p.encoder.buffer(buffer); stored != 0 {
			c.RenderPassEncoderDrawIndexedIndirect(p.handle, stored, offset)
		}
	}
}

// MultiDrawIndirect draws drawCount times, with the arguments from offset in
// the buffer stored at buffer's index, through wgpu.h's multi-draw, as
// MultiDrawIndexedIndirect does.
func (p renderPass) MultiDrawIndirect(buffer gfx.Buffer, offset uint64, drawCount uint32) {
	if c := p.encoder.lockPass(uintptr(p.handle)); c != nil {
		defer p.encoder.device.mutex.Unlock()
		if stored := p.encoder.buffer(buffer); stored != 0 {
			c.RenderPassEncoderMultiDrawIndirect(p.handle, stored, offset, drawCount)
		}
	}
}

func (p renderPass) MultiDrawIndexedIndirect(buffer gfx.Buffer, offset uint64, drawCount uint32) {
	if c := p.encoder.lockPass(uintptr(p.handle)); c != nil {
		defer p.encoder.device.mutex.Unlock()
		if stored := p.encoder.buffer(buffer); stored != 0 {
			c.RenderPassEncoderMultiDrawIndexedIndirect(p.handle, stored, offset, drawCount)
		}
	}
}

// bindGroup answers the bind group stored at group's index for a command,
// and adds its buffers to those the encoder uses, or zero once the encoder
// has an error, recording one when it holds none, under the device's mutex.
func (e *commandEncoder) bindGroup(group gfx.BindGroup) wgpu.BindGroup {
	stored := recorded(e, &e.device.bindGroups, group, "bind group")
	if stored != 0 {
		e.used.addGroup(group, *e.device.bindGroupBuffers.At(group.Index()))
	}
	return stored
}

// offsets answers dynamicOffsets copied into c's block.
func offsets(c *wgpu.Caller, dynamicOffsets []uint32) []uint32 {
	c.Reset()
	copied := wgpu.Slice[uint32](c, len(dynamicOffsets))
	copy(copied, dynamicOffsets)
	return copied
}
