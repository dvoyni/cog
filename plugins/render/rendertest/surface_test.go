package rendertest_test

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/gfx/recording"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/render/rendertest"
)

func TestASurfaceRequestReachesEverySurfaceBeforeTheNextAcquire(t *testing.T) {
	h := rendertest.NewHarness(t)
	h.Spawn(nil, &firstFramePlugin[render.Surface]{onFirstFrame: func(_ *kernel.Kernel, surface render.Surface) {
		surface.Request(render.SurfaceRequest{Format: render.TextureFormatBGRA8UnormSrgb, PresentMode: render.PresentModeMailbox})
	}})
	windowSizes := []platform.Size{{Width: 64, Height: 48}, {Width: 32, Height: 16}, {Width: 16, Height: 8}}
	windows := []platform.Window{h.OpenWindow(windowSizes[0]), h.OpenWindow(windowSizes[1])}
	h.Step()
	callCountBefore := len(h.Calls())

	h.Step()
	windows = append(windows, h.OpenWindow(windowSizes[2]))
	h.Step()

	var configureArguments []recording.ConfigureSurfaceArguments
	for _, call := range h.Calls()[callCountBefore:] {
		switch call.Kind {
		case recording.CallKindConfigureSurface:
			configureArguments = append(configureArguments, call.Arguments.(recording.ConfigureSurfaceArguments))
		case recording.CallKindAcquireFramebuffer:
			if len(configureArguments) < 2 {
				t.Fatalf("an acquire after %d configures, want both windows configured before the next acquire", len(configureArguments))
			}
		}
	}
	for index, window := range windows {
		want := recording.ConfigureSurfaceArguments{Window: window, Configuration: gfx.SurfaceConfiguration{
			Format:      gfx.TextureFormatBGRA8UnormSrgb,
			PresentMode: gfx.PresentModeMailbox,
			Width:       uint32(windowSizes[index].Width),
			Height:      uint32(windowSizes[index].Height),
		}}
		if !slices.Contains(configureArguments, want) {
			t.Errorf("configured %+v, want %+v among them", configureArguments, want)
		}
	}
}

func TestFramebufferFormatAnswersTheFormatEachWindowsSurfaceTook(t *testing.T) {
	h := rendertest.NewHarness(t)
	h.AnswerNext(recording.CallKindSurfaceCapabilities, recording.Answer{Capabilities: gfx.SurfaceCapabilities{
		Formats:      []gfx.TextureFormat{gfx.TextureFormatRGBA8Unorm},
		PresentModes: []gfx.PresentMode{gfx.PresentModeFifo},
		AlphaModes:   []gfx.CompositeAlphaMode{gfx.CompositeAlphaModeInherit},
	}})
	var rgbaWindow, bgraWindow platform.Window
	// answers are what each frame's FramebufferFormat answered of rgbaWindow,
	// bgraWindow and the zero Window.
	var answers [2][3]formatAnswer
	var allocations float64
	h.Spawn(nil, &loaderPlugin{files: makeDrawFiles(t), duringFrame: func(frameIndex int, inventory render.Inventory, _ render.Frame) {
		for index, window := range []platform.Window{rgbaWindow, bgraWindow, {}} {
			answer := &answers[frameIndex][index]
			answer.format, answer.ok = inventory.FramebufferFormat(window)
		}
		allocations = testing.AllocsPerRun(heldCallCount, func() { inventory.FramebufferFormat(rgbaWindow) })
	}})
	rgbaWindow = h.OpenWindow(platform.Size{Width: 64, Height: 48})

	h.Step()
	bgraWindow = h.OpenWindow(platform.Size{Width: 32, Height: 16})
	h.Step()

	if allocations != 0 && !raceEnabled {
		t.Errorf("FramebufferFormat allocated %v times, want none", allocations)
	}
	want := [2][3]formatAnswer{
		{{render.TextureFormatRGBA8Unorm, true}, {}, {}},
		{{render.TextureFormatRGBA8Unorm, true}, {render.TextureFormatBGRA8Unorm, true}, {}},
	}
	if answers != want {
		t.Errorf("FramebufferFormat answered %+v over two frames, want %+v", answers, want)
	}
}

// formatAnswer is what one call of FramebufferFormat answered.
type formatAnswer struct {
	format render.TextureFormat
	ok     bool
}
