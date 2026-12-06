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

// unbuiltSuiteTests are the suite's tests of what platformnative has yet to
// build on Windows, by name, each with the ticket building it, which go test
// skips until it is built.
var unbuiltSuiteTests = map[string]string{
	"ATitleSetIsTheOneTheSystemShows":                          "cog#1285",
	"AResizeIsReportedInWindowSpaceForTheWindowResizedAlone":   "cog#1285",
	"AWindowGoesFullscreenAndComesBackAtTheSizeAskedMeanwhile": "cog#1285",
	"AWindowsMonitorIsKnownAsItOpens":                          "cog#1286",
	"EachWindowsCursorIsShownAsThePointerEntersIt":             "cog#1287",
	"ACursorModeReadsNormalInAWindowWithoutTheFocus":           "cog#1287",
	"ACursorModeInForceFollowsTheFocus":                        "cog#1287",
	"TheCursorMovesWhereAskedOrTheSystemsRefusalIsLogged":      "cog#1287",
}

// What the driver cannot make or read on Windows yet, each with the ticket
// building it, and what it answers for a window not open.
var (
	errNoTitleOrShown = platformtest.Unsupported("platformnative changes no window on Windows yet (cog#1285)")
	errNoFocus        = platformtest.Unsupported("platformnative reports no focus or minimize on Windows yet (cog#1286)")
	errNoCursor       = platformtest.Unsupported("platformnative shows no cursor of its own on Windows yet (cog#1287)")
	errNoKey          = platformtest.Unsupported("platformnative reports no key on Windows yet (cog#1288)")
	errNoPointer      = platformtest.Unsupported("platformnative reports no pointer on Windows yet (cog#1289)")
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

func (*driver) Focus(platform.Window, bool) error { return errNoFocus }

func (*driver) Minimize(platform.Window, bool) error { return errNoFocus }

func (*driver) Key(platform.Window, input.Key, input.Modifiers, bool, bool) error { return errNoKey }

func (*driver) Cross(platform.Window, bool) error { return errNoPointer }

func (*driver) Title(platform.Window) (string, error) { return "", errNoTitleOrShown }

func (*driver) Shown(platform.Window) (bool, error) { return false, errNoTitleOrShown }

func (*driver) ShownCursor() (platform.CursorShape, bool, error) { return 0, false, errNoCursor }
