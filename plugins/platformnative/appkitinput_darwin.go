//go:build amd64 || arm64

package platformnative

import "github.com/dvoyni/cog/plugins/input"

// appKitInput is the plugin's input.KeyboardMouseSocket on macOS. It reports
// the keys, the mouse, the text committed and the layout's changes the
// window system's pump reads, labels the keys by the layout, and turns the
// text input system on in a window while a text field is edited there.
type appKitInput struct {
	// plugin holds what the input source shares with the window system.
	plugin *Plugin
}

// AppendChanges appends to changes what the window system's pump read since
// its last call, in the order it read it, and answers it. What the pump read
// before its first call is not kept.
func (s appKitInput) AppendChanges(changes []input.Change) []input.Change {
	state := &s.plugin.native
	changes = append(changes, state.inputChanges...)
	state.inputChanges, state.inputCollected = state.inputChanges[:0], true
	return changes
}

// Label answers the character the current keyboard layout types on key,
// unshifted, as the pump last read it: at start, and again as the layout's
// notification arrives. A key whose character no layout decides, as Enter
// and F1, has none.
func (s appKitInput) Label(key input.Key) rune {
	labels := &s.plugin.native.labels
	if int(key) >= len(labels) {
		return 0
	}
	return labels[key]
}
