package ui

// EditingAction is what a key of the keyboard does in a text field, beside the characters it
// types. A key that does anything types none.
//
// A move puts the caret elsewhere, and with InputEvent.IsShiftHeld has the selection reach there
// from where it was. One to the left or to the right goes through the text in its reading order,
// and so the other way where the paragraph of the caret's line reads right to left.
type EditingAction uint8

const (
	// EditingActionNone is nothing.
	EditingActionNone EditingAction = iota
	// EditingActionShortcut is nothing a field does, of a key that types nothing all the same, as
	// one held with a modifier for a shortcut of the game's does.
	EditingActionShortcut
	// EditingActionMoveLeft and EditingActionMoveRight move by a character, or with no Shift, from
	// a selection, to its end that way. EditingActionMoveWordLeft and EditingActionMoveWordRight
	// move by a word, as Interface.SetWordJumpToStart says, and EditingActionMoveLineLeft and
	// EditingActionMoveLineRight to the end of the line that way.
	EditingActionMoveLeft
	EditingActionMoveRight
	EditingActionMoveWordLeft
	EditingActionMoveWordRight
	EditingActionMoveLineLeft
	EditingActionMoveLineRight
	// EditingActionMoveUp and EditingActionMoveDown move to the line above and to the one below,
	// to the place nearest across to where the first of several such moves started. From the first
	// line and from the last they go where Interface.SetLineMoveToTextEnd says.
	EditingActionMoveUp
	EditingActionMoveDown
	// EditingActionMovePageUp and EditingActionMovePageDown move so by as many lines as show whole, and
	// by one at least, no further than the first line and the last. In a field that is not
	// Element.Multiline they do nothing.
	EditingActionMovePageUp
	EditingActionMovePageDown
	// EditingActionMoveToLineStart and EditingActionMoveToLineEnd move to where the line starts
	// and ends in its reading order, and EditingActionMoveToTextStart and
	// EditingActionMoveToTextEnd to where the text does.
	EditingActionMoveToLineStart
	EditingActionMoveToLineEnd
	EditingActionMoveToTextStart
	EditingActionMoveToTextEnd
	// EditingActionSelectAll selects the whole text, with the caret at its end.
	EditingActionSelectAll
	// EditingActionDeleteBackward removes the character before the caret, and
	// EditingActionDeleteForward the one after it, EditingActionDeleteWordBackward and
	// EditingActionDeleteWordForward what is up to where a move by a word goes, and
	// EditingActionDeleteToLineStart what is before the caret on its line. Where anything is
	// selected each removes that alone.
	EditingActionDeleteBackward
	EditingActionDeleteForward
	EditingActionDeleteWordBackward
	EditingActionDeleteWordForward
	EditingActionDeleteToLineStart
	// EditingActionEnter tells InteractionSubmit of the field, which ends editing it, or breaks the
	// line of one that is Element.Multiline, as Element.SubmitOnEnter says.
	EditingActionEnter
	// EditingActionCancel ends editing the field, as NavigationDismiss does.
	EditingActionCancel
)

// isMove is whether the action moves the caret, selecting all the text included.
func (action EditingAction) isMove() bool {
	return action >= EditingActionMoveLeft && action <= EditingActionSelectAll
}

// isMoveByPage is whether the action moves the caret by as many lines as show.
func (action EditingAction) isMoveByPage() bool {
	return action == EditingActionMovePageUp || action == EditingActionMovePageDown
}

// isDeletion is whether the action removes what is selected, or something beside the caret.
func (action EditingAction) isDeletion() bool {
	return action >= EditingActionDeleteBackward && action <= EditingActionDeleteToLineStart
}
