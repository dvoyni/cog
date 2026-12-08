//go:build !android && (amd64 || arm64)

package host

import (
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// waylandInput is the plugin's input.KeyboardMouseSocket on Wayland: it
// reports the keys, their repeats, the text they type or an input method
// commits, the keyboard's focus and the layout's changes, and the pointer's
// crossings, moves, buttons and scrolls, the window system's Pump decoded
// (waylandkeyboard_linux.go, waylandtext_linux.go,
// waylandpointer_linux.go), labels the keys by the compositor's keymap, and
// follows the text fields edited with IBus and the compositor's text input.
// input calls it on the main thread alone.
type waylandInput struct {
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

// SetEdited turns text input on in window while a text field is edited
// there, and off after: the keys pressed there type text, and IBus is
// told the focus while window has the keyboard's, found afresh as it gets
// it where no IME answered before, or, where none answers on the bus, the
// compositor's text input is enabled there once it enters window.
func (i waylandInput) SetEdited(window platform.Window, edited bool) {
	i.plugin.native.wayland.setEdited(window, edited)
}

// SetEditedArea gives IBus, or the compositor's text input, the field
// edited in window from its cursor to its right edge, in window space grown
// to whole points, for an input method's candidates to sit beside.
func (i waylandInput) SetEditedArea(window platform.Window, area platform.Rect, cursor int) {
	i.plugin.native.wayland.setEditedArea(window, area, cursor)
}
