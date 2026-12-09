//go:build arm64

package host_test

import (
	"errors"

	"github.com/dvoyni/cog/plugins/host"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
)

// newDriver answers the driver of Android, once the activity's launch has
// settled: it records what it makes as Java's main thread and the input
// thread record what Android tells host, for the pump to decode as it
// decodes theirs, since Android makes none of it unattended inside a test.
func newDriver() platformtest.Driver {
	host.SettleActivity()
	return &driver{}
}

// unbuiltOnAndroid is why each test of the suite that checks what Android's
// one window has no counterpart for is skipped there, before it calls the
// driver.
var unbuiltOnAndroid = map[string]string{
	"WindowsOpenAndCloseThroughTheWindowManager":               "Android's window takes the activity's size, not the one asked, a limit in host's design",
	"TheUsersCloseClosesItsWindowAloneAndTheLastTerminates":    "Android has one window, a limit in host's design",
	"EachWindowsCursorIsShownAsThePointerEntersIt":             "Android has one window and shows no cursor, limits in host's design",
	"ACursorModeReadsNormalInAWindowWithoutTheFocus":           "Android's window has the activity's focus as it opens, and shows no cursor, a limit in host's design",
	"ACursorModeInForceFollowsTheFocus":                        "Android has one window and shows no cursor, limits in host's design",
	"TheOnScreenKeyboardOpensNoneOnADesktop":                   "Android is no desktop: host binds its on-screen keyboard there, which host's own tests check",
	"AResizeIsReportedInWindowSpaceForTheWindowResizedAlone":   "Android has one window, at the activity's size, limits in host's design",
	"AWindowGoesFullscreenAndComesBackAtTheSizeAskedMeanwhile": "Android's window is the activity's, which fullscreen and the size asked have no counterpart for, a limit in host's design",
	"FocusMovesBetweenTwoWindows":                              "Android has one window, a limit in host's design",
	"EachWindowShownAsItOpensIsRaisedAndTakesTheFocus":         "Android has one window, a limit in host's design",
	"AWindowsMonitorIsKnownAsItOpens":                          "Android reports no monitor, a limit in host's design",
	"SeveralWindowsAreOpenAtOnce":                              "Android has one window, a limit in host's design",
	"ADesktopWindowsSafeAreaIsTheWholeWindow":                  "Android is no desktop: the cutout and the system bars leave its safe area, which host's own tests check",
	"ThePointerIsFollowedAcrossTwoWindows":                     "Android has one window, a limit in host's design",
	"AKeyHeldAsTheFocusedWindowGoesAwayIsPressedAfreshAfterIt": "Android has one window, a limit in host's design",
	"TextInputIsOnOnlyInAWindowWhileATextFieldIsEditedThere":   "Android has one window, a limit in host's design",
	"TheCursorMovesWhereAskedOrTheSystemsRefusalIsLogged":      "Android shows no cursor, and SetCursorPosition answers errors.ErrUnsupported as it is, a limit in host's design",
	"EachButtonIsTheMousesKeyOfItsPlace":                       "Android has no mouse: its touch drives the pointer as touch, which host's own tests check",
}

// Unbuilt answers why the test of the suite named test is skipped on
// Android, where its window has no counterpart for what it checks, and ""
// for every other test.
func (*driver) Unbuilt(test string) string { return unbuiltOnAndroid[test] }

// What the driver cannot make on Android, and what it answers for a window
// not open.
var (
	errNoMinimize     = platformtest.Unsupported("Android minimizes no window: the activity stops, which host's own tests make")
	errNoPlace        = platformtest.Unsupported("Android places the key by no scan code and no key code")
	errHeldModifier   = platformtest.Unsupported("host reads Shift, Control, Alt and Super from the modifier keys held, not from a key's meta state")
	errNoHover        = platformtest.Unsupported("Android tells host the pointer entering, moving and leaving only as a finger or stylus touches, which Button makes")
	errNoButton       = platformtest.Unsupported("Android's touch drives the pointer as KeyMouseLeft alone")
	errNoWheel        = platformtest.Unsupported("host drops a mouse, whose wheel alone scrolls on Android")
	errNoGerman       = platformtest.Unsupported("Android's layout follows the keyboard attached, which no test switches")
	errNoTitle        = platformtest.Unsupported("Android shows no title")
	errNoShown        = platformtest.Unsupported("Android's window is the activity's, shown while it runs, whatever the window asks")
	errNoCursor       = platformtest.Unsupported("Android shows no cursor")
	errNoInputMethods = platformtest.Unsupported("Android's on-screen keyboard holds no area for an input method, whose composition host leaves out")
	errNoWindowFlags  = platformtest.Unsupported("Android tells native code no window's flags, which androidtest reads over adb for the screen kept on")
	errNotOpen        = errors.New("the window is not open")
)

// madeTouch is whether a finger touches the window, as Button made it go
// down and not yet up, so that Motion and Cross make its move and its leave.
var madeTouch bool

// madeModifierKeys is the modifier keys Key made held, a bit for each from
// KeyLeftShift to KeyRightSuper.
var madeModifierKeys uint8

// madeFocusLoss is whether Focus made the activity's window lose the focus
// last, which the activity has as a test begins.
var madeFocusLoss bool

// releaseMadeKeys forgets the touch and the modifier keys made, for a new
// test, and records the activity's window gaining the focus back where a
// test made it lose it: the activity's focus is the process's, as is
// what the pump decoded of it.
func releaseMadeKeys() {
	madeTouch = false
	madeModifierKeys = 0
	if madeFocusLoss {
		madeFocusLoss = false
		host.RecordFocus(true)
	}
}

// RequestClose records the activity finishing though the game did not ask
// it to, as Java's main thread records a swipe from the recent apps: a
// forced close request of window.
func (d *driver) RequestClose(window platform.Window) error {
	if err := d.checkOpen(window); err != nil {
		return err
	}
	host.RecordCloseRequest()
	return nil
}

// Focus records the activity's window gaining the focus, or losing it, as
// Java's main thread records it.
func (d *driver) Focus(window platform.Window, focused bool) error {
	if err := d.checkOpen(window); err != nil {
		return err
	}
	madeFocusLoss = !focused
	host.RecordFocus(focused)
	return nil
}

// Minimize answers errNoMinimize.
func (*driver) Minimize(platform.Window, bool) error { return errNoMinimize }

// Key records key's press or release with the meta state of modifiers, as
// the input thread records a key event, a repeat as a press, which input
// tells from the key held: errNoPlace where Android places it by no code,
// and errHeldModifier where modifiers differ from the Shift, Control, Alt
// and Super of the modifier keys Key made held, besides those of a modifier
// key's own press or release, which are Android's.
func (d *driver) Key(window platform.Window, key input.Key, modifiers input.Modifiers, pressed, _ bool) error {
	if err := d.checkOpen(window); err != nil {
		return err
	}
	if !host.IsKeyPlaced(key) {
		return errNoPlace
	}
	held := madeModifierKeys
	if key >= input.KeyLeftShift && key <= input.KeyRightSuper {
		bit := uint8(1) << (key - input.KeyLeftShift)
		if pressed {
			held |= bit
		} else {
			held &^= bit
		}
	}
	own := host.ModifierOfKey(key)
	const lockModifiers = input.ModifierCapsLock | input.ModifierNumLock
	if modifiers&^lockModifiers&^own != readHeldModifiers(held)&^own {
		return errHeldModifier
	}
	madeModifierKeys = held
	host.RecordKey(key, pressed, modifiers)
	return nil
}

// readHeldModifiers answers the modifiers of the modifier keys held, a bit
// for each from KeyLeftShift.
func readHeldModifiers(held uint8) input.Modifiers {
	var modifiers input.Modifiers
	for key := input.KeyLeftShift; key <= input.KeyRightSuper; key++ {
		if held&(1<<(key-input.KeyLeftShift)) != 0 {
			modifiers |= host.ModifierOfKey(key)
		}
	}
	return modifiers
}

// Cross records the touch's cancel for the pointer leaving while a finger
// touches, as the input thread records a system gesture taking it, which
// host reports as its leave alone: errNoHover otherwise.
func (d *driver) Cross(window platform.Window, entered bool) error {
	if err := d.checkOpen(window); err != nil {
		return err
	}
	if entered || !madeTouch {
		return errNoHover
	}
	madeTouch = false
	host.RecordTouchCancel()
	return nil
}

// Motion records the touch's move to position while a finger touches, in
// pixels at the scale the pump last decoded, as the input thread records
// it: errNoHover otherwise. A touch carries no delta of its own.
func (d *driver) Motion(window platform.Window, position, _ platform.Point) error {
	if err := d.checkOpen(window); err != nil {
		return err
	}
	if !madeTouch {
		return errNoHover
	}
	scale := host.DecodedScale()
	host.RecordTouchMove(platform.Point{X: position.X * scale, Y: position.Y * scale})
	return nil
}

// Button records the first finger's touch going down at position, or
// lifting there, in pixels at the scale the pump last decoded, as the input
// thread records them, which host reports as the pointer's enter and
// KeyMouseLeft's press, and its release and the leave: errNoButton for
// another button.
func (d *driver) Button(window platform.Window, button input.Key, pressed bool, position platform.Point) error {
	if err := d.checkOpen(window); err != nil {
		return err
	}
	if button != input.KeyMouseLeft {
		return errNoButton
	}
	madeTouch = pressed
	scale := host.DecodedScale()
	host.RecordTouch(pressed, platform.Point{X: position.X * scale, Y: position.Y * scale})
	return nil
}

// Wheel answers errNoWheel.
func (*driver) Wheel(platform.Window, platform.Point, platform.Point) error { return errNoWheel }

// Text records each character of text typed, as the input thread records a
// key's character.
func (d *driver) Text(window platform.Window, text string) error {
	if err := d.checkOpen(window); err != nil {
		return err
	}
	host.RecordText(text)
	return nil
}

// SwitchLayout answers errNoGerman.
func (*driver) SwitchLayout(platform.Window, bool) error { return errNoGerman }

// Title answers errNoTitle.
func (*driver) Title(platform.Window) (string, error) { return "", errNoTitle }

// Shown answers errNoShown.
func (*driver) Shown(platform.Window) (bool, error) { return false, errNoShown }

// ShownCursor answers errNoCursor.
func (*driver) ShownCursor() (platform.CursorShape, bool, error) { return 0, false, errNoCursor }

// TextInput answers errNoInputMethods.
func (*driver) TextInput(platform.Window) (bool, platform.Rect, int, error) {
	return false, platform.Rect{}, 0, errNoInputMethods
}

// DeviceKeptAwake answers errNoWindowFlags.
func (*driver) DeviceKeptAwake() (bool, error) { return false, errNoWindowFlags }

// MeetsGate answers nil for the idle pump and a burst of input, which
// allocate nothing on Android.
func (*driver) MeetsGate(platformtest.Gate) error { return nil }

// checkOpen answers errNotOpen unless window is the plugin's open window.
func (d *driver) checkOpen(window platform.Window) error {
	if host.OpenedWindow(d.plugin) != window {
		return errNotOpen
	}
	return nil
}
