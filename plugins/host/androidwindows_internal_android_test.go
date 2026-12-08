//go:build amd64 || arm64

package host

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
)

// TestTheApplicationsSuspendAndResumeComeInOrderWithTheWindowsSizes stops and
// starts the activity as NativeActivity's onStop and onStart do: the window
// is 0x0 at the scale it had, then the application suspended; then it
// resumed, then the window at its sizes again, the safe areas aside. It runs where an activity
// lives with its native window, as in the test binary cogship -test
// launches.
func TestTheApplicationsSuspendAndResumeComeInOrderWithTheWindowsSizes(t *testing.T) {
	windows, _, window := openAndroidWindow(t)
	if shownWindow.window == nil {
		t.Skip("no activity lives with a native window: cogship -test runs the test in one")
	}
	sizes := shownWindow.sizes

	hostRecordActivityStop(nil)
	hostRecordActivityStart(nil)
	changes := slices.DeleteFunc(windows.Pump(nil), func(change platform.WindowChange) bool {
		return change.Kind == platform.WindowChangeSafeArea
	})

	want := []platform.WindowChange{
		{Kind: platform.WindowChangeResize, Window: window, Scale: sizes.scale},
		{Kind: platform.WindowChangeApplicationSuspended},
		{Kind: platform.WindowChangeApplicationResumed},
		{Kind: platform.WindowChangeResize, Window: window, Size: sizes.size, FramebufferSize: sizes.framebuffer, Scale: sizes.scale},
	}
	if !slices.Equal(changes, want) {
		t.Errorf("a stop and a start reported\n%+v\nwant\n%+v", changes, want)
	}
}

// TestTheCutoutAndTheVisibleBarsAreLeftOutOfTheSafeArea tells the insets of
// a portrait window and of a landscape one, as the moto g06 has them: the
// safe area leaves out the deeper of the cutout and the bars at each edge,
// in window space.
func TestTheCutoutAndTheVisibleBarsAreLeftOutOfTheSafeArea(t *testing.T) {
	windows, _, window := openAndroidWindow(t)
	portrait := androidSizes{size: platform.Size{Width: 411, Height: 937}, framebuffer: platform.Size{Width: 720, Height: 1640}, scale: 1.75}
	landscape := androidSizes{size: platform.Size{Width: 937, Height: 411}, framebuffer: platform.Size{Width: 1640, Height: 720}, scale: 1.75}

	for _, test := range []struct {
		name   string
		sizes  androidSizes
		insets androidInsets
		want   platform.Rect
	}{
		{"portrait", portrait, androidInsets{cutout: pixelInsets{top: 70}, bars: pixelInsets{top: 56, bottom: 42}, width: 720, height: 1640},
			platform.Rect{Y: 40, Width: 411, Height: 937 - 40 - 24}},
		{"landscape", landscape, androidInsets{cutout: pixelInsets{left: 70}, bars: pixelInsets{bottom: 42}, width: 1640, height: 720},
			platform.Rect{X: 40, Width: 937 - 40, Height: 411 - 24}},
	} {
		receivedRecords.Push(androidRecord{kind: androidRecordInsets, insets: test.insets})
		receivedRecords.Push(androidRecord{kind: androidRecordResize, sizes: test.sizes})
		changes := windows.Pump(nil)

		want := platform.WindowChange{Kind: platform.WindowChangeSafeArea, Window: window, SafeArea: test.want}
		if index := slices.IndexFunc(changes, func(change platform.WindowChange) bool {
			return change.Kind == platform.WindowChangeSafeArea
		}); index < 0 || changes[index] != want {
			t.Errorf("%s's insets reported\n%+v\nwant them to hold %+v", test.name, changes, want)
		}
	}
}
