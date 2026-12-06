//go:build amd64 || arm64

package platformnative

import (
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative/internal/appkit"
)

// TestAWindowLeavingFullscreenDuringTheAnimationIntoItTakesTheSizeAskedMeanwhile
// drives the window socket as platform does, asking a window out of
// fullscreen while AppKit's animation into it runs, with a size asked in
// fullscreen, and reads what AppKit shows: the window out of fullscreen at
// that size. The suite's test of fullscreen reads the sizes platform
// reports, which macOS reports only once its resizes are built: cog#1294
// deletes this test as the suite's runs.
func TestAWindowLeavingFullscreenDuringTheAnimationIntoItTakesTheSizeAskedMeanwhile(t *testing.T) {
	if err := appkit.Load(); err != nil {
		t.Fatal(err)
	}
	p := NewPlugin()
	windows := appKitWindows{unbuiltWindows: newUnbuiltWindows("macOS"), plugin: p}
	var window platform.Window
	windowed := platform.WindowEntry{Title: "platformnative fullscreen", Size: platform.Size{Width: 320, Height: 200}}
	fullscreen := windowed
	fullscreen.Fullscreen = true
	asked := platform.Size{Width: 400, Height: 300}
	var inFullscreen, sizeInFullscreen, settled platform.Size
	var leftFullscreen bool
	var errs []error
	platformtest.RunOnMainThread(func() {
		if err := startSystem(p); err != nil {
			errs = append(errs, err)
			return
		}
		defer stopSystem(p)
		var changes []platform.WindowChange
		if err := windows.Open(window, windowed); err != nil {
			errs = append(errs, err)
			return
		}
		changes = windows.Pump(changes[:0])

		errs = append(errs, windows.Change(window, windowed, fullscreen))
		changes = windows.Pump(changes[:0])
		inFullscreen = contentSize(p.native.windows[0].native)
		resized := fullscreen
		resized.Size = asked
		errs = append(errs, windows.Change(window, fullscreen, resized))
		sizeInFullscreen = contentSize(p.native.windows[0].native)
		left := windowed
		left.Size = asked
		errs = append(errs, windows.Change(window, resized, left))

		for deadline := time.Now().Add(10 * time.Second); time.Now().Before(deadline); time.Sleep(10 * time.Millisecond) {
			changes = windows.Pump(changes[:0])
			if settled = contentSize(p.native.windows[0].native); settled == asked && !p.native.windows[0].native.Fullscreen() {
				leftFullscreen = true
				break
			}
		}
	})

	for _, err := range errs {
		if err != nil {
			t.Fatal(err)
		}
	}
	if inFullscreen.Width <= windowed.Size.Width || inFullscreen.Height <= windowed.Size.Height {
		t.Fatalf("the window is %v after it was asked into fullscreen, want it larger than %v", inFullscreen, windowed.Size)
	}
	if sizeInFullscreen != inFullscreen {
		t.Errorf("the fullscreen window went from %v to %v at a size asked, want it kept", inFullscreen, sizeInFullscreen)
	}
	if !leftFullscreen {
		t.Errorf("the window is %v 10s after it was asked out of fullscreen, want it out of fullscreen at the size asked meanwhile, %v", settled, asked)
	}
}
