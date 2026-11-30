package input

import "github.com/dvoyni/cog/plugins/platform"

// editedTextFields is the resource EditedTextFields's value: the reads alone,
// which editedTextFieldsWriter adds the write to.
type editedTextFields struct{ windowSet }

// IsEdited answers whether a text field is being edited in window.
func (f *editedTextFields) IsEdited(window platform.Window) bool { return f.contains(window) }
