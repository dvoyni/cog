//go:build amd64 || arm64

package platformnative_test

import (
	"errors"
	"os"
	"path/filepath"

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
	errUnbuiltText   = platformtest.Unsupported("platformnative reports no text on Wayland yet (cog#1320)")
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
	"EachWindowsCursorIsShownAsThePointerEntersIt":           "platformnative sets no cursor on Wayland yet (cog#1317)",
	"ACursorModeReadsNormalInAWindowWithoutTheFocus":         "platformnative sets no cursor mode on Wayland yet (cog#1317)",
	"ACursorModeInForceFollowsTheFocus":                      "platformnative sets no cursor mode on Wayland yet (cog#1317)",
	"TheCursorMovesWhereAskedOrTheSystemsRefusalIsLogged":    "platformnative moves no cursor on Wayland yet (cog#1317)",
	"ATitleSetIsTheOneTheSystemShows":                        "platformnative titles no window on Wayland yet (cog#1313)",
	"AResizeIsReportedInWindowSpaceForTheWindowResizedAlone": "platformnative resizes no window on Wayland yet (cog#1314)",
	"EachWindowShownAsItOpensIsRaisedAndTakesTheFocus":       "platformnative reports no focus the compositor gives a window shown on Wayland yet (cog#1314)",
	"AWindowsMonitorIsKnownAsItOpens":                        "platformnative knows no monitor on Wayland yet (cog#1314)",
}

// unlabelledOnWayland names the test of the suite that reads the labels
// with nothing made before, which no keymap labels where the compositor
// offers no seat, as weston's headless backend: what the keyboard of a
// compositor offering none would send, the driver makes only as a test
// asks for a key.
var unlabelledOnWayland = func() map[string]string {
	if os.Getenv("WAYLAND_DISPLAY") == "" || platformnative.WaylandOffersSeat() {
		return nil
	}
	return map[string]string{
		"EveryLetterKeyIsLabelledByTheLayoutAndEnterAndTheMouseAreNot": "the compositor offers no seat, whose keyboard's keymap labels the keys",
	}
}()

// germanKeymap is a keymap of the US, Russian and German layouts, in that
// order, which SwitchLayout makes the compositor send before it switches
// to the German one.
var germanKeymap = func() []byte {
	text, err := os.ReadFile(filepath.Join("internal", "xkb", "testdata", "keymap", "us-ru-de.xkb"))
	if err != nil {
		panic(err)
	}
	return text
}()

// The layouts of germanKeymap the driver switches between.
const (
	usLayout     = 0
	germanLayout = 2
)

// releaseMadeKeys does nothing: the keys the driver makes on Wayland are
// fed to the plugin that a test spawned, and go with it.
func releaseMadeKeys() {}

// Unbuilt answers why platformnative cannot pass test on Wayland yet, or in
// this session, "" for a test it passes or one a method's answer skips.
func (*driver) Unbuilt(test string) string {
	if reason := unlabelledOnWayland[test]; reason != "" {
		return reason
	}
	return unbuiltOnWayland[test]
}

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

// Focus feeds the plugin's dispatcher wl_keyboard.enter of window's
// surface, or its leave, as libwayland calls it as the compositor moves the
// keyboard's focus: no client can make the compositor move it.
func (d *driver) Focus(window platform.Window, focused bool) error {
	if !platformnative.MakeWaylandFocus(d.plugin, window, focused) {
		return errNotOpen
	}
	return nil
}

func (*driver) Minimize(platform.Window, bool) error { return errNoMinimize }

// Key feeds the plugin's dispatcher the key at key's place going down in
// window, or up, with modifiers in force, as libwayland calls it as the
// compositor sends it, window's enter first where the keyboard's focus is
// elsewhere: no client can make the compositor send a key. A repeat is
// marked repeated, as a wl_keyboard at version 10 marks the repeats the
// compositor counts, with the plugin's own counting turned off, which its
// unit tests check.
func (d *driver) Key(window platform.Window, key input.Key, modifiers input.Modifiers, pressed, repeat bool) error {
	if !platformnative.MakeWaylandKey(d.plugin, window, key, modifiers, pressed, repeat) {
		return errNotOpen
	}
	return nil
}

func (*driver) Cross(platform.Window, bool) error { return errUnbuiltMouse }

func (*driver) Title(platform.Window) (string, error) { return "", errUnbuiltWindow }

func (*driver) Shown(platform.Window) (bool, error) { return false, errUnbuiltWindow }

func (*driver) ShownCursor() (platform.CursorShape, bool, error) { return 0, false, errUnbuiltCursor }

func (*driver) Motion(platform.Window, platform.Point, platform.Point) error { return errUnbuiltMouse }

func (*driver) Button(platform.Window, input.Key, bool, platform.Point) error { return errUnbuiltMouse }

func (*driver) Wheel(platform.Window, platform.Point, platform.Point) error { return errUnbuiltMouse }

func (*driver) Text(platform.Window, string) error { return errUnbuiltText }

// SwitchLayout feeds the plugin's dispatcher, for the switch to German,
// wl_keyboard.keymap of germanKeymap, and then wl_keyboard.modifiers
// switching to its German layout, as the compositor sends a switch between
// the layouts of its keymap, and for the switch back, the modifiers
// switching to its US layout.
func (d *driver) SwitchLayout(_ platform.Window, german bool) error {
	if !german {
		platformnative.MakeWaylandLayout(d.plugin, usLayout)
		return nil
	}
	if err := platformnative.MakeWaylandKeymap(d.plugin, germanKeymap); err != nil {
		return err
	}
	platformnative.MakeWaylandLayout(d.plugin, germanLayout)
	return nil
}

func (*driver) TextInput(platform.Window) (bool, platform.Rect, int, error) {
	return false, platform.Rect{}, 0, errUnbuiltText
}

// MeetsGate answers nil for the idle pump, and for the input path that its
// events allocate in purego's callbacks.
func (*driver) MeetsGate(gate platformtest.Gate) error {
	if gate == platformtest.GateIdlePump {
		return nil
	}
	return errInputAllocates
}
