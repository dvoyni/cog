//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"fmt"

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
// records render passes that clear, load and store color attachments; every
// other command is not built yet, and records an error naming the ticket
// that builds it. It keeps the first error recorded, which Finish answers;
// once it has one, no pass it begins reaches wgpu-native. Its calls go
// through the device's caller, under the device's mutex.
type commandEncoder struct {
	device *device
	handle wgpu.CommandEncoder
	err    error
}

// unbuilt keeps as the encoder's error, unless it has one, that command is
// not built yet.
func (e *commandEncoder) unbuilt(command string) {
	e.fail(unbuilt(command, encodersTicket))
}

// fail keeps err as the encoder's error, unless it has one.
func (e *commandEncoder) fail(err error) {
	if e.err == nil {
		e.err = err
	}
}

// BeginRenderPass begins wgpu-native's render pass on the color attachments'
// views, stored at their indexes. A view holding nothing is an error, and so
// are a resolve target, a depth-stencil attachment and timestamp writes, not
// built yet.
func (e *commandEncoder) BeginRenderPass(descriptor gfx.RenderPassDescriptor) gfx.RenderPassEncoder {
	if descriptor.DepthStencilAttachment.View != (gfx.TextureView{}) {
		e.unbuilt("a render pass's DepthStencilAttachment")
	}
	if descriptor.TimestampWrites != (gfx.PassTimestampWrites{}) {
		e.unbuilt("a render pass's TimestampWrites")
	}
	d := e.device
	d.mutex.Lock()
	defer d.mutex.Unlock()
	c := &d.caller
	c.Reset()
	attachments := wgpu.Slice[wgpu.RenderPassColorAttachment](c, len(descriptor.ColorAttachments))
	for index, attachment := range descriptor.ColorAttachments {
		if attachment.ResolveTarget != (gfx.TextureView{}) {
			e.unbuilt("a color attachment's ResolveTarget")
		}
		var view wgpu.TextureView
		if slot := d.textureViews.At(attachment.View.Index()); slot != nil {
			view = wgpu.TextureView(slot.Load())
		}
		if view == 0 {
			e.fail(fmt.Errorf("wgpunative: the color attachment %v holds no texture view", attachment.View))
		}
		attachments[index] = wgpu.RenderPassColorAttachment{
			View:       view,
			DepthSlice: wgpu.DepthSliceUndefined,
			LoadOp:     wgpu.LoadOp(attachment.LoadOp),
			StoreOp:    wgpu.StoreOp(attachment.StoreOp),
			ClearValue: wgpu.Color{R: attachment.ClearValue.R, G: attachment.ClearValue.G, B: attachment.ClearValue.B, A: attachment.ClearValue.A},
		}
	}
	if e.err != nil {
		return renderPass{encoder: e}
	}
	native := wgpu.New[wgpu.RenderPassDescriptor](c)
	native.Label = c.String(descriptor.Label)
	native.ColorAttachmentCount = uintptr(len(attachments))
	if len(attachments) > 0 {
		native.ColorAttachments = &attachments[0]
	}
	return renderPass{encoder: e, handle: c.CommandEncoderBeginRenderPass(e.handle, native)}
}

// BeginComputePass records an error: compute passes are not built yet.
func (e *commandEncoder) BeginComputePass(gfx.ComputePassDescriptor) gfx.ComputePassEncoder {
	e.unbuilt("BeginComputePass")
	return computePass{}
}

func (e *commandEncoder) ResolveQuerySet(gfx.QuerySet, uint32, uint32, gfx.Buffer, uint64) {
	e.unbuilt("ResolveQuerySet")
}
func (e *commandEncoder) CopyBufferToBuffer(gfx.Buffer, uint64, gfx.Buffer, uint64, uint64) {
	e.unbuilt("CopyBufferToBuffer")
}
func (e *commandEncoder) CopyBufferToTexture(gfx.Buffer, gfx.Texture, []gfx.BufferTextureCopy) {
	e.unbuilt("CopyBufferToTexture")
}
func (e *commandEncoder) CopyTextureToBuffer(gfx.Texture, gfx.Buffer, []gfx.BufferTextureCopy) {
	e.unbuilt("CopyTextureToBuffer")
}
func (e *commandEncoder) CopyTextureToTexture(gfx.Texture, gfx.Texture, []gfx.TextureCopy) {
	e.unbuilt("CopyTextureToTexture")
}
func (e *commandEncoder) ClearBuffer(gfx.Buffer, uint64, uint64) {
	e.unbuilt("ClearBuffer")
}

// Finish answers the commands recorded as a command buffer, or the first
// error recorded, releasing the encoder either way.
func (e *commandEncoder) Finish() (gfx.CommandBuffer, error) {
	d := e.device
	d.mutex.Lock()
	defer d.mutex.Unlock()
	defer d.caller.CommandEncoderRelease(e.handle)
	if e.err != nil {
		return nil, e.err
	}
	return commandBuffer{device: d, handle: d.caller.CommandEncoderFinish(e.handle, nil)}, nil
}

// DiscardEncoding releases the encoder, its commands unfinished.
func (e *commandEncoder) DiscardEncoding() {
	d := e.device
	d.mutex.Lock()
	defer d.mutex.Unlock()
	d.caller.CommandEncoderRelease(e.handle)
}

// renderPass is wgpu-native's render pass of encoder, as gfx's; its handle
// is zero for a pass that reached no render pass, its encoder's error
// recorded. Only its End is built: every other command records an error
// naming the ticket that builds it.
type renderPass struct {
	encoder *commandEncoder
	handle  wgpu.RenderPassEncoder
}

// End ends and releases wgpu-native's render pass.
func (p renderPass) End() {
	if p.handle == 0 {
		return
	}
	d := p.encoder.device
	d.mutex.Lock()
	defer d.mutex.Unlock()
	d.caller.RenderPassEncoderEnd(p.handle)
	d.caller.RenderPassEncoderRelease(p.handle)
}

func (p renderPass) SetPipeline(gfx.RenderPipeline) {
	p.encoder.unbuilt("SetPipeline")
}
func (p renderPass) SetBindGroup(uint32, gfx.BindGroup, []uint32) {
	p.encoder.unbuilt("SetBindGroup")
}
func (p renderPass) SetVertexBuffer(uint32, gfx.Buffer, uint64) {
	p.encoder.unbuilt("SetVertexBuffer")
}
func (p renderPass) SetIndexBuffer(gfx.Buffer, gfx.IndexFormat, uint64) {
	p.encoder.unbuilt("SetIndexBuffer")
}
func (p renderPass) SetViewport(gfx.Viewport) {
	p.encoder.unbuilt("SetViewport")
}
func (p renderPass) SetScissorRect(gfx.ScissorRect) {
	p.encoder.unbuilt("SetScissorRect")
}
func (p renderPass) SetBlendConstant(gfx.Color) {
	p.encoder.unbuilt("SetBlendConstant")
}
func (p renderPass) SetStencilReference(uint32) {
	p.encoder.unbuilt("SetStencilReference")
}
func (p renderPass) Draw(gfx.DrawArgs) { p.encoder.unbuilt("Draw") }
func (p renderPass) DrawIndexed(gfx.DrawIndexedArgs) {
	p.encoder.unbuilt("DrawIndexed")
}
func (p renderPass) DrawIndirect(gfx.Buffer, uint64) {
	p.encoder.unbuilt("DrawIndirect")
}
func (p renderPass) DrawIndexedIndirect(gfx.Buffer, uint64) {
	p.encoder.unbuilt("DrawIndexedIndirect")
}
func (p renderPass) MultiDrawIndirect(gfx.Buffer, uint64, uint32) {
	p.encoder.unbuilt("MultiDrawIndirect")
}
func (p renderPass) MultiDrawIndexedIndirect(gfx.Buffer, uint64, uint32) {
	p.encoder.unbuilt("MultiDrawIndexedIndirect")
}

// computePass is the compute pass BeginComputePass answers, recording
// nothing: compute passes are not built yet.
type computePass struct{}

func (computePass) SetPipeline(gfx.ComputePipeline)              {}
func (computePass) SetBindGroup(uint32, gfx.BindGroup, []uint32) {}
func (computePass) Dispatch(uint32, uint32, uint32)              {}
func (computePass) DispatchIndirect(gfx.Buffer, uint64)          {}
func (computePass) End()                                         {}
