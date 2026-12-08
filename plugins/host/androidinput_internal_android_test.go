//go:build amd64 || arm64

package host

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// openAndroidWindow opens a window in a new plugin's window system, at a
// scale of 2, pumps it and collects its input source's changes once, as
// input's first ProcessInput does, and answers the window system, its input
// source and the window.
func openAndroidWindow(t *testing.T) (androidWindows, androidInput, platform.Window) {
	t.Helper()
	p := NewPlugin()
	windows := androidWindows{unbuiltWindows: newUnbuiltWindows("Android"), plugin: p}
	source := androidInput{plugin: p}
	var manager platform.WindowManager
	window := manager.Open(platform.WindowEntry{})
	if err := windows.Open(window, platform.WindowEntry{}); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { stopSystem(p) })
	receivedRecords.Push(androidRecord{kind: androidRecordResize, sizes: androidSizes{scale: 2}})
	windows.Pump(nil)
	source.AppendChanges(nil)
	return windows, source, window
}

// pushTouch pushes the records the input thread pushes for a touch down at
// down, moved to each of moves, and lifted at the last, all in pixels.
func pushTouch(down platform.Point, moves ...platform.Point) {
	receivedRecords.Push(androidRecord{kind: androidRecordTouchDown, position: down})
	for _, move := range moves {
		receivedRecords.Push(androidRecord{kind: androidRecordTouchMove, position: move})
	}
	receivedRecords.Push(androidRecord{kind: androidRecordTouchUp, position: moves[len(moves)-1]})
}

// makeTouchChange makes a touch's change of kind in window at position, a
// press or release of KeyMouseLeft for a key change.
func makeTouchChange(kind input.ChangeKind, window platform.Window, position platform.Point, pressed bool) input.Change {
	return input.Change{Kind: kind, Window: window, Key: input.KeyMouseLeft, Pressed: pressed, Position: position, PointerKind: input.PointerKindTouch}
}

func TestATouchDrivesThePointerAsTouchInWindowSpace(t *testing.T) {
	windows, source, window := openAndroidWindow(t)

	pushTouch(platform.Point{X: 100, Y: 60}, platform.Point{X: 120, Y: 80})
	windows.Pump(nil)
	changes := source.AppendChanges(nil)

	want := []input.Change{
		makeTouchChange(input.ChangePointerEnter, window, platform.Point{X: 50, Y: 30}, false),
		makeTouchChange(input.ChangeKey, window, platform.Point{X: 50, Y: 30}, true),
		makeTouchChange(input.ChangePointerMove, window, platform.Point{X: 60, Y: 40}, false),
		makeTouchChange(input.ChangeKey, window, platform.Point{X: 60, Y: 40}, false),
		makeTouchChange(input.ChangePointerLeave, window, platform.Point{X: 60, Y: 40}, false),
	}
	if !slices.Equal(changes, want) {
		t.Errorf("a touch reported\n%+v\nwant\n%+v", changes, want)
	}
}

func TestACancelledTouchIsItsLeaveAlone(t *testing.T) {
	windows, source, window := openAndroidWindow(t)

	receivedRecords.Push(androidRecord{kind: androidRecordTouchDown, position: platform.Point{X: 40, Y: 20}})
	receivedRecords.Push(androidRecord{kind: androidRecordTouchCancel})
	windows.Pump(nil)
	changes := source.AppendChanges(nil)

	want := []input.Change{
		makeTouchChange(input.ChangePointerEnter, window, platform.Point{X: 20, Y: 10}, false),
		makeTouchChange(input.ChangeKey, window, platform.Point{X: 20, Y: 10}, true),
		makeTouchChange(input.ChangePointerLeave, window, platform.Point{}, false),
	}
	if !slices.Equal(changes, want) {
		t.Errorf("a cancelled touch reported\n%+v\nwant\n%+v", changes, want)
	}
}

func TestBackIsKeyBrowserBack(t *testing.T) {
	windows, source, window := openAndroidWindow(t)

	receivedRecords.Push(androidRecord{kind: androidRecordKey, key: input.KeyBrowserBack, pressed: true})
	receivedRecords.Push(androidRecord{kind: androidRecordKey, key: input.KeyBrowserBack})
	windows.Pump(nil)
	changes := source.AppendChanges(nil)

	want := []input.Change{
		{Kind: input.ChangeKey, Window: window, Key: input.KeyBrowserBack, Pressed: true},
		{Kind: input.ChangeKey, Window: window, Key: input.KeyBrowserBack},
	}
	if !slices.Equal(changes, want) {
		t.Errorf("back reported\n%+v\nwant\n%+v", changes, want)
	}
}

func TestInputBeforeTheSourceIsAskedIsDropped(t *testing.T) {
	p := NewPlugin()
	windows := androidWindows{unbuiltWindows: newUnbuiltWindows("Android"), plugin: p}
	var manager platform.WindowManager
	if err := windows.Open(manager.Open(platform.WindowEntry{}), platform.WindowEntry{}); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { stopSystem(p) })
	windows.Pump(nil)

	pushTouch(platform.Point{X: 100, Y: 60}, platform.Point{X: 120, Y: 80})
	windows.Pump(nil)

	if changes := (androidInput{plugin: p}).AppendChanges(nil); len(changes) != 0 {
		t.Errorf("a touch before the input source was first asked reported %+v, want nothing", changes)
	}
}
