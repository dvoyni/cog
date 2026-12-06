//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl3_test

import (
	"runtime"
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/sdl3"
)

// framebufferOf answers size in window space times scale, as platform holds
// a framebuffer to be.
func framebufferOf(size platform.Size, scale float32) platform.Size {
	return platform.Size{Width: int(float32(size.Width)*scale + 0.5), Height: int(float32(size.Height)*scale + 0.5)}
}

func TestATitleSetIsTheOneTheSystemShows(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(testWindow)
	const title = "sdl3 test, retitled: ✓"

	h.pump(func(manager *platform.WindowManager) { manager.SetTitle(window, title) })

	var got string
	onMainThread(func() { got = sdl3.Title(h.plugin, window) })
	if got != title {
		t.Errorf("the system shows the window titled %q, want %q", got, title)
	}
}

func TestAWindowIsShownAndHiddenAsAsked(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(testWindow)
	checkShown := func(want bool) {
		t.Helper()
		var shown bool
		onMainThread(func() { shown = sdl3.Shown(h.plugin, window) })
		if shown != want {
			t.Errorf("the window is shown %v, want %v", shown, want)
		}
	}
	checkShown(false)

	h.pump(func(manager *platform.WindowManager) { manager.SetHidden(window, false) })
	checkShown(true)
	h.pump(func(manager *platform.WindowManager) { manager.SetHidden(window, true) })
	checkShown(false)
}

// TestAResizeIsReportedInWindowSpaceForTheWindowResizedAlone checks that the
// size asked, in window space, comes back as the size SDL reports, on Windows
// and X11 through SDL's pixels, with the framebuffer at that size times the
// scale, each resize reported once, and the other window left as it was.
func TestAResizeIsReportedInWindowSpaceForTheWindowResizedAlone(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	resized := h.openWindow(testWindow)
	other := h.openWindow(testWindow)
	h.takeChanged()
	var otherFramebuffer platform.Size
	want := platform.Size{Width: 400, Height: 300}
	h.pump(func(manager *platform.WindowManager) {
		otherFramebuffer = manager.FramebufferSize(other)
		manager.SetSize(resized, want)
	})

	if !h.pumpUntil(func(manager *platform.WindowManager) bool { return manager.Size(resized) == want }) {
		t.Fatalf("no pump in 5s reported %v resized to %v", resized, want)
	}

	var last platform.ResizeEvent
	h.pump(func(manager *platform.WindowManager) {
		last = platform.ResizeEvent{Window: resized, Size: want, FramebufferSize: manager.FramebufferSize(resized), Scale: manager.Scale(resized)}
		if last.Scale <= 0 || last.FramebufferSize != framebufferOf(want, last.Scale) {
			t.Errorf("the resized window's framebuffer is %v at scale %v, want its size times its scale", last.FramebufferSize, last.Scale)
		}
		if manager.Size(other) != testWindow.Size || manager.FramebufferSize(other) != otherFramebuffer {
			t.Errorf("the other window is %v with a framebuffer of %v, want %v and %v as before", manager.Size(other), manager.FramebufferSize(other), testWindow.Size, otherFramebuffer)
		}
	})
	var resizes []platform.ResizeEvent
	for _, event := range h.takeChanged() {
		if resize, ok := event.(platform.ResizeEvent); ok {
			resizes = append(resizes, resize)
		}
	}
	if len(resizes) == 0 || resizes[len(resizes)-1] != last {
		t.Fatalf("the resizes published are %v, want them to end with %v", resizes, last)
	}
	for index, resize := range resizes {
		if resize.Window != resized || index > 0 && resize == resizes[index-1] {
			t.Errorf("the resizes published are %v, want the resized window's alone, each once", resizes)
			break
		}
	}
}

// TestAWindowGoesFullscreenAndComesBackAtTheSizeAskedMeanwhile checks that a
// window fullscreen covers its monitor, keeps the size asked meanwhile for
// later, and takes it as it leaves fullscreen. On Linux the window manager
// applies fullscreen, and the test skips where none does. It skips on
// Wayland, where a window leaves fullscreen only at its next drawn frame,
// which this test's never draws: wgpunative's test of the same name, over a
// window drawing every beat, covers it.
func TestAWindowGoesFullscreenAndComesBackAtTheSizeAskedMeanwhile(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	entry := testWindow
	entry.Hidden = false
	window := h.openWindow(entry)
	if wantWindowSystem(t) == platform.WindowSystemWayland {
		t.Skip("on Wayland a window leaves fullscreen only at its next drawn frame, and this one never draws: wgpunative's test of the same name covers it")
	}

	h.pump(func(manager *platform.WindowManager) { manager.SetFullscreen(window, true) })
	var monitor platform.MonitorMetrics
	var size platform.Size
	if !h.pumpUntil(func(manager *platform.WindowManager) bool {
		size = manager.Size(window)
		monitor, _ = manager.MonitorMetrics(window)
		return size.Width > entry.Size.Width && size.Height > entry.Size.Height
	}) {
		if runtime.GOOS == "linux" {
			t.Skipf("the window stayed at %v in 5s after it was set fullscreen: no window manager applies it", size)
		}
		t.Fatalf("the window stayed at %v in 5s after it was set fullscreen", size)
	}
	if monitor.Scale <= 0 || float32(size.Width)*monitor.Scale > float32(monitor.Size.Width)+1 || float32(size.Height)*monitor.Scale > float32(monitor.Size.Height)+1 {
		t.Errorf("the fullscreen window is %v, beyond its monitor's %v at scale %v", size, monitor.Size, monitor.Scale)
	}

	asked := platform.Size{Width: 400, Height: 300}
	h.pump(func(manager *platform.WindowManager) { manager.SetSize(window, asked) })
	h.pump(func(manager *platform.WindowManager) {
		if got := manager.Size(window); got != size {
			t.Errorf("the fullscreen window went from %v to %v at a size asked, want it kept", size, got)
		}
		manager.SetFullscreen(window, false)
	})

	if !h.pumpUntil(func(manager *platform.WindowManager) bool {
		size = manager.Size(window)
		return size == asked
	}) {
		t.Errorf("the window is %v 5s after it left fullscreen, want the size asked while fullscreen, %v", size, asked)
	}
}

func TestFocusMovesBetweenTwoWindows(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	first := h.openWindow(testWindow)
	second := h.openWindow(testWindow)
	h.takeChanged()
	checkFocusedAlone := func(focused, unfocused platform.Window, want []any) {
		t.Helper()
		h.pump(nil)
		h.pump(func(manager *platform.WindowManager) {
			if !manager.IsFocused(focused) || manager.IsFocused(unfocused) {
				t.Errorf("%v is focused %v and %v %v, want %v alone", focused, manager.IsFocused(focused), unfocused, manager.IsFocused(unfocused), focused)
			}
		})
		if changed := h.takeChanged(); !slices.Equal(changed, want) {
			t.Errorf("the focus changes published %v, want %v", changed, want)
		}
	}

	onMainThread(func() { sdl3.ReportFocus(h.plugin, first, true) })
	checkFocusedAlone(first, second, []any{platform.FocusEvent{Window: first, Focused: true}})
	onMainThread(func() {
		sdl3.ReportFocus(h.plugin, first, false)
		sdl3.ReportFocus(h.plugin, second, true)
	})
	checkFocusedAlone(second, first, []any{platform.FocusEvent{Window: first}, platform.FocusEvent{Window: second, Focused: true}})
}

// TestEachWindowShownAsItOpensIsRaisedAndTakesTheFocus checks the system's
// own focus: each window shown is raised over the one before, which gives it
// the focus where the system lets it. It skips where the system gives the
// first none: macOS may keep a bare binary started from a terminal behind
// others, Wayland shows no window that has drawn nothing, and X11 with no
// window manager may leave the focus with the pointer.
func TestEachWindowShownAsItOpensIsRaisedAndTakesTheFocus(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	entry := testWindow
	entry.Hidden = false
	first := h.openWindow(entry)
	if !h.pumpUntil(func(manager *platform.WindowManager) bool { return manager.IsFocused(first) }) {
		t.Skip("the system gave the first window shown no focus in 5s")
	}

	second := h.openWindow(entry)

	if !h.pumpUntil(func(manager *platform.WindowManager) bool {
		return manager.IsFocused(second) && !manager.IsFocused(first)
	}) {
		t.Error("the second window shown did not take the focus from the first in 5s")
	}
}

// TestAWindowsMonitorIsKnownAsItOpens checks the monitor a window is on,
// read as it opens and published in that run: it holds the window's
// framebuffer, and its scale is the window's, since the window takes the
// scale of the monitor it is on.
func TestAWindowsMonitorIsKnownAsItOpens(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(testWindow)

	changed := h.takeChanged()
	var event platform.MonitorMetricsEvent
	ok := false
	if len(changed) == 1 {
		event, ok = changed[0].(platform.MonitorMetricsEvent)
	}
	if !ok || event.Window != window {
		t.Fatalf("opening published %v, want the window's monitor", changed)
	}
	metrics := event.Metrics
	h.pump(func(manager *platform.WindowManager) {
		if got, known := manager.MonitorMetrics(window); !known || got != metrics {
			t.Errorf("the window's monitor is %v, known %v, want %v as published", got, known, metrics)
		}
		framebuffer := manager.FramebufferSize(window)
		if metrics.Size.Width < framebuffer.Width || metrics.Size.Height < framebuffer.Height {
			t.Errorf("the monitor is %v, smaller than the window's framebuffer, %v", metrics.Size, framebuffer)
		}
		if scale := manager.Scale(window); metrics.Scale != scale {
			t.Errorf("the monitor's scale is %v, want the window's, %v", metrics.Scale, scale)
		}
	})
}

// TestSeveralWindowsAreOpenAtOnce checks that windows open beside each other,
// each with its own native window, Wayland's included.
func TestSeveralWindowsAreOpenAtOnce(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	var windows [3]platform.Window
	h.pump(func(manager *platform.WindowManager) {
		for index := range windows {
			windows[index] = manager.Open(testWindow)
		}
	})

	h.pump(func(manager *platform.WindowManager) {
		natives := map[uintptr]bool{}
		for _, window := range windows {
			native := manager.Native(window)
			if !manager.IsOpen(window) || native.Window == 0 || natives[native.Window] {
				t.Errorf("%v is open %v with native handle %+v, want it open with a native window of its own", window, manager.IsOpen(window), native)
			}
			natives[native.Window] = true
			manager.Close(window)
		}
	})

	want := []any{platform.WindowOpenedEvent{Window: windows[0]}, platform.WindowOpenedEvent{Window: windows[1]}, platform.WindowOpenedEvent{Window: windows[2]},
		platform.WindowClosedEvent{Window: windows[0]}, platform.WindowClosedEvent{Window: windows[1]}, platform.WindowClosedEvent{Window: windows[2]}}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Errorf("the windows published %v, want %v", published, want)
	}
}

// TestAMinimizedWindowIsZeroSizedUntilRestored checks that a window the
// system minimizes is reported 0x0, its size and its framebuffer's, at its
// scale, so that nothing is drawn into it, and at its sizes again once
// restored, though SDL keeps telling its last size meanwhile. wgpunative's
// test of the same name minimizes a window drawn every beat for real, on
// Windows.
func TestAMinimizedWindowIsZeroSizedUntilRestored(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(testWindow)
	var restored platform.ResizeEvent
	h.pump(func(manager *platform.WindowManager) {
		restored = platform.ResizeEvent{Window: window, Size: manager.Size(window), FramebufferSize: manager.FramebufferSize(window), Scale: manager.Scale(window)}
	})
	h.takeChanged()

	h.pushed(func() bool { return sdl3.ReportMinimized(h.plugin, window, true) })

	h.pump(func(manager *platform.WindowManager) {
		if size, framebuffer := manager.Size(window), manager.FramebufferSize(window); size != (platform.Size{}) || framebuffer != (platform.Size{}) {
			t.Errorf("the minimized window is %v with a framebuffer of %v, want both 0x0", size, framebuffer)
		}
	})
	if changed, want := h.takeChanged(), []any{platform.ResizeEvent{Window: window, Scale: restored.Scale}}; !slices.Equal(changed, want) {
		t.Errorf("the minimize published %v, want %v", changed, want)
	}

	h.pushed(func() bool { return sdl3.ReportMinimized(h.plugin, window, false) })

	h.pump(func(manager *platform.WindowManager) {
		if size, framebuffer := manager.Size(window), manager.FramebufferSize(window); size != restored.Size || framebuffer != restored.FramebufferSize {
			t.Errorf("the restored window is %v with a framebuffer of %v, want %v and %v as before", size, framebuffer, restored.Size, restored.FramebufferSize)
		}
	})
	if changed, want := h.takeChanged(), []any{restored}; !slices.Equal(changed, want) {
		t.Errorf("the restore published %v, want %v", changed, want)
	}
}

// TestADesktopWindowsSafeAreaIsTheWholeWindow checks that a desktop window,
// which nothing covers, has the whole window as its safe area, which
// platform answers with no SafeAreaEvent.
func TestADesktopWindowsSafeAreaIsTheWholeWindow(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(testWindow)

	h.pump(func(manager *platform.WindowManager) {
		if area := manager.SafeArea(window); area != (platform.Rect{Width: 320, Height: 240}) {
			t.Errorf("SafeArea = %v, want the whole 320x240 window", area)
		}
	})
	if slices.ContainsFunc(h.takeChanged(), func(event any) bool { _, ok := event.(platform.SafeAreaEvent); return ok }) {
		t.Error("a desktop window published a SafeAreaEvent, want none")
	}
}
