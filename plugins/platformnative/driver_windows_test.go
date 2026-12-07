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

// newDriver answers the driver, the one of the only window system there.
func newDriver() platformtest.Driver { return &driver{} }

// Unbuilt answers "" for every test: each behaviour the suite tests before
// it calls the driver is built on Windows, and a test of text, which is not
// yet, skips as Text answers Unsupported.
func (*driver) Unbuilt(string) string { return "" }

// What the driver cannot make or read on Windows yet, each with the ticket
// building it, and what it answers for a window not open.
var (
	errNoScancode = platformtest.Unsupported("Windows has no scancode for the key")
	errNoGerman   = platformtest.Unsupported("Windows has no German layout to switch to")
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

func (*driver) Text(platform.Window, string) error { return errNoText }

func (*driver) TextInput(platform.Window) (bool, platform.Rect, int, error) {
	return false, platform.Rect{}, 0, errNoText
}

// MeetsGate answers nil for the idle pump, which allocates nothing on
// Windows, and unsupported for a burst of input, which types text, which
// Windows's input source does not report yet: keys alone are gated by
// TestAPumpThroughKeysAndALayoutChangeAllocatesNothing, and the mouse by
// TestAPumpThroughTheMouseAllocatesNothing.
func (*driver) MeetsGate(gate platformtest.Gate) error {
	if gate == platformtest.GateIdlePump {
		return nil
	}
	return errNoText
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

// releaseMadeKeys sets the main thread's keyboard state to no key down and
// no lock on, as Key left it held for the window procedure to read, so that
// a test begins with none an earlier one held. It resolves the Win32 calls
// first, as a test's first plugin has yet to; where it cannot, that plugin
// fails to start.
func releaseMadeKeys() {
	if win32.Load() != nil {
		return
	}
	keyboard = win32.KeyboardState{}
	win32.SetKeyboard(&keyboard)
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
