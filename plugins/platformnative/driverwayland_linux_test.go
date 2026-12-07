//go:build amd64 || arm64

package platformnative_test

import (
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative"
)

// waylandDriver is the driver where the start order picks Wayland: what the
// compositor sends it makes, and what it shows it reads.
type waylandDriver struct{ *driver }

// What the driver answers for what it cannot make or read on Wayland, made
// once, so that answering allocates nothing.
var (
	errNoMinimize    = platformtest.Unsupported("Wayland tells no minimize")
	errUnbuiltFocus  = platformtest.Unsupported("platformnative reports no focus on Wayland yet (cog#1314)")
	errUnbuiltKeys   = platformtest.Unsupported("platformnative reports no key, text or layout on Wayland yet (cog#1318, cog#1320)")
	errUnbuiltMouse  = platformtest.Unsupported("platformnative reports no pointer on Wayland yet (cog#1319)")
	errUnbuiltWindow = platformtest.Unsupported("platformnative titles, shows and hides no window on Wayland yet (cog#1313)")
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
	"ATitleSetIsTheOneTheSystemShows":                              "platformnative titles no window on Wayland yet (cog#1313)",
	"AResizeIsReportedInWindowSpaceForTheWindowResizedAlone":       "platformnative resizes no window on Wayland yet (cog#1314)",
	"EachWindowShownAsItOpensIsRaisedAndTakesTheFocus":             "platformnative reports no focus on Wayland yet (cog#1314)",
	"AWindowsMonitorIsKnownAsItOpens":                              "platformnative knows no monitor on Wayland yet (cog#1314)",
	"EveryLetterKeyIsLabelledByTheLayoutAndEnterAndTheMouseAreNot": "platformnative labels no key on Wayland yet (cog#1318)",
}

// Unbuilt answers why platformnative cannot pass test on Wayland yet, "" for
// a test it passes or one a method's answer skips.
func (waylandDriver) Unbuilt(test string) string { return unbuiltOnWayland[test] }

// RequestClose feeds the plugin's dispatcher xdg_toplevel.close for window,
// as libwayland calls it as the compositor sends it at the close button: no
// client can make the compositor send it. A hidden window, which has no
// toplevel, is fed it all the same, as the plugin tells a window by its tag.
func (d waylandDriver) RequestClose(window platform.Window) error {
	if !platformnative.RequestWaylandClose(d.plugin, window) {
		return errNotOpen
	}
	return nil
}

func (waylandDriver) Focus(platform.Window, bool) error { return errUnbuiltFocus }

func (waylandDriver) Minimize(platform.Window, bool) error { return errNoMinimize }

func (waylandDriver) Key(platform.Window, input.Key, input.Modifiers, bool, bool) error {
	return errUnbuiltKeys
}

// releaseMadeWaylandKeys does nothing: the driver makes no key on Wayland
// yet.
func releaseMadeWaylandKeys() {}

func (waylandDriver) Cross(platform.Window, bool) error { return errUnbuiltMouse }

func (waylandDriver) Title(platform.Window) (string, error) { return "", errUnbuiltWindow }

func (waylandDriver) Shown(platform.Window) (bool, error) { return false, errUnbuiltWindow }

func (waylandDriver) ShownCursor() (platform.CursorShape, bool, error) {
	return 0, false, errUnbuiltCursor
}

func (waylandDriver) Motion(platform.Window, platform.Point, platform.Point) error {
	return errUnbuiltMouse
}

func (waylandDriver) Button(platform.Window, input.Key, bool, platform.Point) error {
	return errUnbuiltMouse
}

func (waylandDriver) Wheel(platform.Window, platform.Point, platform.Point) error {
	return errUnbuiltMouse
}

func (waylandDriver) Text(platform.Window, string) error { return errUnbuiltKeys }

func (waylandDriver) SwitchLayout(platform.Window, bool) error { return errUnbuiltKeys }

func (waylandDriver) TextInput(platform.Window) (bool, platform.Rect, int, error) {
	return false, platform.Rect{}, 0, errUnbuiltKeys
}

// MeetsGate answers nil for the idle pump, and for the input path that its
// events allocate in purego's callbacks.
func (waylandDriver) MeetsGate(gate platformtest.Gate) error {
	if gate == platformtest.GateIdlePump {
		return nil
	}
	return errInputAllocates
}
