package plugin

import (
	"fmt"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
)

// The IDs of the dialogs screen's elements.
const (
	countButtonID ElementID = iota + 1
	optionsButtonID
	messageButtonID
	optionsDialogID
	optionButtonID
	resetButtonID
	closeButtonID
	resetDialogID
	yesButtonID
	noButtonID
	messageDialogID
)

// dialogNames are the names of the dialogs screen's elements.
var dialogNames = map[ElementID]string{
	countButtonID:   "count",
	optionsButtonID: "options",
	messageButtonID: "message",
	optionsDialogID: "the options",
	optionButtonID:  "count two",
	resetButtonID:   "reset",
	closeButtonID:   "close",
	resetDialogID:   "the question",
	yesButtonID:     "yes",
	noButtonID:      "no",
	messageDialogID: "the message",
}

// dialogsState is what the player did on the dialogs screen.
type dialogsState struct {
	log interactionLog
	// hasFocus is whether anything has focus, and focusedName its name.
	hasFocus    bool
	focusedName string
	count       int
	// isOpen is whether each dialog is open, indexed by its ID.
	isOpen [messageDialogID + 1]bool
}

// react notes what the player did, and opens and closes the dialogs by it.
func (s *dialogsState) react(interactions ui.Interactions[ElementID]) {
	s.log.note(interactions, false)
	id, hasFocus := interactions.Focused(platform.Window{})
	s.hasFocus = hasFocus
	s.focusedName = "nothing"
	if hasFocus {
		s.focusedName = dialogNames[id]
	}
	for _, interaction := range interactions.All() {
		switch {
		case interaction.Kind == ui.InteractionDismiss:
			s.isOpen[interaction.ID] = false
		case interaction.Kind == ui.InteractionClick && interaction.Button == ui.ButtonLeft:
			s.click(interaction.ID)
		}
	}
}

// declareDialogs declares a screen of a menu that has focus from the start, over which its
// buttons open a dialog that opens another, and a message with nothing to focus. At the right
// is what the game was told last.
func declareDialogs(tree ui.Tree[ElementID], demo *demoState) {
	state := &demo.dialogs
	if !state.hasFocus {
		tree.Focus(countButtonID)
	}
	menu := tree.Vertical(
		declareDialogButton(tree, countButtonID),
		declareDialogButton(tree, optionsButtonID),
		declareDialogButton(tree, messageButtonID),
		tree.Label(ui.TextParams{Text: fmt.Sprintf("counted: %d", state.count)}),
		tree.Label(ui.TextParams{Text: "focus is on " + state.focusedName}),
	).Width(260).GapY(8).ChildrenAlignmentX(ui.AlignStretch)
	tree.Add(0, tree.Horizontal(menu, tree.Spacer(), state.log.declare(tree, dialogNames)).
		Fill().Padding(24).Visual(ui.Color(ui.ColorParams{Color: backgroundColor})))
	if state.isOpen[optionsDialogID] {
		tree.Add(1, declareDialog(tree, optionsDialogID,
			declareDialogButton(tree, optionButtonID),
			declareDialogButton(tree, resetButtonID),
			declareDialogButton(tree, closeButtonID).FocusFirst(),
		).Left(120).Top(240))
	}
	if state.isOpen[resetDialogID] {
		tree.Add(2, declareDialog(tree, resetDialogID,
			tree.Label(ui.TextParams{Text: "reset the count?"}),
			declareDialogButton(tree, yesButtonID),
			declareDialogButton(tree, noButtonID),
		).Left(240).Top(320))
	}
	if state.isOpen[messageDialogID] {
		tree.Add(1, declareDialog(tree, messageDialogID,
			tree.Label(ui.TextParams{Text: "cancel dismisses this"}),
		).Left(120).Top(240))
	}
}

// declareDialog declares the dialog with id, with children under each other. It looks focused
// where it counts as that itself, as what is inside it then does.
func declareDialog(tree ui.Tree[ElementID], id ElementID, children ...ui.Element[ElementID]) ui.Element[ElementID] {
	return tree.Vertical(children...).ID(id).KeepFocusInside().
		Width(220).Padding(16).GapY(8).ChildrenAlignmentX(ui.AlignStretch).
		Visual(ui.Color(ui.ColorParams{Color: frameColor})).
		StateParams(ui.VisualStateFlagFocused, ui.ColorParams{Color: focusedColor})
}

// declareDialogButton declares the button with id of the menu or a dialog.
func declareDialogButton(tree ui.Tree[ElementID], id ElementID) ui.Element[ElementID] {
	return tree.Button(id, tree.Label(ui.TextParams{Text: dialogNames[id]})).Height(40).Padding(8).
		Visual(ui.Color(ui.ColorParams{Color: blueColor})).
		StateParams(ui.VisualStateFlagFocused, ui.ColorParams{Color: focusedColor}).
		StateParams(ui.VisualStateFlagPressed, ui.ColorParams{Color: pressedColor})
}

// click does what the button with id is for.
func (s *dialogsState) click(id ElementID) {
	switch id {
	case countButtonID:
		s.count++
	case optionButtonID:
		s.count += 2
	case optionsButtonID:
		s.isOpen[optionsDialogID] = true
	case messageButtonID:
		s.isOpen[messageDialogID] = true
	case resetButtonID:
		s.isOpen[resetDialogID] = true
	case closeButtonID:
		s.isOpen[optionsDialogID] = false
	case yesButtonID:
		s.count = 0
		s.isOpen[resetDialogID] = false
	case noButtonID:
		s.isOpen[resetDialogID] = false
	}
}
