//go:build amd64 || arm64

package platformnative_test

import (
	"errors"
	"slices"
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
		"mouse motion, crossings, buttons and the wheel (cog#1289)": {
			// The locked cursor's raw motion is built (cog#1287), but the
			// test moves the pointer by WM_MOUSEMOVE before the lock.
			"ALockedCursorsMoveKeepsThePointerInPlaceAndGivesItsDelta",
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
	errNoScancode = platformtest.Unsupported("Windows has no scancode for the key")
	errNoGerman   = platformtest.Unsupported("Windows has no German layout to switch to")
	errNoPointer  = platformtest.Unsupported("platformnative reports no pointer on Windows yet (cog#1289)")
	errNoText     = platformtest.Unsupported("platformnative reports no text on Windows yet (cog#1290)")
	errNotOpen    = errors.New("the window is not open")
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

// Focus sends window WM_SETFOCUS, or WM_KILLFOCUS when focused is false,
// through the window procedure at once, as Windows sends it as the
// keyboard's focus moves, so that it keeps its place among the keys Key
// sends: the system moves the focus only to a window shown, which the
// suite's tests of focus keep hidden.
func (d *driver) Focus(window platform.Window, focused bool) error {
	handle, open := platformnative.WindowHandle(d.plugin, window)
	if !open {
		return errNotOpen
	}
	message := uint32(win32.MessageKillFocus)
	if focused {
		message = win32.MessageSetFocus
	}
	win32.SendMessage(handle, message, 0, 0)
	return nil
}

// Minimize minimizes window for real, or restores it when minimized is
// false, activating no window, as the user does from its title bar or the
// taskbar: Windows sends the window procedure what changed during the call.
func (d *driver) Minimize(window platform.Window, minimized bool) error {
	handle, open := platformnative.WindowHandle(d.plugin, window)
	if !open {
		return errNotOpen
	}
	if minimized {
		win32.ShowMinimized(handle)
	} else {
		win32.ShowRestored(handle)
	}
	return nil
}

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

func (*driver) Button(platform.Window, input.Key, bool, platform.Point) error { return errNoPointer }

func (*driver) Wheel(platform.Window, platform.Point, platform.Point) error { return errNoPointer }

func (*driver) Text(platform.Window, string) error { return errNoText }

func (*driver) TextInput(platform.Window) (bool, platform.Rect, int, error) {
	return false, platform.Rect{}, 0, errNoText
}

// MeetsGate answers nil for the idle pump, which allocates nothing on
// Windows, and unsupported for a burst of input, whose pointer Windows's
// input source does not report yet: keys alone are gated by
// TestAPumpThroughKeysAndALayoutChangeAllocatesNothing.
func (*driver) MeetsGate(gate platformtest.Gate) error {
	if gate == platformtest.GateIdlePump {
		return nil
	}
	return errNoPointer
}

// keyboard is the thread's keyboard state Key sets, kept here so that
// setting it allocates nothing.
var keyboard win32.KeyboardState

// Key sends window the key message Windows sends as key goes down, repeats
// or goes up, through the window procedure at once, with the thread's
// keyboard state set first to modifiers in force and the key itself down
// while pressed, which the window procedure reads as Windows keeps it for
// the message handled: WM_SYSKEYDOWN and WM_SYSKEYUP for Alt and F10, and a
// key while Alt is held without Control, WM_KEYDOWN and WM_KEYUP otherwise,
// their lParam the scancode, the extended flag, Alt's context, the previous
// state, down for a repeat and a release, and the transition. Print Screen
// sends nothing going down, as Windows sends its release alone.
func (d *driver) Key(window platform.Window, key input.Key, modifiers input.Modifiers, pressed, repeat bool) error {
	handle, open := platformnative.WindowHandle(d.plugin, window)
	if !open {
		return errNotOpen
	}
	scancode, known := platformnative.KeyScancode(key)
	if !known {
		return errNoScancode
	}
	if key == input.KeyPrintScreen && pressed {
		return nil
	}
	virtualKey := uint32(win32.VirtualKeyPause)
	if key != input.KeyPause {
		virtualKey = win32.VirtualKey(scancode, win32.KeyboardLayout())
	}
	setKeyboard(key, virtualKey, modifiers, pressed)
	alt := modifiers&input.ModifierAlt != 0 || key == input.KeyLeftAlt || key == input.KeyRightAlt
	control := modifiers&input.ModifierControl != 0
	lParam := uintptr(1) | uintptr(scancode&0xFF)<<16
	if scancode > 0xFF {
		lParam |= 1 << 24
	}
	if alt && !control {
		lParam |= 1 << 29
	}
	if repeat || !pressed {
		lParam |= 1 << 30
	}
	message := uint32(win32.MessageKeyDown)
	if !pressed {
		lParam |= 1 << 31
		message = win32.MessageKeyUp
	}
	if (alt && !control) || key == input.KeyF10 {
		message += win32.MessageSystemKeyDown - win32.MessageKeyDown
	}
	win32.SendMessage(handle, message, uintptr(genericVirtualKey(virtualKey)), lParam)
	return nil
}

// setKeyboard sets the thread's keyboard state to modifiers in force, each
// held on the left but where key is its right key, with key, whose virtual
// key is virtualKey, down while pressed.
func setKeyboard(key input.Key, virtualKey uint32, modifiers input.Modifiers, pressed bool) {
	keyboard = win32.KeyboardState{}
	side := func(left, right int, rightKey input.Key) int {
		if key == rightKey {
			return right
		}
		return left
	}
	for _, held := range [...]struct {
		modifier          input.Modifiers
		virtualKey, sided int
	}{
		{input.ModifierShift, win32.VirtualKeyShift, side(win32.VirtualKeyLeftShift, win32.VirtualKeyRightShift, input.KeyRightShift)},
		{input.ModifierControl, win32.VirtualKeyControl, side(win32.VirtualKeyLeftControl, win32.VirtualKeyRightControl, input.KeyRightControl)},
		{input.ModifierAlt, win32.VirtualKeyAlt, side(win32.VirtualKeyLeftAlt, win32.VirtualKeyRightAlt, input.KeyRightAlt)},
		{input.ModifierSuper, win32.VirtualKeyLeftWindows, side(win32.VirtualKeyLeftWindows, win32.VirtualKeyRightWindows, input.KeyRightSuper)},
	} {
		if modifiers&held.modifier != 0 {
			keyboard.SetDown(held.virtualKey)
			keyboard.SetDown(held.sided)
		}
	}
	if modifiers&input.ModifierCapsLock != 0 {
		keyboard.SetToggled(win32.VirtualKeyCapsLock)
	}
	if modifiers&input.ModifierNumLock != 0 {
		keyboard.SetToggled(win32.VirtualKeyNumLock)
	}
	if pressed {
		keyboard.SetDown(int(virtualKey))
		keyboard.SetDown(int(genericVirtualKey(virtualKey)))
	}
	win32.SetKeyboard(&keyboard)
}

// genericVirtualKey answers virtualKey, with Shift's, Control's and Alt's of
// either side as the key of both, as a key message's wParam has them.
func genericVirtualKey(virtualKey uint32) uint32 {
	switch virtualKey {
	case win32.VirtualKeyLeftShift, win32.VirtualKeyRightShift:
		return win32.VirtualKeyShift
	case win32.VirtualKeyLeftControl, win32.VirtualKeyRightControl:
		return win32.VirtualKeyControl
	case win32.VirtualKeyLeftAlt, win32.VirtualKeyRightAlt:
		return win32.VirtualKeyAlt
	}
	return virtualKey
}

// germanLayout is the name of German's layout, as Windows knows it.
const germanLayout = "00000407"

// The layout SwitchLayout switched from and the German one it switched to,
// and whether it loaded German's, which switching back unloads.
var (
	layoutBefore, german win32.Layout
	germanLoadedHere     bool
)

// SwitchLayout switches the main thread's layout to German, loading it
// unless the system had it loaded, or back to the layout before, unloading
// German's where it loaded it, with ActivateKeyboardLayout, and sends
// window WM_INPUTLANGCHANGE through the window procedure, as Windows does
// at the user's switch: a thread switches its own layout on Windows, and
// Windows tells only a window with the focus, which the suite's keep hidden
// lack.
func (d *driver) SwitchLayout(window platform.Window, toGerman bool) error {
	handle, open := platformnative.WindowHandle(d.plugin, window)
	if !open {
		return errNotOpen
	}
	if !toGerman {
		if err := win32.ActivateKeyboardLayout(layoutBefore); err != nil {
			return err
		}
		win32.SendMessage(handle, win32.MessageInputLanguageChange, 0, uintptr(layoutBefore))
		if germanLoadedHere {
			win32.UnloadKeyboardLayout(german)
		}
		return nil
	}
	layoutBefore = win32.KeyboardLayout()
	loaded := win32.KeyboardLayouts()
	var err error
	if german, err = win32.LoadKeyboardLayout(germanLayout); err != nil {
		return errNoGerman
	}
	germanLoadedHere = !slices.Contains(loaded, german)
	if err := win32.ActivateKeyboardLayout(german); err != nil {
		return err
	}
	win32.SendMessage(handle, win32.MessageInputLanguageChange, 0, uintptr(german))
	return nil
}
