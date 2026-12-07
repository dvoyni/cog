//go:build amd64 || arm64

package platformnative

import (
	"unicode"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
)

// win32Keyboard is what Windows's input source keeps of the keyboard between
// pumps: the keys it reported held, the window of the last key it reported,
// whether the left Control held is AltGr's fake one, the labels of the
// layout last read, if read, and the high surrogate of a character typed
// whose low one is still to come, or 0.
type win32Keyboard struct {
	held          [input.KeyMouseLeft]bool
	window        platform.Window
	fakeControl   bool
	labels        [input.KeyMouseLeft]rune
	labelsRead    bool
	highSurrogate rune
}

// keyScancodes is the scancode Windows gives each keyboard key by its place,
// an extended key's prefixed 0xE0, indexed by the Key: Pause's is SDL's
// 0xE046, though Windows sends it as 0x45 unextended, Num Lock's 0xE045.
// The ISO key left of Enter shares US Backslash's 0x2B.
var keyScancodes = [input.KeyMouseLeft]uint32{
	input.KeyA: 0x1E, input.KeyB: 0x30, input.KeyC: 0x2E, input.KeyD: 0x20, input.KeyE: 0x12,
	input.KeyF: 0x21, input.KeyG: 0x22, input.KeyH: 0x23, input.KeyI: 0x17, input.KeyJ: 0x24,
	input.KeyK: 0x25, input.KeyL: 0x26, input.KeyM: 0x32, input.KeyN: 0x31, input.KeyO: 0x18,
	input.KeyP: 0x19, input.KeyQ: 0x10, input.KeyR: 0x13, input.KeyS: 0x1F, input.KeyT: 0x14,
	input.KeyU: 0x16, input.KeyV: 0x2F, input.KeyW: 0x11, input.KeyX: 0x2D, input.KeyY: 0x15,
	input.KeyZ: 0x2C,

	input.Key1: 0x02, input.Key2: 0x03, input.Key3: 0x04, input.Key4: 0x05, input.Key5: 0x06,
	input.Key6: 0x07, input.Key7: 0x08, input.Key8: 0x09, input.Key9: 0x0A, input.Key0: 0x0B,

	input.KeyF1: 0x3B, input.KeyF2: 0x3C, input.KeyF3: 0x3D, input.KeyF4: 0x3E, input.KeyF5: 0x3F,
	input.KeyF6: 0x40, input.KeyF7: 0x41, input.KeyF8: 0x42, input.KeyF9: 0x43, input.KeyF10: 0x44,
	input.KeyF11: 0x57, input.KeyF12: 0x58, input.KeyF13: 0x64, input.KeyF14: 0x65, input.KeyF15: 0x66,
	input.KeyF16: 0x67, input.KeyF17: 0x68, input.KeyF18: 0x69, input.KeyF19: 0x6A, input.KeyF20: 0x6B,
	input.KeyF21: 0x6C, input.KeyF22: 0x6D, input.KeyF23: 0x6E, input.KeyF24: 0x76,

	input.KeyEscape: 0x01, input.KeyTab: 0x0F, input.KeyBackspace: 0x0E, input.KeyEnter: 0x1C,
	input.KeySpace: 0x39, input.KeyInsert: 0xE052, input.KeyDelete: 0xE053, input.KeyHome: 0xE047,
	input.KeyEnd: 0xE04F, input.KeyPageUp: 0xE049, input.KeyPageDown: 0xE051, input.KeyLeft: 0xE04B,
	input.KeyRight: 0xE04D, input.KeyUp: 0xE048, input.KeyDown: 0xE050,

	input.KeyLeftShift: 0x2A, input.KeyRightShift: 0x36, input.KeyLeftControl: 0x1D,
	input.KeyRightControl: 0xE01D, input.KeyLeftAlt: 0x38, input.KeyRightAlt: 0xE038,
	input.KeyLeftSuper: 0xE05B, input.KeyRightSuper: 0xE05C,

	input.KeyMinus: 0x0C, input.KeyEqual: 0x0D, input.KeyLeftBracket: 0x1A, input.KeyRightBracket: 0x1B,
	input.KeyBackslash: 0x2B, input.KeySemicolon: 0x27, input.KeyApostrophe: 0x28, input.KeyGrave: 0x29,
	input.KeyComma: 0x33, input.KeyPeriod: 0x34, input.KeySlash: 0x35, input.KeyIntlBackslash: 0x56,
	input.KeyIntlYen: 0x7D,

	input.KeyNumpad0: 0x52, input.KeyNumpad1: 0x4F, input.KeyNumpad2: 0x50, input.KeyNumpad3: 0x51,
	input.KeyNumpad4: 0x4B, input.KeyNumpad5: 0x4C, input.KeyNumpad6: 0x4D, input.KeyNumpad7: 0x47,
	input.KeyNumpad8: 0x48, input.KeyNumpad9: 0x49, input.KeyNumpadDecimal: 0x53,
	input.KeyNumpadDivide: 0xE035, input.KeyNumpadMultiply: 0x37, input.KeyNumpadSubtract: 0x4A,
	input.KeyNumpadAdd: 0x4E, input.KeyNumpadEnter: 0xE01C, input.KeyNumpadEqual: 0x59,

	input.KeyCapsLock: 0x3A, input.KeyScrollLock: 0x46, input.KeyNumLock: 0xE045,
	input.KeyPrintScreen: 0xE037, input.KeyPause: 0xE046, input.KeyContextMenu: 0xE05D,

	input.KeyBrowserBack: 0xE06A,
}

// scancodeKeys is the Key of each scancode packed into a byte, as SDL packs
// it, its low byte with the top bit set for an extended key, KeyUnknown for
// a scancode cog names no key for: keyScancodes reversed, with Alt+Print
// Screen's 0x54 Print Screen too, as SDL has it.
var scancodeKeys = func() (keys [256]input.Key) {
	for key, scancode := range keyScancodes {
		if scancode != 0 {
			keys[packScancode(scancode)] = input.Key(key)
		}
	}
	keys[0x54] = input.KeyPrintScreen
	return keys
}()

// packScancode answers scancode, an extended key's prefixed 0xE0, packed
// into scancodeKeys' index.
func packScancode(scancode uint32) uint8 {
	if scancode > 0xFF {
		return uint8(scancode) | 0x80
	}
	return uint8(scancode)
}

// decodeKey answers the Key of a key message's wParam, its virtual key, and
// lParam, its scancode and flags, as SDL decodes them: an on-screen
// keyboard's break bit masked, 0x45 unextended as Pause, and a scancode of
// 0, as injected input has, taken from the virtual key in the thread's
// layout, Pause's 0xE11D as 0xE046.
func decodeKey(wParam, lParam uintptr) input.Key {
	scancode := uint32(lParam>>16) & 0x7F
	switch {
	case scancode == 0:
		scancode = win32.Scancode(uint32(wParam), win32.KeyboardLayout())
		if scancode == 0xE11D {
			scancode = 0xE046
		}
	case lParam&(1<<24) != 0:
		scancode |= 0xE000
	case scancode == 0x45:
		scancode = 0xE046
	}
	return scancodeKeys[packScancode(scancode)]
}

// isKeyMessage answers whether message is a key's going down, repeating or
// up.
func isKeyMessage(message uint32) bool {
	switch message {
	case win32.MessageKeyDown, win32.MessageKeyUp, win32.MessageSystemKeyDown, win32.MessageSystemKeyUp:
		return true
	}
	return false
}

// isKeyDown answers whether message is a key's going down or repeating.
func isKeyDown(message uint32) bool {
	return message == win32.MessageKeyDown || message == win32.MessageSystemKeyDown
}

// bufferKey writes a key message to handle, with wParam and lParam, into the
// received messages as bufferMessage does, with what the thread's keyboard
// state tells of the modifiers in force and the message's time, which only
// the window procedure may read: Windows keeps the state as of the message
// handled, so the pump, which decodes messages once all are dispatched,
// would read the last one's.
func bufferKey(handle win32.Window, message uint32, wParam, lParam uintptr) {
	received := bufferMessage(handle, message, wParam, lParam)
	if received == nil {
		return
	}
	received.modifiers, received.leftControl = readModifiers(win32.ReadKeyboard())
	received.time = win32.MessageTime()
}

// readModifiers answers the modifiers keyboard holds in force, but for the
// left Control, and whether the left Control is down, which may be AltGr's
// fake one.
func readModifiers(keyboard *win32.KeyboardState) (modifiers input.Modifiers, leftControl bool) {
	for _, pair := range [...]struct {
		in       bool
		modifier input.Modifiers
	}{
		{keyboard.Down(win32.VirtualKeyShift), input.ModifierShift},
		{keyboard.Down(win32.VirtualKeyRightControl), input.ModifierControl},
		{keyboard.Down(win32.VirtualKeyAlt), input.ModifierAlt},
		{keyboard.Down(win32.VirtualKeyLeftWindows) || keyboard.Down(win32.VirtualKeyRightWindows), input.ModifierSuper},
		{keyboard.Toggled(win32.VirtualKeyCapsLock), input.ModifierCapsLock},
		{keyboard.Toggled(win32.VirtualKeyNumLock), input.ModifierNumLock},
	} {
		if pair.in {
			modifiers |= pair.modifier
		}
	}
	return modifiers, keyboard.Down(win32.VirtualKeyLeftControl)
}

// withLeftControl answers modifiers, as readModifiers read them with
// leftControl, with Control in force where the left Control down is no
// AltGr's fake one: a mouse's button or scroll buffered as a key is carries
// the modifiers so too.
func (keyboard *win32Keyboard) withLeftControl(modifiers input.Modifiers, leftControl bool) input.Modifiers {
	if leftControl && !keyboard.fakeControl {
		modifiers |= input.ModifierControl
	}
	return modifiers
}

// reportKey has the input source's next AppendChanges report the key
// message first of received, those after it the messages received after it,
// as SDL corrects it: a left Control going down just before a right Alt at
// the same time is AltGr's fake one, dropped with its repeats and its
// release, and no Control while it is held; a Print Screen going up, which Windows sends alone, is pressed
// first; a repeat is a press, which input tells from the keys held. A key
// cog names none is dropped, and so is one the input method takes, its
// virtual key VK_PROCESSKEY, as SDL drops it.
func (state *nativeState) reportKey(received []receivedMessage) {
	message := received[0]
	key := decodeKey(message.wParam, message.lParam)
	if key == input.KeyUnknown || message.wParam == win32.VirtualKeyProcessKey {
		return
	}
	keyboard := &state.keyboard
	pressed := isKeyDown(message.message)
	if key == input.KeyLeftControl {
		fakeReleased := keyboard.fakeControl && !pressed
		keyboard.fakeControl = pressed && len(received) > 1 && isAltGr(message, received[1])
		if keyboard.fakeControl || fakeReleased {
			return
		}
	}
	modifiers := keyboard.withLeftControl(message.modifiers, message.leftControl)
	if key == input.KeyPrintScreen && !pressed && !keyboard.held[key] {
		state.appendKey(message.window, key, modifiers, true)
	}
	state.appendKey(message.window, key, modifiers, pressed)
}

// isAltGr answers whether next, the message received after control, a left
// Control's going down, is a right Alt's going down in the same window at
// the same time, which makes control AltGr's fake one.
func isAltGr(control, next receivedMessage) bool {
	return next.window == control.window && isKeyDown(next.message) && next.time == control.time &&
		decodeKey(next.wParam, next.lParam) == input.KeyRightAlt
}

// appendKey has the next AppendChanges report key going down in window, or
// up, with modifiers in force, and keeps it held, or not.
func (state *nativeState) appendKey(window platform.Window, key input.Key, modifiers input.Modifiers, pressed bool) {
	state.keyboard.held[key] = pressed
	state.keyboard.window = window
	state.inputChanges = append(state.inputChanges, input.Change{Kind: input.ChangeKey, Window: window, Key: key, Pressed: pressed, Modifiers: modifiers})
}

// lostKeys are the keys whose release Windows may lose, each with its
// virtual key: a Shift released while the other is held, and a Windows key
// released on the secure desktop, as Win+L leaves it.
var lostKeys = [...]struct {
	key        input.Key
	virtualKey int
}{
	{input.KeyLeftShift, win32.VirtualKeyLeftShift},
	{input.KeyRightShift, win32.VirtualKeyRightShift},
	{input.KeyLeftSuper, win32.VirtualKeyLeftWindows},
	{input.KeyRightSuper, win32.VirtualKeyRightWindows},
}

// releaseLostKeys has the next AppendChanges release each key of lostKeys
// reported held that Windows tells up as of the message handled last, in
// the window of the last key reported, as SDL does after each pump.
func (state *nativeState) releaseLostKeys() {
	for _, lost := range lostKeys {
		if state.keyboard.held[lost.key] && !win32.IsKeyDown(lost.virtualKey) {
			modifiers := state.keyboard.withLeftControl(readModifiers(win32.ReadKeyboard()))
			state.appendKey(state.keyboard.window, lost.key, modifiers, false)
		}
	}
}

// reportFocus has the next AppendChanges report window's gain of the
// keyboard's focus, or its loss, in order with the keys, and at a loss
// forgets the keys held, which input releases.
func (state *nativeState) reportFocus(window platform.Window, focused bool) {
	if !focused {
		state.keyboard.held = [input.KeyMouseLeft]bool{}
		state.keyboard.fakeControl = false
	}
	state.inputChanges = append(state.inputChanges, input.Change{Kind: input.ChangeFocus, Window: window, Focused: focused})
}

// reportLayoutChange reads the labels of the thread's layout anew, and has
// the next AppendChanges report a layout change when they differ from those
// last read. Before any were read, it reads them alone, as input asks them
// at its first run.
func (state *nativeState) reportLayoutChange() {
	keyboard := &state.keyboard
	if !keyboard.labelsRead {
		keyboard.readLabels()
		return
	}
	labels := keyboard.labels
	keyboard.readLabels()
	if labels != keyboard.labels {
		state.inputChanges = append(state.inputChanges, input.Change{Kind: input.ChangeLayout})
	}
}

// label answers the label of key in the layout last read, reading the
// thread's first unless one was, or 0 for a key that is none of the
// keyboard's, and for every key where Windows's calls do not resolve.
func (keyboard *win32Keyboard) label(key input.Key) rune {
	if key >= input.KeyMouseLeft {
		return 0
	}
	if !keyboard.labelsRead {
		if win32.Load() != nil {
			return 0
		}
		keyboard.readLabels()
	}
	return keyboard.labels[key]
}

// readLabels reads the label of every keyboard key in the thread's layout:
// the character it types with no other key down, a dead key's own, or 0 for
// a key typing a control character, as Enter and Tab, or none.
func (keyboard *win32Keyboard) readLabels() {
	layout := win32.KeyboardLayout()
	for key, scancode := range keyScancodes {
		label := rune(0)
		if scancode != 0 {
			label = win32.Label(scancode, layout)
		}
		if unicode.IsControl(label) {
			label = 0
		}
		keyboard.labels[key] = label
	}
	keyboard.labelsRead = true
}
