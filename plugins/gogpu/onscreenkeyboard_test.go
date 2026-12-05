package gogpu_test

import (
	"reflect"
	"slices"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gogpu"
	"github.com/dvoyni/cog/plugins/platform"
)

func TestTheOnScreenKeyboardIsGogpusAndOpensNoneOnADesktop(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	socket := reflect.TypeFor[platform.OnScreenKeyboardSocket]()
	for _, described := range h.kernel.Describe().Sockets {
		if described.Type == socket && !slices.Equal(described.Binders, []kernel.PluginName{gogpu.PluginName}) {
			t.Errorf("the on-screen keyboard is bound by %v, want gogpu", described.Binders)
		}
	}
	window := h.openShownWindow()
	opened := true
	covered := platform.Rect{X: -1}
	h.useOnScreenKeyboard(func(keyboard platform.WriteOnScreenKeyboard) {
		opened = keyboard.Show(window, platform.Rect{X: 10, Y: 200, Width: 120, Height: 24})
		covered = keyboard.CoveredArea(window)
		keyboard.Hide(window)
	})
	if opened {
		t.Error("Show answered true, want no keyboard opened on a desktop")
	}
	if covered != (platform.Rect{}) {
		t.Errorf("CoveredArea = %v, want it empty", covered)
	}
}

// platform calls the keyboard from the job holding its resource, on any
// thread, while the window system opens and closes windows on the main
// thread: under -race, the two never touch the windows at once.
func TestTheOnScreenKeyboardIsCalledFromAnyThreadWhileWindowsOpenAndClose(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	window := h.openShownWindow()
	keyboard := gogpu.MakeOnScreenKeyboard(h.plugin)
	windowsCycled := make(chan struct{})
	callsEnded := make(chan struct{})
	go func() {
		defer close(callsEnded)
		for {
			select {
			case <-windowsCycled:
				return
			default:
				keyboard.Show(window, platform.Rect{X: 10, Y: 200, Width: 120, Height: 24})
				keyboard.Hide(window)
			}
		}
	}()
	for range 5 {
		var opened platform.Window
		h.pump(func(manager *platform.WindowManager) { opened = manager.Open(testWindow) })
		h.pump(func(manager *platform.WindowManager) { manager.Close(opened) })
	}
	close(windowsCycled)
	<-callsEnded
}
