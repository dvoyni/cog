package ui_test

import (
	"testing"
	"time"
	"unicode"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// gateRowCount is how many rows the gate's screen lists, enough for its
// elements to outgrow those a tree starts with.
const gateRowCount = 400

// gateMeasuredRunCount is how many times the gate declares its screen while it
// counts, besides AllocsPerRun's own warm-up run: its count a run is rounded
// down, so fewer allocations than this over them all, made by the runtime or
// the test framework meanwhile, count none.
const gateMeasuredRunCount = 10

// declareGateScreen declares a screen through every constructor and setter: a
// header over a list of rows added in a loop, more of them than it has room
// for, a footer whose children stretch and shrink into thirds and parts of
// units, an overlay on another layer, a bar of relative sizes aligned every
// way, the zero Element as a child and a root, elements placed by edges and
// pivots, in an overlay and out of the layout of a row, a root that covers the
// screen, what floats, stays on screen, takes layers of its own and is clipped or
// not, a line of thirds that are minimums, a grid changed to a horizontal, a
// button, with a cursor, and
// what is dragged, as content and by scrollbars too, and adjusted in an overlay that keeps focus
// inside and lets the pointer through, and what declareGateVisuals,
// declareGateStates, declareGateGrids, declareGateWrapping, declareGateScrolling
// and declareGateFields declare.
func declareGateScreen(tree *tree) {
	list := tree.Vertical().Width(300).Height(400).GapY(2).ShrinkY(2)
	for row := range gameID(gateRowCount) {
		list.Children(tree.Horizontal(
			tree.Overlay().Width(16).Height(16).ShrinkX(0),
			tree.Spacer().Width(8),
			tree.NewElement().Width(100).Height(16).MaxHeight(18),
			element{},
		).ID(100 + row).FocusUp(99 + row).Height(20).MinHeight(float32(row % 3)).GapX(4).Padding(2))
	}
	tree.Add(0, tree.Vertical(
		tree.Horizontal(tree.Overlay().Width(40).Height(40)).ID(1).Height(48).
			PaddingTop(4).PaddingRight(4).PaddingBottom(4).PaddingLeft(4),
		list,
		tree.Horizontal(
			tree.NewElement().ID(3).StretchX(1).StretchY(1).MaxWidth(20),
			tree.NewElement().ID(4).StretchX(1),
			tree.NewElement().ID(5).StretchX(1),
		).Width(101).Height(8),
		tree.Horizontal(
			tree.NewElement().ID(6).Width(300).MinWidth(20),
			tree.NewElement().ID(7).Width(300).ShrinkX(3),
			tree.Vertical(tree.NewElement().Width(90)).ID(8).IgnoreChildrenSize().Width(50).MaxWidth(60),
		).Width(100).Height(8),
	).Width(320).Height(480).Padding(8, 10).GapY(4), element{})
	tree.Add(1000, tree.Overlay(tree.Overlay().ID(2).Width(10).Height(10)).Padding(1, 2, 3))
	tree.Add(1001, tree.Horizontal(
		tree.NewElement().ID(9).Width(30).WidthRel(0.25).Height(10).AlignY(ui.AlignEnd),
		tree.NewElement().ID(10).MinWidth(5).MinWidthRel(0.1).MaxWidth(90).MaxWidthRel(0.2).
			HeightRel(0.5).MinHeightRel(0.1).MaxHeightRel(0.9),
		tree.Vertical(
			tree.NewElement().Width(10).Height(5).AlignX(ui.AlignEnd),
			tree.NewElement().ID(11).Width(10).Height(5).AlignX(ui.AlignBaseline),
		).GapY(1).GapYRel(0.1).ChildrenAlignmentX(ui.AlignCenter).ChildrenAlignmentY(ui.AlignSpaceAround),
		tree.Vertical(tree.NewElement().ID(12)).ChildrenAlignmentY(ui.AlignStretch),
	).Width(200).Height(40).PaddingRel(0.05, 0.02).
		PaddingTopRel(0.1).PaddingRightRel(0.01).PaddingBottomRel(0.1).PaddingLeftRel(0.01).
		GapX(2).GapXRel(0.05).ChildrenAlignmentX(ui.AlignSpaceBetween).ChildrenAlignmentY(ui.AlignStretch).
		AlignX(ui.AlignCenter).AlignY(ui.AlignEnd))
	tree.Add(1002, tree.Overlay(
		tree.NewElement().ID(13).Width(20).Height(10).Left(3).Top(4).PivotLeft(2).PivotTop(1),
		tree.NewElement().ID(14).Right(5).Bottom(6).PivotRight(2).PivotBottom(1),
		tree.NewElement().ID(15).LeftRel(0.1).RightRel(0.2).TopRel(0.3).BottomRel(0.4).
			PivotLeftRel(0.1).PivotRightRel(0.2).PivotTopRel(0.3).PivotBottomRel(0.4),
		tree.Horizontal(
			tree.NewElement().ID(16).Width(10).Height(10),
			tree.NewElement().ID(17).Fill().IgnoreLayout(),
		).Left(1),
	).Width(100).Height(60).CoverScreen())
	tree.Add(1004, tree.Overlay(
		ui.WithFloating(
			tree.NewElement().ID(22).Width(20).Height(20),
			tree.NewElement().ID(23).Width(60).Height(10).TopRel(1).AlignX(ui.AlignCenter).
				Layer(5).StayOnScreen(),
		),
		tree.NewElement().ID(24).Width(30).Height(30).Left(40).Layer(-1),
		tree.NewElement().ID(25).Width(30).Height(30).Left(40).IgnoreClip(),
	).Width(50).Height(40))
	tree.Add(1004, tree.Horizontal(
		tree.NewElement().ID(26).MinWidthRel(1.0/3).Height(10),
		tree.NewElement().ID(27).MinWidthRel(1.0/3).Height(10),
		tree.NewElement().ID(28).MaxWidthRel(1.0/3).StretchX(1).Height(10),
	).Width(100))
	tree.Add(1004, tree.Grid(
		tree.NewElement().ID(32).Width(10).Height(10),
		tree.NewElement().ID(33).Width(10).Height(10),
	).Columns(1).Rows(1).Layout(ui.LayoutHorizontal))
	tree.Add(1006, tree.Overlay(
		tree.Button(gateButtonID, tree.NewElement().Height(10)).Right(0).Top(0).Width(40).Height(20).
			Cursor(ui.CursorShapePointer).
			Focusable().FocusLeft(gateButtonID).FocusRight(gateButtonID).FocusUp(99).FocusDown(99),
		tree.NewElement().ID(gateDraggedID).Right(0).Top(20).Width(40).Height(20).Draggable(),
		tree.Vertical(tree.NewElement().Height(1e6)).ID(gateDraggedListID).ScrollY().DragScroll().Right(0).Top(80).Width(40).Height(20),
		tree.Vertical(
			tree.NewElement().Height(100),
			tree.NewElement().ID(gateFocusedID).Width(40).Height(20).Focusable().FocusFirst().AdjustableX().AdjustableY(),
		).ID(gateFocusListID).ScrollY().Right(0).Top(50).Height(25),
		tree.Overlay(tree.NewElement().Width(400).Height(400)).ID(gateBarredListID).ScrollX().ScrollY().
			ScrollbarX(tree.NewElement().Height(5), tree.NewElement()).
			ScrollbarY(tree.NewElement().Width(5), tree.NewElement()).Right(50).Top(0).Width(40).Height(40),
		tree.Vertical(tree.NewElement().Height(1e6)).ID(gateWheeledListID).ScrollY().Right(100).Top(0).Width(40).Height(40),
		// With no ID it keeps nothing.
		tree.NewElement().KeepFocusInside(),
	).ID(gateDialogID).Fill().IgnoreHitTest().KeepFocusInside())
	tree.Add(1003,
		declareGateVisuals(tree).Material(material{name: "picture"}).TextMaterial(material{name: "text"}),
		declareGateStates(tree),
	)
	tree.Add(1004, declareGateGrids(tree))
	tree.Add(1005, declareGateWrapping(tree))
	tree.Add(1005, declareGateScrolling(tree))
	tree.Add(1005, declareGateFields(tree))
	tree.Add(1005, declareGateMultilineFields(tree))
}

// gateFieldID is the ID of the first of the gate's text fields.
const gateFieldID gameID = 900

// declareGateFields declares text fields, more than the tree makes places for at once, every second
// masked, limited, with visuals, params for states, carets and selections of their own.
func declareGateFields(tree *tree) element {
	list := tree.Vertical()
	for field := range gameID(gateVisualRowCount) {
		declared := declareField(tree, gateFieldID+field, "a text longer than its field")
		if field%2 == 1 {
			declared.Mask('•')
		}
		list.Children(declared.MaxLength(40).AllowRunes(unicode.IsLetter).
			TextStateParams(ui.VisualStateFlagEditing, fieldParams{size: 12}).
			Caret(pictureVisual{}, pictureParams{}).CaretWidth(2).Selection(pictureVisual{}, pictureParams{}).
			Visual(pictureVisual{}, pictureParams{width: 8, height: 8}))
	}
	return list
}

// gateMultilineFieldID is the ID of the first of the gate's multi-line text fields.
const gateMultilineFieldID gameID = 1200

// declareGateMultilineFields declares multi-line text fields, more than the tree makes places for at
// once, with params for states, something inside them and scrollbars.
func declareGateMultilineFields(tree *tree) element {
	list := tree.Vertical()
	for field := range gameID(gateVisualRowCount) {
		list.Children(declareMultiline(tree, gateMultilineFieldID+field, "a text\nof more lines than its field shows").
			SubmitOnEnter().Height(40).
			TextStateParams(ui.VisualStateFlagEditing, fieldParams{size: 12}).
			Children(tree.NewElement().Width(5).Height(5).IgnoreHitTest()).
			ScrollbarY(tree.NewElement().Width(5), tree.NewElement()))
	}
	return list
}

// The caret goes from one end of the text to the other, so the field is scrolled in each update.
func TestEditingAMultilineFieldAllocatesNothing(t *testing.T) {
	player := newPlayer(t)
	tree := newTree()
	tree.Add(0, declareGateMultilineFields(tree))
	trees := []placedTree{placeTree(tree)}
	player.press(ui.ButtonLeft, 5, 5)
	player.update(trees...)
	var positions scrollPositions
	var earlier m.Vec2
	lastKey := keyTextStart
	update := func() {
		player.timePassed = 600 * time.Millisecond
		player.tapKeys(keyUp, keyDown, keyPageUp, keyPageDown, keyHome, keyEnd, lastKey)
		player.tapKeysWithShift(keyUp, keyDown, keyPageUp, keyPageDown)
		lastKey = keyTextStart + keyTextEnd - lastKey
		player.updateAll(trees...)
		tree.Reset()
		tree.Add(0, declareGateMultilineFields(tree))
		player.state.ReadScrollPositions(&positions)
		tree.SetScrollPositions(&positions)
		tree.LayOut(screen, measurer{})
		player.state.SettleTextFields(trees, measurer{})
		player.state.KeepScrollPositions(&positions)
		tree.Draw(measurer{}, func(ui.DrawnElement[measurer, material]) (drawer, bool) { return drawer{}, true })
		position, _, _ := tree.ScrollPosition(gateMultilineFieldID)
		if position == earlier {
			t.Fatalf("the field stays at %v", position)
		}
		earlier = position
	}
	update()
	update()

	allocations := testing.AllocsPerRun(gateMeasuredRunCount, update)

	if allocations != 0 && !raceEnabled {
		t.Errorf("an update of a multi-line field being edited allocated %v times, want none", allocations)
	}
}

func TestEditingAFieldAllocatesNothing(t *testing.T) {
	for index, name := range []string{"as it is", "masked"} {
		t.Run(name, func(t *testing.T) { testEditingAllocatesNothing(t, gateFieldID+gameID(index), 5+float32(index)*20) })
	}
}

// testEditingAllocatesNothing edits the gate's field with id, at y, which the game drives too,
// with what lies below 10 above the field's bottom covered.
func testEditingAllocatesNothing(t *testing.T, id gameID, y float32) {
	player := newPlayer(t)
	tree := newTree()
	tree.Add(0, declareGateFields(tree))
	trees := []placedTree{placeTree(tree)}
	player.press(ui.ButtonLeft, 5, y)
	player.update(trees...)
	covered := m.Rect{Y: y + 5, Width: screen.Width, Height: screen.Height - y - 5}
	shownCount := 0
	selectedCount := 0
	movedCount := 0
	var cursorShapes []ui.WindowCursorShape[windowID]
	var windows []windowID
	update := func() {
		player.timePassed = 600 * time.Millisecond
		player.tapKeys(keySelectAll, keyHome, keyWordRight, keyLineRight, keyWordLeft, keyLeft)
		player.tapKeysWithShift(keyWordLeft, keyRight)
		// A key that types is bound to an action, which it does not press.
		player.pressBoundKey(keyW, true, ui.NavigationDismiss, false)
		player.releaseBoundKey(keyW, ui.NavigationDismiss)
		// The caret is placed, a word and then a line selected, extended and dragged past the side.
		player.clickTimes(3, 25, y)
		player.release(ui.ButtonLeft, 35, y)
		player.pressWithShift(55, y)
		player.moveTo(130, y)
		player.updateAll(trees...)
		windows = player.state.AppendEditedWindows(windows[:0])
		if from, to, _ := player.state.Selection(id); from != to {
			selectedCount++
		}
		tree.Reset()
		tree.Add(0, declareGateFields(tree))
		tree.StartEditing(id)
		tree.SetSelection(id, 3, 1)
		tree.InsertText(id, "")
		// Nothing is before the caret.
		tree.SetSelection(gateFieldID+2, 0, 0)
		tree.DeleteBackward(gateFieldID + 2)
		tree.LayOut(screen, measurer{})
		player.state.KeepEditedFieldClear(trees, player.window, covered)
		if rect, _ := tree.Rect(id); rect.Y == y-15 {
			movedCount++
		}
		cursorShapes = player.state.SettleVisualStates(trees, cursorShapes[:0])
		player.state.SettleTextFields(trees, measurer{})
		tree.Draw(measurer{}, func(element ui.DrawnElement[measurer, material]) (drawer, bool) {
			if element.VisualStates&ui.VisualStateFlagEditing != 0 {
				shownCount++
			}
			return drawer{}, true
		})
	}
	update()
	update()
	shownCount = 0
	selectedCount = 0
	movedCount = 0

	allocations := testing.AllocsPerRun(gateMeasuredRunCount, update)

	if shownCount != gateMeasuredRunCount+1 {
		t.Errorf("a field was drawn as edited %d times, want each of %d", shownCount, gateMeasuredRunCount+1)
	}
	if movedCount != gateMeasuredRunCount+1 {
		t.Errorf("the field was moved clear of what is covered %d times, want each of %d", movedCount, gateMeasuredRunCount+1)
	}
	if selectedCount != gateMeasuredRunCount+1 {
		t.Errorf("text was selected %d times, want each of %d", selectedCount, gateMeasuredRunCount+1)
	}
	if allocations != 0 && !raceEnabled {
		t.Errorf("an update of a field being edited allocated %v times, want none", allocations)
	}
}

// countingVisual counts how many times it is drawn.
type countingVisual struct{}

func (countingVisual) DefaultSize(measurer, *int) m.Vec2 { return m.Vec2{} }

func (countingVisual) Draw(_ drawer, _ ui.DrawnElement[measurer, material], count *int) { *count++ }

// Nothing is done in the field, so the caret shows in every second update.
func TestABlinkingCaretAllocatesNothing(t *testing.T) {
	shownCount := 0
	tree := newTree()
	declare := func() {
		tree.Reset()
		tree.Add(0, declareField(tree, gateFieldID, "text").Caret(countingVisual{}, &shownCount))
		tree.LayOut(screen, measurer{})
	}
	declare()
	trees := []placedTree{placeTree(tree)}
	player := newPlayer(t)
	player.state.SetCaretBlinkTime(time.Second)
	player.timePassed = time.Second
	player.press(ui.ButtonLeft, 5, 5)
	update := func() {
		player.updateAll(trees...)
		declare()
		player.state.SettleTextFields(trees, measurer{})
		tree.Draw(measurer{}, func(ui.DrawnElement[measurer, material]) (drawer, bool) { return drawer{}, true })
	}
	update()
	update()
	shownCount = 0

	allocations := testing.AllocsPerRun(gateMeasuredRunCount, update)

	if want := (gateMeasuredRunCount + 1) / 2; shownCount != want && shownCount != want+1 {
		t.Errorf("the caret showed in %d updates of %d, want every second", shownCount, gateMeasuredRunCount+1)
	}
	if allocations != 0 && !raceEnabled {
		t.Errorf("an update with a blinking caret allocated %v times, want none", allocations)
	}
}

// gateButtonID is the ID of the gate's button, at the screen's top right, and gateDraggedID
// of what is dragged, below it.
const (
	gateButtonID  gameID = 34
	gateDraggedID gameID = 35
)

// gateDraggedListID is the ID of the area whose content is dragged, and gateBarredListID of the one
// with scrollbars that are.
const (
	gateDraggedListID gameID = 1102
	gateBarredListID  gameID = 1100
)

// gateWheeledListID is the ID of the area the wheel and a touchpad scroll, left of that one.
const gateWheeledListID gameID = 1101

// gateFocusedID is the ID of what lies under the gate's button, to be focused and adjusted too,
// gateFocusListID of the scroll area it is in, and gateDialogID of what keeps focus inside,
// around them all.
const (
	gateFocusedID   gameID = 36
	gateDialogID    gameID = 37
	gateFocusListID gameID = 38
)

// declareGateStates declares visuals in states, some inherited and some their own,
// with params for them, more than the tree makes places for at once, and one that
// floats.
func declareGateStates(tree *tree) element {
	list := tree.Vertical().State(ui.VisualStateFlagHovered, 0)
	for range gateVisualRowCount {
		list.Children(
			tree.Visual(pictureVisual{}, pictureParams{width: 8, height: 8}).
				StateParams(ui.VisualStateFlagDisabled, pictureParams{name: "disabled"}).
				StateParams(ui.VisualStateFlagHovered, pictureParams{name: "hovered"}),
			tree.Visual(textVisual{}, textParams{text: "text"}).State(stateFlagSelected, ui.VisualStateFlagHovered).
				StateParams(ui.VisualStateFlagHovered|stateFlagSelected, textParams{text: "other text"}),
		)
	}
	return ui.WithFloating(list, declareWithStateParams(tree))
}

// gateTagCount is how many elements each of the gate's wrapping elements has,
// enough to break into more lines than a tree's line starts with room for.
const gateTagCount = 100

// gateWrappingIDs are the IDs of what declareGateWrapping declares.
var gateWrappingIDs = []gameID{600, 601, 602, 603, 604}

// declareGateWrapping declares a wrapping horizontal on baselines, its tags'
// texts wrapping, and a wrapping vertical of a set height too narrow for its
// columns, of rows and columns that are measured with nothing wrapped first, and
// of grids, one more of each whose gaps across are shares of a set size, and one
// inside another.
func declareGateWrapping(tree *tree) element {
	tags := tree.Horizontal().ID(600).Wrap().GapX(4).GapY(2).ChildrenAlignmentY(ui.AlignBaseline)
	columns := tree.Vertical().ID(601).Wrap().Height(100).Width(200).GapX(2).GapY(1)
	for tag := range gateTagCount {
		tags.Children(
			tree.Visual(textVisual{}, textParams{text: "a tag", wraps: true}),
			tree.NewElement().Width(float32(10+tag%30)).HeightRel(0.5),
		)
		columns.Children(tree.Horizontal(
			tree.Visual(textVisual{}, textParams{text: "a longer tag", wraps: true}),
			tree.Visual(pictureVisual{}, pictureParams{width: 8, height: 8}).PreserveAspectRatio(),
			tree.Grid(declareBox(tree, 0, 3, 3), tree.NewElement()).Columns(2),
		).ChildrenAlignmentY(ui.AlignBaseline))
	}
	return tree.Vertical(
		tags, columns,
		tree.Horizontal(declareBox(tree, 0, 30, 10), declareBox(tree, 0, 30, 10)).ID(602).
			Wrap().Width(50).Height(40).GapYRel(0.1),
		tree.Vertical(declareBox(tree, 0, 30, 10), declareBox(tree, 0, 30, 10)).ID(603).
			Wrap().Width(70).Height(10).GapXRel(0.1),
		tree.Vertical(
			tree.Vertical(declareWrapped(tree, 0, "a tag"), declareWrapped(tree, 0, "another tag")).ID(604).
				Wrap().Height(30),
			declareBox(tree, 0, 30, 10),
		).Wrap().Height(35),
	).Width(300)
}

// gateScrollAreaCount is how many scroll areas the gate lists, more than the tree makes
// places for at once, and gateScrollAreaID the ID of the first.
const (
	gateScrollAreaCount        = 100
	gateScrollAreaID    gameID = 700
)

// gateScrollingIDs are the IDs of what declareGateScrolling declares.
var gateScrollingIDs = []gameID{
	gateScrollAreaID, gateScrollAreaID + 1, gateScrollAreaID + gateScrollAreaCount, gateScrollAreaID + gateScrollAreaCount + 1,
}

// declareGateScrolling declares a scroll area of scroll areas, of a label, a picture, a grid,
// a wrapping vertical and an overlay with an element hung on it, one with no ID, and asks for
// each to be somewhere, one that is not declared too, and for what some hold to be shown.
func declareGateScrolling(tree *tree) element {
	list := tree.Vertical().ID(gateScrollAreaID + gateScrollAreaCount).ScrollX().ScrollY().MaxHeight(80).MaxWidth(30)
	for area := range gameID(gateScrollAreaCount) {
		list.Children(declareWrapped(tree, gateScrollAreaID+area, "a label that scrolls").ScrollY().Width(80).MaxHeight(25).
			ScrollbarY(tree.NewElement().Width(5), declareNamed(tree, "thumb")))
		tree.ScrollTo(gateScrollAreaID+area, m.Vec2{Y: float32(area)})
	}
	list.Children(
		declareImage(tree, 0, 20, 40).ScrollY().MaxHeight(10),
		tree.Grid(declareBox(tree, 0, 20, 20), declareBox(tree, 0, 20, 20)).ScrollX().ScrollY().Width(20).Height(20),
		tree.Vertical(declareBox(tree, 0, 20, 20), declareBox(tree, 0, 20, 20)).ScrollX().Wrap().Width(10).Height(30),
		tree.Overlay(declareBox(tree, gateScrollAreaID+gateScrollAreaCount+1, 20, 20).Left(90),
			tree.NewElement().IgnoreLayout()).ID(gateScrollAreaID+gateScrollAreaCount+2).ScrollX().Width(50),
	)
	tree.ScrollTo(gateScrollAreaID+gateScrollAreaCount+3, m.Vec2{X: 10, Y: 10})
	tree.ScrollIntoView(gateScrollAreaID + gateScrollAreaCount/2)
	tree.ScrollIntoView(gateScrollAreaID + gateScrollAreaCount + 1)
	return list
}

// gateGridChildCount is how many children the gate's largest grid has.
const gateGridChildCount = 100

// gateGridIDs are the IDs of what declareGateGrids declares.
var gateGridIDs = []gameID{500, 501, 502, 503, 504, 505, 506, 507, 508, 509}

// declareGateGrids declares grids that fill row by row, column by column and
// with both counts set a child past them: columns narrower than their wrapped
// text, rows to spare among columns that hold nothing, relative gaps, shares of
// cells, an empty cell, a child that ignores layout, and what
// declareGateChosenGrids declares.
func declareGateGrids(tree *tree) element {
	list := tree.Grid().ID(500).Columns(3).Width(200).GapX(2).GapY(2).ChildrenAlignmentX(ui.AlignStretch)
	for range gateGridChildCount {
		list.Children(declareWrapped(tree, 501, "wrapped in a column"))
	}
	return tree.Vertical(
		list,
		tree.Grid(
			tree.NewElement().ID(502).WidthRel(0.5).HeightRel(0.5),
			element{},
			tree.NewElement().Fill().IgnoreLayout(),
		).Rows(2).Width(100).Height(60).GapXRel(0.01).GapYRel(0.01),
		tree.Grid(declareBox(tree, 503, 10, 10), tree.NewElement()).Columns(1).Rows(1),
		declareGateChosenGrids(tree),
	)
}

// gateChosenRepeatCount is how many times each grid choosing its shape takes the
// gate's three children.
const gateChosenRepeatCount = 7

// declareGateChosenGrids declares grids that choose their shapes: with nothing
// set, by a width, by a height, which counts what each child holds with nothing
// wrapped, and by both, and ones that choose again, stretched to a wider width
// with a height set and shrunk by a line without one.
func declareGateChosenGrids(tree *tree) element {
	addChildren := func(grid element) element {
		for range gateChosenRepeatCount {
			grid.Children(
				declareWrapped(tree, 501, "wrapped in a cell").Width(40),
				tree.Vertical(
					tree.Visual(pictureVisual{}, pictureParams{width: 40, height: 20}).PreserveAspectRatio().Width(20),
					tree.NewElement().Width(10).Height(5),
				).GapY(1),
				tree.Grid(tree.NewElement().Width(5).Height(5), tree.NewElement().Width(5).Height(5)),
			)
		}
		return grid
	}
	return tree.Vertical(
		addChildren(tree.Grid().ID(504)),
		addChildren(tree.Grid().ID(505).Width(200).GapX(2)),
		addChildren(tree.Grid().ID(506).Height(60).GapY(2)),
		addChildren(tree.Grid().ID(507).MaxWidth(200).Height(60).Padding(3)),
		tree.Vertical(addChildren(tree.Grid().ID(508).Height(60).GapXRel(0.01))).
			Width(300).ChildrenAlignmentX(ui.AlignStretch),
		tree.Horizontal(addChildren(tree.Grid().ID(509))).Width(90),
	)
}

// gateVisualRowCount is how many rows of visuals the gate's screen lists, enough
// to outgrow the places the tree makes at once for visuals of one type of
// params.
const gateVisualRowCount = 100

// declareGateVisuals declares a list through every call a visual takes part in:
// rows on baselines of an image keeping its ratio and wrapped text, with one
// that ignores layout among them, a visual with a minimum, one ignored but for
// its ratio, an author's ratio, an image two edges give a height, one capped by a
// maximum and one by a relative one, one inside relative padding of a set height,
// one whose own relative padding its height holds, and a row squeezed to what sits
// on its baseline.
func declareGateVisuals(tree *tree) element {
	list := tree.Vertical().ID(18).MaxWidth(200).Height(300).ChildrenAlignmentX(ui.AlignStretch)
	for range gateVisualRowCount {
		list.Children(tree.Horizontal(
			tree.Visual(pictureVisual{}, pictureParams{width: 32, height: 32}).PreserveAspectRatio(),
			tree.Visual(textVisual{}, textParams{text: "text long enough to wrap in its list", wraps: true}),
			tree.Horizontal(
				tree.Visual(glyphVisual{}, glyphParams{width: 10, height: 20, ascent: 15}),
			).ChildrenAlignmentY(ui.AlignBaseline),
			tree.Visual(glyphVisual{}, glyphParams{width: 10, height: 20, ascent: 15}).IgnoreLayout(),
		).GapX(8).ChildrenAlignmentY(ui.AlignBaseline))
	}
	return tree.Vertical(
		list,
		tree.NewElement().ID(19).AspectRatio(2).Width(50).
			Visual(nineSliceVisual{}, nineSliceParams{size: m.Vec2{X: 20, Y: 20}, minimum: m.Vec2{X: 4, Y: 4}}),
		tree.Visual(pictureVisual{}, pictureParams{width: 40, height: 20}).ID(20).
			IgnoreVisualSize().PreserveAspectRatio().Height(30),
		tree.Overlay(
			tree.Visual(pictureVisual{}, pictureParams{width: 40, height: 20}).ID(21).
				PreserveAspectRatio().Top(5).Bottom(5),
		).Height(40),
		declareImage(tree, 29, 40, 20).MaxHeight(10),
		tree.Overlay(declareImage(tree, 32, 40, 20).MaxHeightRel(0.5)).Height(20),
		declareImage(tree, 33, 40, 20).Width(40).PaddingRel(0.1),
		tree.Horizontal(declareImage(tree, 30, 40, 20).StretchY(1).PaddingRel(0.1)).Height(20).PaddingRel(0.1),
		tree.Vertical(
			tree.Horizontal(
				declareGlyphs(tree, 0, 20, 18),
				declareGlyphs(tree, 31, 20, 2),
				declareGlyphs(tree, 0, 20, 2).HeightRel(0.5),
			).ChildrenAlignmentY(ui.AlignBaseline),
			declareWrapped(tree, 0, "text"),
		).Height(45),
	)
}

func TestLayingATreeOutTwiceGivesTheSameResult(t *testing.T) {
	tree := newTree()
	declareGateScreen(tree)
	var ids []gameID
	for id := range gateButtonID {
		ids = append(ids, 1+id)
	}
	for row := range gameID(gateRowCount) {
		ids = append(ids, 100+row)
	}
	ids = append(ids, gateGridIDs...)
	ids = append(ids, gateWrappingIDs...)
	ids = append(ids, gateScrollingIDs...)

	tree.LayOut(screen, measurer{})
	first := make([]m.Rect, len(ids))
	for index, id := range ids {
		first[index], _ = tree.Rect(id)
	}
	tree.LayOut(screen, measurer{})

	for index, id := range ids {
		expectRect(t, tree, id, first[index])
	}
}

func TestAnUpdateOfAnUnchangedScreenAllocatesNothing(t *testing.T) {
	cases := []struct {
		name          string
		pixelsPerUnit float32
		floating      bool
	}{
		{"one pixel a unit", 1, false},
		{"150%", 1.5, false},
		{"floating point positions", 1.5, true},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			var layers []int32
			var state ui.Interface[gameID, windowID, measurer, drawer, material]
			var trees placedTrees
			var settledFocus ui.SettledFocus[gameID, windowID]
			var requests []ui.FocusRequest[gameID, windowID]
			var interactions []interaction
			var cursorShapes []ui.WindowCursorShape[windowID]
			var positions scrollPositions
			var reports []error
			state.SetAlwaysShowFocus(true)
			state.SetScrollGlide(10 * time.Second)
			state.SetScrollCoast(time.Minute)
			state.SetLongPressTime(time.Second)
			// Focus moves to what is below and back, which is pressed and dismissed, and there
			// again, where it is brought into view, adjusted, and scrolled around by a stick and
			// by a page. The button is clicked twice, and then pressed again and held until its release is made up, and what is below
			// it dragged to where it was dragged from, or onto the button, every other time, so
			// that each update the pointer leaves one for the other. One scroll area is scrolled
			// by the wheel and a touchpad and glides on as each update ends, as one does whose content
			// is asked to be shown, one is dragged, its coast stopped by the press, and one is scrolled
			// by its thumb and its track. The middle button is pressed where the pointer is left and held
			// there into the next update, a long press.
			const buttonX, buttonY = 790, 5
			const draggedY = 30
			events := []ui.InputEvent[windowID]{
				{Kind: ui.InputEventPointerEnter, Window: mainWindow},
				{Kind: ui.InputEventPointerMove, Window: mainWindow, Position: m.Vec2{X: buttonX, Y: buttonY}},
				{Kind: ui.InputEventRelease, Window: mainWindow, Button: ui.ButtonMiddle, Position: m.Vec2{X: buttonX, Y: buttonY}},
				{Kind: ui.InputEventRelease, Window: mainWindow, Button: ui.ButtonRight, Position: m.Vec2{X: buttonX, Y: draggedY}},
				{Kind: ui.InputEventRelease, Window: mainWindow, IsMadeUp: true},
				{Kind: ui.InputEventPress, Window: mainWindow, Position: m.Vec2{X: 749, Y: 1}},
				{Kind: ui.InputEventRelease, Window: mainWindow, Position: m.Vec2{X: 749, Y: 30}},
				{Kind: ui.InputEventPress, Window: mainWindow, Position: m.Vec2{X: 730, Y: 39}},
				{Kind: ui.InputEventRelease, Window: mainWindow, Position: m.Vec2{X: 735, Y: 5}},
				{Kind: ui.InputEventPress, Window: mainWindow, Position: m.Vec2{X: buttonX, Y: 95}},
				{Kind: ui.InputEventRelease, Window: mainWindow, Position: m.Vec2{X: buttonX, Y: 75}},
				{Kind: ui.InputEventPress, Window: mainWindow, Position: m.Vec2{X: buttonX, Y: buttonY}},
				{Kind: ui.InputEventRelease, Window: mainWindow, Position: m.Vec2{X: buttonX, Y: buttonY}},
				{Kind: ui.InputEventPress, Window: mainWindow, Position: m.Vec2{X: buttonX, Y: buttonY}},
				{Kind: ui.InputEventRelease, Window: mainWindow, Position: m.Vec2{X: buttonX, Y: buttonY}},
				{Kind: ui.InputEventPress, Window: mainWindow, Position: m.Vec2{X: buttonX, Y: buttonY}},
				{Kind: ui.InputEventPress, Window: mainWindow, Button: ui.ButtonRight, Position: m.Vec2{X: buttonX, Y: draggedY}},
				{Kind: ui.InputEventPointerMove, Window: mainWindow, Position: m.Vec2{X: buttonX, Y: draggedY - 10}},
				{Kind: ui.InputEventPress, Window: mainWindow, Button: ui.ButtonMiddle, Position: m.Vec2{X: buttonX, Y: draggedY - 10}},
				{Kind: ui.InputEventNavigationPress, Window: mainWindow, Action: ui.NavigationDown},
				{Kind: ui.InputEventNavigationRelease, Window: mainWindow, Action: ui.NavigationDown},
				{Kind: ui.InputEventNavigationPress, Window: mainWindow, Action: ui.NavigationNext},
				{Kind: ui.InputEventNavigationRelease, Window: mainWindow, Action: ui.NavigationNext},
				{Kind: ui.InputEventNavigationPress, Window: mainWindow, Action: ui.NavigationPress},
				{Kind: ui.InputEventNavigationRelease, Window: mainWindow, Action: ui.NavigationPress},
				{Kind: ui.InputEventNavigationPress, Window: mainWindow, Action: ui.NavigationDismiss},
				{Kind: ui.InputEventNavigationPress, Window: mainWindow, Action: ui.NavigationDown},
				{Kind: ui.InputEventNavigationPress, Window: mainWindow, Action: ui.NavigationRight},
				{Kind: ui.InputEventNavigationScroll, Window: mainWindow, ScrollDelta: m.Vec2{X: 1, Y: -1}},
				{Kind: ui.InputEventNavigationPress, Window: mainWindow, Action: ui.NavigationPageDown},
				{Kind: ui.InputEventScroll, Window: mainWindow, Position: m.Vec2{X: 680, Y: 5}, ScrollDelta: m.Vec2{X: 1, Y: 1}, InNotches: true},
				{Kind: ui.InputEventScroll, Window: mainWindow, Position: m.Vec2{X: 680, Y: 5}, ScrollDelta: m.Vec2{X: 1, Y: 1}},
				{Kind: ui.InputEventScroll, Window: mainWindow, Position: m.Vec2{X: 680, Y: 5}, ScrollDelta: m.Vec2{X: 1, Y: 1}, InNotches: true},
			}
			isWarm := false
			var earlierDragged m.Vec2
			var earlierGlided m.Vec2
			var earlierWheeled m.Vec2
			middleRelease := &events[2].Position
			lastMove := &events[17].Position
			middlePress := &events[18].Position
			update := func() {
				middleRelease.Y = middlePress.Y
				lastMove.Y = buttonY + draggedY - 10 - lastMove.Y
				middlePress.Y = lastMove.Y
				interactions = state.ApplyInput(trees, ui.Input[windowID]{Events: events, TimePassed: time.Second}, measurer{}, interactions[:0])
				focused, _ := state.Focused(mainWindow)
				// The long press and its release, the drag and the press before end, the parts of
				// scrollbars are pressed and released, two clicks come and two presses more, one is
				// left for the other, and a drag begins. Focus moves back to the button as it is
				// laid out, and then three times, and another click, a dismissal and an adjustment
				// come.
				isLeft := len(interactions) == 24+9+4 && interactions[32].Kind == ui.InteractionOut &&
					interactions[2].Kind == ui.InteractionLongPress
				inUse, _ := state.FocusInUse()
				if isWarm && (!isLeft || focused != gateFocusedID || inUse != focused || !state.IsPointerTaken(mainWindow)) {
					t.Fatalf("the interactions are %+v, the pointer taken: %v", interactions, state.IsPointerTaken(mainWindow))
				}
				tree.Reset()
				tree.SetPixelsPerUnit(test.pixelsPerUnit)
				tree.SetFloatingPointPosition(test.floating)
				tree.SetSafeArea(screen)
				declareGateScreen(tree)
				measured := tree.Visual(textVisual{}, textParams{text: "measured on its own", wraps: true}).Padding(4)
				if size := tree.Measure(measured, m.Vec2{X: 100, Y: 100}, measurer{}); size.Y == 0 {
					t.Fatal("the element measured alone has no height")
				}
				state.ReadScrollPositions(&positions)
				tree.SetScrollPositions(&positions)
				tree.LayOut(screen, measurer{})
				if _, ok := tree.Rect(100 + gateRowCount - 1); !ok {
					t.Fatal("the list's last row was not laid out")
				}
				_, onALayer := tree.Layer(23)
				_, cut := tree.Clip(24)
				_, drawn := tree.DrawOrder(25)
				if !onALayer || !cut || !drawn {
					t.Fatal("what floats and is clipped was not laid out as it should be")
				}
				tree.EndDeclaration()
				layers = tree.AppendVisualLayers(layers[:0])
				trees = append(trees[:0], placeLaidOutTree(tree, screen, layers))
				trees.SettleScrollPositions(&positions)
				state.KeepScrollPositions(&positions)
				glided, furthest, _ := tree.ScrollPosition(gateScrollAreaID + gateScrollAreaCount)
				if isWarm && (glided.X <= earlierGlided.X || glided.X >= furthest.X || glided.Y <= earlierGlided.Y || glided.Y >= furthest.Y) {
					t.Fatalf("the list of scroll areas went from %v to %v of %v, want it gliding", earlierGlided, glided, furthest)
				}
				earlierGlided = glided
				focusListPosition, _, _ := tree.ScrollPosition(gateFocusListID)
				if isWarm && focusListPosition.Y == 0 {
					t.Fatal("what has focus was not scrolled around")
				}
				if reports = tree.AppendReports(reports[:0]); len(reports) != 2 {
					t.Fatalf("the reports are %v", reports)
				}
				// It went further than by the touchpad's point, and not all of a notch.
				wheeled, _, _ := tree.ScrollPosition(gateWheeledListID)
				if movement := wheeled.Y - earlierWheeled.Y; isWarm && (movement <= 2 || movement >= 60) {
					t.Fatalf("the list that is wheeled went from %v to %v, want it gliding", earlierWheeled, wheeled)
				}
				earlierWheeled = wheeled
				dragged, _, _ := tree.ScrollPosition(gateDraggedListID)
				if isWarm && dragged.Y <= earlierDragged.Y+20 {
					t.Fatalf("the list whose content is dragged and coasts went from %v to %v", earlierDragged, dragged)
				}
				earlierDragged = dragged
				barred, _, _ := tree.ScrollPosition(gateBarredListID)
				if isWarm && (barred.X == 0 || barred.Y == 0) {
					t.Fatalf("the area with scrollbars is at %v", barred)
				}
				cursorShapes = state.SettleVisualStates(trees, cursorShapes[:0])
				requests = append(requests[:0], ui.FocusRequest[gameID, windowID]{ID: m.Some(gateButtonID), Window: mainWindow})
				state.SettleFocus(trees, requests, &settledFocus)
				state.TakeFocus(&settledFocus)
				if isWarm && (len(cursorShapes) != 1 || cursorShapes[0].Shape != ui.CursorShapePointer) {
					t.Fatalf("the cursors' shapes are %+v", cursorShapes)
				}
				drawnCount := 0
				tree.Draw(measurer{}, func(ui.DrawnElement[measurer, material]) (drawer, bool) {
					drawnCount++
					return drawer{}, true
				})
				if len(layers) == 0 || drawnCount == 0 {
					t.Fatal("the screen's visuals were not drawn")
				}
			}
			update()
			update()
			isWarm = true

			allocations := testing.AllocsPerRun(gateMeasuredRunCount, update)
			if allocations != 0 && !raceEnabled {
				t.Errorf("applying input to, declaring, laying out and drawing an unchanged screen allocated %v times, want none", allocations)
			}
		})
	}
}
