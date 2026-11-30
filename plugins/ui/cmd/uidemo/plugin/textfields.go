package plugin

import (
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
)

// The IDs of the text fields screen's elements.
const (
	nameFieldID ElementID = iota + 1
	chatFieldID
	centeredFieldID
	caretFieldID
	disabledFieldID
	fieldsButtonID
)

// textFieldNames are the names of the text fields screen's elements.
var textFieldNames = map[ElementID]string{
	nameFieldID:     "the name",
	chatFieldID:     "the chat",
	centeredFieldID: "the centred one",
	caretFieldID:    "the one with a caret",
	disabledFieldID: "the disabled one",
	fieldsButtonID:  "the button",
}

// maximumSaidCount is how many lines of chat the text fields screen keeps.
const maximumSaidCount = 6

// textFieldsState is what the player did on the text fields screen.
type textFieldsState struct {
	log interactionLog
	// texts are the fields' texts, and said the chat's lines.
	texts map[ElementID]string
	said  []string
	// editedName is the name of what is edited, and focusedName of what has focus.
	editedName  string
	focusedName string
}

// makeTextFieldsState answers the state of the screen as it is first shown.
func makeTextFieldsState() textFieldsState {
	return textFieldsState{texts: map[ElementID]string{
		nameFieldID:     "Zoë",
		centeredFieldID: "in the middle",
		caretFieldID:    "a text a good deal longer than the field it is shown in",
		disabledFieldID: "not to be edited",
	}}
}

// react keeps the fields' texts as the player edits them, and what the player did.
func (s *textFieldsState) react(interactions ui.Interactions[ElementID]) {
	s.log.note(interactions, false)
	for _, interaction := range interactions.All() {
		switch {
		case interaction.Kind == ui.InteractionEdit:
			s.texts[interaction.ID] = interaction.Text
		case interaction.Kind == ui.InteractionSubmit && interaction.ID == chatFieldID && s.texts[chatFieldID] != "":
			s.said = append(s.said, s.texts[chatFieldID])
			s.said = s.said[max(len(s.said)-maximumSaidCount, 0):]
			s.texts[chatFieldID] = ""
		}
	}
	s.editedName = "nothing"
	if id, ok := interactions.Editing(platform.Window{}); ok {
		s.editedName = textFieldNames[id]
	}
	s.focusedName = "nothing"
	if id, ok := interactions.Focused(platform.Window{}); ok {
		s.focusedName = textFieldNames[id]
	}
}

// declareTextFields declares a screen of text fields, one of them a chat's with a placeholder,
// whose lines are over it when they are submitted, one centred, one with a caret of its own and
// one disabled, and a button. Lines under them say what is edited and what has focus, and at the
// right is what the game was told last.
func declareTextFields(tree ui.Tree[ElementID], demo *demoState) {
	state := &demo.textFields
	chat := declareTextField(tree, state, chatFieldID, ui.TextParams{})
	if state.texts[chatFieldID] == "" {
		chat.Children(tree.Label(ui.TextParams{Text: "say something", Color: disabledColor}).IgnoreHitTest())
	}
	said := tree.Vertical().Height(120).ChildrenAlignmentY(ui.AlignEnd)
	for _, line := range state.said {
		said.Children(tree.Label(ui.TextParams{Text: line}))
	}
	caret, caretParams := ui.Color(ui.ColorParams{Color: greenColor})
	fields := tree.Vertical(
		tree.Horizontal(
			tree.Label(ui.TextParams{Text: "Name:"}),
			declareTextField(tree, state, nameFieldID, ui.TextParams{}).StretchX(1),
		).GapX(8).ChildrenAlignmentY(ui.AlignBaseline),
		said,
		chat,
		declareTextField(tree, state, centeredFieldID, ui.TextParams{Alignment: canvas.TextAlignCenter}),
		declareTextField(tree, state, caretFieldID, ui.TextParams{Profile: canvas.Outline(2, backgroundColor)}).Caret(4, caret, caretParams),
		declareTextField(tree, state, disabledFieldID, ui.TextParams{}).State(ui.VisualStateFlagDisabled, 0),
		tree.Button(fieldsButtonID, tree.Label(ui.TextParams{Text: "a button"})).Height(40).Padding(8).
			Visual(ui.Color(ui.ColorParams{Color: blueColor})).
			StateParams(ui.VisualStateFlagFocused, ui.ColorParams{Color: focusedColor}).
			StateParams(ui.VisualStateFlagPressed, ui.ColorParams{Color: pressedColor}),
		tree.Label(ui.TextParams{Text: "edited is " + state.editedName}),
		tree.Label(ui.TextParams{Text: "focus is on " + state.focusedName}),
	).Width(360).GapY(8).ChildrenAlignmentX(ui.AlignStretch)
	tree.Add(0, tree.Horizontal(fields, tree.Spacer(), state.log.declare(tree, textFieldNames)).
		Fill().Padding(24).Visual(ui.Color(ui.ColorParams{Color: backgroundColor})))
}

// declareTextField declares the field with id, its text looking as params have it.
func declareTextField(tree ui.Tree[ElementID], state *textFieldsState, id ElementID, params ui.TextParams) ui.Element[ElementID] {
	params.Text = state.texts[id]
	dimmed := params
	dimmed.Color = disabledColor
	return tree.TextField(id, params).Padding(6, 10).
		TextStateParams(ui.VisualStateFlagDisabled, dimmed).
		Visual(ui.Color(ui.ColorParams{Color: frameColor})).
		StateParams(ui.VisualStateFlagFocused, ui.ColorParams{Color: focusedColor}).
		StateParams(ui.VisualStateFlagHovered, ui.ColorParams{Color: blueColor}).
		StateParams(ui.VisualStateFlagEditing, ui.ColorParams{Color: pressedColor})
}
