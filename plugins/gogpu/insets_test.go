package gogpu_test

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/gogpu"
	"github.com/dvoyni/cog/plugins/platform"
	host "github.com/dvoyni/gogpu"
)

// openWindowForInsets opens testWindow, 320x240, and drops what opening it
// published.
func openWindowForInsets(h *harness) platform.Window {
	h.t.Helper()
	var window platform.Window
	h.pump(func(manager *platform.WindowManager) { window = manager.Open(testWindow) })
	h.takePublished()
	return window
}

// reportInsets reports insets for window, as the plugin's insets callback on
// window's gogpu window does when Android tells them, and pumps.
func reportInsets(h *harness, window platform.Window, insets host.WindowInsets) {
	h.t.Helper()
	onMainThread(func() { gogpu.ReportInsets(h.plugin, window, insets) })
	h.pump(nil)
}

func TestADesktopWindowsSafeAreaIsTheWholeWindow(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	window := openWindowForInsets(h)

	h.pump(func(manager *platform.WindowManager) {
		if area := manager.SafeArea(window); area != (platform.Rect{Width: 320, Height: 240}) {
			t.Errorf("SafeArea = %v, want the whole 320x240 window", area)
		}
	})
	if published := h.takePublished(); slices.ContainsFunc(published, func(event any) bool { _, ok := event.(platform.SafeAreaEvent); return ok }) {
		t.Errorf("a desktop window published %v, want no SafeAreaEvent", published)
	}
}

// The moto g06 in landscape: the cutout's 40 DIP on the side the notch is,
// the gesture navigation bar's 24 at the bottom, and the hidden status bar
// covering nothing.
func TestTheCutoutAndTheVisibleBarsAreLeftOutOfTheSafeAreaWhereverTheNotchTurns(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	window := openWindowForInsets(h)

	reportInsets(h, window, host.WindowInsets{
		DisplayCutout: host.Insets{Left: 40},
		SystemBars:    host.Insets{Left: 10, Bottom: 24},
	})
	notchLeft := platform.Rect{X: 40, Width: 280, Height: 216}
	reportInsets(h, window, host.WindowInsets{
		DisplayCutout: host.Insets{Right: 40},
		SystemBars:    host.Insets{Bottom: 24},
	})
	notchRight := platform.Rect{Width: 280, Height: 216}

	want := []any{platform.SafeAreaEvent{Window: window, Area: notchLeft}, platform.SafeAreaEvent{Window: window, Area: notchRight}}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Errorf("the turn published %v, want %v", published, want)
	}
	h.pump(func(manager *platform.WindowManager) {
		if area := manager.SafeArea(window); area != notchRight {
			t.Errorf("SafeArea = %v, want %v", area, notchRight)
		}
	})
}

func TestTheKeyboardsInsetsAreItsCoveredAreaAndLeaveTheSafeArea(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	window := openWindowForInsets(h)
	bars := host.Insets{Bottom: 24}
	reportInsets(h, window, host.WindowInsets{SystemBars: bars})
	h.takePublished()

	reportInsets(h, window, host.WindowInsets{SystemBars: bars, OnScreenKeyboard: host.Insets{Bottom: 100}})
	var covered platform.Rect
	h.useOnScreenKeyboard(func(keyboard platform.WriteOnScreenKeyboard) { covered = keyboard.CoveredArea(window) })
	if want := (platform.Rect{Y: 140, Width: 320, Height: 100}); covered != want {
		t.Errorf("CoveredArea with the keyboard open = %v, want %v", covered, want)
	}
	if published := h.takePublished(); len(published) != 0 {
		t.Errorf("opening the keyboard published %v, want the safe area unchanged", published)
	}

	reportInsets(h, window, host.WindowInsets{SystemBars: bars})
	h.useOnScreenKeyboard(func(keyboard platform.WriteOnScreenKeyboard) { covered = keyboard.CoveredArea(window) })
	if covered != (platform.Rect{}) {
		t.Errorf("CoveredArea with the keyboard closed = %v, want it empty", covered)
	}
}
