//go:build amd64 || arm64

package platformnative

import "github.com/dvoyni/cog/plugins/input"

// win32Input is the plugin's input.KeyboardMouseSocket on Windows. It reports
// what the window system's Pump decoded for it, a locked cursor's motion
// alone yet: its other methods are its unbuiltInput's, until Windows's input
// is built.
type win32Input struct {
	unbuiltInput
	// plugin holds what the input source shares with the window system.
	plugin *Plugin
}

// AppendChanges appends to changes what the window system's Pumps decoded
// for the input source since its last call, in the order Windows sent it,
// and answers it.
func (source win32Input) AppendChanges(changes []input.Change) []input.Change {
	state := &source.plugin.native
	changes = append(changes, state.inputChanges...)
	state.inputChanges = state.inputChanges[:0]
	return changes
}
