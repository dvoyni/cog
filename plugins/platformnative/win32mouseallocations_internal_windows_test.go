//go:build (amd64 || arm64) && !race

package platformnative

import (
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
)

// TestAPumpThroughTheMouseAllocatesNothing sends the pointer entering a
// window and moving, a click, a side button's, both wheels and the leave,
// with Shift held, then pumps and collects the input source's changes, once
// warm: it allocates nothing. The race detector's runtime allocates on its
// own, so it does not run under it.
func TestAPumpThroughTheMouseAllocatesNothing(t *testing.T) {
	windows, opened := openTestWindows(t, 1)
	handle, _ := WindowHandle(windows.plugin, opened[0])
	source := win32Input{plugin: windows.plugin}
	shift := keyboardOf(win32.VirtualKeyShift, win32.VirtualKeyLeftShift)
	changes := make([]input.Change, 0, 16)
	var reported int
	var allocations float64

	platformtest.RunOnMainThread(func() {
		win32.SetKeyboard(&shift)
		x, y := win32.ClientToScreen(handle, 12, 23)
		cycle := func() {
			sendMouse(handle, win32.MessageMouseMove, 0, 10, 20)
			sendMouse(handle, win32.MessageMouseMove, 0, 12, 23)
			sendMouse(handle, win32.MessageLeftButtonDown, 0, 12, 23)
			sendMouse(handle, win32.MessageLeftButtonUp, 0, 12, 23)
			sendMouse(handle, win32.MessageExtraButtonDown, win32.ExtraButton2, 12, 23)
			sendMouse(handle, win32.MessageExtraButtonUp, win32.ExtraButton2, 12, 23)
			sendMouse(handle, win32.MessageMouseWheel, win32.WheelDelta, x, y)
			sendMouse(handle, win32.MessageMouseHorizontalWheel, win32.WheelDelta, x, y)
			win32.SendMessage(handle, win32.MessageMouseLeave, 0, 0)
			windows.Pump(nil)
			changes = source.AppendChanges(changes[:0])
			reported = len(changes)
		}
		for range 8 {
			cycle()
		}
		allocations = testing.AllocsPerRun(100, cycle)
		win32.SetKeyboard(new(win32.KeyboardState))
	})

	if reported != 8 {
		t.Errorf("a pump reported %d input changes, want 8", reported)
	}
	if allocations != 0 {
		t.Errorf("a pump through the mouse allocated %v times once warm, want none", allocations)
	}
}
