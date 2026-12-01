package input

import (
	"slices"

	"github.com/dvoyni/cog/plugins/platform"
)

// editedTextFields is the resource EditedTextFields's value: the reads alone,
// which editedTextFieldsWriter adds the writes to.
type editedTextFields struct {
	// windows holds each window a text field is edited in once.
	windows []editedWindow
}

// IsEdited answers whether a text field is being edited in window.
func (f *editedTextFields) IsEdited(window platform.Window) bool { return f.find(window) != nil }

// find answers window's, which is valid until windows changes, and nil where no
// text field is edited in it.
func (f *editedTextFields) find(window platform.Window) *editedWindow {
	index := slices.IndexFunc(f.windows, func(edited editedWindow) bool { return edited.window == window })
	if index < 0 {
		return nil
	}
	return &f.windows[index]
}

// forgetGone takes out each window that manager's window state, whose windows
// are known, does not know and its window request does not hold: it has closed.
func (f *editedTextFields) forgetGone(manager *platform.WindowManager, known []platform.Window) {
	f.windows = slices.DeleteFunc(f.windows, func(edited editedWindow) bool {
		_, requested := manager.Entry(edited.window)
		return !requested && !slices.Contains(known, edited.window)
	})
}
