package ui

// EditingAction is what a key of the keyboard does in a text field, beside the characters it
// types.
type EditingAction uint8

const (
	// EditingActionNone is nothing.
	EditingActionNone EditingAction = iota
	// EditingActionDeleteBackward removes the character before the caret, and
	// EditingActionDeleteForward the one after it.
	EditingActionDeleteBackward
	EditingActionDeleteForward
	// EditingActionEnter tells InteractionSubmit of the field, which ends editing it.
	EditingActionEnter
)
