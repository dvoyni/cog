//go:build amd64 || arm64

package platformnative

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
)

// TestThePumpAllocatesNothing gates the window system's Pump on Windows at
// zero allocations, idle and through the user's close of a window open,
// posted as Windows posts it, once the changes it appends to have room.
func TestThePumpAllocatesNothing(t *testing.T) {
	p := NewPlugin()
	windows := win32Windows{unbuiltWindows: newUnbuiltWindows("Windows"), plugin: p}
	var window platform.Window
	var openErr error
	platformtest.RunOnMainThread(func() {
		openErr = windows.Open(window, platform.WindowEntry{Title: t.Name(), Size: platform.Size{Width: 320, Height: 240}, Hidden: true})
	})
	t.Cleanup(func() { platformtest.RunOnMainThread(func() { stopSystem(p) }) })
	if openErr != nil {
		t.Fatal(openErr)
	}
	handle, _ := WindowHandle(p, window)
	changes := make([]platform.WindowChange, 0, 8)
	var idle, closing float64
	var postErr error

	platformtest.RunOnMainThread(func() {
		changes = windows.Pump(changes[:0])
		idle = testing.AllocsPerRun(100, func() { changes = windows.Pump(changes[:0]) })
		closing = testing.AllocsPerRun(100, func() {
			postErr = win32.PostMessage(handle, win32.MessageSystemCommand, win32.SystemCommandClose, 0)
			changes = windows.Pump(changes[:0])
		})
	})

	if postErr != nil {
		t.Fatal(postErr)
	}
	if idle != 0 || closing != 0 {
		t.Errorf("a pump allocated %v times idle and %v times through the user's close, want 0", idle, closing)
	}
	if want := []platform.WindowChange{{Kind: platform.WindowChangeCloseRequested, Window: window}}; !slices.Equal(changes, want) {
		t.Errorf("the last pump appended %v, want the user's close alone", changes)
	}
}
