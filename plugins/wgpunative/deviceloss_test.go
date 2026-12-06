//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative_test

import (
	"errors"
	"image"
	"image/color"
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/platform"
)

// TestAfterADeviceLossGfxRecoversAndDrawsAgainWithItsHandlesKept loses the
// device under a window gfx draws, the way prepareDeviceLoss has on this
// system, Vulkan's loss layer on Linux and DX12's RemoveDevice on Windows,
// and checks that gfx logs the loss alone, recovers, and draws the scene
// again through the pipeline it created before the loss, under its old
// handle.
func TestAfterADeviceLossGfxRecoversAndDrawsAgainWithItsHandlesKept(t *testing.T) {
	config, lose := prepareDeviceLoss(t)
	h := newHarness(t)
	h.mustSpawnWithWindows(pixelConfig(), config)
	window := h.openShownWindows(1)[0]
	h.mustDrawUntilFramed([]platform.Window{window}, nil)
	var framebuffer platform.Size
	h.pump(func(manager *platform.WindowManager) { framebuffer = manager.FramebufferSize(window) })
	var pipeline gfx.RenderPipeline
	h.readDevice(func(device gfx.Device) { pipeline = createPaintingPipeline(t, device, window) })
	scissor := image.Rect(framebuffer.Width/4, framebuffer.Height/4, framebuffer.Width/2, framebuffer.Height/2)
	paint := func(event gfx.DrawEvent, device gfx.Device) {
		encoder, err := device.Encoder(event.Frame, 0, "")
		if err != nil {
			t.Errorf("Encoder answered %v", err)
			return
		}
		pass := encoder.BeginRenderPass(gfx.RenderPassDescriptor{ColorAttachments: []gfx.RenderPassColorAttachment{{
			View: device.Framebuffer(event.Frame, window), LoadOp: gfx.LoadOpClear, StoreOp: gfx.StoreOpStore, ClearValue: gfx.Color{B: 1, A: 1},
		}}})
		pass.SetPipeline(pipeline)
		pass.SetScissorRect(gfx.ScissorRect{X: uint32(scissor.Min.X), Y: uint32(scissor.Min.Y), Width: uint32(scissor.Dx()), Height: uint32(scissor.Dy())})
		pass.Draw(gfx.DrawArgs{VertexCount: 3, InstanceCount: 1})
		pass.End()
	}
	white, blue := color.NRGBA{R: 0xFF, G: 0xFF, B: 0xFF, A: 0xFF}, color.NRGBA{B: 0xFF, A: 0xFF}
	scene := func(x, y int) color.NRGBA {
		if image.Pt(x, y).In(scissor) {
			return white
		}
		return blue
	}
	checkPicture(t, h.capture(window, paint), scene)

	lose()
	h.awaitRecovery()

	if logged := h.takeLogged(); len(logged) == 0 || slices.ContainsFunc(logged, func(err error) bool { return !errors.Is(err, gfx.ErrDeviceLost) }) {
		t.Errorf("logged %v, want the loss alone", logged)
	}
	checkPicture(t, h.capture(window, paint), scene)
}

// awaitRecovery pumps and draws beats, creating a buffer before each, until
// gfx publishes its device recovered, failing the test when that takes over
// 10s. The creation is what meets a DX12 removal: RemoveDevice signals
// every fence, so a submit or a poll may pass it by.
func (h *harness) awaitRecovery() {
	h.t.Helper()
	for deadline := time.Now().Add(10 * time.Second); time.Now().Before(deadline); {
		h.readDevice(func(device gfx.Device) {
			if buffer, err := device.CreateBuffer(gfx.BufferDescriptor{Size: 4, Usage: gfx.BufferUsageFlagCopyDst}); err == nil {
				device.ReleaseBuffer(buffer)
			}
		})
		h.pump(nil)
		h.draw(nil, nil)
		h.mutex.Lock()
		recovered := h.recovered
		h.mutex.Unlock()
		if recovered {
			return
		}
	}
	h.t.Fatal("gfx published no recovery in 10s of the device's loss")
}
