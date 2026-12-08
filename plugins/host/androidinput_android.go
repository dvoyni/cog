//go:build amd64 || arm64

package host

import (
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// androidInput is the plugin's input.KeyboardMouseSocket on Android: it
// reports the touch and the back key the window system's Pump decoded from
// the input thread's records, inputthread_android.go. input calls it on the
// main thread alone.
type androidInput struct {
	// plugin holds what the input source shares with the window system.
	plugin *Plugin
}

// AppendChanges appends to changes the input changes the window system's
// Pump decoded since its last call, in the order Android sent them, and
// answers it.
func (i androidInput) AppendChanges(changes []input.Change) []input.Change {
	state := &i.plugin.native
	changes = append(changes, state.inputChanges...)
	state.inputChanges = state.inputChanges[:0]
	state.inputCollected = true
	return changes
}

// Label answers 0: no key Android reports types a character.
func (androidInput) Label(input.Key) rune { return 0 }

// SetEdited does nothing: Android reports no typed text.
func (androidInput) SetEdited(platform.Window, bool) {}

// SetEditedArea does nothing: Android shows no input method's candidates.
func (androidInput) SetEditedArea(platform.Window, platform.Rect, int) {}
