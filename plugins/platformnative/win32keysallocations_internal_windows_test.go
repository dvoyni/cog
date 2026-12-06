//go:build (amd64 || arm64) && !race

package platformnative

import (
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
)

// TestAPumpThroughKeysAndALayoutChangeAllocatesNothing sends a burst of
// keys, a focus loss and a layout change, then pumps and collects the input
// source's changes, once warm: it allocates nothing, the labels read anew
// included. The race detector's runtime allocates on its own, so it does not
// run under it.
func TestAPumpThroughKeysAndALayoutChangeAllocatesNothing(t *testing.T) {
	windows, opened := openTestWindows(t, 1)
	handle, _ := WindowHandle(windows.plugin, opened[0])
	source := win32Input{plugin: windows.plugin}
	shift := keyboardOf(win32.VirtualKeyShift, win32.VirtualKeyLeftShift)
	shiftW := keyboardOf(win32.VirtualKeyShift, win32.VirtualKeyLeftShift, 'W')
	none := keyboardOf()
	changes := make([]input.Change, 0, 16)
	var reported int
	var allocations float64

	platformtest.RunOnMainThread(func() {
		source.Label(input.KeyA)
		cycle := func() {
			sendKey(handle, win32.MessageKeyDown, win32.VirtualKeyShift, 0x2A, &shift)
			sendKey(handle, win32.MessageKeyDown, 'W', 0x11, &shiftW)
			sendKey(handle, win32.MessageKeyUp, 'W', 0x11, &shift)
			sendKey(handle, win32.MessageKeyUp, win32.VirtualKeyShift, 0x2A, &none)
			sendKey(handle, win32.MessageKeyUp, 0x2C, 0xE037, &none)
			win32.SendMessage(handle, win32.MessageKillFocus, 0, 0)
			win32.SendMessage(handle, win32.MessageInputLanguageChange, 0, uintptr(win32.KeyboardLayout()))
			windows.Pump(nil)
			changes = source.AppendChanges(changes[:0])
			reported = len(changes)
		}
		for range 8 {
			cycle()
		}
		allocations = testing.AllocsPerRun(100, cycle)
	})

	if reported != 7 {
		t.Errorf("a pump reported %d input changes, want 7", reported)
	}
	if allocations != 0 {
		t.Errorf("a pump through keys allocated %v times once warm, want none", allocations)
	}
}
