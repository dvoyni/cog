package ui

import "time"

// textFieldEdit is the editing of one text field, of which each window has one at most.
type textFieldEdit[I, W comparable] struct {
	// followedElement is the field.
	followedElement[I]
	window W
	// text is the field's, as the update's input has changed it, and caret where in it the
	// caret is, in bytes, which may be past the end of a text the caller has made shorter,
	// until the text reaches it.
	text  string
	caret int
	// scroll is how far the text was moved to the left as it was last laid out, in units.
	scroll float32
	// activeTime is when the caret was last made to show, as the Interface counts time.
	activeTime time.Duration
}

// follow takes what trees, just laid out, make of the field, its text included. It stays as it
// was where they have none.
func (edit *textFieldEdit[I, W]) follow[M, D, T any](trees PlacedTrees[I, W, M, D, T]) {
	placed, declared := trees.findTextField(edit.window, edit.id)
	if declared == nil {
		return
	}
	edit.followedElement = makeFollowedElement(placed, declared)
	edit.text = declared.textField.text.findText()
	edit.scroll = declared.textField.edit.Or(InspectedEdit{}).Scroll
}

// replace puts inserted in place of the edit's text from from to to, and the caret behind it.
func (edit *textFieldEdit[I, W]) replace(from, to int, inserted string) {
	edit.text = edit.text[:from] + inserted + edit.text[to:]
	edit.caret = from + len(inserted)
}
