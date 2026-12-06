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
		"cursors, their modes and the warp (cog#1295)": {
			"EachWindowsCursorIsShownAsThePointerEntersIt",
			"ACursorModeReadsNormalInAWindowWithoutTheFocus",
			"ACursorModeInForceFollowsTheFocus",
			"TheCursorMovesWhereAskedOrTheSystemsRefusalIsLogged",
		},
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

// Minimize minimizes the window into the Dock with miniaturize:, or restores
// it with deminiaturize: when minimized is false, which shows it, as its
// title bar's button and its Dock tile do. AppKit animates either, and tells
// the window's delegate as the animation ends, at a later pump.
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

func (*driver) Cross(platform.Window, bool) error { return errUnbuilt }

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

func (*driver) ShownCursor() (platform.CursorShape, bool, error) { return 0, false, errUnbuilt }

func (*driver) Motion(platform.Window, platform.Point, platform.Point) error { return errUnbuilt }

func (*driver) Button(platform.Window, input.Key, bool, platform.Point) error { return errUnbuilt }

func (*driver) Wheel(platform.Window, platform.Point, platform.Point) error { return errUnbuilt }

func (*driver) Text(platform.Window, string) error { return errUnbuilt }

func (*driver) SwitchLayout(platform.Window, bool) error { return errUnbuilt }

func (*driver) TextInput(platform.Window) (bool, platform.Rect, int, error) {
	return false, platform.Rect{}, 0, errUnbuilt
}

// MeetsGate answers nil for the idle pump, and errUnbuilt for the input path,
// which macOS's input does not make yet.
func (*driver) MeetsGate(gate platformtest.Gate) error {
	if gate == platformtest.GateIdlePump {
		return nil
	}
	return errUnbuilt
}
