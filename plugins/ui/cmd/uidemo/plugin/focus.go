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

// focusState is what the player did on the focus screen.
type focusState struct {
	// told are the last interactions of focus, the latest last.
	told []ui.Interaction[ElementID]
	// focusedID is what has focus, where hasFocus says something does.
	focusedID ElementID
	hasFocus  bool
	// asksFocus and asksClear are whether the button that focuses the first cell, and the
	// one that clears the focus, were clicked and the tree not yet asked.
	asksFocus bool
	asksClear bool
}

// maximumFocusToldCount is how many interactions the focus screen lists.
const maximumFocusToldCount = 10

// react notes what the player did.
func (s *focusState) react(interactions ui.Interactions[ElementID]) {
	for _, interaction := range interactions.All() {
		if interaction.Kind == ui.InteractionFocusIn || interaction.Kind == ui.InteractionFocusOut {
			s.told = append(s.told, interaction)
		}
	}
	s.told = s.told[max(len(s.told)-maximumFocusToldCount, 0):]
	s.focusedID, s.hasFocus = interactions.Focused(platform.Window{})
	s.asksFocus = s.asksFocus || interactions.Clicked(focusButtonID)
	s.asksClear = s.asksClear || interactions.Clicked(clearButtonID)
}

// declareFocus declares a screen of cells that take focus: a grid whose last row is short
// and one of whose cells is disabled, a tall cell beside it, and under it one that names
// what is right of it. Two buttons for the pointer focus the first cell and clear the focus,
// and at the right is what the game was told last.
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
		declareFocusButton(tree, focusButtonID, "focus cell 1"),
		declareFocusButton(tree, clearButtonID, "clear the focus"),
	).GapX(8)
	told := tree.Vertical(
		tree.Label(ui.TextParams{Text: "focus is on " + state.describeFocused()}),
	).Width(260).Padding(8).GapY(4).Visual(ui.Color(ui.ColorParams{Color: frameColor}))
	for _, interaction := range state.told {
		text := "in: "
		if interaction.Kind == ui.InteractionFocusOut {
			text = "out: "
		}
		told.Children(tree.Label(ui.TextParams{Text: text + nameFocusCell(interaction.ID)}))
	}
	tree.Add(0, tree.Horizontal(
		tree.Vertical(cells, buttons).GapY(24), tree.Spacer(), told,
	).Fill().Padding(24).Visual(ui.Color(ui.ColorParams{Color: backgroundColor})))
}

// describeFocused answers the name of what has focus, or that nothing does.
func (s *focusState) describeFocused() string {
	if !s.hasFocus {
		return "nothing"
	}
	return nameFocusCell(s.focusedID)
}

// declareFocusCell declares the cell with id.
func declareFocusCell(tree ui.Tree[ElementID], id ElementID) ui.Element[ElementID] {
	return tree.Vertical(tree.Label(ui.TextParams{Text: nameFocusCell(id)})).ID(id).Focusable().
		Width(130).MinHeight(56).Padding(8).
		ChildrenAlignmentX(ui.AlignCenter).ChildrenAlignmentY(ui.AlignCenter).
		Visual(ui.Color(ui.ColorParams{Color: blueColor})).
		StateParams(ui.VisualStateFlagDisabled, ui.ColorParams{Color: disabledColor}).
		StateParams(ui.VisualStateFlagFocused, ui.ColorParams{Color: focusedColor})
}

// declareFocusButton declares a button for the pointer, with id and text.
func declareFocusButton(tree ui.Tree[ElementID], id ElementID, text string) ui.Element[ElementID] {
	return tree.Button(id, tree.Label(ui.TextParams{Text: text})).Height(40).Padding(8).
		Visual(ui.Color(ui.ColorParams{Color: greenColor})).
		StateParams(ui.VisualStateFlagPressed, ui.ColorParams{Color: pressedColor})
}

// nameFocusCell answers the name of the cell with id.
func nameFocusCell(id ElementID) string {
	switch id {
	case tallCellID:
		return "tall"
	case jumpingCellID:
		return "right: cell 1"
	}
	return fmt.Sprintf("cell %d", id-firstCellID+1)
}
