//go:build amd64 || arm64

package platformnative_test

import (
	"errors"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative"
)

// unbuiltWindows says why the suite does not run on macOS: empty, since
// macOS's windows are built.
const unbuiltWindows = ""

// errUnbuilt is what the driver answers for what it cannot make or read on
// macOS yet.
var errUnbuilt = platformtest.Unsupported("platformnative does not make or read this on macOS yet")

// unbuiltTests are the suite's tests whose behaviours later tickets build on
// macOS, each with what Unbuilt answers for it.
var unbuiltTests = func() map[string]string {
	unbuilt := map[string]string{}
	for ticket, tests := range map[string][]string{
		"keys and labels (cog#1296)": {
			"EveryLetterKeyIsLabelledByTheLayoutAndEnterAndTheMouseAreNot",
		},
	} {
		for _, test := range tests {
			unbuilt[test] = "platformnative has yet to build macOS's " + ticket
		}
	}
	return unbuilt
}()

// Unbuilt answers why unbuiltTests skips test, "" for a test whose
// behaviours are built.
func (*driver) Unbuilt(test string) string { return unbuiltTests[test] }

// errNotOpen is what a method answers for a window not open.
var errNotOpen = errors.New("the window is not open")

// RequestClose clicks the window's close button through performClose:, as
// the user does, which AppKit tells the window's delegate.
func (d *driver) RequestClose(window platform.Window) error {
	native, open := platformnative.Native(d.plugin, window)
	if !open {
		return errNotOpen
	}
	native.PerformClose()
	return nil
}

// Focus sends the window's delegate windowDidBecomeKey:, or
// windowDidResignKey: when focused is false, as AppKit does: AppKit gives the
// key to no window of an application it does not activate, and it may not
// activate a binary started unattended, as from a shell with no terminal in
// front.
func (d *driver) Focus(window platform.Window, focused bool) error {
	native, open := platformnative.Native(d.plugin, window)
	if !open {
		return errNotOpen
	}
	native.TellFocus(focused)
	return nil
}

// Minimize minimizes the window into the Dock with miniaturize:, as its
// title bar's button does, which AppKit may animate, telling the window's
// delegate as the animation ends, at a later pump. Where minimized is false
// it restores the window with orderFront:, as bringing it forward does,
// which shows it at once: a click on its Dock tile, deminiaturize:, waits on
// the Dock, which GitHub's macOS runner never finished in 5s.
func (d *driver) Minimize(window platform.Window, minimized bool) error {
	native, open := platformnative.Native(d.plugin, window)
	if !open {
		return errNotOpen
	}
	if minimized {
		native.Minimize()
	} else {
		native.Restore()
	}
	return nil
}

func (*driver) Key(platform.Window, input.Key, input.Modifiers, bool, bool) error { return errUnbuilt }

// Cross posts the pointer entering the window, or leaving it, as the
// window server tells it.
func (d *driver) Cross(window platform.Window, entered bool) error {
	if !platformnative.PostCrossing(d.plugin, window, entered) {
		return errNotOpen
	}
	return nil
}

// Title reads the title of the window's NSWindow.
func (d *driver) Title(window platform.Window) (string, error) {
	native, open := platformnative.Native(d.plugin, window)
	if !open {
		return "", errNotOpen
	}
	return native.Title(), nil
}

// Shown reads whether the window's NSWindow is visible.
func (d *driver) Shown(window platform.Window) (bool, error) {
	native, open := platformnative.Native(d.plugin, window)
	if !open {
		return false, errNotOpen
	}
	return native.Visible(), nil
}

// errUnknownCursor is what ShownCursor answers where the application shows
// a cursor platformnative did not make.
var errUnknownCursor = errors.New("the application shows a cursor platformnative did not make")

// ShownCursor reads the cursor the application shows, NSCursor's current
// one, which tells its shape and whether it is visible.
func (*driver) ShownCursor() (platform.CursorShape, bool, error) {
	shape, visible, known := platformnative.ShownCursor()
	if !known {
		return 0, false, errUnknownCursor
	}
	return shape, visible, nil
}

func (*driver) Text(platform.Window, string) error { return errUnbuilt }

func (*driver) SwitchLayout(platform.Window, bool) error { return errUnbuilt }

func (*driver) TextInput(platform.Window) (bool, platform.Rect, int, error) {
	return false, platform.Rect{}, 0, errUnbuilt
}

// errBurstUnbuilt is what MeetsGate answers for the input burst, which
// makes keys and text besides the mouse.
var errBurstUnbuilt = platformtest.Unsupported("the burst makes keys and text, which platformnative has yet to build on macOS (cog#1296, cog#1298)")

// MeetsGate answers nil for the idle pump, and errBurstUnbuilt for the input
// burst.
func (*driver) MeetsGate(gate platformtest.Gate) error {
	if gate == platformtest.GateIdlePump {
		return nil
	}
	return errBurstUnbuilt
}
