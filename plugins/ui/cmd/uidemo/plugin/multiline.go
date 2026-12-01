package plugin

import (
	"fmt"
	"strings"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
)

// The IDs of the multi-line fields screen's elements.
const (
	notesFieldID ElementID = iota + 1
	messageFieldID
	poemFieldID
	multilineButtonID
)

// multilineNames are the names of the multi-line fields screen's elements.
var multilineNames = map[ElementID]string{
	notesFieldID:      "the notes",
	messageFieldID:    "the message",
	poemFieldID:       "the poem",
	multilineButtonID: "the button",
}

// maximumMessageCount is how many messages the multi-line fields screen keeps.
const maximumMessageCount = 2

// multilineState is what the player did on the multi-line fields screen.
type multilineState struct {
	log interactionLog
	// texts are the fields' texts, and messages those submitted.
	texts    map[ElementID]string
	messages []string
	// editedName is the name of what is edited and focusedName that of what has focus, and
	// notesPosition is where the notes are scrolled to.
	editedName    string
	focusedName   string
	notesPosition m.Vec2
}

// makeMultilineState answers the state of the screen as it is first shown.
func makeMultilineState() multilineState {
	return multilineState{texts: map[ElementID]string{
		notesFieldID: "The notes wrap at the side of their field, which grows with their lines.\nEnter breaks one.",
		poemFieldID:  "A short line\nand one after it",
	}}
}

// react keeps the fields' texts as the player edits them, and what the player did.
func (s *multilineState) react(interactions ui.Interactions[ElementID]) {
	s.log.note(interactions, false)
	for _, interaction := range interactions.All() {
		switch {
		case interaction.Kind == ui.InteractionEdit:
			s.texts[interaction.ID] = interaction.Text
		case interaction.Kind == ui.InteractionSubmit && s.texts[interaction.ID] != "":
			s.messages = append(s.messages, s.texts[interaction.ID])
			s.messages = s.messages[max(len(s.messages)-maximumMessageCount, 0):]
			s.texts[interaction.ID] = ""
		}
	}
	s.editedName = "nothing"
	if id, ok := interactions.Editing(platform.Window{}); ok {
		s.editedName = multilineNames[id]
	}
	s.focusedName = "nothing"
	if id, ok := interactions.Focused(platform.Window{}); ok {
		s.focusedName = multilineNames[id]
	}
	s.notesPosition, _, _ = interactions.ScrollPosition(notesFieldID)
}

// declareMultiline declares a screen of multi-line text fields: notes that grow up to a height and
// then scroll, with a scrollbar, a message that Enter submits, whose messages are over it, and a
// poem, centred in a field higher than it; and a button. Lines under them say what is edited, what
// has focus and where the notes are scrolled to, and at the right is what the game was told last.
func declareMultiline(tree ui.Tree[ElementID], demo *demoState) {
	state := &demo.multiline
	notes := declareMultilineField(tree, state, notesFieldID, ui.TextParams{}).PaddingRight(gutterThickness+8).MaxHeight(140).
		ScrollbarY(
			declarePanel(tree, trackColor).Width(gutterThickness).Padding(4).Cursor(ui.CursorShapeDefault),
			declareThumb(tree),
		)
	message := declareMultilineField(tree, state, messageFieldID, ui.TextParams{}).SubmitOnEnter().MaxHeight(70)
	if state.texts[messageFieldID] == "" {
		message.Children(tree.Label(ui.TextParams{Text: "write a message", Color: disabledColor}).IgnoreHitTest())
	}
	messages := tree.Vertical().Height(110).GapY(6).ChildrenAlignmentY(ui.AlignEnd)
	for _, text := range state.messages {
		messages.Children(tree.Label(ui.TextParams{Text: text, WordWrapping: true}))
	}
	fields := tree.Vertical(
		notes,
		messages,
		message,
		declareMultilineField(tree, state, poemFieldID, ui.TextParams{Alignment: canvas.TextAlignCenter}).Height(80),
		tree.Button(multilineButtonID, tree.Label(ui.TextParams{Text: "a button"})).Height(40).Padding(8).
			Visual(ui.Color(ui.ColorParams{Color: blueColor})).
			StateParams(ui.VisualStateFlagFocused, ui.ColorParams{Color: focusedColor}).
			StateParams(ui.VisualStateFlagPressed, ui.ColorParams{Color: pressedColor}),
		tree.Label(ui.TextParams{Text: "edited is " + state.editedName}),
		tree.Label(ui.TextParams{Text: "focus is on " + state.focusedName}),
		tree.Label(ui.TextParams{Text: fmt.Sprintf("the notes are %d lines, at %.0f",
			strings.Count(state.texts[notesFieldID], "\n")+1, state.notesPosition.Y)}),
	).Width(360).GapY(8).ChildrenAlignmentX(ui.AlignStretch)
	tree.Add(0, tree.Horizontal(fields, tree.Spacer(), state.log.declare(tree, multilineNames)).
		Fill().Padding(24).Visual(ui.Color(ui.ColorParams{Color: backgroundColor})))
}

// declareMultilineField declares the field with id, its text looking as params have it.
func declareMultilineField(tree ui.Tree[ElementID], state *multilineState, id ElementID, params ui.TextParams) ui.Element[ElementID] {
	params.Text = state.texts[id]
	return tree.TextField(id, params).Multiline().Padding(6, 10).
		Visual(ui.Color(ui.ColorParams{Color: frameColor})).
		StateParams(ui.VisualStateFlagFocused, ui.ColorParams{Color: focusedColor}).
		StateParams(ui.VisualStateFlagHovered, ui.ColorParams{Color: blueColor}).
		StateParams(ui.VisualStateFlagEditing, ui.ColorParams{Color: pressedColor})
}
