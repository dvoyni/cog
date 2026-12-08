//go:build amd64 || arm64

package host

import "github.com/dvoyni/cog/plugins/input"

// keyAndroidCodes is the key code Android gives each keyboard key at its US
// place, as android/keycodes.h numbers them, indexed by the Key, 0 for a key
// with none: what a key event with no scan code, such as adb's input
// keyevent's, is placed by, and the location key code the layout's key code
// of a key's place is asked for, through which its label is read.
// Delete is KEYCODE_FORWARD_DEL and Backspace KEYCODE_DEL, Home and End
// KEYCODE_MOVE_HOME and KEYCODE_MOVE_END, the arrows the D-pad's, Print
// Screen KEYCODE_SYSRQ, Pause KEYCODE_BREAK and Context Menu KEYCODE_MENU, as
// Android's Generic.kl maps their evdev codes.
var keyAndroidCodes = [input.KeyMouseLeft]uint8{
	input.KeyA: 29, input.KeyB: 30, input.KeyC: 31, input.KeyD: 32, input.KeyE: 33,
	input.KeyF: 34, input.KeyG: 35, input.KeyH: 36, input.KeyI: 37, input.KeyJ: 38,
	input.KeyK: 39, input.KeyL: 40, input.KeyM: 41, input.KeyN: 42, input.KeyO: 43,
	input.KeyP: 44, input.KeyQ: 45, input.KeyR: 46, input.KeyS: 47, input.KeyT: 48,
	input.KeyU: 49, input.KeyV: 50, input.KeyW: 51, input.KeyX: 52, input.KeyY: 53,
	input.KeyZ: 54,

	input.Key0: 7, input.Key1: 8, input.Key2: 9, input.Key3: 10, input.Key4: 11,
	input.Key5: 12, input.Key6: 13, input.Key7: 14, input.Key8: 15, input.Key9: 16,

	input.KeyF1: 131, input.KeyF2: 132, input.KeyF3: 133, input.KeyF4: 134, input.KeyF5: 135,
	input.KeyF6: 136, input.KeyF7: 137, input.KeyF8: 138, input.KeyF9: 139, input.KeyF10: 140,
	input.KeyF11: 141, input.KeyF12: 142,

	input.KeyEscape: 111, input.KeyTab: 61, input.KeyBackspace: 67, input.KeyEnter: 66,
	input.KeySpace: 62, input.KeyInsert: 124, input.KeyDelete: 112, input.KeyHome: 122,
	input.KeyEnd: 123, input.KeyPageUp: 92, input.KeyPageDown: 93, input.KeyLeft: 21,
	input.KeyRight: 22, input.KeyUp: 19, input.KeyDown: 20,

	input.KeyLeftShift: 59, input.KeyRightShift: 60, input.KeyLeftControl: 113,
	input.KeyRightControl: 114, input.KeyLeftAlt: 57, input.KeyRightAlt: 58,
	input.KeyLeftSuper: 117, input.KeyRightSuper: 118,

	input.KeyMinus: 69, input.KeyEqual: 70, input.KeyLeftBracket: 71, input.KeyRightBracket: 72,
	input.KeyBackslash: 73, input.KeySemicolon: 74, input.KeyApostrophe: 75, input.KeyGrave: 68,
	input.KeyComma: 55, input.KeyPeriod: 56, input.KeySlash: 76, input.KeyIntlYen: 216,

	input.KeyNumpad0: 144, input.KeyNumpad1: 145, input.KeyNumpad2: 146, input.KeyNumpad3: 147,
	input.KeyNumpad4: 148, input.KeyNumpad5: 149, input.KeyNumpad6: 150, input.KeyNumpad7: 151,
	input.KeyNumpad8: 152, input.KeyNumpad9: 153, input.KeyNumpadDecimal: 158,
	input.KeyNumpadDivide: 154, input.KeyNumpadMultiply: 155, input.KeyNumpadSubtract: 156,
	input.KeyNumpadAdd: 157, input.KeyNumpadEnter: 160, input.KeyNumpadEqual: 161,

	input.KeyCapsLock: 115, input.KeyScrollLock: 116, input.KeyNumLock: 143,
	input.KeyPrintScreen: 120, input.KeyPause: 121, input.KeyContextMenu: 82,

	input.KeyBrowserBack: 4,
}

// androidCodeKeys is the Key of each Android key code below 256, KeyUnknown
// for a code cog names no key for: keyAndroidCodes reversed.
var androidCodeKeys = func() (keys [256]input.Key) {
	for key, code := range keyAndroidCodes {
		if code != 0 {
			keys[code] = input.Key(key)
		}
	}
	return keys
}()

// findAndroidKey answers the Key of a key event's scanCode, its evdev code,
// keeping the key's place whatever the layout, or, where it has none or cog
// names no key for it, of its keyCode at its US place, or KeyUnknown where
// neither names one.
func findAndroidKey(scanCode, keyCode int32) input.Key {
	if key := evdevKey(uint32(scanCode)); scanCode > 0 && key != input.KeyUnknown {
		return key
	}
	if keyCode <= 0 || keyCode >= int32(len(androidCodeKeys)) {
		return input.KeyUnknown
	}
	return androidCodeKeys[keyCode]
}

// Android's meta state flags host reads, as android/input.h numbers them.
const (
	metaShiftOn    = 0x1
	metaAltOn      = 0x2
	metaControlOn  = 0x1000
	metaMetaOn     = 0x10000
	metaCapsLockOn = 0x100000
	metaNumLockOn  = 0x200000
)

// modifierKeyModifiers is the modifier each modifier key holds, indexed by
// the Key less KeyLeftShift, from KeyLeftShift to KeyRightSuper.
var modifierKeyModifiers = [...]input.Modifiers{
	input.ModifierShift, input.ModifierShift, input.ModifierControl, input.ModifierControl,
	input.ModifierAlt, input.ModifierAlt, input.ModifierSuper, input.ModifierSuper,
}

// metaModifierFlags is the meta state's flag of each modifier in force.
var metaModifierFlags = [...]struct {
	meta     int32
	modifier input.Modifiers
}{
	{metaShiftOn, input.ModifierShift}, {metaControlOn, input.ModifierControl},
	{metaAltOn, input.ModifierAlt}, {metaMetaOn, input.ModifierSuper},
	{metaCapsLockOn, input.ModifierCapsLock}, {metaNumLockOn, input.ModifierNumLock},
}

// readMetaModifiers answers the modifiers metaState, a key event's meta
// state, holds in force.
func readMetaModifiers(metaState int32) input.Modifiers {
	var modifiers input.Modifiers
	for _, flag := range metaModifierFlags {
		if metaState&flag.meta != 0 {
			modifiers |= flag.modifier
		}
	}
	return modifiers
}
