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
		"resizes, scale, minimize, focus and the monitor (cog#1294)": {
			"AResizeIsReportedInWindowSpaceForTheWindowResizedAlone",
			"AWindowsMonitorIsKnownAsItOpens",
			"AWindowGoesFullscreenAndComesBackAtTheSizeAskedMeanwhile",
			"EachWindowShownAsItOpensIsRaisedAndTakesTheFocus",
		},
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

func (*driver) Focus(platform.Window, bool) error { return errUnbuilt }

func (*driver) Minimize(platform.Window, bool) error { return errUnbuilt }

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
