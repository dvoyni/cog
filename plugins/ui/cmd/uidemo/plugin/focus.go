package plugin

import (
	"fmt"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
)

// focusCellCount is how many cells the focus screen's grid has, in rows of
// focusColumnCount.
const (
	focusCellCount   = 8
	focusColumnCount = 3
)

// The IDs of the focus screen's elements. The grid's cells come first, row by row.
const (
	firstCellID    ElementID = 100
	disabledCellID           = firstCellID + 4
	lastCellID               = firstCellID + focusCellCount - 1
	tallCellID     ElementID = 120
	jumpingCellID  ElementID = 121
	focusButtonID  ElementID = 130
	clearButtonID  ElementID = 131
)

// focusNames are the names of the focus screen's elements.
var focusNames = makeFocusNames()

// makeFocusNames answers focusNames.
func makeFocusNames() map[ElementID]string {
	names := map[ElementID]string{
		tallCellID:    "tall",
		jumpingCellID: "right: cell 1",
		focusButtonID: "focus cell 1",
		clearButtonID: "clear the focus",
	}
	for id := firstCellID; id <= lastCellID; id++ {
		names[id] = fmt.Sprintf("cell %d", id-firstCellID+1)
	}
	return names
}

// focusState is what the player did on the focus screen.
type focusState struct {
	log interactionLog
	// focusedName is the name of what has focus.
	focusedName string
	// asksFocus and asksClear are whether the button that focuses the first cell, and the
	// one that clears the focus, were clicked and the tree not yet asked.
	asksFocus bool
	asksClear bool
}

// react notes what the player did.
func (s *focusState) react(interactions ui.Interactions[ElementID]) {
	s.log.note(interactions, false)
	s.focusedName = "nothing"
	if id, ok := interactions.Focused(platform.Window{}); ok {
		s.focusedName = focusNames[id]
	}
	s.asksFocus = s.asksFocus || interactions.Clicked(focusButtonID)
	s.asksClear = s.asksClear || interactions.Clicked(clearButtonID)
}

// declareFocus declares a screen of cells that take focus: a grid whose last row is short
// and one of whose cells is disabled, a tall cell beside it, and under it one that names
// what is right of it. Two buttons for the pointer focus the first cell and clear the focus,
// a line says what has it, and at the right is what the game was told last.
func declareFocus(tree ui.Tree[ElementID], demo *demoState) {
	state := &demo.focus
	if state.asksFocus {
		tree.Focus(firstCellID)
	}
	if state.asksClear {
		tree.ClearFocus()
	}
	state.asksFocus = false
	state.asksClear = false

	grid := tree.Grid().Columns(focusColumnCount).GapX(8).GapY(8)
	for id := firstCellID; id <= lastCellID; id++ {
		cell := declareFocusCell(tree, id)
		if id == disabledCellID {
			cell.State(ui.VisualStateFlagDisabled, 0)
		}
		grid.Children(cell)
	}
	cells := tree.Horizontal(
		tree.Vertical(grid, declareFocusCell(tree, jumpingCellID).FocusRight(firstCellID)).GapY(40),
		declareFocusCell(tree, tallCellID),
	).GapX(8).ChildrenAlignmentY(ui.AlignStretch)
	buttons := tree.Horizontal(
		declareFocusButton(tree, focusButtonID),
		declareFocusButton(tree, clearButtonID),
	).GapX(8)
	focused := tree.Label(ui.TextParams{Text: "focus is on " + state.focusedName})
	tree.Add(0, tree.Horizontal(
		tree.Vertical(cells, buttons, focused).GapY(24), tree.Spacer(), state.log.declare(tree, focusNames),
	).Fill().Padding(24).Visual(ui.Color(ui.ColorParams{Color: backgroundColor})))
}

// declareFocusCell declares the cell with id.
func declareFocusCell(tree ui.Tree[ElementID], id ElementID) ui.Element[ElementID] {
	return tree.Vertical(tree.Label(ui.TextParams{Text: focusNames[id]})).ID(id).Focusable().
		Width(130).MinHeight(56).Padding(8).
		ChildrenAlignmentX(ui.AlignCenter).ChildrenAlignmentY(ui.AlignCenter).
		Visual(ui.Color(ui.ColorParams{Color: blueColor})).
		StateParams(ui.VisualStateFlagDisabled, ui.ColorParams{Color: disabledColor}).
		StateParams(ui.VisualStateFlagFocused, ui.ColorParams{Color: focusedColor})
}

// declareFocusButton declares the button with id, for the pointer alone: it is none of
// Tree.Button's, which take focus.
func declareFocusButton(tree ui.Tree[ElementID], id ElementID) ui.Element[ElementID] {
	return tree.Vertical(tree.Label(ui.TextParams{Text: focusNames[id]})).ID(id).Height(40).Padding(8).
		ChildrenAlignmentY(ui.AlignCenter).
		Visual(ui.Color(ui.ColorParams{Color: greenColor})).
		StateParams(ui.VisualStateFlagPressed, ui.ColorParams{Color: pressedColor})
}
