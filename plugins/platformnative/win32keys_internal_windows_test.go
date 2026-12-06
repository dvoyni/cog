//go:build amd64 || arm64

package platformnative

import (
	"maps"
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
)

// keyboardOf answers the keyboard state of virtualKeys down.
func keyboardOf(virtualKeys ...int) win32.KeyboardState {
	var keyboard win32.KeyboardState
	for _, key := range virtualKeys {
		keyboard.SetDown(key)
	}
	return keyboard
}

// sendKey sets the thread's keyboard state to keyboard and sends handle the
// key message Windows sends, message with virtualKey for wParam and an
// lParam of scancode, an extended key's prefixed 0xE0, and of the previous
// state and the transition of a release, through the window procedure.
func sendKey(handle win32.Window, message, virtualKey, scancode uint32, keyboard *win32.KeyboardState) {
	win32.SetKeyboard(keyboard)
	lParam := uintptr(1) | uintptr(scancode&0xFF)<<16
	if scancode > 0xFF {
		lParam |= 1 << 24
	}
	if !isKeyDown(message) {
		lParam |= 3 << 30
	}
	win32.SendMessage(handle, message, uintptr(virtualKey), lParam)
}

// pumpKeys runs make on the main thread, then a pump of windows, and
// answers what its input source's AppendChanges reports after it.
func pumpKeys(windows win32Windows, make func()) []input.Change {
	var changes []input.Change
	platformtest.RunOnMainThread(func() {
		make()
		windows.Pump(nil)
		changes = win32Input{plugin: windows.plugin}.AppendChanges(nil)
	})
	return changes
}

// keyChange answers the change of key going down in window, or up, with
// modifiers in force.
func keyChange(window platform.Window, key input.Key, modifiers input.Modifiers, pressed bool) input.Change {
	return input.Change{Kind: input.ChangeKey, Window: window, Key: key, Modifiers: modifiers, Pressed: pressed}
}

// TestAltGrsFakeLeftControlIsDroppedAndHoldsNoControl types Q with AltGr,
// as Windows sends it: a left Control and a right Alt going down at the
// same time, the left Control going up first. The left Control is reported
// neither going down nor up, and no key carries Control.
func TestAltGrsFakeLeftControlIsDroppedAndHoldsNoControl(t *testing.T) {
	windows, opened := openTestWindows(t, 1)
	handle, _ := WindowHandle(windows.plugin, opened[0])
	altGr := keyboardOf(win32.VirtualKeyControl, win32.VirtualKeyLeftControl, win32.VirtualKeyAlt, win32.VirtualKeyRightAlt)
	rightAlt := keyboardOf(win32.VirtualKeyAlt, win32.VirtualKeyRightAlt)
	none := keyboardOf()

	pressed := pumpKeys(windows, func() {
		sendKey(handle, win32.MessageKeyDown, win32.VirtualKeyControl, 0x1D, &altGr)
		sendKey(handle, win32.MessageKeyDown, win32.VirtualKeyAlt, 0xE038, &altGr)
		sendKey(handle, win32.MessageKeyDown, 'Q', 0x10, &altGr)
	})
	released := pumpKeys(windows, func() {
		sendKey(handle, win32.MessageKeyUp, 'Q', 0x10, &altGr)
		sendKey(handle, win32.MessageKeyUp, win32.VirtualKeyControl, 0x1D, &rightAlt)
		sendKey(handle, win32.MessageKeyUp, win32.VirtualKeyAlt, 0xE038, &none)
	})

	if want := []input.Change{
		keyChange(opened[0], input.KeyRightAlt, input.ModifierAlt, true),
		keyChange(opened[0], input.KeyQ, input.ModifierAlt, true),
	}; !slices.Equal(pressed, want) {
		t.Errorf("AltGr and Q going down reported %v, want %v", pressed, want)
	}
	if want := []input.Change{
		keyChange(opened[0], input.KeyQ, input.ModifierAlt, false),
		keyChange(opened[0], input.KeyRightAlt, 0, false),
	}; !slices.Equal(released, want) {
		t.Errorf("Q and AltGr going up reported %v, want %v", released, want)
	}
}

// TestALeftControlBeforeARightAltInAnotherPumpIsReal presses the left
// Control, then the right Alt a pump later: both are reported, with Control.
func TestALeftControlBeforeARightAltInAnotherPumpIsReal(t *testing.T) {
	windows, opened := openTestWindows(t, 1)
	handle, _ := WindowHandle(windows.plugin, opened[0])
	control := keyboardOf(win32.VirtualKeyControl, win32.VirtualKeyLeftControl)
	controlAlt := keyboardOf(win32.VirtualKeyControl, win32.VirtualKeyLeftControl, win32.VirtualKeyAlt, win32.VirtualKeyRightAlt)

	first := pumpKeys(windows, func() { sendKey(handle, win32.MessageKeyDown, win32.VirtualKeyControl, 0x1D, &control) })
	second := pumpKeys(windows, func() { sendKey(handle, win32.MessageKeyDown, win32.VirtualKeyAlt, 0xE038, &controlAlt) })

	if want := []input.Change{keyChange(opened[0], input.KeyLeftControl, input.ModifierControl, true)}; !slices.Equal(first, want) {
		t.Errorf("the left Control reported %v, want %v", first, want)
	}
	if want := []input.Change{keyChange(opened[0], input.KeyRightAlt, input.ModifierControl|input.ModifierAlt, true)}; !slices.Equal(second, want) {
		t.Errorf("the right Alt reported %v, want %v", second, want)
	}
}

// TestPrintScreensReleaseAloneIsPressedFirst sends Print Screen's release,
// all Windows sends of it: its press is reported first.
func TestPrintScreensReleaseAloneIsPressedFirst(t *testing.T) {
	windows, opened := openTestWindows(t, 1)
	handle, _ := WindowHandle(windows.plugin, opened[0])
	none := keyboardOf()

	changes := pumpKeys(windows, func() { sendKey(handle, win32.MessageKeyUp, 0x2C, 0xE037, &none) })

	if want := []input.Change{
		keyChange(opened[0], input.KeyPrintScreen, 0, true),
		keyChange(opened[0], input.KeyPrintScreen, 0, false),
	}; !slices.Equal(changes, want) {
		t.Errorf("Print Screen's release reported %v, want %v", changes, want)
	}
}

// TestAShiftWhoseReleaseWindowsLostIsReleasedAtThePump holds both Shifts,
// then has Windows tell them up with no key-up of the left one, as it loses
// it: the pump releases it.
func TestAShiftWhoseReleaseWindowsLostIsReleasedAtThePump(t *testing.T) {
	windows, opened := openTestWindows(t, 1)
	handle, _ := WindowHandle(windows.plugin, opened[0])
	left := keyboardOf(win32.VirtualKeyShift, win32.VirtualKeyLeftShift)
	both := keyboardOf(win32.VirtualKeyShift, win32.VirtualKeyLeftShift, win32.VirtualKeyRightShift)
	none := keyboardOf()

	pumpKeys(windows, func() {
		sendKey(handle, win32.MessageKeyDown, win32.VirtualKeyShift, 0x2A, &left)
		sendKey(handle, win32.MessageKeyDown, win32.VirtualKeyShift, 0x36, &both)
	})
	changes := pumpKeys(windows, func() { sendKey(handle, win32.MessageKeyUp, win32.VirtualKeyShift, 0x36, &none) })

	if want := []input.Change{
		keyChange(opened[0], input.KeyRightShift, 0, false),
		keyChange(opened[0], input.KeyLeftShift, 0, false),
	}; !slices.Equal(changes, want) {
		t.Errorf("the right Shift's release alone reported %v, want %v", changes, want)
	}
}

// TestAKeyIsDecodedByItsPlaceAsWindowsSendsIt checks the scancodes Windows
// sends unlike others: Pause as 0x45 unextended, Num Lock as 0x45
// extended, and a key injected with no scancode by its virtual key.
func TestAKeyIsDecodedByItsPlaceAsWindowsSendsIt(t *testing.T) {
	windows, opened := openTestWindows(t, 1)
	handle, _ := WindowHandle(windows.plugin, opened[0])
	none := keyboardOf()

	changes := pumpKeys(windows, func() {
		sendKey(handle, win32.MessageKeyDown, win32.VirtualKeyPause, 0x45, &none)
		sendKey(handle, win32.MessageKeyDown, win32.VirtualKeyNumLock, 0xE045, &none)
		sendKey(handle, win32.MessageKeyDown, 'A', 0, &none)
		sendKey(handle, win32.MessageSystemKeyDown, win32.VirtualKeyAlt, 0x38, &none)
	})

	if want := []input.Change{
		keyChange(opened[0], input.KeyPause, 0, true),
		keyChange(opened[0], input.KeyNumLock, 0, true),
		keyChange(opened[0], input.KeyA, 0, true),
		keyChange(opened[0], input.KeyLeftAlt, 0, true),
	}; !slices.Equal(changes, want) {
		t.Errorf("Pause, Num Lock, an injected A and Alt reported %v, want %v", changes, want)
	}
}

// TestALayoutChangeKeepingTheLabelsIsNotReported tells a window of a layout
// change to the layout in force, as Windows may tell it twice: no layout
// change is reported.
func TestALayoutChangeKeepingTheLabelsIsNotReported(t *testing.T) {
	windows, opened := openTestWindows(t, 1)
	handle, _ := WindowHandle(windows.plugin, opened[0])
	source := win32Input{plugin: windows.plugin}

	changes := pumpKeys(windows, func() {
		source.Label(input.KeyA)
		win32.SendMessage(handle, win32.MessageInputLanguageChange, 0, uintptr(win32.KeyboardLayout()))
	})

	if len(changes) != 0 {
		t.Errorf("a change to the layout in force reported %v, want nothing", changes)
	}
}

// TestAKeyIsLabelledInTheLayoutAndAControlCharacterIsNot checks the labels
// of keys every layout types the same: Space, and none on Enter, Tab and
// F1, or on a mouse's button.
func TestAKeyIsLabelledInTheLayoutAndAControlCharacterIsNot(t *testing.T) {
	source := win32Input{plugin: NewPlugin()}
	labels := map[input.Key]rune{}
	platformtest.RunOnMainThread(func() {
		for _, key := range []input.Key{input.KeySpace, input.KeyEnter, input.KeyTab, input.KeyF1, input.KeyMouseLeft} {
			labels[key] = source.Label(key)
		}
	})
	if want := (map[input.Key]rune{input.KeySpace: ' ', input.KeyEnter: 0, input.KeyTab: 0, input.KeyF1: 0, input.KeyMouseLeft: 0}); !maps.Equal(labels, want) {
		t.Errorf("the labels are %v, want %v", labels, want)
	}
}
