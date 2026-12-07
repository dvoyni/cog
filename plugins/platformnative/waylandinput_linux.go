//go:build amd64 || arm64

package platformnative

import "github.com/dvoyni/cog/plugins/input"

// waylandInput is the plugin's input.KeyboardMouseSocket on Wayland: it
// reports the keys, their repeats, the keyboard's focus and the layout's
// changes, and the pointer's crossings, moves, buttons and scrolls, the
// window system's Pump decoded (waylandkeyboard_linux.go,
// waylandpointer_linux.go), and labels the keys by the compositor's keymap.
// Text input is its unbuiltInput's still, until it is built. input calls it
// on the main thread alone.
type waylandInput struct {
	unbuiltInput
	// plugin holds what the input source shares with the window system.
	plugin *Plugin
}

// AppendChanges appends to changes the input changes the window system's
// Pump decoded since its last call, in the order the compositor sent them,
// and answers it. Until its first call, nothing is kept.
func (i waylandInput) AppendChanges(changes []input.Change) []input.Change {
	return i.plugin.native.wayland.keyboard.appendChanges(changes)
}

// Label answers the character the compositor's keymap prints on key, a
// keyboard key, in the layout in force, unshifted, or 0 for a key that
// prints a control character or none, as Enter and F1, for a key that is
// none of the keyboard's, and for every key before a keymap came, as where
// the compositor offers no keyboard.
func (i waylandInput) Label(key input.Key) rune { return i.plugin.native.wayland.keyboard.label(key) }
