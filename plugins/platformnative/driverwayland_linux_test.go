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

// waylandDriver is the driver where the start order picks Wayland: what the
// compositor sends it makes, and what it shows it reads.
type waylandDriver struct{ *driver }

// What the driver answers for what it cannot make or read on Wayland, made
// once, so that answering allocates nothing.
var (
	errNoMinimize    = platformtest.Unsupported("Wayland tells no minimize")
	errUnbuiltCursor = platformtest.Unsupported("platformnative sets no cursor on Wayland yet (cog#1317)")
	// errInputMethodFound is what Text answers where an IME answers on the
	// bus, whose commits no client can make.
	errInputMethodFound = platformtest.Unsupported("an input method answers on the bus, whose commits no client can make")
	// errInputAllocates is what MeetsGate answers for the input path, whose
	// every event allocates in purego's callbacks.
	errInputAllocates = platformtest.Unsupported("each Wayland event allocates 3 times in purego's callbacks until purego#562 is released")
	// errFractionalPlace is what a pointer's method answers for a point or
	// lines wl_pointer cannot carry: points in 256ths, wl_fixed_t's unit,
	// and lines in 120ths of a line where the pointer counts them so.
	errFractionalPlace = platformtest.Unsupported("wl_pointer carries points in 256ths and a wheel's lines in 120ths, which the point or lines asked are not")
)

// unbuiltOnWayland names, for each of the suite's tests platformnative
// cannot pass on Wayland yet, the change that builds what it checks. A test
// that calls a "make" or "read" method of the driver's first needs none:
// the method's answer skips it.
var unbuiltOnWayland = map[string]string{
	"EachWindowsCursorIsShownAsThePointerEntersIt":             "platformnative sets no cursor on Wayland yet (cog#1317)",
	"ACursorModeReadsNormalInAWindowWithoutTheFocus":           "platformnative sets no cursor mode on Wayland yet (cog#1317)",
	"ACursorModeInForceFollowsTheFocus":                        "platformnative sets no cursor mode on Wayland yet (cog#1317)",
	"TheCursorMovesWhereAskedOrTheSystemsRefusalIsLogged":      "platformnative moves no cursor on Wayland yet (cog#1317)",
	"ALockedCursorsMoveKeepsThePointerInPlaceAndGivesItsDelta": "platformnative locks no cursor on Wayland yet (cog#1317)",
}

// keymapDependentOnWayland names the test of the suite that this session's
// compositor keeps from passing by sending a keymap or not. Where it sends
// none, as weston's headless backend, with no seat, and Mutter's, with no
// keyboard, no keymap labels the keys for the test that reads the labels
// with nothing made before: what the keyboard of a compositor sending none
// would send, the driver makes only as a test asks for a key. Where it
// sends one, its keymap types the character of the key the typing test
// presses beside the text the test makes, as a key no input method holds
// types its own, and the test expects the text made alone.
var keymapDependentOnWayland = func() map[string]string {
	switch {
	case os.Getenv("WAYLAND_DISPLAY") == "":
		return nil
	case platformnative.WaylandSendsKeymap():
		return map[string]string{
			"TypedTextIsReportedACharacterAtATimeInOrderWithTheKeys": "the compositor's keymap types the character of the key pressed beside the text made",
		}
	}
	return map[string]string{
		"EveryLetterKeyIsLabelledByTheLayoutAndEnterAndTheMouseAreNot": "the compositor sends no keymap, which labels the keys",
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
	if reason := keymapDependentOnWayland[test]; reason != "" {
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

// Cross feeds the plugin's dispatcher wl_pointer.enter of window's surface,
// where the pointer was last, or its leave, with their frame, as libwayland
// calls them as the compositor sends them: no client can make the
// compositor move the pointer. An enter leaves the window the pointer was
// in first, as the compositor does.
func (d waylandDriver) Cross(window platform.Window, entered bool) error {
	if !platformnative.MakeWaylandCross(d.plugin, window, entered) {
		return errNotOpen
	}
	return nil
}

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

// Motion feeds the plugin's dispatcher wl_pointer.motion to position in
// window, with its frame, or window's enter there where the pointer is
// elsewhere, as libwayland calls them as the compositor sends them. delta,
// the mouse's own motion, is relative-pointer's, which a locked cursor
// moves by and the plugin follows with it (cog#1317): the motion carries
// none.
func (d waylandDriver) Motion(window platform.Window, position, _ platform.Point) error {
	return answerMadePointer(platformnative.MakeWaylandMotion(d.plugin, window, position))
}

// Button feeds the plugin's dispatcher wl_pointer.button of button going
// down in window, or up, as libwayland calls it as the compositor sends it,
// the pointer brought to position first, as Motion brings it, where it is
// elsewhere: the button carries no position, the pointer's being the
// compositor's.
func (d waylandDriver) Button(window platform.Window, button input.Key, pressed bool, position platform.Point) error {
	return answerMadePointer(platformnative.MakeWaylandButton(d.plugin, window, button, pressed, position))
}

// Wheel feeds the plugin's dispatcher the wheel's turn by lines in window
// as the compositor sends it, in 120ths of a line, in steps or continuous as
// the pointer's version counts it, grouped in one frame, the pointer brought
// to position first, as for a button.
func (d waylandDriver) Wheel(window platform.Window, lines, position platform.Point) error {
	return answerMadePointer(platformnative.MakeWaylandWheel(d.plugin, window, lines, position))
}

// answerMadePointer answers what a pointer's method answers where the
// event it made was for a window open or not, and could carry what was
// asked or not.
func answerMadePointer(open, exact bool) error {
	switch {
	case !open:
		return errNotOpen
	case !exact:
		return errFractionalPlace
	}
	return nil
}

// Text feeds the plugin's dispatcher what the compositor sends as an input
// method commits text in window over text-input-v3, as libwayland calls it:
// the keyboard's and the text input's enter of window where they are
// elsewhere, commit_string and done. The compositor sends the commit only
// once the plugin enabled its text input, after it found no IME on the bus,
// so the plugin's lookup is settled first, and where an IME answers on the
// bus, whose commits no client can make, Text is unsupported.
func (d waylandDriver) Text(window platform.Window, text string) error {
	open, err := platformnative.MakeWaylandText(d.plugin, window, text)
	switch {
	case !open:
		return errNotOpen
	case errors.Is(err, platformnative.ErrWaylandInputMethodFound):
		return errInputMethodFound
	}
	return err
}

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

// TextInput answers whether the plugin turned text input on in window, and
// the area it gave the input method there, IBus or the compositor's text
// input, with its cursor's offset: no client can read back what either
// holds.
func (d waylandDriver) TextInput(window platform.Window) (bool, platform.Rect, int, error) {
	on, area, cursor, open := platformnative.WaylandTextInput(d.plugin, window)
	if !open {
		return false, platform.Rect{}, 0, errNotOpen
	}
	return on, area, cursor, nil
}

// MeetsGate answers nil for the idle pump, and for the input path that its
// events allocate in purego's callbacks.
func (waylandDriver) MeetsGate(gate platformtest.Gate) error {
	if gate == platformtest.GateIdlePump {
		return nil
	}
	return errInputAllocates
}
