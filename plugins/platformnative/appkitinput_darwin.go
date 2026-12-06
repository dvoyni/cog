//go:build amd64 || arm64

package platformnative

import "github.com/dvoyni/cog/plugins/input"

// appKitInput is the plugin's input.KeyboardMouseSocket on macOS. It reports
// the mouse the window system's pump reads; the methods of the socket it has
// yet to implement are its unbuiltInput's.
type appKitInput struct {
	unbuiltInput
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
