//go:build amd64 || arm64

package host

import "github.com/dvoyni/cog/plugins/input"

// keyEvdevCodes is the evdev code Linux gives each keyboard key by its
// place, as linux/input-event-codes.h numbers them, indexed by the Key:
// what Wayland's wl_keyboard.key carries, XKB's keycode less 8, and an
// Android key event's scan code, since Android is Linux and this file alone
// of Linux's builds for it. Context
// Menu is KEY_COMPOSE, the key beside the right Super, Yen KEY_YEN and
// Browser Back KEY_BACK, as SDL maps them.
var keyEvdevCodes = [input.KeyMouseLeft]uint8{
	input.KeyA: 30, input.KeyB: 48, input.KeyC: 46, input.KeyD: 32, input.KeyE: 18,
	input.KeyF: 33, input.KeyG: 34, input.KeyH: 35, input.KeyI: 23, input.KeyJ: 36,
	input.KeyK: 37, input.KeyL: 38, input.KeyM: 50, input.KeyN: 49, input.KeyO: 24,
	input.KeyP: 25, input.KeyQ: 16, input.KeyR: 19, input.KeyS: 31, input.KeyT: 20,
	input.KeyU: 22, input.KeyV: 47, input.KeyW: 17, input.KeyX: 45, input.KeyY: 21,
	input.KeyZ: 44,

	input.Key1: 2, input.Key2: 3, input.Key3: 4, input.Key4: 5, input.Key5: 6,
	input.Key6: 7, input.Key7: 8, input.Key8: 9, input.Key9: 10, input.Key0: 11,

	input.KeyF1: 59, input.KeyF2: 60, input.KeyF3: 61, input.KeyF4: 62, input.KeyF5: 63,
	input.KeyF6: 64, input.KeyF7: 65, input.KeyF8: 66, input.KeyF9: 67, input.KeyF10: 68,
	input.KeyF11: 87, input.KeyF12: 88, input.KeyF13: 183, input.KeyF14: 184, input.KeyF15: 185,
	input.KeyF16: 186, input.KeyF17: 187, input.KeyF18: 188, input.KeyF19: 189, input.KeyF20: 190,
	input.KeyF21: 191, input.KeyF22: 192, input.KeyF23: 193, input.KeyF24: 194,

	input.KeyEscape: 1, input.KeyTab: 15, input.KeyBackspace: 14, input.KeyEnter: 28,
	input.KeySpace: 57, input.KeyInsert: 110, input.KeyDelete: 111, input.KeyHome: 102,
	input.KeyEnd: 107, input.KeyPageUp: 104, input.KeyPageDown: 109, input.KeyLeft: 105,
	input.KeyRight: 106, input.KeyUp: 103, input.KeyDown: 108,

	input.KeyLeftShift: 42, input.KeyRightShift: 54, input.KeyLeftControl: 29,
	input.KeyRightControl: 97, input.KeyLeftAlt: 56, input.KeyRightAlt: 100,
	input.KeyLeftSuper: 125, input.KeyRightSuper: 126,

	input.KeyMinus: 12, input.KeyEqual: 13, input.KeyLeftBracket: 26, input.KeyRightBracket: 27,
	input.KeyBackslash: 43, input.KeySemicolon: 39, input.KeyApostrophe: 40, input.KeyGrave: 41,
	input.KeyComma: 51, input.KeyPeriod: 52, input.KeySlash: 53, input.KeyIntlBackslash: 86,
	input.KeyIntlYen: 124,

	input.KeyNumpad0: 82, input.KeyNumpad1: 79, input.KeyNumpad2: 80, input.KeyNumpad3: 81,
	input.KeyNumpad4: 75, input.KeyNumpad5: 76, input.KeyNumpad6: 77, input.KeyNumpad7: 71,
	input.KeyNumpad8: 72, input.KeyNumpad9: 73, input.KeyNumpadDecimal: 83,
	input.KeyNumpadDivide: 98, input.KeyNumpadMultiply: 55, input.KeyNumpadSubtract: 74,
	input.KeyNumpadAdd: 78, input.KeyNumpadEnter: 96, input.KeyNumpadEqual: 117,

	input.KeyCapsLock: 58, input.KeyScrollLock: 70, input.KeyNumLock: 69,
	input.KeyPrintScreen: 99, input.KeyPause: 119, input.KeyContextMenu: 127,

	input.KeyBrowserBack: 158,
}

// evdevKeys is the Key of each evdev code below 256, KeyUnknown for a code
// cog names no key for: keyEvdevCodes reversed.
var evdevKeys = func() (keys [256]input.Key) {
	for key, code := range keyEvdevCodes {
		if code != 0 {
			keys[code] = input.Key(key)
		}
	}
	return keys
}()

// evdevKey answers the Key of evdev code, KeyUnknown for one cog names no
// key for.
func evdevKey(code uint32) input.Key {
	if code >= uint32(len(evdevKeys)) {
		return input.KeyUnknown
	}
	return evdevKeys[code]
}
