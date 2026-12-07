//go:build amd64 || arm64

package platformnative_test

import (
	"os"
	"path/filepath"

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
	errUnbuiltText   = platformtest.Unsupported("platformnative reports no text on Wayland yet (cog#1320)")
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
	"EachWindowsCursorIsShownAsThePointerEntersIt":        "platformnative sets no cursor on Wayland yet (cog#1317)",
	"ACursorModeReadsNormalInAWindowWithoutTheFocus":      "platformnative sets no cursor mode on Wayland yet (cog#1317)",
	"ACursorModeInForceFollowsTheFocus":                   "platformnative sets no cursor mode on Wayland yet (cog#1317)",
	"TheCursorMovesWhereAskedOrTheSystemsRefusalIsLogged": "platformnative moves no cursor on Wayland yet (cog#1317)",
	"EachWindowShownAsItOpensIsRaisedAndTakesTheFocus":    "platformnative reports no focus the compositor gives a window shown on Wayland yet (cog#1314)",
	"AWindowsMonitorIsKnownAsItOpens":                     "platformnative knows no monitor on Wayland yet (cog#1314)",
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

// Unbuilt answers why platformnative cannot pass test on Wayland yet, or in
// this session, "" for a test it passes or one a method's answer skips.
func (waylandDriver) Unbuilt(test string) string {
	if reason := unlabelledOnWayland[test]; reason != "" {
		return reason
	}
	return unbuiltOnWayland[test]
}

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

// Focus feeds the plugin's dispatcher wl_keyboard.enter of window's
// surface, or its leave, as libwayland calls it as the compositor moves the
// keyboard's focus: no client can make the compositor move it.
func (d waylandDriver) Focus(window platform.Window, focused bool) error {
	if !platformnative.MakeWaylandFocus(d.plugin, window, focused) {
		return errNotOpen
	}
	return nil
}

func (waylandDriver) Minimize(platform.Window, bool) error { return errNoMinimize }

// Key feeds the plugin's dispatcher the key at key's place going down in
// window, or up, with modifiers in force, as libwayland calls it as the
// compositor sends it, window's enter first where the keyboard's focus is
// elsewhere: no client can make the compositor send a key. A repeat is
// marked repeated, as a wl_keyboard at version 10 marks the repeats the
// compositor counts, with the plugin's own counting turned off, which its
// unit tests check.
func (d waylandDriver) Key(window platform.Window, key input.Key, modifiers input.Modifiers, pressed, repeat bool) error {
	if !platformnative.MakeWaylandKey(d.plugin, window, key, modifiers, pressed, repeat) {
		return errNotOpen
	}
	return nil
}

func (waylandDriver) Cross(platform.Window, bool) error { return errUnbuiltMouse }

// Title answers the title the plugin gave window's toplevel, which a
// hidden window takes at its next show: no client can read a toplevel's
// title back from the compositor.
func (d waylandDriver) Title(window platform.Window) (string, error) {
	title, open := platformnative.WaylandTitle(d.plugin, window)
	if !open {
		return "", errNotOpen
	}
	return title, nil
}

// Shown answers whether window has its toplevel role, which the compositor
// shows it by: a hidden window has only its wl_surface.
func (d waylandDriver) Shown(window platform.Window) (bool, error) {
	shown, open := platformnative.WaylandShown(d.plugin, window)
	if !open {
		return false, errNotOpen
	}
	return shown, nil
}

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

func (waylandDriver) Text(platform.Window, string) error { return errUnbuiltText }

// SwitchLayout feeds the plugin's dispatcher, for the switch to German,
// wl_keyboard.keymap of germanKeymap, and then wl_keyboard.modifiers
// switching to its German layout, as the compositor sends a switch between
// the layouts of its keymap, and for the switch back, the modifiers
// switching to its US layout.
func (d waylandDriver) SwitchLayout(_ platform.Window, german bool) error {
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

func (waylandDriver) TextInput(platform.Window) (bool, platform.Rect, int, error) {
	return false, platform.Rect{}, 0, errUnbuiltText
}

// MeetsGate answers nil for the idle pump, and for the input path that its
// events allocate in purego's callbacks.
func (waylandDriver) MeetsGate(gate platformtest.Gate) error {
	if gate == platformtest.GateIdlePump {
		return nil
	}
	return errInputAllocates
}
