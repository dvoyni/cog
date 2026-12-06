//go:build amd64 || arm64

package platformnative

import "github.com/dvoyni/cog/plugins/input"

// win32Input is the plugin's input.KeyboardMouseSocket on Windows: it reports
// the keys, the focus, the layout's changes and the mouse the window system's
// Pump decoded (win32mouse_windows.go), and labels the keys by the thread's layout. Text input is its
// unbuiltInput's still, until it is built. input calls it on the main thread
// alone.
type win32Input struct {
	unbuiltInput
	// plugin holds what the input source shares with the window system.
	plugin *Plugin
}

// AppendChanges appends to changes the input changes the window system's
// Pump decoded since its last call, in the order Windows sent them, and
// answers it.
func (i win32Input) AppendChanges(changes []input.Change) []input.Change {
	state := &i.plugin.native
	changes = append(changes, state.inputChanges...)
	state.inputChanges = state.inputChanges[:0]
	state.inputCollected = true
	return changes
}

// Label answers the character the thread's layout types on key, a keyboard
// key, with no other key down, a dead key's own, or 0 for a key that types a
// control character or none, as Enter and F1, and for a key that is none of
// the keyboard's. The labels are read at the first call and at each change
// of the layout, not at each call.
func (i win32Input) Label(key input.Key) rune { return i.plugin.native.keyboard.label(key) }
