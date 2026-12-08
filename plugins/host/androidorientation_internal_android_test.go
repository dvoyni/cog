//go:build amd64 || arm64

package host

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
)

// openTurningWindow opens a window in a new plugin's window system, unpumped,
// with nothing decoded of the activity before it, and answers the window
// system and the window.
func openTurningWindow(t *testing.T) (androidWindows, platform.Window) {
	t.Helper()
	decodedActivity = decodedActivityState{records: decodedActivity.records[:0]}
	p := NewPlugin()
	windows := androidWindows{unbuiltWindows: newUnbuiltWindows("Android"), plugin: p}
	var manager platform.WindowManager
	window := manager.Open(platform.WindowEntry{})
	if err := windows.Open(window, platform.WindowEntry{}); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() {
		stopSystem(p)
		decodedActivity = decodedActivityState{records: decodedActivity.records[:0]}
	})
	return windows, window
}

// pushOrientation pushes the record Java's main thread pushes for a display
// facing orientation, reversed where reversed is set.
func pushOrientation(orientation platform.OrientationFlags, reversed bool) {
	receivedRecords.Push(androidRecord{kind: androidRecordOrientation, orientation: androidOrientation{flag: orientation, reversed: reversed}})
}

// pushFramebuffer pushes the record Java's main thread pushes for a
// framebuffer of width by height pixels at a scale of 2.
func pushFramebuffer(width, height int) {
	receivedRecords.Push(androidRecord{kind: androidRecordResize, sizes: androidSizes{
		size:        platform.Size{Width: width / 2, Height: height / 2},
		framebuffer: platform.Size{Width: width, Height: height},
		scale:       2,
	}})
}

// pushCutout pushes the record Java's main thread pushes for the display
// cutout cutout, in pixels, told for a window of width by height pixels.
func pushCutout(cutout pixelInsets, width, height int32) {
	receivedRecords.Push(androidRecord{kind: androidRecordInsets, insets: androidInsets{cutout: cutout, width: width, height: height}})
}

// makeOrientationChange makes the change of window facing orientation,
// reversed where reversed is set.
func makeOrientationChange(window platform.Window, orientation platform.OrientationFlags, reversed bool) platform.WindowChange {
	return platform.WindowChange{Kind: platform.WindowChangeOrientation, Window: window, Orientation: orientation, Reversed: reversed}
}

// makeResizeChange makes the resize of window to a framebuffer of width by
// height pixels at a scale of 2.
func makeResizeChange(window platform.Window, width, height int) platform.WindowChange {
	return platform.WindowChange{
		Kind:            platform.WindowChangeResize,
		Window:          window,
		Size:            platform.Size{Width: width / 2, Height: height / 2},
		FramebufferSize: platform.Size{Width: width, Height: height},
		Scale:           2,
	}
}

func TestEachRotationFacesItsWayFromTheDisplaysNaturalOrientation(t *testing.T) {
	tests := []struct {
		rotation         int32
		naturalLandscape bool
		orientation      platform.OrientationFlags
		reversed         bool
	}{
		{0, false, platform.OrientationFlagPortrait, false},
		{1, false, platform.OrientationFlagLandscape, false},
		{2, false, platform.OrientationFlagPortrait, true},
		{3, false, platform.OrientationFlagLandscape, true},
		{0, true, platform.OrientationFlagLandscape, false},
		{1, true, platform.OrientationFlagPortrait, true},
		{2, true, platform.OrientationFlagLandscape, true},
		{3, true, platform.OrientationFlagPortrait, false},
	}
	for _, test := range tests {
		got := makeAndroidOrientation(test.rotation, test.naturalLandscape)
		if got != (androidOrientation{flag: test.orientation, reversed: test.reversed}) {
			t.Errorf("rotation %d, natural landscape %v, faces %b reversed %v, want %b reversed %v", test.rotation, test.naturalLandscape, got.flag, got.reversed, test.orientation, test.reversed)
		}
	}
}

func TestTheFirstOrientationComesBeforeTheFirstResizeAndSafeArea(t *testing.T) {
	windows, window := openTurningWindow(t)

	pushOrientation(platform.OrientationFlagPortrait, false)
	pushFramebuffer(200, 400)
	changes := windows.Pump(nil)

	want := []platform.WindowChange{
		{Kind: platform.WindowChangeOpened, Window: window, Native: platform.NativeHandle{System: platform.WindowSystemAndroid}},
		makeOrientationChange(window, platform.OrientationFlagPortrait, false),
		makeResizeChange(window, 200, 400),
		{Kind: platform.WindowChangeSafeArea, Window: window, SafeArea: platform.Rect{Width: 100, Height: 200}},
	}
	if !slices.Equal(changes, want) {
		t.Errorf("the first pump reported\n%+v\nwant\n%+v", changes, want)
	}
}

func TestAQuarterTurnReportsItsOrientationResizeAndSafeAreaTogether(t *testing.T) {
	windows, window := openTurningWindow(t)
	pushOrientation(platform.OrientationFlagPortrait, false)
	pushFramebuffer(200, 400)
	pushCutout(pixelInsets{top: 20}, 200, 400)
	windows.Pump(nil)

	pushOrientation(platform.OrientationFlagLandscape, false)
	pushCutout(pixelInsets{left: 20}, 400, 200)
	waiting := windows.Pump(nil)
	pushFramebuffer(400, 200)
	turned := windows.Pump(nil)

	if len(waiting) != 0 {
		t.Errorf("a turn's orientation and insets before its size reported %+v, want nothing", waiting)
	}
	want := []platform.WindowChange{
		makeOrientationChange(window, platform.OrientationFlagLandscape, false),
		makeResizeChange(window, 400, 200),
		{Kind: platform.WindowChangeSafeArea, Window: window, SafeArea: platform.Rect{X: 10, Width: 190, Height: 100}},
	}
	if !slices.Equal(turned, want) {
		t.Errorf("a quarter turn reported\n%+v\nwant\n%+v", turned, want)
	}
}

func TestAHalfTurnReportsItsOrientationBeforeItsSafeArea(t *testing.T) {
	windows, window := openTurningWindow(t)
	pushOrientation(platform.OrientationFlagLandscape, false)
	pushFramebuffer(400, 200)
	pushCutout(pixelInsets{left: 20}, 400, 200)
	windows.Pump(nil)

	pushOrientation(platform.OrientationFlagLandscape, true)
	pushCutout(pixelInsets{right: 20}, 400, 200)
	changes := windows.Pump(nil)

	want := []platform.WindowChange{
		makeOrientationChange(window, platform.OrientationFlagLandscape, true),
		{Kind: platform.WindowChangeSafeArea, Window: window, SafeArea: platform.Rect{Width: 190, Height: 100}},
	}
	if !slices.Equal(changes, want) {
		t.Errorf("a half turn reported\n%+v\nwant\n%+v", changes, want)
	}
}

func TestATurnWithNoSizeWaitsForTheSize(t *testing.T) {
	windows, window := openTurningWindow(t)
	pushOrientation(platform.OrientationFlagPortrait, false)
	pushFramebuffer(200, 400)
	windows.Pump(nil)
	pushFramebuffer(0, 0)
	windows.Pump(nil)

	pushOrientation(platform.OrientationFlagLandscape, false)
	waiting := windows.Pump(nil)
	pushFramebuffer(400, 200)
	turned := windows.Pump(nil)

	if len(waiting) != 0 {
		t.Errorf("a turn while the window has no size reported %+v, want nothing", waiting)
	}
	want := []platform.WindowChange{
		makeOrientationChange(window, platform.OrientationFlagLandscape, false),
		makeResizeChange(window, 400, 200),
		{Kind: platform.WindowChangeSafeArea, Window: window, SafeArea: platform.Rect{Width: 200, Height: 100}},
	}
	if !slices.Equal(turned, want) {
		t.Errorf("the size after a turn reported\n%+v\nwant\n%+v", turned, want)
	}
}

func TestAnOrientationToldAgainReportsNothing(t *testing.T) {
	windows, _ := openTurningWindow(t)
	pushOrientation(platform.OrientationFlagPortrait, false)
	pushFramebuffer(200, 400)
	windows.Pump(nil)

	pushOrientation(platform.OrientationFlagPortrait, false)
	changes := windows.Pump(nil)

	if len(changes) != 0 {
		t.Errorf("an orientation told again reported %+v, want nothing", changes)
	}
}
