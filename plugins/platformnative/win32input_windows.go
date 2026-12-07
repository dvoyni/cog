//go:build amd64 || arm64

package platformnative

import (
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
)

// win32Input is the plugin's input.KeyboardMouseSocket on Windows: it reports
// the keys, the focus, the layout's changes, the mouse and the text the
// window system's Pump decoded (win32mouse_windows.go,
// win32textinput_windows.go), labels the keys by the thread's layout, and
// turns a window's text input and its input method on while a text field is
// edited there. input calls it on the main thread alone.
type win32Input struct {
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

// SetEdited turns window's text input on as a text field starts being
// edited there, associating the window with its thread's input context, so
// that an input method takes its keys and commits text, and off as editing
// stops, cancelling what the input method composes and associating the
// window with none, so that no input method takes a key typed meanwhile.
// Either way it drops a dead key typed and awaiting its character, as SDL
// does. A window not open, as one closed while edited, is left alone.
func (i win32Input) SetEdited(window platform.Window, edited bool) {
	state := &i.plugin.native
	index := state.find(window)
	if index < 0 {
		return
	}
	opened := &state.windows[index]
	opened.textInput = textInput{on: edited}
	win32.ResetDeadKey()
	if edited {
		win32.EnableInputMethod(opened.handle)
	} else {
		win32.DisableInputMethod(opened.handle)
	}
}

// SetEditedArea sets where the text field edited in window lies, area in
// window space with its cursor's offset, and has the input method compose
// over it and show its candidates beside it, at the window's scale as last
// reported, and again as the window gains the focus and as its DPI
// changes. A window not open, or with no field edited, is left alone.
func (i win32Input) SetEditedArea(window platform.Window, area platform.Rect, cursor int) {
	state := &i.plugin.native
	index := state.find(window)
	if index < 0 || !state.windows[index].textInput.on {
		return
	}
	opened := &state.windows[index]
	opened.textInput = textInput{on: true, area: area, cursor: cursor, placed: true}
	opened.textInput.place(opened.handle, opened.reported.sizes.scale)
}
