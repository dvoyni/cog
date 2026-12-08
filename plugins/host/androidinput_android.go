//go:build amd64 || arm64

package host

import (
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// androidInput is the plugin's input.KeyboardMouseSocket on Android: it
// reports the touch, the keys, the text typed, the focus and the layout's
// changes the window system's Pump decoded from the records of the input
// thread, inputthread_android.go, and of Java's main thread. input calls it
// on the main thread alone.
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

// Label answers the character key types, unshifted, in the character map of
// the last full physical keyboard a key was pressed on, or of Android's
// virtual keyboard before any, as the Pump decoded it last, or 0. Below API
// 33 it is the character of the key code of key's place in the US layout,
// so a key a layout moves by scan code, as German's Y, is labelled as on a
// US keyboard, a limit in host's design.
func (androidInput) Label(key input.Key) rune {
	if key >= input.KeyMouseLeft {
		return 0
	}
	return decodedActivity.labels[key]
}

// SetEdited has a key's press type text while edited is set: Android has
// one window.
func (androidInput) SetEdited(_ platform.Window, edited bool) { editedText.Store(edited) }

// SetEditedArea does nothing: Android shows no input method's candidates.
func (androidInput) SetEditedArea(platform.Window, platform.Rect, int) {}
