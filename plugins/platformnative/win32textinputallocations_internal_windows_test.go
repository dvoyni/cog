//go:build (amd64 || arm64) && !race

package platformnative

import (
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
)

// TestAPumpThroughTextAllocatesNothing sends, while a field is edited, a
// key the input method takes, a character and one past the Basic
// Multilingual Plane as its surrogates, then pumps and collects the input
// source's changes, once warm: it allocates nothing. The suite's burst gate
// covers text too, but skips at a scale its pointer's points fall between
// pixels at. The race detector's runtime allocates on its own, so it does
// not run under it.
func TestAPumpThroughTextAllocatesNothing(t *testing.T) {
	windows, opened := openTestWindows(t, 1)
	handle, _ := WindowHandle(windows.plugin, opened[0])
	source := win32Input{plugin: windows.plugin}
	editTextField(windows, opened[0], true)
	none := keyboardOf()
	changes := make([]input.Change, 0, 16)
	var reported int
	var allocations float64

	platformtest.RunOnMainThread(func() {
		cycle := func() {
			sendKey(handle, win32.MessageKeyDown, win32.VirtualKeyProcessKey, 0x1E, &none)
			sendCharacters(handle, 'é', 0xD83D, 0xDE00)
			windows.Pump(nil)
			changes = source.AppendChanges(changes[:0])
			reported = len(changes)
		}
		for range 8 {
			cycle()
		}
		allocations = testing.AllocsPerRun(100, cycle)
	})

	if reported != 2 {
		t.Errorf("a pump reported %d input changes, want 2", reported)
	}
	if allocations != 0 {
		t.Errorf("a pump through text allocated %v times once warm, want none", allocations)
	}
}
