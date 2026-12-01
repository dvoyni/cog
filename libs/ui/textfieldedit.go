package ui

import "time"

// textFieldEdit is the editing of one text field, of which each window has one at most.
type textFieldEdit[I, W comparable] struct {
	// followedElement is the field.
	followedElement[I]
	window W
	// text is the field's, as the update's input has changed it, and selection what is selected
	// in it, which may reach past the end of a text the caller has made shorter, until the text
	// reaches it.
	text      string
	selection textSelection
	// scroll is how far the text was moved to the left as it was last laid out, in units.
	scroll float32
	// shownCaret is where the caret was shown as the field was last laid out, and isCaretMoved
	// whether the player moved it, or typed at it, in this update.
	shownCaret   int
	isCaretMoved bool
	// drag is the left button's press on the field.
	drag textDrag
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
	shown := declared.textField.edit.Or(InspectedEdit{})
	edit.scroll = shown.Scroll
	edit.shownCaret = shown.CaretOffset
	edit.isCaretMoved = false
}

// showCaret has the caret show, and in view, as the player moves it at time, as the Interface
// counts that.
func (edit *textFieldEdit[I, W]) showCaret(time time.Duration) {
	edit.activeTime = time
	edit.isCaretMoved = true
}

// replace puts inserted in place of the edit's text from from to to, and the caret behind it,
// with nothing selected, which ends its drag.
func (edit *textFieldEdit[I, W]) replace(from, to int, inserted string) {
	edit.text = edit.text[:from] + inserted + edit.text[to:]
	edit.selection = makeCaretSelection(from + len(inserted))
	edit.drag = textDrag{}
}
