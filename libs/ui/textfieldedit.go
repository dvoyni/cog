package ui

import "time"

// textFieldEdit is the editing of one text field, of which each window has one at most, or what is
// left of it once the field is not edited, by which the caller may change its text.
type textFieldEdit[I, W comparable] struct {
	// followedElement is the field.
	followedElement[I]
	window W
	// text is the field's, as the update's input has changed it, and selection what is selected
	// in it, which may reach past the end of a text the caller has made shorter, until the text
	// reaches it.
	text      string
	selection textSelection
	// isCaretAtEnd is whether the field was never edited, nor its selection set, so that its caret is
	// at the end of whatever its text is, and this is kept for one ApplyInput alone.
	isCaretAtEnd bool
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

// makeTextFieldEdit answers the edit of the text field with id in window, which trees have and which
// was never edited.
func makeTextFieldEdit[I, W comparable, M, D, T any](
	trees PlacedTrees[I, W, M, D, T], window W, id I,
) textFieldEdit[I, W] {
	edit := textFieldEdit[I, W]{window: window, isCaretAtEnd: true}
	edit.id = id
	edit.follow(trees)
	edit.selection = makeCaretSelection(len(edit.text))
	return edit
}

// follow takes what trees, just laid out, make of the field, its text included, and answers whether
// they have it. It stays as it was where they do not.
func (edit *textFieldEdit[I, W]) follow[M, D, T any](trees PlacedTrees[I, W, M, D, T]) bool {
	placed, declared := trees.findTextField(edit.window, edit.id)
	if declared == nil {
		return false
	}
	edit.followedElement = makeFollowedElement(placed, declared)
	edit.text = declared.textField.text.findText()
	shown := declared.textField.edit.Or(InspectedEdit{})
	edit.scroll = shown.Scroll
	edit.shownCaret = shown.CaretOffset
	edit.isCaretMoved = false
	return true
}

// showCaret has the caret show, and in view, as the player moves it at time, as the Interface
// counts that.
func (edit *textFieldEdit[I, W]) showCaret(time time.Duration) {
	edit.activeTime = time
	edit.isCaretMoved = true
}
