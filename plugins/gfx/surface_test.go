package gfx_test

import (
	"errors"
	"reflect"
	"slices"
	"sync"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/gfx/recording"
	"github.com/dvoyni/cog/plugins/platform"
)

func TestAnOpenedWindowGetsASurfaceFromItsNativeHandle(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)

	h.openWindow()
	window := h.openWindow()
	var native platform.NativeHandle
	h.editWindows(func(manager *platform.WindowManager) { native = manager.Native(window) })

	var created []recording.CreateSurfaceArguments
	for _, call := range h.waitForSurfaces(2) {
		created = append(created, call.Arguments.(recording.CreateSurfaceArguments))
	}
	if !slices.Contains(created, recording.CreateSurfaceArguments{Window: window, Native: native}) {
		t.Fatalf("created surfaces %+v, want one for %v from %+v", created, window, native)
	}
}

func TestAClosedWindowsSurfaceIsReleased(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow()
	h.waitForSurfaces(1)

	h.closeWindow(window)

	if call := h.waitForCalls(recording.CallKindReleaseSurface, 1)[0]; call.Arguments != window || call.Error != nil {
		t.Fatalf("released the surface of %v, answering %v, want %v's", call.Arguments, call.Error, window)
	}
}

func TestTeardownReleasesTheSurfacesOfOpenWindowsBeforeTheDevice(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow()
	h.waitForSurfaces(1)

	h.quit()

	assertSurfaceReleasedBeforeTheDevice(t, h, window)
}

func TestAPinnedReleaseOfOpenSurfacesRunsOnTheMainThreadAtTeardown(t *testing.T) {
	h := newHarness(t)
	h.pinTasks = true
	h.mustSpawn(nil)
	window := h.openWindow()
	h.waitForSurfaces(1)

	h.quit()

	assertSurfaceReleasedBeforeTheDevice(t, h, window)
}

// assertSurfaceReleasedBeforeTheDevice fails t unless the last calls h's
// instance recorded are window's surface release, then the device's, the
// adapter's and the instance's.
func assertSurfaceReleasedBeforeTheDevice(t *testing.T, h *harness, window platform.Window) {
	t.Helper()
	calls := h.instance.Recording().Calls
	want := []recording.CallKind{
		recording.CallKindReleaseSurface, recording.CallKindReleaseDevice,
		recording.CallKindReleaseAdapter, recording.CallKindReleaseInstance,
	}
	if got := kinds(calls[len(calls)-len(want):]); !slices.Equal(got, want) {
		t.Fatalf("last calls = %v, want %v", kinds(calls), want)
	}
	if released := calls[len(calls)-len(want)]; released.Arguments != window || released.Error != nil {
		t.Errorf("released the surface of %v, answering %v, want %v's", released.Arguments, released.Error, window)
	}
}

func TestAFailedSurfaceIsLoggedAndNeverReleased(t *testing.T) {
	failure := errors.New("no surface")
	h := newHarness(t)
	h.answerBeforeSpawn(recording.CallKindCreateSurface, recording.Answer{Error: failure})
	h.mustSpawn(nil)
	window := h.openWindow()
	h.waitForSurfaces(1)

	h.closeWindow(window)
	h.quit()

	if logged := h.takeLogged(); len(logged) != 1 || !errors.Is(logged[0], failure) {
		t.Errorf("logged %v, want %v", logged, failure)
	}
	for _, call := range h.instance.Recording().Calls {
		if call.Kind == recording.CallKindReleaseSurface {
			t.Fatalf("released the surface of %v, which was never created", call.Arguments)
		}
	}
}

func TestHandlersHoldTheSurfaceSubscriptions(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)

	if !h.handlersFound {
		t.Fatal("gfx installed no Handlers")
	}
	if h.handlers.CreateSurface == (kernel.Sub[platform.WindowOpenedEvent]{}) {
		t.Error("Handlers.CreateSurface is the zero Sub")
	}
	if h.handlers.ResizeSurface == (kernel.Sub[platform.ResizeEvent]{}) {
		t.Error("Handlers.ResizeSurface is the zero Sub")
	}
	if h.handlers.ReleaseSurface == (kernel.Sub[platform.WindowClosedEvent]{}) {
		t.Error("Handlers.ReleaseSurface is the zero Sub")
	}
	if h.handlers.ChangeSurface == (kernel.Sub[platform.NativeHandleEvent]{}) {
		t.Error("Handlers.ChangeSurface is the zero Sub")
	}
}

func TestAnEmptyNativeHandleMidFrameIsPresentedThenReleasedAndLetGo(t *testing.T) {
	h := newHarness(t)
	release := make(chan struct{})
	h.holdFrame = func(gfx.DrawEvent) { <-release }
	h.mustSpawn(nil)
	window := h.openWindow()
	h.waitForSurfaces(1)
	h.clock.Jump(time.Millisecond)
	h.waitForCalls(recording.CallKindAcquireFramebuffer, 1)

	h.changeHandle(window, emptyHandle)
	h.pump()
	if len(h.windows.released) != 0 {
		t.Fatalf("let go of the handles of %v with the frame in flight", h.windows.released)
	}
	close(release)
	h.settle()
	h.waitForCalls(recording.CallKindReleaseSurface, 1)
	h.pump()

	calls := frameCalls(h.instance.Recording().Calls)
	want := []recording.CallKind{recording.CallKindAcquireFramebuffer, recording.CallKindPresent, recording.CallKindReleaseSurface}
	if got := kinds(calls); !slices.Equal(got, want) {
		t.Fatalf("calls = %v, want %v: the frame in flight presented before the surface's release", got, want)
	}
	if presented, released := calls[1].Arguments, calls[2].Arguments; presented != window || released != window {
		t.Errorf("presented %v and released the surface of %v, want %v's", presented, released, window)
	}
	checkNoErrors(t, calls)
	if want := []platform.Window{window}; !slices.Equal(h.windows.released, want) {
		t.Errorf("let go of the handles of %v, want %v once its surface was released", h.windows.released, want)
	}

	h.advance(time.Millisecond)
	if got := kinds(frameCalls(h.instance.Recording().Calls)); !slices.Equal(got, want) {
		t.Errorf("calls after the next frame = %v, want %v: nothing acquired without a handle", got, want)
	}
}

func TestANewNativeHandleMakesASurfaceFromIt(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow()
	h.waitForSurfaces(1)
	h.changeHandle(window, emptyHandle)
	h.waitForCalls(recording.CallKindReleaseSurface, 1)
	h.pump()

	h.changeHandle(window, givenHandle)
	created := h.waitForSurfaces(2)[1]
	h.advance(time.Millisecond)

	if created.Arguments != (recording.CreateSurfaceArguments{Window: window, Native: givenHandle}) || created.Error != nil {
		t.Fatalf("created a surface %+v, answering %v, want %v's from %+v", created.Arguments, created.Error, window, givenHandle)
	}
	if acquired := h.waitForCalls(recording.CallKindAcquireFramebuffer, 1)[0].Arguments.(recording.AcquireFramebufferArguments); acquired.Window != window {
		t.Errorf("acquired the framebuffer of %v, want %v's on its new surface", acquired.Window, window)
	}
}

func TestAWindowOpenedWithAnEmptyHandleMakesNoSurfaceUntilItsFirstHandle(t *testing.T) {
	h := newHarness(t)
	h.windows.openEmpty = true
	h.mustSpawn(nil)
	window := h.openWindow()
	h.readDevice(func(gfx.Device) {})

	for _, call := range h.instance.Recording().Calls {
		if call.Kind == recording.CallKindCreateSurface {
			t.Fatalf("created a surface %+v from an empty handle", call.Arguments)
		}
	}

	h.changeHandle(window, givenHandle)
	if created := h.waitForSurfaces(1)[0]; created.Arguments != (recording.CreateSurfaceArguments{Window: window, Native: givenHandle}) {
		t.Errorf("created a surface %+v, want %v's from %+v", created.Arguments, window, givenHandle)
	}
}

func TestANewSurfaceIsConfiguredWithBGRA8UnormAndFifoBeforeItsFirstAcquire(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow()
	h.waitForSurfaces(1)

	h.advance(time.Millisecond)

	want := gfx.SurfaceConfiguration{Format: gfx.TextureFormatBGRA8Unorm, PresentMode: gfx.PresentModeFifo, Width: 64, Height: 48}
	calls := surfaceCalls(h.instance.Recording().Calls)
	if got := kinds(calls); !slices.Equal(got, []recording.CallKind{
		recording.CallKindSurfaceCapabilities, recording.CallKindConfigureSurface,
		recording.CallKindAcquireFramebuffer, recording.CallKindPresent,
	}) {
		t.Fatalf("surface calls = %v, want the capabilities and the configure before the acquire", got)
	}
	if configured := calls[1]; configured.Arguments != (recording.ConfigureSurfaceArguments{Window: window, Configuration: want}) || configured.Error != nil {
		t.Errorf("configured %+v, answering %v, want %v with %+v", configured.Arguments, configured.Error, window, want)
	}
	h.readDevice(func(device gfx.Device) {
		if got, ok := device.SurfaceConfiguration(window); !ok || got != want {
			t.Errorf("SurfaceConfiguration = %+v, %v, want %+v", got, ok, want)
		}
	})
}

func TestEverySurfaceIsConfiguredFromConfigSurface(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(&gfx.Config{Surface: gfx.SurfaceRequest{Format: gfx.TextureFormatBGRA8UnormSrgb, PresentMode: gfx.PresentModeMailbox}})
	first := h.openWindow()
	second := h.openWindow()
	h.waitForSurfaces(2)

	h.advance(time.Millisecond)

	var configured []recording.ConfigureSurfaceArguments
	for _, call := range h.waitForCalls(recording.CallKindConfigureSurface, 2) {
		configured = append(configured, call.Arguments.(recording.ConfigureSurfaceArguments))
	}
	want := gfx.SurfaceConfiguration{Format: gfx.TextureFormatBGRA8UnormSrgb, PresentMode: gfx.PresentModeMailbox, Width: 64, Height: 48}
	for _, window := range []platform.Window{first, second} {
		if !slices.Contains(configured, recording.ConfigureSurfaceArguments{Window: window, Configuration: want}) {
			t.Errorf("configured %+v, want %v with %+v", configured, window, want)
		}
	}
}

func TestASurfaceIsConfiguredOnceAcrossFrames(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	h.openWindow()
	h.waitForSurfaces(1)

	for range 3 {
		h.advance(time.Millisecond)
	}

	count := 0
	for _, call := range h.instance.Recording().Calls {
		if call.Kind == recording.CallKindConfigureSurface {
			count++
		}
	}
	if count != 1 {
		t.Errorf("%d configures over three frames, want 1", count)
	}
}

func TestAPartTheSurfaceLacksFallsBackWithALogErr(t *testing.T) {
	h := newHarness(t)
	h.answerBeforeSpawn(recording.CallKindSurfaceCapabilities, recording.Answer{Capabilities: gfx.SurfaceCapabilities{
		Formats:      []gfx.TextureFormat{gfx.TextureFormatRGBA8Unorm, gfx.TextureFormatBGRA8Unorm},
		PresentModes: []gfx.PresentMode{gfx.PresentModeFifo},
		AlphaModes:   []gfx.CompositeAlphaMode{gfx.CompositeAlphaModeOpaque},
	}})
	h.mustSpawn(&gfx.Config{Surface: gfx.SurfaceRequest{Format: gfx.TextureFormatRGBA8UnormSrgb, PresentMode: gfx.PresentModeMailbox}})
	window := h.openWindow()
	h.waitForSurfaces(1)

	h.advance(time.Millisecond)

	want := gfx.SurfaceConfiguration{Format: gfx.TextureFormatBGRA8Unorm, PresentMode: gfx.PresentModeFifo, Width: 64, Height: 48}
	if configured := h.waitForCalls(recording.CallKindConfigureSurface, 1)[0]; configured.Arguments != (recording.ConfigureSurfaceArguments{Window: window, Configuration: want}) {
		t.Errorf("configured %+v, want %v with %+v", configured.Arguments, window, want)
	}
	if logged := h.takeLogged(); len(logged) != 2 {
		t.Errorf("logged %v, want the format's and the present mode's fallbacks", logged)
	}
}

func TestASurfaceLackingBGRA8UnormTakesTheFirstFormatItOffers(t *testing.T) {
	for _, test := range []struct {
		name    string
		request gfx.TextureFormat
		logged  int
	}{
		{"asked for none", gfx.TextureFormatUndefined, 0},
		{"asked for BGRA8Unorm", gfx.TextureFormatBGRA8Unorm, 1},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := newHarness(t)
			h.answerBeforeSpawn(recording.CallKindSurfaceCapabilities, recording.Answer{Capabilities: gfx.SurfaceCapabilities{
				Formats:      []gfx.TextureFormat{gfx.TextureFormatRGBA8Unorm, gfx.TextureFormatRGBA8UnormSrgb},
				PresentModes: []gfx.PresentMode{gfx.PresentModeFifo},
				AlphaModes:   []gfx.CompositeAlphaMode{gfx.CompositeAlphaModeInherit},
			}})
			h.mustSpawn(&gfx.Config{Surface: gfx.SurfaceRequest{Format: test.request}})
			window := h.openWindow()
			h.waitForCalls(recording.CallKindCreateSurface, 1)

			h.advance(time.Millisecond)

			want := gfx.SurfaceConfiguration{Format: gfx.TextureFormatRGBA8Unorm, PresentMode: gfx.PresentModeFifo, Width: 64, Height: 48}
			if configured := h.waitForCalls(recording.CallKindConfigureSurface, 1)[0]; configured.Arguments != (recording.ConfigureSurfaceArguments{Window: window, Configuration: want}) {
				t.Errorf("configured %+v, want %v with %+v", configured.Arguments, window, want)
			}
			if logged := h.takeLogged(); len(logged) != test.logged {
				t.Errorf("logged %v, want %d errors", logged, test.logged)
			}
		})
	}
}

func TestASurfaceOfferingNoFormatYetIsConfiguredOnceItOffersOne(t *testing.T) {
	h := newHarness(t)
	h.answerBeforeSpawn(recording.CallKindSurfaceCapabilities, recording.Answer{Capabilities: gfx.SurfaceCapabilities{
		PresentModes: []gfx.PresentMode{gfx.PresentModeFifo},
		AlphaModes:   []gfx.CompositeAlphaMode{gfx.CompositeAlphaModeOpaque},
	}})
	h.mustSpawn(nil)
	window := h.openWindow()
	h.waitForCalls(recording.CallKindCreateSurface, 1)

	h.advance(time.Millisecond)
	h.readDevice(func(device gfx.Device) {
		if got, ok := device.SurfaceConfiguration(window); ok {
			t.Errorf("SurfaceConfiguration = %+v, want none while the surface offers no format", got)
		}
	})
	h.advance(time.Millisecond)

	want := gfx.SurfaceConfiguration{Format: gfx.TextureFormatBGRA8Unorm, PresentMode: gfx.PresentModeFifo, Width: 64, Height: 48}
	if configured := h.waitForCalls(recording.CallKindConfigureSurface, 1)[0]; configured.Arguments != (recording.ConfigureSurfaceArguments{Window: window, Configuration: want}) {
		t.Errorf("configured %+v, want %v with %+v", configured.Arguments, window, want)
	}
	if logged := h.takeLogged(); len(logged) != 0 {
		t.Errorf("logged %v, want nothing for a surface with no format yet", logged)
	}
}

func TestAFailingConfigureIsLoggedAndItsWindowNotAcquired(t *testing.T) {
	failure := errors.New("no configure")
	h := newHarness(t)
	h.answerBeforeSpawn(recording.CallKindConfigureSurface, recording.Answer{Error: failure})
	h.mustSpawn(nil)
	window := h.openWindow()
	h.waitForSurfaces(1)

	h.advance(time.Millisecond)

	if logged := h.takeLogged(); len(logged) != 1 || !errors.Is(logged[0], failure) {
		t.Errorf("logged %v, want %v", logged, failure)
	}
	if calls := frameCalls(h.instance.Recording().Calls); len(calls) != 0 {
		t.Errorf("frame calls = %v, want none for a surface not configured", kinds(calls))
	}
	h.readDevice(func(device gfx.Device) {
		if got, ok := device.SurfaceConfiguration(window); ok {
			t.Errorf("SurfaceConfiguration = %+v, want none", got)
		}
	})
}

func TestAClosedWindowHasNoSurfaceConfiguration(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow()
	h.waitForSurfaces(1)
	h.advance(time.Millisecond)

	h.closeWindow(window)
	h.waitForCalls(recording.CallKindReleaseSurface, 1)

	h.readDevice(func(device gfx.Device) {
		if got, ok := device.SurfaceConfiguration(window); ok {
			t.Errorf("SurfaceConfiguration = %+v after the close, want none", got)
		}
	})
}

func TestAResizedSurfaceIsConfiguredAtItsNewSizeBeforeTheNextAcquire(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow()
	h.waitForSurfaces(1)
	h.advance(time.Millisecond)
	before := len(surfaceCalls(h.instance.Recording().Calls))

	h.windows.Resize(window, platform.Size{Width: 128, Height: 96}, platform.Size{Width: 256, Height: 192}, 2)
	h.pump()
	if calls := surfaceCalls(h.instance.Recording().Calls)[before:]; len(calls) != 0 {
		t.Errorf("surface calls on the resize = %v, want none: the resize only marks the surface", kinds(calls))
	}
	h.advance(time.Millisecond)

	calls := surfaceCalls(h.instance.Recording().Calls)[before:]
	if got := kinds(calls); !slices.Equal(got, []recording.CallKind{
		recording.CallKindSurfaceCapabilities, recording.CallKindConfigureSurface,
		recording.CallKindAcquireFramebuffer, recording.CallKindPresent,
	}) {
		t.Fatalf("surface calls after the resize = %v, want the configure before the acquire", got)
	}
	want := gfx.SurfaceConfiguration{Format: gfx.TextureFormatBGRA8Unorm, PresentMode: gfx.PresentModeFifo, Width: 256, Height: 192}
	if configured := calls[1].Arguments; configured != (recording.ConfigureSurfaceArguments{Window: window, Configuration: want}) {
		t.Errorf("configured %+v, want %v with %+v", configured, window, want)
	}
}

func TestAHiddenWindowIsNeitherConfiguredNorAcquiredUntilShown(t *testing.T) {
	h := newHarness(t)
	var mutex sync.Mutex
	var window platform.Window
	var framebuffers []gfx.TextureView
	h.readFrame = func(event gfx.DrawEvent, device gfx.Device) {
		mutex.Lock()
		defer mutex.Unlock()
		framebuffers = append(framebuffers, device.Framebuffer(event.Frame, window))
	}
	h.mustSpawn(nil)
	h.editWindows(func(manager *platform.WindowManager) {
		mutex.Lock()
		defer mutex.Unlock()
		window = manager.Open(platform.WindowEntry{Size: platform.Size{Width: 64, Height: 48}, Hidden: true})
	})
	h.pump()
	h.waitForSurfaces(1)

	h.advance(time.Millisecond)

	if calls := surfaceCalls(h.instance.Recording().Calls); len(calls) != 0 {
		t.Errorf("surface calls for a hidden window = %v, want none", kinds(calls))
	}
	mutex.Lock()
	if len(framebuffers) != 1 || framebuffers[0] != (gfx.TextureView{}) {
		t.Errorf("framebuffers = %v, want the zero view for the hidden window", framebuffers)
	}
	mutex.Unlock()

	h.editWindows(func(manager *platform.WindowManager) { manager.SetHidden(window, false) })
	h.pump()
	h.advance(time.Millisecond)

	if got := kinds(surfaceCalls(h.instance.Recording().Calls)); !slices.Equal(got, []recording.CallKind{
		recording.CallKindSurfaceCapabilities, recording.CallKindConfigureSurface,
		recording.CallKindAcquireFramebuffer, recording.CallKindPresent,
	}) {
		t.Errorf("surface calls once shown = %v, want the configure and the acquire", got)
	}
}

// TestAWindowHiddenAfterItsConfigureIsNotAcquiredAndIsConfiguredAgainOnceShown
// hides a window between two frames: no frame acquires it, and once shown its
// surface is configured again before its acquire, since a Wayland Fifo
// swapchain may wait forever for a frame callback its last present asked of
// a surface hidden since.
func TestAWindowHiddenAfterItsConfigureIsNotAcquiredAndIsConfiguredAgainOnceShown(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow()
	h.waitForSurfaces(1)
	h.advance(time.Millisecond)
	before := len(surfaceCalls(h.instance.Recording().Calls))

	h.editWindows(func(manager *platform.WindowManager) { manager.SetHidden(window, true) })
	h.pump()
	h.advance(time.Millisecond)

	if calls := surfaceCalls(h.instance.Recording().Calls)[before:]; len(calls) != 0 {
		t.Errorf("surface calls once hidden = %v, want none", kinds(calls))
	}

	h.editWindows(func(manager *platform.WindowManager) { manager.SetHidden(window, false) })
	h.pump()
	h.advance(time.Millisecond)

	if got := kinds(surfaceCalls(h.instance.Recording().Calls)[before:]); !slices.Equal(got, []recording.CallKind{
		recording.CallKindSurfaceCapabilities, recording.CallKindConfigureSurface,
		recording.CallKindAcquireFramebuffer, recording.CallKindPresent,
	}) {
		t.Errorf("surface calls once shown = %v, want the configure before the acquire", got)
	}
}

func TestAZeroFramebufferIsNeitherConfiguredNorAcquiredUntilResized(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow()
	h.waitForSurfaces(1)
	h.advance(time.Millisecond)
	before := len(surfaceCalls(h.instance.Recording().Calls))

	h.windows.Resize(window, platform.Size{}, platform.Size{}, 1)
	h.pump()
	h.advance(time.Millisecond)

	if calls := surfaceCalls(h.instance.Recording().Calls)[before:]; len(calls) != 0 {
		t.Errorf("surface calls at a zero framebuffer = %v, want none", kinds(calls))
	}

	h.windows.Resize(window, platform.Size{Width: 64, Height: 48}, platform.Size{Width: 64, Height: 48}, 1)
	h.pump()
	h.advance(time.Millisecond)

	if got := kinds(surfaceCalls(h.instance.Recording().Calls)[before:]); !slices.Equal(got, []recording.CallKind{
		recording.CallKindSurfaceCapabilities, recording.CallKindConfigureSurface,
		recording.CallKindAcquireFramebuffer, recording.CallKindPresent,
	}) {
		t.Errorf("surface calls once resized back = %v, want the configure and the acquire", got)
	}
}

func TestASuboptimalFramebufferIsDrawnAndItsSurfaceConfiguredAgain(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	h.openWindow()
	h.waitForSurfaces(1)
	h.advance(time.Millisecond)
	before := len(surfaceCalls(h.instance.Recording().Calls))

	h.instance.AnswerNext(recording.CallKindAcquireFramebuffer, recording.Answer{Status: uint8(gfx.AcquireStatusSuboptimal)})
	h.advance(time.Millisecond)
	h.advance(time.Millisecond)

	if got := kinds(surfaceCalls(h.instance.Recording().Calls)[before:]); !slices.Equal(got, []recording.CallKind{
		recording.CallKindAcquireFramebuffer, recording.CallKindPresent,
		recording.CallKindSurfaceCapabilities, recording.CallKindConfigureSurface,
		recording.CallKindAcquireFramebuffer, recording.CallKindPresent,
	}) {
		t.Errorf("surface calls after a suboptimal acquire = %v, want it presented, then a configure before the next acquire", got)
	}
	if logged := h.takeLogged(); len(logged) != 0 {
		t.Errorf("logged %v, want nothing", logged)
	}
}

func TestAnOutdatedSurfaceOrAFailedPresentDrawsNothingMoreAndIsConfiguredBeforeTheNextAcquire(t *testing.T) {
	failure := errors.New("present failed")
	for _, test := range []struct {
		name string
		kind recording.CallKind
		// answer is what the call of kind answers once.
		answer recording.Answer
		// failedCalls are the surface calls of the frame that answer ends.
		failedCalls []recording.CallKind
		// logged is the error logged once, none when nil.
		logged error
	}{
		{"outdated at the acquire", recording.CallKindAcquireFramebuffer, recording.Answer{Status: uint8(gfx.AcquireStatusOutdated)}, []recording.CallKind{recording.CallKindAcquireFramebuffer}, nil},
		{"outdated at the present", recording.CallKindPresent, recording.Answer{Status: uint8(gfx.PresentStatusOutdated)}, []recording.CallKind{recording.CallKindAcquireFramebuffer, recording.CallKindPresent}, nil},
		{"a present that fails", recording.CallKindPresent, recording.Answer{Error: failure}, []recording.CallKind{recording.CallKindAcquireFramebuffer, recording.CallKindPresent}, failure},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawn(nil)
			h.openWindow()
			h.waitForSurfaces(1)
			h.advance(time.Millisecond)
			before := len(surfaceCalls(h.instance.Recording().Calls))

			h.instance.AnswerNext(test.kind, test.answer)
			h.advance(time.Millisecond)
			h.advance(time.Millisecond)

			want := slices.Concat(test.failedCalls, []recording.CallKind{
				recording.CallKindSurfaceCapabilities, recording.CallKindConfigureSurface,
				recording.CallKindAcquireFramebuffer, recording.CallKindPresent,
			})
			if got := kinds(surfaceCalls(h.instance.Recording().Calls)[before:]); !slices.Equal(got, want) {
				t.Errorf("surface calls = %v, want %v: nothing more drawn, then a configure before the next acquire", got, want)
			}
			logged := h.takeLogged()
			if test.logged == nil && len(logged) != 0 {
				t.Errorf("logged %v, want nothing", logged)
			}
			if test.logged != nil && (len(logged) != 1 || !errors.Is(logged[0], test.logged)) {
				t.Errorf("logged %v, want %v once", logged, test.logged)
			}
		})
	}
}

func TestALostSurfaceIsRecreatedFromItsNativeHandleAndConfiguredAgain(t *testing.T) {
	for _, test := range []struct {
		name string
		kind recording.CallKind
		// status is what the call of kind answers once: the surface lost.
		status uint8
		// failedCalls are the surface calls of the frame that status ends.
		failedCalls []recording.CallKind
	}{
		{"at the acquire", recording.CallKindAcquireFramebuffer, uint8(gfx.AcquireStatusLost), []recording.CallKind{recording.CallKindAcquireFramebuffer}},
		{"at the present", recording.CallKindPresent, uint8(gfx.PresentStatusLost), []recording.CallKind{recording.CallKindAcquireFramebuffer, recording.CallKindPresent}},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawn(nil)
			window := h.openWindow()
			var native platform.NativeHandle
			h.editWindows(func(manager *platform.WindowManager) { native = manager.Native(window) })
			h.waitForSurfaces(1)
			h.advance(time.Millisecond)
			before := len(surfaceLifeCalls(h.instance.Recording().Calls))

			h.instance.AnswerNext(test.kind, recording.Answer{Status: test.status})
			h.advance(time.Millisecond)
			h.advance(time.Millisecond)

			calls := surfaceLifeCalls(h.instance.Recording().Calls)[before:]
			want := slices.Concat(test.failedCalls, []recording.CallKind{
				recording.CallKindReleaseSurface, recording.CallKindCreateSurface,
				recording.CallKindSurfaceCapabilities, recording.CallKindConfigureSurface,
				recording.CallKindAcquireFramebuffer, recording.CallKindPresent,
			})
			if got := kinds(calls); !slices.Equal(got, want) {
				t.Fatalf("surface calls = %v, want %v: nothing more drawn, then the surface recreated and configured before the next acquire", got, want)
			}
			created := calls[slices.IndexFunc(calls, func(call recording.Call) bool { return call.Kind == recording.CallKindCreateSurface })]
			if created.Arguments != (recording.CreateSurfaceArguments{Window: window, Native: native}) {
				t.Errorf("recreated %+v, want %v from %+v", created.Arguments, window, native)
			}
			for _, call := range calls {
				if call.Error != nil {
					t.Errorf("%v answered %v", call.Kind, call.Error)
				}
			}
			if logged := h.takeLogged(); len(logged) != 0 {
				t.Errorf("logged %v, want nothing", logged)
			}
		})
	}
}

func TestALostSurfaceThatFailsToRecreateIsLoggedAndNeverAcquired(t *testing.T) {
	failure := errors.New("no surface")
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow()
	h.waitForSurfaces(1)
	h.advance(time.Millisecond)
	before := len(surfaceLifeCalls(h.instance.Recording().Calls))

	h.instance.AnswerNext(recording.CallKindAcquireFramebuffer, recording.Answer{Status: uint8(gfx.AcquireStatusLost)})
	h.instance.AnswerNext(recording.CallKindCreateSurface, recording.Answer{Error: failure})
	h.advance(time.Millisecond)
	h.advance(time.Millisecond)
	h.closeWindow(window)
	h.advance(time.Millisecond)

	if got := kinds(surfaceLifeCalls(h.instance.Recording().Calls)[before:]); !slices.Equal(got, []recording.CallKind{
		recording.CallKindAcquireFramebuffer,
		recording.CallKindReleaseSurface, recording.CallKindCreateSurface,
	}) {
		t.Errorf("surface calls after a failed recreation = %v, want no configure, acquire or second release", got)
	}
	if logged := h.takeLogged(); len(logged) != 1 || !errors.Is(logged[0], failure) {
		t.Errorf("logged %v, want %v", logged, failure)
	}
	h.readDevice(func(device gfx.Device) {
		if got, ok := device.SurfaceConfiguration(window); ok {
			t.Errorf("SurfaceConfiguration = %+v, want none", got)
		}
	})
}

func TestATimedOutAcquireSkipsTheWindowWithoutAConfigure(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	h.openWindow()
	h.waitForSurfaces(1)
	h.advance(time.Millisecond)
	before := len(surfaceCalls(h.instance.Recording().Calls))

	h.instance.AnswerNext(recording.CallKindAcquireFramebuffer, recording.Answer{Status: uint8(gfx.AcquireStatusTimeout)})
	h.advance(time.Millisecond)
	h.advance(time.Millisecond)

	if got := kinds(surfaceCalls(h.instance.Recording().Calls)[before:]); !slices.Equal(got, []recording.CallKind{
		recording.CallKindAcquireFramebuffer,
		recording.CallKindAcquireFramebuffer, recording.CallKindPresent,
	}) {
		t.Errorf("surface calls after a timed-out acquire = %v, want nothing presented and no configure", got)
	}
	if logged := h.takeLogged(); len(logged) != 0 {
		t.Errorf("logged %v, want nothing", logged)
	}
}

func TestAnAcquireWithNoFramebufferLeavesItsTextureAndViewStale(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	h.openWindow()
	h.waitForSurfaces(1)
	h.instance.AnswerNext(recording.CallKindAcquireFramebuffer, recording.Answer{Status: uint8(gfx.AcquireStatusTimeout)})

	h.advance(time.Millisecond)

	acquired := h.waitForCalls(recording.CallKindAcquireFramebuffer, 1)[0].Arguments.(recording.AcquireFramebufferArguments)
	h.readDevice(func(device gfx.Device) {
		if described := device.TextureDescriptor(acquired.Texture); !reflect.DeepEqual(described, gfx.TextureDescriptor{}) {
			t.Errorf("the texture handed to the timed-out acquire is described %+v, want the zero descriptor", described)
		}
		if texture := device.TextureViewTexture(acquired.View); texture != (gfx.Texture{}) {
			t.Errorf("the view handed to the timed-out acquire is of %v, want the zero texture", texture)
		}
	})
}

func TestAFailingAcquireIsLoggedAndItsSurfaceConfiguredAgain(t *testing.T) {
	failure := errors.New("no framebuffer")
	h := newHarness(t)
	h.mustSpawn(nil)
	h.openWindow()
	h.waitForSurfaces(1)
	h.advance(time.Millisecond)
	before := len(surfaceCalls(h.instance.Recording().Calls))

	h.instance.AnswerNext(recording.CallKindAcquireFramebuffer, recording.Answer{Error: failure})
	h.advance(time.Millisecond)
	h.advance(time.Millisecond)

	if got := kinds(surfaceCalls(h.instance.Recording().Calls)[before:]); !slices.Equal(got, []recording.CallKind{
		recording.CallKindAcquireFramebuffer,
		recording.CallKindSurfaceCapabilities, recording.CallKindConfigureSurface,
		recording.CallKindAcquireFramebuffer, recording.CallKindPresent,
	}) {
		t.Errorf("surface calls after a failing acquire = %v, want nothing presented, then a configure before the next acquire", got)
	}
	if logged := h.takeLogged(); len(logged) != 1 || !errors.Is(logged[0], failure) {
		t.Errorf("logged %v, want %v", logged, failure)
	}
}

func TestARequestedPresentModeReachesEverySurfaceBeforeTheNextAcquire(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	first := h.openWindow()
	second := h.openWindow()
	h.waitForSurfaces(2)
	h.advance(time.Millisecond)
	before := len(surfaceCalls(h.instance.Recording().Calls))

	h.writeDevice(func(device kernel.Write[gfx.Device]) {
		gfx.ElevateDeviceAccess(device).RequestSurface(gfx.SurfaceRequest{PresentMode: gfx.PresentModeMailbox})
	})
	if calls := surfaceCalls(h.instance.Recording().Calls)[before:]; len(calls) != 0 {
		t.Errorf("surface calls on the request = %v, want none: the request only marks the surfaces", kinds(calls))
	}
	h.advance(time.Millisecond)

	calls := surfaceCalls(h.instance.Recording().Calls)[before:]
	if got := kinds(calls); !slices.Equal(got, []recording.CallKind{
		recording.CallKindSurfaceCapabilities, recording.CallKindConfigureSurface,
		recording.CallKindSurfaceCapabilities, recording.CallKindConfigureSurface,
		recording.CallKindAcquireFramebuffer, recording.CallKindAcquireFramebuffer,
		recording.CallKindPresent, recording.CallKindPresent,
	}) {
		t.Fatalf("surface calls after the request = %v, want both configures before the acquires", got)
	}
	want := gfx.SurfaceConfiguration{Format: gfx.TextureFormatBGRA8Unorm, PresentMode: gfx.PresentModeMailbox, Width: 64, Height: 48}
	configured := []any{calls[1].Arguments, calls[3].Arguments}
	for _, window := range []platform.Window{first, second} {
		if !slices.Contains(configured, any(recording.ConfigureSurfaceArguments{Window: window, Configuration: want})) {
			t.Errorf("configured %+v, want %v with %+v", configured, window, want)
		}
	}
	h.readDevice(func(device gfx.Device) {
		if got, _ := device.SurfaceConfiguration(first); got != want {
			t.Errorf("SurfaceConfiguration = %+v, want %+v", got, want)
		}
	})
}

func TestAWindowOpenedAfterARequestIsConfiguredFromIt(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)

	h.writeDevice(func(device kernel.Write[gfx.Device]) {
		gfx.ElevateDeviceAccess(device).RequestSurface(gfx.SurfaceRequest{Format: gfx.TextureFormatBGRA8UnormSrgb, PresentMode: gfx.PresentModeImmediate})
	})
	window := h.openWindow()
	h.waitForSurfaces(1)
	h.advance(time.Millisecond)

	want := gfx.SurfaceConfiguration{Format: gfx.TextureFormatBGRA8UnormSrgb, PresentMode: gfx.PresentModeImmediate, Width: 64, Height: 48}
	if configured := h.waitForCalls(recording.CallKindConfigureSurface, 1)[0]; configured.Arguments != (recording.ConfigureSurfaceArguments{Window: window, Configuration: want}) {
		t.Errorf("configured %+v, want %v with %+v", configured.Arguments, window, want)
	}
}

// surfaceLifeCalls answers the surface creations and releases among calls,
// in order with surfaceCalls.
func surfaceLifeCalls(calls []recording.Call) []recording.Call {
	var answer []recording.Call
	for _, call := range calls {
		switch call.Kind {
		case recording.CallKindCreateSurface, recording.CallKindReleaseSurface,
			recording.CallKindSurfaceCapabilities, recording.CallKindConfigureSurface,
			recording.CallKindAcquireFramebuffer, recording.CallKindPresent:
			answer = append(answer, call)
		}
	}
	return answer
}

// surfaceCalls answers the capabilities, configures, acquires and presents
// among calls, in order.
func surfaceCalls(calls []recording.Call) []recording.Call {
	var answer []recording.Call
	for _, call := range calls {
		switch call.Kind {
		case recording.CallKindSurfaceCapabilities, recording.CallKindConfigureSurface,
			recording.CallKindAcquireFramebuffer, recording.CallKindPresent:
			answer = append(answer, call)
		}
	}
	return answer
}

func TestTasksHoldTheSurfaceJobsTheReleaseAndTheRecoveryForABackendToPin(t *testing.T) {
	h := newHarness(t)
	h.pinTasks = true
	h.mustSpawn(nil)

	if !h.tasksFound {
		t.Fatal("gfx installed no Tasks")
	}
	if h.tasks.CreateSurface == nil || h.tasks.ReleaseSurface == nil || h.tasks.ConfigureSurfaces == nil ||
		h.tasks.AcquireFramebuffers == nil || h.tasks.PresentFramebuffers == nil || h.tasks.ReleaseOpenSurfaces == nil ||
		h.tasks.ReleaseDevice == nil || h.tasks.RecoverDevice == nil {
		t.Errorf("Tasks = %+v, want every surface job, the device's release and the recovery", h.tasks)
	}
}
