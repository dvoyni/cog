//go:build amd64 || arm64

package platformnative

import (
	"slices"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/appkit"
)

// Native answers window's NSWindow, for the driver to act on as the user
// does and to read what AppKit shows, and false where window is not open in
// p.
func Native(p *Plugin, window platform.Window) (appkit.Window, bool) {
	index := p.native.find(window)
	if index < 0 {
		return appkit.Window{}, false
	}
	return p.native.windows[index].native, true
}

// PostCrossing posts the pointer entering window's NSWindow, or leaving it
// where entered is false, as the window server tells it, and answers false
// where window is not open in p.
func PostCrossing(p *Plugin, window platform.Window, entered bool) bool {
	index := p.native.find(window)
	if index >= 0 {
		p.native.windows[index].native.PostCrossing(entered)
	}
	return index >= 0
}

// ShownCursor answers the shape of the cursor the application shows, and
// whether it is visible, read from the cursor itself, and false where it is
// none the plugin shows.
func ShownCursor() (shape platform.CursorShape, visible, known bool) {
	current := appkit.CurrentCursor()
	for shape, cursor := range appKitCursorShapes {
		switch current {
		case appkit.ShapeCursor(cursor, false):
			return platform.CursorShape(shape), true, true
		case appkit.ShapeCursor(cursor, true):
			return platform.CursorShape(shape), false, true
		}
	}
	return 0, false, false
}

// KeyCode answers the code AppKit gives the place of key on the keyboard
// typed on last, and false for a key AppKit places nowhere.
func KeyCode(key input.Key) (uint16, bool) {
	code := slices.Index(appKitKeys[:], key)
	if key == input.KeyUnknown || code < 0 {
		return 0, false
	}
	return placedCode(uint16(code)), true
}

// ModifierKeyFlags answers the device flag of key, a modifier key but Caps
// Lock, and the flag it shares with the other side's, and false for another
// key.
func ModifierKeyFlags(key input.Key) (own, either appkit.ModifierFlags, isModifier bool) {
	modifier, isModifier := modifierKeyOf(key)
	return modifier.own, modifier.either, isModifier
}

// Flags answers AppKit's flags of modifiers, and false where AppKit has none
// for one of them, as for Num Lock.
func Flags(modifiers input.Modifiers) (appkit.ModifierFlags, bool) {
	var flags appkit.ModifierFlags
	for _, pair := range modifierFlags {
		if modifiers&pair.modifier != 0 {
			flags |= pair.flag
			modifiers &^= pair.modifier
		}
	}
	return flags, modifiers == 0
}

// Label answers p's label of key, as its input source answers it.
func Label(p *Plugin, key input.Key) rune { return appKitInput{plugin: p}.Label(key) }
