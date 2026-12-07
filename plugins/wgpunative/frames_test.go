//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative_test

import (
	"image"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/platform"
)

// The tests below are the gogpu plugin's tests of the same names, over the
// windows platformnative opens.

// hiddenWindow is testWindow hidden.
var hiddenWindow = func() platform.WindowEntry {
	hidden := testWindow
	hidden.Hidden = true
	return hidden
}()

// pumpUntil pumps until done, which reads the WindowManager before each
// pump, answers true, and answers false when that takes over 5s.
func (h *harness) pumpUntil(done func(manager *platform.WindowManager) bool) bool {
	h.t.Helper()
	finished := false
	for deadline := time.Now().Add(5 * time.Second); !finished && time.Now().Before(deadline); {
		h.pump(func(manager *platform.WindowManager) { finished = done(manager) })
	}
	return finished
}

// checkUnframed pumps and draws beats, failing the test on any that has
// window's framebuffer.
func (h *harness) checkUnframed(window platform.Window, beats int, why string) {
	h.t.Helper()
	for range beats {
		h.pump(nil)
		h.draw(func(event gfx.DrawEvent, device gfx.Device) {
			if view := device.Framebuffer(event.Frame, window); view != (gfx.TextureView{}) {
				h.t.Errorf("the %s window had framebuffer %v, want none", why, view)
			}
		}, nil)
	}
}

func TestAShownWindowGetsAFramebufferAgainAfterEachPresent(t *testing.T) {
	h := newHarness(t)
	h.mustSpawnWithWindows(nil, nil)
	windows := h.openShownWindows(1)

	for range 4 {
		h.mustDrawUntilFramed(windows, nil)
	}
}

func TestAHiddenWindowIsSkipped(t *testing.T) {
	h := newHarness(t)
	h.mustSpawnWithWindows(nil, nil)
	window := h.openWindows(hiddenWindow, 1)[0]

	h.checkUnframed(window, 3, "hidden")
}

func TestShowingAWindowReachesTheOneItNames(t *testing.T) {
	h := newHarness(t)
	h.mustSpawnWithWindows(nil, nil)
	windows := h.openWindows(hiddenWindow, 2)
	first, second := windows[0], windows[1]

	h.pump(func(manager *platform.WindowManager) { manager.SetHidden(second, false) })
	h.mustDrawUntilFramed([]platform.Window{second}, func(event gfx.DrawEvent, device gfx.Device) {
		if view := device.Framebuffer(event.Frame, first); view != (gfx.TextureView{}) {
			t.Errorf("the first window, still hidden, had framebuffer %v as the second was shown", view)
		}
	})
	h.pump(func(manager *platform.WindowManager) { manager.SetHidden(first, false) })
	h.mustDrawUntilFramed([]platform.Window{first}, nil)
}

// TestAWindowHiddenBetweenItsAcquireAndPresentDrawsAgainOnceShown hides a
// window after its frame's acquire: gfx discards its framebuffer unpresented,
// so once shown its next acquire takes a new one, where a surface texture
// still held would answer wgpu-native's Error status, which the harness fails
// on as logged.
func TestAWindowHiddenBetweenItsAcquireAndPresentDrawsAgainOnceShown(t *testing.T) {
	h := newHarness(t)
	h.mustSpawnWithWindows(nil, nil)
	window := h.openShownWindows(1)[0]
	h.mustDrawUntilFramed([]platform.Window{window}, nil)

	acquired := false
	for deadline := time.Now().Add(3 * time.Second); !acquired && time.Now().Before(deadline); {
		h.draw(func(event gfx.DrawEvent, device gfx.Device) {
			acquired = device.Framebuffer(event.Frame, window) != gfx.TextureView{}
		}, func(manager *platform.WindowManager) {
			if acquired {
				manager.SetHidden(window, true)
			}
		})
	}
	if !acquired {
		t.Fatal("no beat in 3s acquired the window")
	}

	h.pump(func(manager *platform.WindowManager) { manager.SetHidden(window, false) })
	h.mustDrawUntilFramed([]platform.Window{window}, nil)
}

// TestResizingOneOfTwoWindowsChangesItsSizesAloneAndItsSurfaceAtItsNextFrame
// resizes one of two windows drawn every beat: its sizes change, the other's
// stay, and its next capture is at its new framebuffer's size.
func TestResizingOneOfTwoWindowsChangesItsSizesAloneAndItsSurfaceAtItsNextFrame(t *testing.T) {
	h := newHarness(t)
	h.mustSpawnWithWindows(nil, nil)
	windows := h.openShownWindows(2)
	resized, other := windows[0], windows[1]
	h.mustDrawUntilFramed(windows, nil)
	var framebufferBefore, otherFramebuffer platform.Size
	want := platform.Size{Width: 400, Height: 300}
	h.pump(func(manager *platform.WindowManager) {
		framebufferBefore = manager.FramebufferSize(resized)
		otherFramebuffer = manager.FramebufferSize(other)
		manager.SetSize(resized, want)
	})

	if !h.pumpUntil(func(manager *platform.WindowManager) bool { return manager.Size(resized) == want }) {
		t.Fatalf("no pump in 5s reported %v resized to %v", resized, want)
	}
	var framebuffer platform.Size
	h.pump(func(manager *platform.WindowManager) {
		framebuffer = manager.FramebufferSize(resized)
		if framebuffer == framebufferBefore {
			t.Errorf("the resized window's framebuffer stayed %v", framebuffer)
		}
		if manager.Size(other) != testWindow.Size || manager.FramebufferSize(other) != otherFramebuffer {
			t.Errorf("the other window is %v with a framebuffer of %v, want %v and %v as before", manager.Size(other), manager.FramebufferSize(other), testWindow.Size, otherFramebuffer)
		}
	})
	picture := h.capture(resized, func(event gfx.DrawEvent, device gfx.Device) {
		clearFramebuffer(t, event, device, resized, gfx.Color{G: 1, A: 1})
	})
	if size := picture.Bounds().Size(); size != image.Pt(framebuffer.Width, framebuffer.Height) {
		t.Errorf("the capture after the resize is %v, want the resized framebuffer, %v", size, framebuffer)
	}
}

// TestAFramesSubmitIsSeenFinishedByALaterPoll skips on a CPU adapter, which
// may finish a submit at once, taking no time on a coarse clock.
func TestAFramesSubmitIsSeenFinishedByALaterPoll(t *testing.T) {
	h := newHarness(t)
	h.mustSpawnWithWindows(nil, nil)
	var info gfx.AdapterInfo
	h.readDevice(func(device gfx.Device) { info = device.AdapterInfo() })
	if info.DeviceType == gfx.DeviceTypeCPU {
		t.Skipf("wgpu-native picked %q, a CPU adapter, which may finish a submit at once", info.Name)
	}
	windows := h.openShownWindows(1)

	var latency time.Duration
	for frame := 0; frame < 10 && latency == 0; frame++ {
		h.mustDrawUntilFramed(windows, func(event gfx.DrawEvent, device gfx.Device) {
			latency = event.GPULatency
			clearFramebuffer(t, event, device, windows[0], gfx.Color{A: 1})
		})
	}
	if latency <= 0 {
		t.Error("no DrawEvent in 10 frames carried a GPU latency, want a frame's submit seen finished")
	}
}
