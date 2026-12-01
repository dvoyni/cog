package plugin

import (
	"unicode"

	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
)

// The IDs of the passwords screen's elements, the last the first of the keypad's ten digits.
const (
	passwordFieldID ElementID = iota + 1
	showButtonID
	pinFieldID
	lateFieldID
	editButtonID
	selectButtonID
	deleteButtonID
	digitButtonID
)

// pinLength is how many digits the passwords screen's PIN has.
const pinLength = 4

// passwordNames are the names of the passwords screen's elements.
var passwordNames = map[ElementID]string{
	passwordFieldID:   "the password",
	showButtonID:      "show",
	pinFieldID:        "the PIN",
	lateFieldID:       "the late one",
	editButtonID:      "edit",
	selectButtonID:    "select all",
	deleteButtonID:    "delete",
	digitButtonID:     "0",
	digitButtonID + 1: "1",
	digitButtonID + 2: "2",
	digitButtonID + 3: "3",
	digitButtonID + 4: "4",
	digitButtonID + 5: "5",
	digitButtonID + 6: "6",
	digitButtonID + 7: "7",
	digitButtonID + 8: "8",
	digitButtonID + 9: "9",
}

// passwordsState is what the player did on the passwords screen.
type passwordsState struct {
	log interactionLog
	// texts are the fields' texts, lateText what that of the late one will be in the next update,
	// and isShown whether the password is shown.
	texts    map[ElementID]string
	lateText string
	isShown  bool
	// clicked are what was clicked in this update, and isPINEntered whether the PIN was typed to its
	// end in it.
	clicked      []ElementID
	isPINEntered bool
	editedName   string
}

// makePasswordsState answers the state of the screen as it is first shown.
func makePasswordsState() passwordsState {
	return passwordsState{texts: map[ElementID]string{passwordFieldID: "open sésame"}}
}

// react keeps the fields' texts as they are edited, that of the late one an update late, and what
// was clicked.
func (s *passwordsState) react(interactions ui.Interactions[ElementID]) {
	s.log.note(interactions, false)
	s.clicked = s.clicked[:0]
	s.isPINEntered = false
	s.texts[lateFieldID] = s.lateText
	for _, interaction := range interactions.All() {
		switch {
		case interaction.Kind == ui.InteractionClick:
			s.clicked = append(s.clicked, interaction.ID)
		case interaction.Kind != ui.InteractionEdit:
		case interaction.ID == lateFieldID:
			s.lateText = interaction.Text
		default:
			s.texts[interaction.ID] = interaction.Text
			s.isPINEntered = interaction.ID == pinFieldID && len(interaction.Text) == pinLength
		}
	}
	if interactions.Clicked(showButtonID) {
		s.isShown = !s.isShown
	}
	s.editedName = "nothing"
	if id, ok := interactions.Editing(platform.Window{}); ok {
		s.editedName = passwordNames[id]
	}
}

// declarePasswords declares a password, hidden until it is shown, a PIN of four digits, which a
// keypad of the game's types into and the game ends the editing of once it is entered, and a field
// whose changes the game answers an update late. At the right is what the game was told last.
func declarePasswords(tree ui.Tree[ElementID], demo *demoState) {
	state := &demo.passwords
	driveTextFields(tree, state)
	password := declareFramedField(tree, passwordFieldID, ui.TextParams{Text: state.texts[passwordFieldID]}).StretchX(1).MaxLength(16)
	showText := "hide"
	if !state.isShown {
		password.Mask('•')
		showText = "show"
	}
	pin := declareFramedField(tree, pinFieldID, ui.TextParams{Text: state.texts[pinFieldID], Alignment: canvas.TextAlignCenter, Tracking: 0.5}).
		Mask('*').MaxLength(pinLength).AllowRunes(unicode.IsDigit)
	keypad := tree.Grid().Columns(5).GapX(8).GapY(8)
	for id := digitButtonID; id < digitButtonID+10; id++ {
		keypad.Children(declareKeypadButton(tree, id, passwordNames[id]))
	}
	fields := tree.Vertical(
		tree.Horizontal(password, declareKeypadButton(tree, showButtonID, showText).Width(80)).GapX(8),
		pin,
		keypad,
		tree.Horizontal(
			declareKeypadButton(tree, editButtonID, passwordNames[editButtonID]).StretchX(1),
			declareKeypadButton(tree, selectButtonID, passwordNames[selectButtonID]).StretchX(1),
			declareKeypadButton(tree, deleteButtonID, passwordNames[deleteButtonID]).StretchX(1),
		).GapX(8),
		tree.Label(ui.TextParams{Text: "answered an update late:"}),
		declareFramedField(tree, lateFieldID, ui.TextParams{Text: state.texts[lateFieldID]}),
		tree.Label(ui.TextParams{Text: "edited is " + state.editedName}),
	).Width(360).GapY(8).ChildrenAlignmentX(ui.AlignStretch)
	tree.Add(0, tree.Horizontal(fields, tree.Spacer(), state.log.declare(tree, passwordNames)).
		Fill().Padding(24).Visual(ui.Color(ui.ColorParams{Color: backgroundColor})))
}

// driveTextFields does in the PIN what was clicked, and ends its editing as it is entered.
func driveTextFields(tree ui.Tree[ElementID], state *passwordsState) {
	for _, id := range state.clicked {
		switch {
		case id == editButtonID:
			tree.StartEditing(pinFieldID)
		case id == selectButtonID:
			tree.StartEditing(pinFieldID)
			tree.SetSelection(pinFieldID, 0, len(state.texts[pinFieldID]))
		case id == deleteButtonID:
			tree.DeleteBackward(pinFieldID)
		case id >= digitButtonID:
			tree.InsertText(pinFieldID, passwordNames[id])
		}
	}
	if state.isPINEntered {
		tree.StopEditing()
	}
}

// declareKeypadButton declares the button with id that says text.
func declareKeypadButton(tree ui.Tree[ElementID], id ElementID, text string) ui.Element[ElementID] {
	return tree.Button(id, tree.Label(ui.TextParams{Text: text}).AlignX(ui.AlignCenter)).Height(40).Padding(8).
		Visual(ui.Color(ui.ColorParams{Color: blueColor})).
		StateParams(ui.VisualStateFlagHovered, ui.ColorParams{Color: focusedColor}).
		StateParams(ui.VisualStateFlagPressed, ui.ColorParams{Color: pressedColor})
}
