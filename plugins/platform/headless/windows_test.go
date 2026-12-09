package headless_test

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/headless"
)

func TestAWindowOpensFromTheNextPumpWithAZeroNativeHandle(t *testing.T) {
	h := spawn(t)
	var window platform.Window
	var openBefore bool
	h.change(func(manager *platform.WindowManager) {
		window = manager.Open(platform.WindowEntry{Title: "main", Size: platform.Size{Width: 640, Height: 480}})
		openBefore = manager.IsOpen(window)
	})
	if openBefore {
		t.Fatal("the window is open before a pump")
	}
	h.pump()
	fullHD := platform.MonitorMetrics{Size: platform.Size{Width: 1920, Height: 1080}, Scale: 1}
	want := []any{platform.WindowOpenedEvent{Window: window}, platform.FocusEvent{Window: window, Focused: true}, platform.MonitorMetricsEvent{Window: window, Metrics: fullHD}}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Fatalf("the pump published %v, want the window opened with the focus on a Full HD monitor", published)
	}
	h.change(func(manager *platform.WindowManager) {
		if !manager.IsOpen(window) {
			t.Error("the window is not open after the pump")
		}
		size := platform.Size{Width: 640, Height: 480}
		if got := manager.Size(window); got != size {
			t.Errorf("Size = %v, want %v", got, size)
		}
		if got := manager.FramebufferSize(window); got != size {
			t.Errorf("FramebufferSize = %v, want %v", got, size)
		}
		if got := manager.Scale(window); got != 1 {
			t.Errorf("Scale = %v, want 1", got)
		}
		if got := manager.Native(window); got != (platform.NativeHandle{}) {
			t.Errorf("Native = %v, want the zero handle", got)
		}
	})
}

func TestAWindowOpensOnTheMonitorOfTheOptionsAScaleOfZeroBeingOne(t *testing.T) {
	h := spawnConfigured(t, headless.Config{Windows: headless.WindowsOptions{Monitor: platform.MonitorMetrics{Size: platform.Size{Width: 1280, Height: 800}}}})
	var window platform.Window
	h.change(func(manager *platform.WindowManager) { window = manager.Open(platform.WindowEntry{}) })
	h.pump()
	deck := platform.MonitorMetrics{Size: platform.Size{Width: 1280, Height: 800}, Scale: 1}
	h.change(func(manager *platform.WindowManager) {
		if got, known := manager.MonitorMetrics(window); !known || got != deck {
			t.Errorf("MonitorMetrics = %v, %v, want %v", got, known, deck)
		}
	})
}

func TestAMonitorFromTheTestIsPublishedFromTheNextPump(t *testing.T) {
	h := spawn(t)
	var window platform.Window
	h.change(func(manager *platform.WindowManager) { window = manager.Open(platform.WindowEntry{}) })
	h.pump()
	h.takePublished()
	retina := platform.MonitorMetrics{Size: platform.Size{Width: 3024, Height: 1964}, Scale: 2}
	h.windows.SetMonitorMetrics(window, retina)
	h.pump()
	want := []any{platform.MonitorMetricsEvent{Window: window, Metrics: retina}}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Fatalf("the pump published %v, want %v", published, want)
	}

	h.change(func(manager *platform.WindowManager) { manager.Close(window) })
	h.pump()
	h.takePublished()
	h.windows.SetMonitorMetrics(window, retina)
	if _, known := h.windows.MonitorMetrics(window); known {
		t.Error("a window closed is on a monitor")
	}
}

func TestAMonitorFromAnotherGoroutineReachesTheWindow(t *testing.T) {
	h := spawn(t)
	var window platform.Window
	h.change(func(manager *platform.WindowManager) { window = manager.Open(platform.WindowEntry{}) })
	h.pump()
	done := make(chan struct{})
	go func() {
		for side := 1; side <= 50; side++ {
			h.windows.SetMonitorMetrics(window, platform.MonitorMetrics{Size: platform.Size{Width: side, Height: side}, Scale: 1})
		}
		close(done)
	}()
	for running := true; running; {
		select {
		case <-done:
			running = false
		default:
		}
		h.pump()
	}
	h.pump()
	h.change(func(manager *platform.WindowManager) {
		want := platform.MonitorMetrics{Size: platform.Size{Width: 50, Height: 50}, Scale: 1}
		if got, _ := manager.MonitorMetrics(window); got != want {
			t.Errorf("MonitorMetrics = %v, want the last one set, %v", got, want)
		}
	})
}

func TestAClosedWindowIsGoneFromTheNextPump(t *testing.T) {
	h := spawn(t)
	var first, second platform.Window
	h.change(func(manager *platform.WindowManager) {
		first = manager.Open(platform.WindowEntry{Title: "first"})
		second = manager.Open(platform.WindowEntry{Title: "second"})
	})
	h.pump()
	h.takePublished()
	h.change(func(manager *platform.WindowManager) { manager.Close(first) })
	h.pump()
	if published := h.takePublished(); !slices.Equal(published, []any{platform.WindowClosedEvent{Window: first}}) {
		t.Fatalf("the pump published %v, want the first window closed", published)
	}
	h.change(func(manager *platform.WindowManager) {
		if manager.IsOpen(first) {
			t.Error("the closed window is still open")
		}
		if !manager.IsOpen(second) {
			t.Error("the other window closed with it")
		}
	})
	h.pump()
	if published := h.takePublished(); len(published) != 0 {
		t.Errorf("a later pump published %v, want nothing", published)
	}
}

func TestAResizeFromTheTestIsPublishedFromTheNextPump(t *testing.T) {
	h := spawn(t)
	var window platform.Window
	h.change(func(manager *platform.WindowManager) {
		window = manager.Open(platform.WindowEntry{Size: platform.Size{Width: 640, Height: 480}})
	})
	h.pump()
	h.takePublished()
	size := platform.Size{Width: 800, Height: 600}
	framebufferSize := platform.Size{Width: 1600, Height: 1200}
	h.windows.Resize(window, size, framebufferSize, 2)
	h.pump()
	want := []any{platform.ResizeEvent{Window: window, Size: size, FramebufferSize: framebufferSize, Scale: 2}}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Fatalf("the pump published %v, want %v", published, want)
	}
	h.change(func(manager *platform.WindowManager) {
		if got := manager.Size(window); got != size {
			t.Errorf("Size = %v, want %v", got, size)
		}
		if got := manager.FramebufferSize(window); got != framebufferSize {
			t.Errorf("FramebufferSize = %v, want %v", got, framebufferSize)
		}
		if got := manager.Scale(window); got != 2 {
			t.Errorf("Scale = %v, want 2", got)
		}
	})
}

func TestAResizeFromAnotherGoroutineReachesTheWindow(t *testing.T) {
	h := spawn(t)
	var window platform.Window
	h.change(func(manager *platform.WindowManager) { window = manager.Open(platform.WindowEntry{}) })
	h.pump()
	done := make(chan struct{})
	go func() {
		for side := 1; side <= 50; side++ {
			size := platform.Size{Width: side, Height: side}
			h.windows.Resize(window, size, size, 1)
		}
		close(done)
	}()
	for running := true; running; {
		select {
		case <-done:
			running = false
		default:
		}
		h.pump()
	}
	h.change(func(manager *platform.WindowManager) {
		if got, want := manager.Size(window), (platform.Size{Width: 50, Height: 50}); got != want {
			t.Errorf("Size = %v, want the last resize, %v", got, want)
		}
	})
}

func TestAResizeOfAWindowClosedBeforeThePumpIsDropped(t *testing.T) {
	h := spawn(t)
	var window platform.Window
	h.change(func(manager *platform.WindowManager) { window = manager.Open(platform.WindowEntry{}) })
	h.pump()
	h.takePublished()
	size := platform.Size{Width: 800, Height: 600}
	h.windows.Resize(window, size, size, 1)
	h.change(func(manager *platform.WindowManager) { manager.Close(window) })
	h.pump()
	if published := h.takePublished(); !slices.Equal(published, []any{platform.WindowClosedEvent{Window: window}}) {
		t.Fatalf("the pump published %v, want the window closed alone", published)
	}
	h.windows.Resize(window, size, size, 1)
	h.pump()
	if published := h.takePublished(); len(published) != 0 {
		t.Errorf("a resize of the closed window published %v, want nothing", published)
	}
}

func TestASafeAreaFromTheTestIsPublishedOnceFromTheNextPump(t *testing.T) {
	h := spawn(t)
	var window platform.Window
	h.change(func(manager *platform.WindowManager) {
		window = manager.Open(platform.WindowEntry{Size: platform.Size{Width: 800, Height: 400}})
	})
	h.pump()
	h.takePublished()
	area := platform.Rect{X: 32, Y: 0, Width: 720, Height: 376}
	h.windows.SetSafeArea(window, area)
	h.pump()
	h.pump()
	want := []any{platform.SafeAreaEvent{Window: window, Area: area}}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Fatalf("the pumps published %v, want %v", published, want)
	}
	h.change(func(manager *platform.WindowManager) {
		if got := manager.SafeArea(window); got != area {
			t.Errorf("SafeArea = %v, want %v", got, area)
		}
	})
}

func TestASafeAreaOfAWindowClosedBeforeThePumpIsDropped(t *testing.T) {
	h := spawn(t)
	var window platform.Window
	h.change(func(manager *platform.WindowManager) { window = manager.Open(platform.WindowEntry{}) })
	h.pump()
	h.takePublished()
	area := platform.Rect{Width: 10, Height: 10}
	h.windows.SetSafeArea(window, area)
	h.change(func(manager *platform.WindowManager) { manager.Close(window) })
	h.pump()
	if published := h.takePublished(); !slices.Equal(published, []any{platform.WindowClosedEvent{Window: window}}) {
		t.Fatalf("the pump published %v, want the window closed alone", published)
	}
	h.windows.SetSafeArea(window, area)
	h.pump()
	if published := h.takePublished(); len(published) != 0 {
		t.Errorf("a safe area of the closed window published %v, want nothing", published)
	}
}

func TestHidingThroughTheRequestIsAppliedByThePump(t *testing.T) {
	h := spawn(t)
	var window platform.Window
	h.change(func(manager *platform.WindowManager) { window = manager.Open(platform.WindowEntry{}) })
	h.pump()
	h.change(func(manager *platform.WindowManager) { manager.SetHidden(window, true) })
	if h.windows.IsHidden(window) {
		t.Fatal("the window is hidden before a pump")
	}
	h.pump()
	if !h.windows.IsHidden(window) {
		t.Fatal("the window is not hidden after the pump")
	}
	h.change(func(manager *platform.WindowManager) { manager.SetHidden(window, false) })
	h.pump()
	if h.windows.IsHidden(window) {
		t.Error("the window is still hidden after it was shown")
	}
}

func TestAWindowOpenedHiddenIsHidden(t *testing.T) {
	h := spawn(t)
	var window platform.Window
	h.change(func(manager *platform.WindowManager) { window = manager.Open(platform.WindowEntry{Hidden: true}) })
	h.pump()
	if !h.windows.IsHidden(window) {
		t.Error("the window opened hidden is not hidden")
	}
}

func TestAWindowTakesTheFocusAsItOpens(t *testing.T) {
	h := spawn(t)
	var first, second platform.Window
	h.change(func(manager *platform.WindowManager) { first = manager.Open(platform.WindowEntry{}) })
	h.pump()
	h.expectFocused(first, true)
	h.takePublished()

	h.change(func(manager *platform.WindowManager) { second = manager.Open(platform.WindowEntry{}) })
	h.pump()
	want := []any{
		platform.WindowOpenedEvent{Window: second},
		platform.FocusEvent{Window: first},
		platform.FocusEvent{Window: second, Focused: true},
		platform.MonitorMetricsEvent{Window: second, Metrics: platform.MonitorMetrics{Size: platform.Size{Width: 1920, Height: 1080}, Scale: 1}},
	}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Errorf("opening the second window published %v, want %v", published, want)
	}
	h.expectFocused(first, false)
	h.expectFocused(second, true)
}

func TestTheFocusMovesAsTheTestSetsIt(t *testing.T) {
	h := spawn(t)
	var first, second platform.Window
	h.change(func(manager *platform.WindowManager) {
		first = manager.Open(platform.WindowEntry{})
		second = manager.Open(platform.WindowEntry{})
	})
	h.pump()
	h.takePublished()

	h.windows.SetFocused(first, true)
	h.windows.SetFocused(first, true)
	h.windows.SetFocused(second, false)
	h.pump()
	want := []any{platform.FocusEvent{Window: second}, platform.FocusEvent{Window: first, Focused: true}}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Errorf("giving the first window the focus published %v, want %v", published, want)
	}

	h.windows.SetFocused(first, false)
	h.pump()
	if published := h.takePublished(); !slices.Equal(published, []any{platform.FocusEvent{Window: first}}) {
		t.Errorf("taking the focus away published %v, want the first window losing it", published)
	}
	h.expectFocused(first, false)
	h.expectFocused(second, false)
}

func TestAFocusedWindowThatClosesLeavesNoneFocused(t *testing.T) {
	h := spawn(t)
	var first, second platform.Window
	h.change(func(manager *platform.WindowManager) {
		first = manager.Open(platform.WindowEntry{})
		second = manager.Open(platform.WindowEntry{})
	})
	h.pump()
	h.takePublished()

	h.change(func(manager *platform.WindowManager) { manager.Close(second) })
	h.pump()
	h.windows.SetFocused(second, true)
	h.windows.SetFocused(first, true)
	h.pump()
	want := []any{platform.WindowClosedEvent{Window: second}, platform.FocusEvent{Window: first, Focused: true}}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Errorf("the close, and the focus given after it, published %v, want %v", published, want)
	}
	h.expectFocused(first, true)
}

// expectFocused checks whether window has the focus against focused.
func (h *harness) expectFocused(window platform.Window, focused bool) {
	h.t.Helper()
	h.change(func(manager *platform.WindowManager) {
		if got := manager.IsFocused(window); got != focused {
			h.t.Errorf("%v has the focus %v, want %v", window, got, focused)
		}
	})
}
