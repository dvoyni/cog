//go:build amd64 || arm64

package platformnative_test

import (
	"fmt"
	"os"
	"os/exec"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative"
)

// x11Driver is the driver where the start order picks X11: what the server
// and the window manager send it makes, as real events where a client can
// send them, and what the server shows it reads.
type x11Driver struct{ *driver }

// What the driver answers for what it cannot make or read on X11 yet, each
// with the ticket building it, made once, so that answering allocates
// nothing.
var (
	errX11UnbuiltWindow = platformtest.Unsupported("platformnative titles, shows, hides and minimizes no window on X11 yet (cog#1306)")
	errX11UnbuiltFocus  = platformtest.Unsupported("platformnative reports no focus on X11 yet (cog#1307)")
	errX11UnbuiltCursor = platformtest.Unsupported("platformnative sets no cursor on X11 yet (cog#1308)")
	errX11UnbuiltMouse  = platformtest.Unsupported("platformnative reports no pointer on X11 yet (cog#1310)")
	errX11UnbuiltText   = platformtest.Unsupported("platformnative reports no text on X11 yet (cog#1311)")
	errX11Unmade        = platformtest.Unsupported("the key has no evdev code, or a modifier no real modifier in the server's keymap")
	errSharedXServer    = platformtest.Unsupported("an X server's layout is every client's: TestLabelsFollowTheLayoutOnAnXServerOfItsOwn runs this test on an X server of its own")
)

// unbuiltOnX11 names, for each of the suite's tests platformnative cannot
// pass on X11 yet, the ticket that builds what it checks. A test that calls
// a "make" or "read" method of the driver's first needs none: the method's
// answer skips it.
var unbuiltOnX11 = map[string]string{
	"EachWindowsCursorIsShownAsThePointerEntersIt":             "platformnative sets no cursor on X11 yet (cog#1308)",
	"ACursorModeReadsNormalInAWindowWithoutTheFocus":           "platformnative sets no cursor mode on X11 yet (cog#1308)",
	"TheCursorMovesWhereAskedOrTheSystemsRefusalIsLogged":      "platformnative moves no cursor on X11 yet (cog#1308)",
	"ATitleSetIsTheOneTheSystemShows":                          "platformnative titles no window on X11 yet (cog#1306)",
	"AResizeIsReportedInWindowSpaceForTheWindowResizedAlone":   "platformnative resizes no window on X11 yet (cog#1306, cog#1307)",
	"AWindowGoesFullscreenAndComesBackAtTheSizeAskedMeanwhile": "platformnative puts no window fullscreen on X11 yet (cog#1306)",
	"EachWindowShownAsItOpensIsRaisedAndTakesTheFocus":         "platformnative raises no window and reports no focus on X11 yet (cog#1306, cog#1307)",
	"AWindowsMonitorIsKnownAsItOpens":                          "platformnative knows no monitor on X11 yet (cog#1307)",
}

// Unbuilt answers why platformnative cannot pass test on X11 yet, "" for a
// test it passes or one a method's answer skips.
func (x11Driver) Unbuilt(test string) string { return unbuiltOnX11[test] }

// RequestClose sends window WM_DELETE_WINDOW as the window manager does at
// its close button, a ClientMessage the server delivers to the plugin, and
// waits until the plugin has read it, for its next pump to report.
func (d x11Driver) RequestClose(window platform.Window) error {
	open, err := platformnative.RequestX11Close(d.plugin, window)
	if !open {
		return errNotOpen
	}
	return err
}

func (x11Driver) Focus(platform.Window, bool) error { return errX11UnbuiltFocus }

func (x11Driver) Minimize(platform.Window, bool) error { return errX11UnbuiltWindow }

// x11KeyTime is the time of the last key the driver made, which each key
// made after it passes, so that no release and press it makes are taken for
// a repeat the server made without detectable autorepeat.
var x11KeyTime uint32

// Key sends window the key's KeyPress or KeyRelease as the server sends it,
// with modifiers in force after it, the plugin having made the window and
// so taking what is sent to it with no mask: a repeat is a press of the key
// held, as the server sends it with detectable autorepeat. A hidden window
// takes no key from the keyboard, nor from XTEST, so the event is sent.
func (d x11Driver) Key(window platform.Window, key input.Key, modifiers input.Modifiers, pressed, _ bool) error {
	x11KeyTime += 10
	open, made, err := platformnative.MakeX11Key(d.plugin, window, key, modifiers, pressed, x11KeyTime)
	switch {
	case !open:
		return errNotOpen
	case !made:
		return errX11Unmade
	}
	return err
}

// releaseMadeX11Keys does nothing: the keys the driver makes are sent to the
// plugin alone, holding none down on the server.
func releaseMadeX11Keys() {}

func (x11Driver) Cross(platform.Window, bool) error { return errX11UnbuiltMouse }

func (x11Driver) Title(platform.Window) (string, error) { return "", errX11UnbuiltWindow }

func (x11Driver) Shown(platform.Window) (bool, error) { return false, errX11UnbuiltWindow }

func (x11Driver) ShownCursor() (platform.CursorShape, bool, error) {
	return 0, false, errX11UnbuiltCursor
}

func (x11Driver) Motion(platform.Window, platform.Point, platform.Point) error {
	return errX11UnbuiltMouse
}

func (x11Driver) Button(platform.Window, input.Key, bool, platform.Point) error {
	return errX11UnbuiltMouse
}

func (x11Driver) Wheel(platform.Window, platform.Point, platform.Point) error {
	return errX11UnbuiltMouse
}

func (x11Driver) Text(platform.Window, string) error { return errX11UnbuiltText }

// SwitchLayout adds German to the server's layout, US as Xvfb starts, with
// setxkbmap, and locks its group, as the user switching to it does, or
// locks the first group and sets US alone back. The plugin hears of the
// keymap's change and of the group's from XKB's notifies. A server's layout
// is every client's, so it switches only on an X server of the test
// process's own, where TestLabelsFollowTheLayoutOnAnXServerOfItsOwn runs it.
func (d x11Driver) SwitchLayout(_ platform.Window, german bool) error {
	if os.Getenv(platformnative.OwnXServerVariable) == "" {
		return errSharedXServer
	}
	if german {
		if err := runSetxkbmap("-layout", "us,de"); err != nil {
			return err
		}
		return platformnative.LockX11Group(d.plugin, 1)
	}
	if err := platformnative.LockX11Group(d.plugin, 0); err != nil {
		return err
	}
	return runSetxkbmap("-layout", "us")
}

// runSetxkbmap runs setxkbmap with arguments, answering what it said where
// it failed.
func runSetxkbmap(arguments ...string) error {
	if output, err := exec.Command("setxkbmap", arguments...).CombinedOutput(); err != nil {
		return fmt.Errorf("setxkbmap %v: %w: %s", arguments, err, output)
	}
	return nil
}

func (x11Driver) TextInput(platform.Window) (bool, platform.Rect, int, error) {
	return false, platform.Rect{}, 0, errX11UnbuiltText
}

// MeetsGate answers nil for the idle pump, and for a burst of input that
// the pointer it makes after its keys is not reported yet.
func (x11Driver) MeetsGate(gate platformtest.Gate) error {
	if gate == platformtest.GateIdlePump {
		return nil
	}
	return errX11UnbuiltMouse
}
