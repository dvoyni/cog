//go:build amd64 || arm64

package platformnative

import (
	"unicode"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platformnative/internal/appkit"
)

// The key codes the plugin reads apart: the two an ISO keyboard swaps, Caps
// Lock's, and the code Caps Lock's change of the modifiers may carry.
const (
	codeISOSection      = 0x0A // kVK_ISO_Section
	codeGrave           = 0x32 // kVK_ANSI_Grave
	codeCapsLock        = 0x39 // kVK_CapsLock
	codeCapsLockUnknown = 0xFF
)

// appKitKeys is input's key of each of AppKit's key codes, by its place, as
// SDL's darwin table places them, KeyUnknown for a code it places nowhere:
// the codes of F13, F14 and F15 are Print Screen, Scroll Lock and Pause,
// which an Apple keyboard prints there, Help's is Insert, and the keypad's
// Clear is Num Lock.
var appKitKeys = [appkit.KeyCodeCount]input.Key{
	0x00: input.KeyA, 0x01: input.KeyS, 0x02: input.KeyD, 0x03: input.KeyF,
	0x04: input.KeyH, 0x05: input.KeyG, 0x06: input.KeyZ, 0x07: input.KeyX,
	0x08: input.KeyC, 0x09: input.KeyV, 0x0A: input.KeyIntlBackslash, 0x0B: input.KeyB,
	0x0C: input.KeyQ, 0x0D: input.KeyW, 0x0E: input.KeyE, 0x0F: input.KeyR,
	0x10: input.KeyY, 0x11: input.KeyT, 0x12: input.Key1, 0x13: input.Key2,
	0x14: input.Key3, 0x15: input.Key4, 0x16: input.Key6, 0x17: input.Key5,
	0x18: input.KeyEqual, 0x19: input.Key9, 0x1A: input.Key7, 0x1B: input.KeyMinus,
	0x1C: input.Key8, 0x1D: input.Key0, 0x1E: input.KeyRightBracket, 0x1F: input.KeyO,
	0x20: input.KeyU, 0x21: input.KeyLeftBracket, 0x22: input.KeyI, 0x23: input.KeyP,
	0x24: input.KeyEnter, 0x25: input.KeyL, 0x26: input.KeyJ, 0x27: input.KeyApostrophe,
	0x28: input.KeyK, 0x29: input.KeySemicolon, 0x2A: input.KeyBackslash, 0x2B: input.KeyComma,
	0x2C: input.KeySlash, 0x2D: input.KeyN, 0x2E: input.KeyM, 0x2F: input.KeyPeriod,
	0x30: input.KeyTab, 0x31: input.KeySpace, 0x32: input.KeyGrave, 0x33: input.KeyBackspace,
	0x35: input.KeyEscape, 0x36: input.KeyRightSuper, 0x37: input.KeyLeftSuper,
	0x38: input.KeyLeftShift, 0x39: input.KeyCapsLock, 0x3A: input.KeyLeftAlt, 0x3B: input.KeyLeftControl,
	0x3C: input.KeyRightShift, 0x3D: input.KeyRightAlt, 0x3E: input.KeyRightControl,
	0x40: input.KeyF17, 0x41: input.KeyNumpadDecimal, 0x43: input.KeyNumpadMultiply,
	0x45: input.KeyNumpadAdd, 0x47: input.KeyNumLock, 0x4B: input.KeyNumpadDivide,
	0x4C: input.KeyNumpadEnter, 0x4E: input.KeyNumpadSubtract, 0x4F: input.KeyF18,
	0x50: input.KeyF19, 0x51: input.KeyNumpadEqual, 0x52: input.KeyNumpad0, 0x53: input.KeyNumpad1,
	0x54: input.KeyNumpad2, 0x55: input.KeyNumpad3, 0x56: input.KeyNumpad4, 0x57: input.KeyNumpad5,
	0x58: input.KeyNumpad6, 0x59: input.KeyNumpad7, 0x5A: input.KeyF20, 0x5B: input.KeyNumpad8,
	0x5C: input.KeyNumpad9, 0x5D: input.KeyIntlYen,
	0x60: input.KeyF5, 0x61: input.KeyF6, 0x62: input.KeyF7, 0x63: input.KeyF3,
	0x64: input.KeyF8, 0x65: input.KeyF9, 0x67: input.KeyF11, 0x69: input.KeyPrintScreen,
	0x6A: input.KeyF16, 0x6B: input.KeyScrollLock, 0x6D: input.KeyF10, 0x6E: input.KeyContextMenu,
	0x6F: input.KeyF12, 0x71: input.KeyPause, 0x72: input.KeyInsert, 0x73: input.KeyHome,
	0x74: input.KeyPageUp, 0x75: input.KeyDelete, 0x76: input.KeyF4, 0x77: input.KeyEnd,
	0x78: input.KeyF2, 0x79: input.KeyPageDown, 0x7A: input.KeyF1, 0x7B: input.KeyLeft,
	0x7C: input.KeyRight, 0x7D: input.KeyDown, 0x7E: input.KeyUp,
}

// placedCode answers the code AppKit gives the key of code's place on an
// ANSI keyboard, on the keyboard typed on last: an ISO keyboard swaps the
// codes of the key left of 1 and the key right of left Shift, as SDL swaps
// them back. It is its own inverse.
func placedCode(code uint16) uint16 {
	if code != codeISOSection && code != codeGrave || !appkit.IsISOKeyboard() {
		return code
	}
	return codeISOSection + codeGrave - code
}

// modifierKey is a modifier key but Caps Lock, with its device flag, the
// other side's and the flag both sides share.
type modifierKey struct {
	key                input.Key
	own, other, either appkit.ModifierFlags
}

// modifierKeys are the modifier keys but Caps Lock, as SDL tells their
// presses from their releases.
var modifierKeys = [...]modifierKey{
	{input.KeyLeftShift, appkit.FlagDeviceLeftShift, appkit.FlagDeviceRightShift, appkit.FlagShift},
	{input.KeyRightShift, appkit.FlagDeviceRightShift, appkit.FlagDeviceLeftShift, appkit.FlagShift},
	{input.KeyLeftControl, appkit.FlagDeviceLeftControl, appkit.FlagDeviceRightControl, appkit.FlagControl},
	{input.KeyRightControl, appkit.FlagDeviceRightControl, appkit.FlagDeviceLeftControl, appkit.FlagControl},
	{input.KeyLeftAlt, appkit.FlagDeviceLeftOption, appkit.FlagDeviceRightOption, appkit.FlagOption},
	{input.KeyRightAlt, appkit.FlagDeviceRightOption, appkit.FlagDeviceLeftOption, appkit.FlagOption},
	{input.KeyLeftSuper, appkit.FlagDeviceLeftCommand, appkit.FlagDeviceRightCommand, appkit.FlagCommand},
	{input.KeyRightSuper, appkit.FlagDeviceRightCommand, appkit.FlagDeviceLeftCommand, appkit.FlagCommand},
}

// modifierKeyOf answers the modifier key of key, and false where key is none
// of modifierKeys.
func modifierKeyOf(key input.Key) (modifierKey, bool) {
	for _, modifier := range modifierKeys {
		if modifier.key == key {
			return modifier, true
		}
	}
	return modifierKey{}, false
}

// modifierHeld answers whether flags, a change of the modifiers', hold key,
// a modifier key: by its device flag, unless the flag both sides share says
// otherwise than the two device flags, as SDL reads them. It answers false
// for another key.
func modifierHeld(key input.Key, flags appkit.ModifierFlags) (held, isModifier bool) {
	modifier, isModifier := modifierKeyOf(key)
	if !isModifier {
		return false, false
	}
	own, either := flags&modifier.own != 0, flags&modifier.either != 0
	if either != (own || flags&modifier.other != 0) {
		return either, true
	}
	return own, true
}

// readKey reports event from the next AppendChanges where it is a key's in
// a window open and AppendChanges has run once, and answers whether it is
// kept from the application: a key's going down or up without ⌘, which the
// menu's key equivalents need, so that no key the plugin reads beeps at the
// end of the responder chain. A change of the modifiers reaches the
// application.
//
// A key is reported by its place, with the modifiers in force; a repeat,
// which AppKit marks isARepeat, as a press, which input tells from the keys
// held. A modifier key is pressed or released by a change of the modifiers,
// as modifierHeld reads it, and Caps Lock, whose change AppKit sends once
// for each toggle, is pressed and released at once. A key AppKit places
// nowhere reports nothing.
func (state *nativeState) readKey(event uintptr) (kept bool) {
	eventType := appkit.TypeOf(event)
	if !eventType.IsKey() {
		return false
	}
	flags := appkit.ModifierFlagsOf(event)
	kept = eventType != appkit.EventFlagsChanged && flags&appkit.FlagCommand == 0
	if !state.inputCollected {
		return kept
	}
	index := state.findNative(appkit.WindowOf(event))
	if index < 0 {
		return kept
	}
	code := appkit.KeyCode(event)
	if eventType == appkit.EventFlagsChanged && code == codeCapsLockUnknown {
		code = codeCapsLock
	}
	if int(code) >= len(appKitKeys) {
		return kept
	}
	key := appKitKeys[placedCode(code)]
	if key == input.KeyUnknown {
		return kept
	}
	change := input.Change{Kind: input.ChangeKey, Window: state.windows[index].window, Key: key, Modifiers: modifiers(flags)}
	switch {
	case eventType != appkit.EventFlagsChanged:
		change.Pressed = eventType == appkit.EventKeyDown
	case key == input.KeyCapsLock:
		change.Pressed = true
		state.inputChanges = append(state.inputChanges, change)
		change.Pressed = false
	default:
		held, isModifier := modifierHeld(key, flags)
		if !isModifier {
			return kept
		}
		change.Pressed = held
	}
	state.inputChanges = append(state.inputChanges, change)
	return kept
}

// labelled answers whether key has a label: a letter, a digit, Space or
// punctuation, whose character the layout decides. The others, Enter and F1
// among them, are labelled by no layout.
func labelled(key input.Key) bool {
	return key >= input.KeyA && key <= input.Key9 || key == input.KeySpace || key >= input.KeyMinus && key <= input.KeyIntlYen
}

// readLabels reads the labels of the current keyboard layout: the character
// it types on each labelled key, unshifted, as SDL reads them, but a control
// character, and none where the layout gives no Unicode data.
func (state *nativeState) readLabels() {
	var typed [appkit.KeyCodeCount]rune
	appkit.ReadLayout(&typed)
	state.labels = [len(state.labels)]rune{}
	for code, key := range appKitKeys {
		if labelled(key) && !unicode.IsControl(typed[code]) {
			state.labels[key] = typed[code]
		}
	}
}

// followLayout reads the labels again where the keyboard layout's
// notification came since the last call, and reports a change of the layout
// from the next AppendChanges where they changed and AppendChanges has run
// once.
func (state *nativeState) followLayout() {
	if !appkit.TakeLayoutChange() {
		return
	}
	before := state.labels
	state.readLabels()
	if state.labels != before && state.inputCollected {
		state.inputChanges = append(state.inputChanges, input.Change{Kind: input.ChangeLayout})
	}
}
