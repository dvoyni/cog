//go:build amd64 || arm64

package platformnative_test

import (
	"errors"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
)

// unbuiltWindows is empty: Windows's windows open, and the suite runs.
const unbuiltWindows = ""

// unbuiltTests are the suite's tests whose behaviours later tickets build on
// Windows, each with what Unbuilt answers for it: they fail before they call
// the driver, so its answering Unsupported cannot skip them.
var unbuiltTests = func() map[string]string {
	unbuilt := map[string]string{}
	for ticket, tests := range map[string][]string{
		"title, size, fullscreen and visibility (cog#1285)": {
			"ATitleSetIsTheOneTheSystemShows",
			"AResizeIsReportedInWindowSpaceForTheWindowResizedAlone",
			"AWindowGoesFullscreenAndComesBackAtTheSizeAskedMeanwhile",
		},
		"cursors, their modes and the warp (cog#1287)": {
			"EachWindowsCursorIsShownAsThePointerEntersIt",
			"ACursorModeReadsNormalInAWindowWithoutTheFocus",
			"ACursorModeInForceFollowsTheFocus",
			"TheCursorMovesWhereAskedOrTheSystemsRefusalIsLogged",
		},
		"keys and labels (cog#1288)": {
			"EveryLetterKeyIsLabelledByTheLayoutAndEnterAndTheMouseAreNot",
		},
	} {
		for _, test := range tests {
			unbuilt[test] = "platformnative has yet to build Windows's " + ticket
		}
	}
	return unbuilt
}()

// Unbuilt answers why unbuiltTests skips test, "" for a test whose
// behaviours are built.
func (*driver) Unbuilt(test string) string { return unbuiltTests[test] }

// What the driver cannot make or read on Windows yet, each with the ticket
// building it, and what it answers for a window not open.
var (
	errNoTitleOrShown = platformtest.Unsupported("platformnative changes no window on Windows yet (cog#1285)")
	errNoCursor       = platformtest.Unsupported("platformnative shows no cursor of its own on Windows yet (cog#1287)")
	errNoKey          = platformtest.Unsupported("platformnative reports no key on Windows yet (cog#1288)")
	errNoPointer      = platformtest.Unsupported("platformnative reports no pointer on Windows yet (cog#1289)")
	errNoText         = platformtest.Unsupported("platformnative reports no text on Windows yet (cog#1290)")
	errNotOpen        = errors.New("the window is not open")
)

// RequestClose posts the close button's WM_SYSCOMMAND to window, as Windows
// does as the user clicks it, which the default window procedure turns into
// WM_CLOSE as the next pump dispatches it.
func (d *driver) RequestClose(window platform.Window) error {
	handle, open := platformnative.WindowHandle(d.plugin, window)
	if !open {
		return errNotOpen
	}
	return win32.PostMessage(handle, win32.MessageSystemCommand, win32.SystemCommandClose, 0)
}

// Focus sends window WM_SETFOCUS, or WM_KILLFOCUS when focused is false,
// through the window procedure as the next pump dispatches it, as Windows
// sends it as the keyboard's focus moves: the system moves it only to a
// window shown, which the suite's tests of focus keep hidden.
func (d *driver) Focus(window platform.Window, focused bool) error {
	handle, open := platformnative.WindowHandle(d.plugin, window)
	if !open {
		return errNotOpen
	}
	message := uint32(win32.MessageKillFocus)
	if focused {
		message = win32.MessageSetFocus
	}
	return win32.PostMessage(handle, message, 0, 0)
}

// Minimize minimizes window for real, or restores it when minimized is
// false, activating no window, as the user does from its title bar or the
// taskbar: Windows sends the window procedure what changed during the call.
func (d *driver) Minimize(window platform.Window, minimized bool) error {
	handle, open := platformnative.WindowHandle(d.plugin, window)
	if !open {
		return errNotOpen
	}
	if minimized {
		win32.ShowMinimized(handle)
	} else {
		win32.ShowRestored(handle)
	}
	return nil
}

func (*driver) Key(platform.Window, input.Key, input.Modifiers, bool, bool) error { return errNoKey }

func (*driver) Cross(platform.Window, bool) error { return errNoPointer }

func (*driver) Title(platform.Window) (string, error) { return "", errNoTitleOrShown }

func (*driver) Shown(platform.Window) (bool, error) { return false, errNoTitleOrShown }

func (*driver) ShownCursor() (platform.CursorShape, bool, error) { return 0, false, errNoCursor }

func (*driver) Motion(platform.Window, platform.Point, platform.Point) error { return errNoPointer }

func (*driver) Button(platform.Window, input.Key, bool, platform.Point) error { return errNoPointer }

func (*driver) Wheel(platform.Window, platform.Point, platform.Point) error { return errNoPointer }

func (*driver) Text(platform.Window, string) error { return errNoText }

func (*driver) SwitchLayout(platform.Window, bool) error { return errNoKey }

func (*driver) TextInput(platform.Window) (bool, platform.Rect, int, error) {
	return false, platform.Rect{}, 0, errNoText
}

// MeetsGate answers nil for the idle pump, which allocates nothing on
// Windows, and unsupported for a burst of input, which Windows's input
// source does not report yet.
func (*driver) MeetsGate(gate platformtest.Gate) error {
	if gate == platformtest.GateIdlePump {
		return nil
	}
	return errNoKey
}
