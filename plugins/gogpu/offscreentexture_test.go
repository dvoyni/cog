package gogpu

import (
	"bytes"
	"testing"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/wgpu"
	"github.com/gogpu/gputypes"
)

func TestACapturedFrameOfAnRGBA8UnormSurfaceIsDrawnOntoItTexelForTexel(t *testing.T) {
	d := &device{device: requestSoftwareDevice(t)}
	t.Cleanup(d.Release)
	offscreen, err := d.newOffscreenTexture(gfx.SurfaceConfiguration{Format: gfx.TextureFormatRGBA8Unorm, PresentMode: gfx.PresentModeFifo, Width: 2, Height: 1})
	if err != nil {
		t.Fatalf("newOffscreenTexture: %v", err)
	}
	defer offscreen.destroy()
	if format := offscreen.texture.Format(); format != gputypes.TextureFormatRGBA8Unorm {
		t.Errorf("the offscreen texture is %v, want RGBA8Unorm, the surface's", format)
	}
	// Red, which a swap of red and blue would turn blue.
	clearTexture(t, d.device, offscreen.view, gputypes.Color{R: 1, A: 1})
	surface, err := d.device.CreateTexture(&wgpu.TextureDescriptor{
		Label:         "surface",
		Size:          wgpu.Extent3D{Width: 2, Height: 1, DepthOrArrayLayers: 1},
		MipLevelCount: 1,
		SampleCount:   1,
		Dimension:     gputypes.TextureDimension2D,
		Format:        gputypes.TextureFormatRGBA8Unorm,
		Usage:         gputypes.TextureUsageRenderAttachment | gputypes.TextureUsageCopySrc,
	})
	if err != nil {
		t.Fatalf("CreateTexture: %v", err)
	}
	defer surface.Release()
	surfaceView, err := d.device.CreateTextureView(surface, nil)
	if err != nil {
		t.Fatalf("CreateTextureView: %v", err)
	}
	defer surfaceView.Release()

	if err := d.drawOffscreenTexture(offscreen, surfaceView); err != nil {
		t.Fatalf("drawOffscreenTexture: %v", err)
	}

	red := []byte{255, 0, 0, 255, 255, 0, 0, 255}
	if drawn := readTexture(t, d.device, surface, 2); !bytes.Equal(drawn, red) {
		t.Errorf("the surface holds %v, want %v, the offscreen texture's red", drawn, red)
	}
}

// clearTexture clears view to color with a render pass, and submits it.
func clearTexture(t *testing.T, device *wgpu.Device, view *wgpu.TextureView, color gputypes.Color) {
	t.Helper()
	encoder, err := device.CreateCommandEncoder(&wgpu.CommandEncoderDescriptor{Label: "clear"})
	if err != nil {
		t.Fatalf("CreateCommandEncoder: %v", err)
	}
	pass, err := encoder.BeginRenderPass(&wgpu.RenderPassDescriptor{
		Label: "clear",
		ColorAttachments: []wgpu.RenderPassColorAttachment{{
			View: view, LoadOp: gputypes.LoadOpClear, StoreOp: gputypes.StoreOpStore, ClearValue: color,
		}},
	})
	if err != nil {
		t.Fatalf("BeginRenderPass: %v", err)
	}
	if err := pass.End(); err != nil {
		t.Fatalf("End: %v", err)
	}
	commandBuffer, err := encoder.Finish()
	if err != nil {
		t.Fatalf("Finish: %v", err)
	}
	if _, err := device.Queue().Submit(commandBuffer); err != nil {
		t.Fatalf("Submit: %v", err)
	}
}

// requestSoftwareDevice answers a device on wgpu's software adapter,
// released with its adapter and instance when the test ends.
func requestSoftwareDevice(t *testing.T) *wgpu.Device {
	t.Helper()
	instance, err := wgpu.CreateInstance(nil)
	if err != nil {
		t.Fatalf("CreateInstance: %v", err)
	}
	t.Cleanup(instance.Release)
	adapter, err := instance.RequestAdapter(&wgpu.RequestAdapterOptions{ForceFallbackAdapter: true})
	if err != nil {
		t.Fatalf("RequestAdapter: %v", err)
	}
	t.Cleanup(adapter.Release)
	device, err := adapter.RequestDevice(nil)
	if err != nil {
		t.Fatalf("RequestDevice: %v", err)
	}
	t.Cleanup(device.Release)
	return device
}

// readTexture answers the texels of texture's first row, width texels of 4
// bytes, copied into a buffer once the submits before it finish.
func readTexture(t *testing.T, device *wgpu.Device, texture *wgpu.Texture, width uint32) []byte {
	t.Helper()
	const bytesPerRow = 256
	buffer, err := device.CreateBuffer(&wgpu.BufferDescriptor{Label: "readback", Size: bytesPerRow, Usage: wgpu.BufferUsageCopyDst | wgpu.BufferUsageMapRead})
	if err != nil {
		t.Fatalf("CreateBuffer: %v", err)
	}
	defer buffer.Release()
	encoder, err := device.CreateCommandEncoder(&wgpu.CommandEncoderDescriptor{Label: "readback"})
	if err != nil {
		t.Fatalf("CreateCommandEncoder: %v", err)
	}
	encoder.CopyTextureToBuffer(texture, buffer, []wgpu.BufferTextureCopy{{
		TextureBase:  wgpu.ImageCopyTexture{Texture: texture, Aspect: gputypes.TextureAspectAll},
		BufferLayout: wgpu.ImageDataLayout{BytesPerRow: bytesPerRow, RowsPerImage: 1},
		Size:         wgpu.Extent3D{Width: width, Height: 1, DepthOrArrayLayers: 1},
	}})
	commandBuffer, err := encoder.Finish()
	if err != nil {
		t.Fatalf("Finish: %v", err)
	}
	if _, err := device.Queue().Submit(commandBuffer); err != nil {
		t.Fatalf("Submit: %v", err)
	}
	device.Poll(wgpu.PollWait)
	pending, err := buffer.MapAsync(wgpu.MapModeRead, 0, bytesPerRow)
	if err != nil {
		t.Fatalf("MapAsync: %v", err)
	}
	device.Poll(wgpu.PollWait)
	if ready, err := pending.Status(); !ready || err != nil {
		t.Fatalf("the readback's map is ready %v, %v", ready, err)
	}
	mapped, err := buffer.MappedRange(0, bytesPerRow)
	if err != nil {
		t.Fatalf("MappedRange: %v", err)
	}
	defer mapped.Release()
	return bytes.Clone(mapped.Bytes()[:width*4])
}
