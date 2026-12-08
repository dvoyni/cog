//go:build !android && (amd64 || arm64)

package host

import (
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// x11Input is the plugin's input.KeyboardMouseSocket on X11: it reports the
// keys, the text they type or IBus commits, the focus, the layout's changes
// and the pointer's crossings, moves, buttons and scrolls the window
// system's Pump decoded (x11keys_linux.go, x11text_linux.go,
// x11pointer_linux.go), labels the keys by the server's keymap in the group
// in force, and follows the text fields edited with IBus.
type x11Input struct {
	// plugin holds what the input source shares with the window system.
	plugin *Plugin
}

// AppendChanges appends to changes the input changes the window system's
// Pump decoded since its last call, in the order the server sent them, and
// answers it.
func (i x11Input) AppendChanges(changes []input.Change) []input.Change {
	connection := &i.plugin.native.x11
	changes = append(changes, connection.inputChanges...)
	connection.inputChanges = connection.inputChanges[:0]
	connection.inputCollected = true
	return changes
}

// Label answers the character the first level of key, a keyboard key, types
// in the group in force, or 0 for a key that types a control character or
// none, as Enter and F1, and for a key that is none of the keyboard's. The
// labels are read as the plugin starts and at each change of the keymap or
// the group, not at each call, and are none where the server has no XKB.
func (i x11Input) Label(key input.Key) rune {
	if key >= input.KeyMouseLeft {
		return 0
	}
	return i.plugin.native.x11.keyboard.labels[key]
}

// SetEdited turns text input on in window while a text field is edited
// there, and off after: the keys pressed there type text, and IBus is told
// the focus while window has the keyboard's, found afresh as it gets it
// where no IME answered before.
func (i x11Input) SetEdited(window platform.Window, edited bool) {
	i.plugin.native.x11.setEdited(window, edited)
}

// SetEditedArea gives IBus the field edited in window from its cursor to
// its right edge, in root coordinates, for an input method's candidates to
// sit beside.
func (i x11Input) SetEditedArea(window platform.Window, area platform.Rect, cursor int) {
	i.plugin.native.x11.setEditedArea(window, area, cursor)
}
