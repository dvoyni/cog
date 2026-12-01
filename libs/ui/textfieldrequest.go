package ui

// textFieldRequestKind is what is asked of a text field.
type textFieldRequestKind uint8

const (
	textFieldRequestStartEditing textFieldRequestKind = iota
	textFieldRequestStopEditing
	textFieldRequestSetSelection
	textFieldRequestEdit
)

// textFieldRequest is what one call of a Tree asks of a text field.
type textFieldRequest[I comparable] struct {
	kind textFieldRequestKind
	// id is the field's, but for textFieldRequestStopEditing, which names none.
	id I
	// selection is what textFieldRequestSetSelection selects.
	selection textSelection
	// action is the deletion textFieldRequestEdit does, EditingActionNone where it inserts text.
	action EditingAction
	text   string
}
