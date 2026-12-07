//go:build amd64 || arm64

package platformnative

import "github.com/dvoyni/cog/plugins/input"

// x11Input is the plugin's input.KeyboardMouseSocket on X11: it reports the
// keys, the layout's changes and the pointer's crossings, moves, buttons and
// scrolls the window system's Pump decoded (x11keys_linux.go,
// x11pointer_linux.go), and labels the keys by the server's keymap in the
// group in force. The focus and text are its unbuiltInput's, until X11's
// are built.
type x11Input struct {
	unbuiltInput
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
