//go:build amd64 || arm64

package platformnative

import (
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative/internal/appkit"
)

// TestARestoreItsDelegateIsNotToldOfIsReportedAtTheNextPump minimizes a
// hidden window for real and restores it for real, dropping what its
// delegate was told of the restore, and checks that the next pump reports
// the window at its sizes again all the same, and the pump after it no
// resize. It reads the resizes alone, since a window shown may be told of
// its screen or the focus.
func TestARestoreItsDelegateIsNotToldOfIsReportedAtTheNextPump(t *testing.T) {
	if err := appkit.Load(); err != nil {
		t.Fatal(err)
	}
	p := NewPlugin()
	windows := appKitWindows{unbuiltWindows: newUnbuiltWindows("macOS"), plugin: p}
	var manager platform.WindowManager
	entry := platform.WindowEntry{Title: t.Name(), Size: platform.Size{Width: 320, Height: 240}, Hidden: true}
	window := manager.Open(entry)
	var openErr error
	var minimized bool
	var restored, after []platform.WindowChange
	var scale float32
	platformtest.RunOnMainThread(func() {
		if openErr = startSystem(p); openErr != nil {
			return
		}
		defer stopSystem(p)
		if openErr = windows.Open(window, entry); openErr != nil {
			return
		}
		windows.Pump(nil)
		native := p.native.windows[0].native
		scale = float32(native.BackingScaleFactor())
		native.Minimize()
		for deadline := time.Now().Add(5 * time.Second); !minimized && time.Now().Before(deadline); time.Sleep(time.Millisecond) {
			windows.Pump(nil)
			minimized = p.native.windows[0].reported.minimized
		}
		if !minimized {
			return
		}

		native.Restore()
		appkit.ClearNotices()

		restored = windows.Pump(nil)
		after = windows.Pump(nil)
	})

	if openErr != nil {
		t.Fatal(openErr)
	}
	if !minimized {
		t.Fatal("the window was not reported minimized 5s after it was asked")
	}
	want := []platform.WindowChange{{Kind: platform.WindowChangeResize, Window: window, Size: entry.Size, FramebufferSize: framebufferSize(entry.Size, scale), Scale: scale}}
	if resizes := resizesIn(restored); !slices.Equal(resizes, want) {
		t.Errorf("the pump after the restore reported the resizes %v, want %v", resizes, want)
	}
	if resizes := resizesIn(after); len(resizes) != 0 {
		t.Errorf("the pump after that reported the resizes %v, want none", resizes)
	}
}

// resizesIn answers the resizes among changes.
func resizesIn(changes []platform.WindowChange) []platform.WindowChange {
	return slices.DeleteFunc(changes, func(change platform.WindowChange) bool { return change.Kind != platform.WindowChangeResize })
}
