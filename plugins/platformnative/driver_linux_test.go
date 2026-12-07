//go:build amd64 || arm64

package platformnative_test

import (
	"errors"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative"
)

// unbuiltWindows says why the suite does not run on Linux: X11's windows
// are not built yet, so it runs only where the start order picks Wayland,
// or where it picks none, which the suite skips as it finds no display. The
// driver's methods below are Wayland's alone.
var unbuiltWindows = func() string {
	if system, err := platformnative.PickLinuxWindowSystem(); err == nil && system == platform.WindowSystemX11 {
		return "platformnative opens no window on X11 yet (cog#1305)"
	}
	return ""
}()

// What the driver answers for what it cannot make or read on Wayland, made
// once, so that answering allocates nothing.
var (
	errNotOpen       = errors.New("the window is not open")
	errNoMinimize    = platformtest.Unsupported("Wayland tells no minimize")
	errUnbuiltFocus  = platformtest.Unsupported("platformnative reports no focus on Wayland yet (cog#1314)")
	errUnbuiltKeys   = platformtest.Unsupported("platformnative reports no key, text or layout on Wayland yet (cog#1318, cog#1320)")
	errUnbuiltMouse  = platformtest.Unsupported("platformnative reports no pointer on Wayland yet (cog#1319)")
	errUnbuiltCursor = platformtest.Unsupported("platformnative sets no cursor on Wayland yet (cog#1317)")
	// errInputAllocates is what MeetsGate answers for the input path, whose
	// every event allocates in purego's callbacks.
	errInputAllocates = platformtest.Unsupported("each Wayland event allocates 3 times in purego's callbacks until purego#562 is released")
)

// unbuiltOnWayland names, for each of the suite's tests platformnative
// cannot pass on Wayland yet, the change that builds what it checks. A test
// that calls a "make" or "read" method of the driver's first needs none:
// the method's answer skips it.
var unbuiltOnWayland = map[string]string{
	"EachWindowsCursorIsShownAsThePointerEntersIt":                 "platformnative sets no cursor on Wayland yet (cog#1317)",
	"ACursorModeReadsNormalInAWindowWithoutTheFocus":               "platformnative sets no cursor mode on Wayland yet (cog#1317)",
	"ACursorModeInForceFollowsTheFocus":                            "platformnative sets no cursor mode on Wayland yet (cog#1317)",
	"TheCursorMovesWhereAskedOrTheSystemsRefusalIsLogged":          "platformnative moves no cursor on Wayland yet (cog#1317)",
	"EachWindowShownAsItOpensIsRaisedAndTakesTheFocus":             "platformnative reports no focus on Wayland yet (cog#1314)",
	"AWindowsMonitorIsKnownAsItOpens":                              "platformnative knows no monitor on Wayland yet (cog#1314)",
	"EveryLetterKeyIsLabelledByTheLayoutAndEnterAndTheMouseAreNot": "platformnative labels no key on Wayland yet (cog#1318)",
}

// releaseMadeKeys does nothing: the driver makes no key on Wayland yet.
func releaseMadeKeys() {}

// Unbuilt answers why platformnative cannot pass test on Wayland yet, "" for
// a test it passes or one a method's answer skips.
func (*driver) Unbuilt(test string) string { return unbuiltOnWayland[test] }

// RequestClose feeds the plugin's dispatcher xdg_toplevel.close for window,
// as libwayland calls it as the compositor sends it at the close button: no
// client can make the compositor send it. A hidden window, which has no
// toplevel, is fed it all the same, as the plugin tells a window by its tag.
func (d *driver) RequestClose(window platform.Window) error {
	if !platformnative.RequestWaylandClose(d.plugin, window) {
		return errNotOpen
	}
	return nil
}

func (*driver) Focus(platform.Window, bool) error { return errUnbuiltFocus }

func (*driver) Minimize(platform.Window, bool) error { return errNoMinimize }

func (*driver) Key(platform.Window, input.Key, input.Modifiers, bool, bool) error {
	return errUnbuiltKeys
}

func (*driver) Cross(platform.Window, bool) error { return errUnbuiltMouse }

// Title answers the title the plugin gave window's toplevel, which a
// hidden window takes at its next show: no client can read a toplevel's
// title back from the compositor.
func (d *driver) Title(window platform.Window) (string, error) {
	title, open := platformnative.WaylandTitle(d.plugin, window)
	if !open {
		return "", errNotOpen
	}
	return title, nil
}

// Shown answers whether window has its toplevel role, which the compositor
// shows it by: a hidden window has only its wl_surface.
func (d *driver) Shown(window platform.Window) (bool, error) {
	shown, open := platformnative.WaylandShown(d.plugin, window)
	if !open {
		return false, errNotOpen
	}
	return shown, nil
}

func (*driver) ShownCursor() (platform.CursorShape, bool, error) { return 0, false, errUnbuiltCursor }

func (*driver) Motion(platform.Window, platform.Point, platform.Point) error { return errUnbuiltMouse }

func (*driver) Button(platform.Window, input.Key, bool, platform.Point) error { return errUnbuiltMouse }

func (*driver) Wheel(platform.Window, platform.Point, platform.Point) error { return errUnbuiltMouse }

func (*driver) Text(platform.Window, string) error { return errUnbuiltKeys }

func (*driver) SwitchLayout(platform.Window, bool) error { return errUnbuiltKeys }

func (*driver) TextInput(platform.Window) (bool, platform.Rect, int, error) {
	return false, platform.Rect{}, 0, errUnbuiltKeys
}

// MeetsGate answers nil for the idle pump, and for the input path that its
// events allocate in purego's callbacks.
func (*driver) MeetsGate(gate platformtest.Gate) error {
	if gate == platformtest.GateIdlePump {
		return nil
	}
	return errInputAllocates
}
