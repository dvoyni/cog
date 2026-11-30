package plugin

import (
	"fmt"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/ui"
)

// The IDs of the buttons screen's elements.
const (
	plainButtonID ElementID = iota + 1
	disabledButtonID
	coveredButtonID
	uncoveredButtonID
	cutButtonID
	buttonCount = iota
)

// buttonNames are the names of the buttons screen's elements.
var buttonNames = map[ElementID]string{
	plainButtonID:     "plain",
	disabledButtonID:  "disabled",
	coveredButtonID:   "covered",
	uncoveredButtonID: "under a film",
	cutButtonID:       "cut",
}

// pressedColor is a button's while it is held.
var pressedColor = m.NewColorSrgb8(48, 84, 156, 255)

// buttonsState is what the player did on the buttons screen.
type buttonsState struct {
	// clickCounts are how often each button was clicked, by the left button.
	clickCounts [buttonCount]int
	log         interactionLog
}

// react notes what the player did.
func (s *buttonsState) react(interactions ui.Interactions[ElementID]) {
	for _, interaction := range interactions.All() {
		if interaction.Kind == ui.InteractionClick && interaction.Button == ui.ButtonLeft {
			s.clickCounts[interaction.ID-plainButtonID]++
		}
	}
	s.log.note(interactions, false)
}

// declareButtons declares a screen of buttons at the left, each counting its clicks, and at
// the right what the game was told last and whether the interface has the pointer. Nothing
// is under the pointer in the middle, the containers around it ignoring hit tests.
func declareButtons(tree ui.Tree[ElementID], demo *demoState) {
	state := &demo.buttons
	buttons := tree.Vertical(
		declareCountingButton(tree, state, plainButtonID),
		declareCountingButton(tree, state, disabledButtonID).State(ui.VisualStateFlagDisabled, 0),
		// A panel with no ID keeps the pointer from what it covers, and one that ignores
		// hit tests does not.
		tree.Overlay(
			declareCountingButton(tree, state, coveredButtonID),
			declarePanel(tree, redColor).Width(60).Right(0).Top(0).Bottom(0),
		).ChildrenAlignmentX(ui.AlignStretch),
		tree.Overlay(
			declareCountingButton(tree, state, uncoveredButtonID),
			declarePanel(tree, greenColor).Width(60).Right(0).Top(0).Bottom(0).IgnoreHitTest(),
		).ChildrenAlignmentX(ui.AlignStretch),
		tree.Overlay(
			declareCountingButton(tree, state, cutButtonID).Left(120).Width(200).ShrinkX(0),
		).Width(220).Height(48).AlignX(ui.AlignStart),
	).Width(340).Padding(8).GapY(8).ChildrenAlignmentX(ui.AlignStretch).Visual(ui.Color(ui.ColorParams{Color: frameColor}))
	tree.Add(0, declarePanel(tree, backgroundColor).Fill().IgnoreHitTest())
	tree.Add(0, tree.Horizontal(buttons, tree.Spacer().IgnoreHitTest(), state.log.declare(tree, buttonNames)).Fill().Padding(12).IgnoreHitTest())
}

// declareCountingButton declares the button with id, which says how often it was clicked.
func declareCountingButton(tree ui.Tree[ElementID], state *buttonsState, id ElementID) ui.Element[ElementID] {
	text := fmt.Sprintf("%s: %d", buttonNames[id], state.clickCounts[id-plainButtonID])
	return tree.Button(id, tree.Label(ui.TextParams{Text: text})).Height(48).Padding(8).
		Visual(ui.Color(ui.ColorParams{Color: blueColor})).
		StateParams(ui.VisualStateFlagPressed, ui.ColorParams{Color: pressedColor}).
		StateParams(ui.VisualStateFlagDisabled, ui.ColorParams{Color: disabledColor})
}
