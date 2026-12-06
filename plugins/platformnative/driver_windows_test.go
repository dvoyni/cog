//go:build amd64 || arm64

package platformnative_test

import (
	"errors"
	"unsafe"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
	"golang.org/x/sys/windows"
)

// unbuiltWindows is empty: Windows's windows open, and the suite runs.
const unbuiltWindows = ""

// unbuiltTests are the suite's tests whose behaviours later tickets build on
// Windows, each with what Unbuilt answers for it: they fail before they call
// the driver, so its answering Unsupported cannot skip them.
var unbuiltTests = func() map[string]string {
	unbuilt := map[string]string{}
	for ticket, tests := range map[string][]string{
		"resizes, scale, minimize, focus and the monitor (cog#1286)": {
			"AResizeIsReportedInWindowSpaceForTheWindowResizedAlone",
			"AWindowGoesFullscreenAndComesBackAtTheSizeAskedMeanwhile",
			"AWindowsMonitorIsKnownAsItOpens",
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
	errNoFocus   = platformtest.Unsupported("platformnative reports no focus or minimize on Windows yet (cog#1286)")
	errNoCursor  = platformtest.Unsupported("platformnative shows no cursor of its own on Windows yet (cog#1287)")
	errNoKey     = platformtest.Unsupported("platformnative reports no key on Windows yet (cog#1288)")
	errNoPointer = platformtest.Unsupported("platformnative reports no pointer on Windows yet (cog#1289)")
	errNoText    = platformtest.Unsupported("platformnative reports no text on Windows yet (cog#1290)")
	errNotOpen   = errors.New("the window is not open")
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

func (*driver) Focus(platform.Window, bool) error { return errNoFocus }

func (*driver) Minimize(platform.Window, bool) error { return errNoFocus }

func (*driver) Key(platform.Window, input.Key, input.Modifiers, bool, bool) error { return errNoKey }

func (*driver) Cross(platform.Window, bool) error { return errNoPointer }

// getWindowText is GetWindowTextW, which the driver reads a title with.
var getWindowText = windows.NewLazySystemDLL("user32.dll").NewProc("GetWindowTextW")

// Title answers the title Windows shows on window.
func (d *driver) Title(window platform.Window) (string, error) {
	handle, open := platformnative.WindowHandle(d.plugin, window)
	if !open {
		return "", errNotOpen
	}
	title := make([]uint16, 256)
	length, _, err := getWindowText.Call(uintptr(handle), uintptr(unsafe.Pointer(&title[0])), uintptr(len(title)))
	if length == 0 && err != windows.ERROR_SUCCESS {
		return "", err
	}
	return windows.UTF16ToString(title[:length]), nil
}

// Shown answers whether Windows shows window.
func (d *driver) Shown(window platform.Window) (bool, error) {
	handle, open := platformnative.WindowHandle(d.plugin, window)
	if !open {
		return false, errNotOpen
	}
	return windows.IsWindowVisible(windows.HWND(handle)), nil
}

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
