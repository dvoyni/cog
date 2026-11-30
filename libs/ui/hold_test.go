package ui_test

import (
	"math"
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// loseFocus has the player's window lose the keys.
func (p *player) loseFocus() {
	p.events = append(p.events, ui.InputEvent[windowID]{Kind: ui.InputEventFocusLoss, Window: p.window})
}

// placeDraggables answers what placeBoxes does, the boxes draggable.
func placeDraggables(count int) placedTree {
	return placeTreeOf(func(tree *tree) []element {
		row := tree.Horizontal()
		for _, box := range declareBoxes(tree, count, 10, 10) {
			row.Children(box.Draggable())
		}
		return []element{row}
	})
}

// makeDragInteraction answers makeInteraction of a drag pressed at press, which moved by
// movement and is over the element with dropTarget.
func makeDragInteraction(id gameID, kind ui.InteractionKind, x, y float32, press, movement m.Vec2, dropTarget m.Maybe[gameID]) interaction {
	made := makeInteraction(id, kind, x, y)
	made.PressPosition = press
	made.Movement = movement
	made.DropTarget = dropTarget
	return made
}

func TestADragIsToldOfInEveryUpdateFromThatItBeginsInToThatBeforeItsRelease(t *testing.T) {
	trees := placeDraggables(3)
	press := m.Vec2{X: 5, Y: 5}
	player := newPlayer(t)

	player.press(ui.ButtonLeft, 5, 5)
	player.expect(player.update(trees), makeInteraction(1, ui.InteractionDown, 5, 5))

	// Four points are no drag.
	player.moveTo(9, 5)
	player.expect(player.update(trees))

	// Moves are handled together, and the movement is all since the press.
	player.moveTo(12, 5)
	player.moveTo(15, 7)
	player.expect(player.update(trees),
		makeDragInteraction(1, ui.InteractionDragStart, 15, 7, press, m.Vec2{}, m.Some[gameID](2)),
		makeDragInteraction(1, ui.InteractionDrag, 15, 7, press, m.Vec2{X: 10, Y: 2}, m.Some[gameID](2)),
	)

	player.expect(player.update(trees), makeDragInteraction(1, ui.InteractionDrag, 15, 7, press, m.Vec2{}, m.Some[gameID](2)))

	// Back where it was pressed it is a drag still, and outside the window too.
	player.moveTo(6, 5)
	player.expect(player.update(trees), makeDragInteraction(1, ui.InteractionDrag, 6, 5, press, m.Vec2{X: -9, Y: -2}, m.Some[gameID](1)))
	player.leave()
	player.moveTo(-10, 5)
	player.expect(player.update(trees), makeDragInteraction(1, ui.InteractionDrag, -10, 5, press, m.Vec2{X: -16}, m.Maybe[gameID]{}))
	player.enter()

	player.release(ui.ButtonLeft, 6, 6)
	player.expect(player.update(trees),
		makeDragInteraction(1, ui.InteractionDragEnd, 6, 6, press, m.Vec2{X: 16, Y: 1}, m.Some[gameID](1)),
		makeInteraction(1, ui.InteractionUp, 6, 6),
	)
	player.expect(player.update(trees))
}

// Released past the threshold in the update of the press or the one after, as a flick is.
func TestADragThatNoUpdateEndsWithBeginsAndEnds(t *testing.T) {
	trees := placeDraggables(3)
	player := newPlayer(t)

	player.press(ui.ButtonLeft, 5, 5)
	player.release(ui.ButtonLeft, 25, 5)

	press := m.Vec2{X: 5, Y: 5}
	player.expect(player.update(trees),
		makeInteraction(1, ui.InteractionDown, 5, 5),
		makeDragInteraction(1, ui.InteractionDragStart, 25, 5, press, m.Vec2{}, m.Some[gameID](3)),
		makeDragInteraction(1, ui.InteractionDragEnd, 25, 5, press, m.Vec2{X: 20}, m.Some[gameID](3)),
		makeInteraction(1, ui.InteractionUp, 25, 5),
	)
}

func TestADraggableElementReleasedWithinTheThresholdIsClicked(t *testing.T) {
	trees := placeDraggables(1)
	player := newPlayer(t)

	player.press(ui.ButtonLeft, 2, 2)
	player.release(ui.ButtonLeft, 6, 2)

	player.expect(player.update(trees),
		makeInteraction(1, ui.InteractionDown, 2, 2),
		makeInteraction(1, ui.InteractionUp, 6, 2),
		makeInteraction(1, ui.InteractionClick, 6, 2),
	)
}

func TestOnlyTheHoldingElementDragsAndOnlyOneThatIsDraggable(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element {
		return []element{tree.Overlay(
			tree.Button(2).Width(10).Height(10),
			// With no ID it is the panel that holds the button.
			tree.NewElement().Left(20).Width(10).Height(10),
		).ID(1).Width(100).Height(100).Draggable()}
	})
	countDrags := func(x float32) map[gameID]int {
		player := newPlayer(t)
		player.press(ui.ButtonLeft, x, 5)
		player.update(trees)
		player.moveTo(x+50, 5)
		counts := map[gameID]int{}
		for _, interaction := range player.update(trees) {
			counts[interaction.ID]++
		}
		return counts
	}

	if counts := countDrags(5); len(counts) != 0 {
		t.Errorf("a button in a draggable panel was dragged: %v", counts)
	}
	if counts := countDrags(25); counts[1] != 2 || len(counts) != 1 {
		t.Errorf("what has no ID in a draggable panel dragged %v, want the panel", counts)
	}
}

func TestEachButtonDragsOnItsOwn(t *testing.T) {
	trees := placeDraggables(2)
	player := newPlayer(t)
	player.press(ui.ButtonRight, 8, 5)
	player.press(ui.ButtonMiddle, 12, 5)
	player.update(trees)

	// Each is told of its own movement, the first pressed first.
	player.moveTo(13, 5)
	right := m.Vec2{X: 8, Y: 5}
	var kinds []ui.InteractionKind
	for _, interaction := range player.update(trees) {
		kinds = append(kinds, interaction.Kind)
		if interaction.Button != ui.ButtonRight || interaction.PressPosition != right {
			t.Errorf("told of %+v, want the right button's drag alone", interaction)
		}
	}
	if len(kinds) != 2 {
		t.Errorf("told of %v, want a drag's start and the drag", kinds)
	}

	player.moveTo(25, 5)
	told := player.update(trees)
	if len(told) != 3 || told[0].Button != ui.ButtonRight || told[0].Movement != (m.Vec2{X: 12}) ||
		told[2].Button != ui.ButtonMiddle || told[2].Movement != (m.Vec2{X: 13}) {
		t.Errorf("told of %+v, want both buttons' drags", told)
	}
}

// Each is told of where its own window's pointer is.
func TestADragFollowsThePointerOfItsWindow(t *testing.T) {
	onMain := placeDraggables(1)
	onOther := placeDraggables(1)
	onOther.Window = otherWindow
	onOther.Screen = 1
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.window = otherWindow
	player.enter()
	player.press(ui.ButtonRight, 5, 5)
	player.update(onMain, onOther)

	player.moveTo(25, 5)
	told := player.update(onMain, onOther)
	if len(told) != 2 || told[0].Button != ui.ButtonRight || told[1].Button != ui.ButtonRight {
		t.Errorf("told of %+v, want the other window's drag alone", told)
	}
}

// Its threshold is in the window's points, and what is told in the units of the screen, as
// its camera shows it now.
func TestADragIsToldOfInTheUnitsOfTheScreen(t *testing.T) {
	trees := placeDraggables(1)
	trees.PointsToUnits = m.Scaling2x3(0.5, 0.5)
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 4, 4)
	player.update(trees)

	player.moveTo(8, 4)
	player.expect(player.update(trees))
	player.moveTo(14, 4)
	told := player.update(trees)
	if len(told) != 2 || told[1].Position != (m.Vec2{X: 7, Y: 2}) || told[1].PressPosition != (m.Vec2{X: 2, Y: 2}) || told[1].Movement != (m.Vec2{X: 5}) {
		t.Errorf("the drag is told of as %+v", told)
	}

	// A camera that moves moves no pointer.
	trees.PointsToUnits = m.Translation2x3(100, 0)
	player.moveTo(16, 4)
	told = player.update(trees)
	if len(told) != 1 || told[0].Position != (m.Vec2{X: 116, Y: 4}) || told[0].Movement != (m.Vec2{X: 2}) {
		t.Errorf("as the camera moved, the drag is told of as %+v", told)
	}
}

func TestADragsDropTargetIsTheTargetUnderThePointer(t *testing.T) {
	declare := func(tree *tree, dragged element) []element {
		return []element{
			declareBox(tree, 1, 10, 10).Draggable(),
			tree.Horizontal(
				declareBox(tree, 2, 10, 10).State(ui.VisualStateFlagDisabled, 0),
				tree.NewElement().Width(10).Height(10),
			).Left(20),
			dragged,
		}
	}
	findDropTarget := func(x float32, dragged func(tree *tree) element) m.Maybe[gameID] {
		player := newPlayer(t)
		player.press(ui.ButtonLeft, 5, 5)
		trees := placeTreeOf(func(tree *tree) []element { return declare(tree, dragged(tree)) })
		player.update(trees)
		player.moveTo(x, 5)
		told := player.update(trees)
		return told[len(told)-1].DropTarget
	}
	none := func(*tree) element { return element{} }
	underThePointer := func(tree *tree) element { return declareBox(tree, 3, 10, 10).Left(20) }

	cases := []struct {
		name    string
		x       float32
		dragged func(tree *tree) element
		want    m.Maybe[gameID]
	}{
		{"a disabled element", 25, none, m.Some[gameID](2)},
		{"one with no ID", 35, none, m.Maybe[gameID]{}},
		{"nothing", 500, none, m.Maybe[gameID]{}},
		{"what is declared under the pointer", 25, underThePointer, m.Some[gameID](3)},
		{"what lies beneath it, ignoring hit tests", 25, func(tree *tree) element { return underThePointer(tree).IgnoreHitTest() }, m.Some[gameID](2)},
	}
	for _, test := range cases {
		if got := findDropTarget(test.x, test.dragged); got != test.want {
			t.Errorf("over %s the drop target is %+v, want %+v", test.name, got, test.want)
		}
	}
}

func TestADragThatOutlivesItsElementCarriesOnWithTheLastRectangleItHad(t *testing.T) {
	moved := placeTreeOf(func(tree *tree) []element { return []element{declareBox(tree, 1, 20, 20).Left(2).Draggable()} })
	gone := placeTreeOf(func(tree *tree) []element { return nil })
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(placeDraggables(1))
	player.moveTo(15, 5)
	player.update(moved)

	expectTold := func(told []interaction, kinds ...ui.InteractionKind) {
		t.Helper()
		if len(told) != len(kinds) {
			t.Fatalf("told of %+v, want %v", told, kinds)
		}
		for index, interaction := range told {
			if interaction.Kind != kinds[index] || interaction.ID != 1 || interaction.Rect != (m.Rect{X: 2, Width: 20, Height: 20}) {
				t.Errorf("told of %+v, want kind %d with the last rectangle", interaction, kinds[index])
			}
		}
	}
	expectTold(player.update(gone), ui.InteractionDrag)
	player.moveTo(20, 5)
	expectTold(player.update(gone), ui.InteractionDrag)
	player.release(ui.ButtonLeft, 5, 5)
	expectTold(player.update(gone), ui.InteractionDragEnd, ui.InteractionUp)
}

// It begins though its element is gone, or is no longer declared draggable.
func TestWhetherAButtonDragsIsSettledAsItIsPressed(t *testing.T) {
	for name, trees := range map[string]placedTree{
		"gone":                  placeTreeOf(func(tree *tree) []element { return nil }),
		"no longer draggable":   placeBoxes(1),
		"draggable all along":   placeDraggables(1),
		"moved under the press": placeTreeOf(func(tree *tree) []element { return []element{declareBox(tree, 2, 30, 30)} }),
	} {
		player := newPlayer(t)
		player.press(ui.ButtonLeft, 5, 5)
		player.update(placeDraggables(1))
		player.moveTo(20, 5)
		if told := player.update(trees); len(told) != 2 || told[0].Kind != ui.InteractionDragStart || told[0].ID != 1 {
			t.Errorf("%s, it told of %+v, want the drag", name, told)
		}
	}

	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(placeBoxes(1))
	player.moveTo(20, 5)
	player.expect(player.update(placeDraggables(1)))
}

func TestTheDragThresholdIsSet(t *testing.T) {
	trees := placeDraggables(1)
	player := newPlayer(t)
	player.state.SetDragThreshold(2)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(trees)
	player.moveTo(7, 5)
	player.expect(player.update(trees))

	player.moveTo(5, 7.1)
	if told := player.update(trees); len(told) != 2 {
		t.Errorf("past the threshold, told of %+v, want a drag's beginning", told)
	}

	// Zero is the default again.
	player.state.SetDragThreshold(0)
	player.release(ui.ButtonLeft, 5, 5)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(trees)
	player.moveTo(5, 8.9)
	player.expect(player.update(trees))

	for _, points := range []float32{-1, float32(math.NaN()), float32(math.Inf(1)), float32(math.Inf(-1))} {
		expectPanic(t, "ui: ", func() { player.state.SetDragThreshold(points) })
	}
}

// Each case is a hold lost without a release: one Cancel comes of it, and nothing after.
func TestALostHoldEndsWithOneCancel(t *testing.T) {
	disabled := func(tree *tree) []element {
		return []element{tree.Horizontal(
			declareBox(tree, 1, 10, 10).State(ui.VisualStateFlagDisabled, 0),
			declareBox(tree, 2, 10, 10),
		)}
	}
	cases := []struct {
		name string
		// lose loses the hold, in the update after that of the press.
		lose func(player *player) placedTree
		// isPointerGone is whether the pointer is too.
		isPointerGone bool
	}{
		{"the focus lost", func(player *player) placedTree {
			player.loseFocus()
			return placeDraggables(2)
		}, false},
		{"another window's focus lost", func(player *player) placedTree {
			player.window = otherWindow
			player.loseFocus()
			player.window = mainWindow
			return placeDraggables(2)
		}, false},
		{"the cursor locked", func(player *player) placedTree {
			player.lockedWindows = []windowID{mainWindow}
			return placeDraggables(2)
		}, true},
		{"the window closed", func(player *player) placedTree {
			player.closeWindow()
			return placeDraggables(2)
		}, true},
		{"the element disabled", func(*player) placedTree { return placeTreeOf(disabled) }, false},
	}
	for _, test := range cases {
		for _, isDragged := range []bool{false, true} {
			player := newPlayer(t)
			player.press(ui.ButtonRight, 5, 5)
			player.update(placeDraggables(2))
			x := float32(6)
			if isDragged {
				x = 15
			}
			player.moveTo(x, 5)
			player.update(placeDraggables(2))

			trees := test.lose(player)
			told := player.update(trees)

			want := makeInteraction(1, ui.InteractionCancel, x, 5)
			want.Button = ui.ButtonRight
			if len(told) != 1 || told[0] != want {
				t.Errorf("%s, dragged: %v: told of %+v, want %+v", test.name, isDragged, told, want)
			}
			if got := player.state.IsPointerTaken(mainWindow); got == test.isPointerGone {
				t.Errorf("%s: the pointer over the elements is taken: %v", test.name, got)
			}
			player.lockedWindows = nil
			player.moveTo(5, 5)
			player.release(ui.ButtonRight, 5, 5)
			if told := player.update(trees); len(told) != 0 {
				t.Errorf("%s, dragged: %v: after it, told of %+v", test.name, isDragged, told)
			}
			player.moveTo(500, 500)
			player.update(trees)
			expectStates(t, player.settleAndDraw(placeTreeOf(func(tree *tree) []element {
				return []element{declareNamed(tree, "held before").ID(1)}
			})), 0)
		}
	}
}

// The release the focus's loss brings comes after it, and is no click.
func TestTheReleaseThatFollowsALossOfTheFocusReportsNothing(t *testing.T) {
	trees := placeBoxes(1)
	player := newPlayer(t)

	player.press(ui.ButtonLeft, 5, 5)
	player.loseFocus()
	player.release(ui.ButtonLeft, 5, 5)
	player.press(ui.ButtonLeft, 6, 6)

	player.expect(player.update(trees),
		makeInteraction(1, ui.InteractionDown, 5, 5),
		makeInteraction(1, ui.InteractionCancel, 5, 5),
		makeInteraction(1, ui.InteractionDown, 6, 6),
	)
}

func TestWhatIsNotLostIsHeldStill(t *testing.T) {
	onMain := placeBoxes(1)
	onOther := placeBoxesElsewhere(2)
	for name, lose := range map[string]func(player *player){
		"closing":         (*player).closeWindow,
		"locking":         func(player *player) { player.lockedWindows = []windowID{otherWindow} },
		"pressing others": func(player *player) { player.press(ui.ButtonRight, 15, 5) },
	} {
		player := newPlayer(t)
		player.press(ui.ButtonLeft, 5, 5)
		player.window = otherWindow
		player.enter()
		player.press(ui.ButtonMiddle, 15, 5)
		player.update(onMain, onOther)

		lose(player)
		player.update(onMain, onOther)
		player.window = mainWindow
		player.release(ui.ButtonLeft, 5, 5)

		told := player.update(onMain, onOther)
		if len(told) != 2 || told[1].Kind != ui.InteractionClick {
			t.Errorf("%s in another window, the release told of %+v, want a click", name, told)
		}
	}
}

// An element is disabled where every one with its ID is.
func TestAHoldIsKeptWhileOneOfTheElementsWithItsIDIsNotDisabled(t *testing.T) {
	declareShared := func(areBothDisabled bool) placedTree {
		return placeTreeOf(func(tree *tree) []element {
			second := declareBox(tree, 1, 10, 10)
			if areBothDisabled {
				second.State(ui.VisualStateFlagDisabled, 0)
			}
			return []element{tree.Horizontal(declareBox(tree, 1, 10, 10).State(ui.VisualStateFlagDisabled, 0), second)}
		})
	}
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 15, 5)
	if told := player.update(declareShared(false)); len(told) != 1 {
		t.Fatalf("the press told of %+v", told)
	}
	player.expect(player.update(declareShared(false)))

	// In another window or where the pointer does not reach, none counts.
	elsewhere := placeBoxes(1)
	elsewhere.Window = otherWindow
	unreached := placeBoxes(1)
	unreached.TakesPointer = false
	told := player.update(elsewhere, unreached, declareShared(true))
	if len(told) != 1 || told[0].Kind != ui.InteractionCancel {
		t.Errorf("as all are disabled, told of %+v, want a cancel", told)
	}
}

// TestALostHoldLeavesTheOthersInTheirOrder loses the one of three in the middle.
func TestALostHoldLeavesTheOthersInTheirOrder(t *testing.T) {
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.press(ui.ButtonRight, 15, 5)
	player.press(ui.ButtonMiddle, 25, 5)
	player.update(placeBoxes(3))

	want := makeInteraction(2, ui.InteractionCancel, 25, 5)
	want.Button = ui.ButtonRight
	player.expect(player.update(placeTreeOf(func(tree *tree) []element {
		boxes := declareBoxes(tree, 3, 10, 10)
		boxes[1].State(ui.VisualStateFlagDisabled, 0)
		return []element{tree.Horizontal(boxes...)}
	})), want)

	player.loseFocus()
	told := player.update(placeBoxes(3))
	if len(told) != 2 || told[0].Button != ui.ButtonLeft || told[1].Button != ui.ButtonMiddle {
		t.Errorf("told of %+v, want the first and the third cancelled", told)
	}
}

func TestASecondClickSoonAfterAnotherIsADoubleOne(t *testing.T) {
	trees := placeBoxes(1)
	player := newPlayer(t)
	click := func(x float32) {
		player.press(ui.ButtonLeft, x, 5)
		player.release(ui.ButtonLeft, x, 5)
	}

	click(2)
	click(6)
	click(6)
	click(6)
	click(6)

	var kinds []ui.InteractionKind
	for _, interaction := range player.update(trees) {
		if interaction.Kind == ui.InteractionClick || interaction.Kind == ui.InteractionDoubleClick {
			kinds = append(kinds, interaction.Kind)
		}
	}
	const click1, double = ui.InteractionClick, ui.InteractionDoubleClick
	want := []ui.InteractionKind{click1, click1, double, click1, click1, double, click1}
	if !slices.Equal(kinds, want) {
		t.Errorf("five clicks are %v, want %v", kinds, want)
	}
}

func TestADoubleClickComesLastAndCarriesWhatItsClickDoes(t *testing.T) {
	trees := placeBoxes(1)
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.release(ui.ButtonLeft, 5, 5)
	player.update(trees)
	player.press(ui.ButtonLeft, 6, 5)
	player.release(ui.ButtonLeft, 7, 5)

	player.expect(player.update(trees),
		makeInteraction(1, ui.InteractionDown, 6, 5),
		makeInteraction(1, ui.InteractionUp, 7, 5),
		makeInteraction(1, ui.InteractionClick, 7, 5),
		makeInteraction(1, ui.InteractionDoubleClick, 7, 5),
	)
}

func TestAClickIsNoDoubleOneUnlessTheOneBeforeItFits(t *testing.T) {
	trees := placeBoxes(2)
	onOther := placeBoxesElsewhere(1)
	gone := placeTreeOf(func(tree *tree) []element { return nil })
	press := func(player *player, button ui.PointerButton, x float32) {
		player.press(button, x, 5)
		player.update(trees, onOther)
		player.release(button, x, 5)
	}
	cases := []struct {
		name    string
		between func(player *player)
		// clicks clicks again, a left click at 5 where it is nil.
		click func(player *player)
		want  bool
	}{
		{"at once", nil, nil, true},
		{"as long after as may be", func(player *player) { player.timePassed = 500 * time.Millisecond }, nil, true},
		{"too long after", func(player *player) { player.timePassed = 501 * time.Millisecond }, nil, false},
		{"too long after in all", func(player *player) {
			player.timePassed = 300 * time.Millisecond
			player.update(trees, onOther)
		}, nil, false},
		{"as far off as may be", nil, func(player *player) { press(player, ui.ButtonLeft, 9) }, true},
		{"too far off", nil, func(player *player) { press(player, ui.ButtonLeft, 9.5) }, false},
		{"on another element", nil, func(player *player) { press(player, ui.ButtonLeft, 12) }, false},
		{"by another button", nil, func(player *player) { press(player, ui.ButtonRight, 5) }, false},
		{"in another window", nil, func(player *player) {
			player.window = otherWindow
			player.enter()
			press(player, ui.ButtonLeft, 5)
		}, false},
		{"after a press of another button", func(player *player) {
			player.press(ui.ButtonRight, 5, 5)
			player.release(ui.ButtonRight, 5, 5)
		}, nil, false},
		{"after a press over nothing", func(player *player) {
			player.press(ui.ButtonLeft, 5, 500)
			player.release(ui.ButtonLeft, 5, 500)
		}, nil, false},
		{"after a press that was no click", func(player *player) {
			player.press(ui.ButtonLeft, 5, 5)
			player.release(ui.ButtonLeft, 5, 500)
		}, nil, false},
		{"after it was gone for a while", func(player *player) {
			player.update(gone)
		}, nil, true},
	}
	for _, test := range cases {
		player := newPlayer(t)
		press(player, ui.ButtonLeft, 5)
		player.update(trees, onOther)
		if test.between != nil {
			test.between(player)
		}
		if test.click != nil {
			test.click(player)
		} else {
			press(player, ui.ButtonLeft, 5)
		}
		player.timePassed = 0
		told := player.update(trees, onOther)
		isDouble := len(told) > 0 && told[len(told)-1].Kind == ui.InteractionDoubleClick
		if isDouble != test.want {
			t.Errorf("a click %s is double: %v, want %v, told of %+v", test.name, isDouble, test.want, told)
		}
	}
}

// Pressed as close by as may be.
func TestAClickOnAnotherElementIsNoDoubleOne(t *testing.T) {
	trees := placeBoxes(2)
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 8, 5)
	player.release(ui.ButtonLeft, 8, 5)
	player.press(ui.ButtonLeft, 12, 5)
	player.release(ui.ButtonLeft, 12, 5)

	told := player.update(trees)
	if last := told[len(told)-1]; last.Kind != ui.InteractionClick || last.ID != 2 {
		t.Errorf("told of %+v last, want a click of the second", last)
	}
}

// The time counts from the press of the first to the press of the second.
func TestTheTimeOfADoubleClickIsFromPressToPress(t *testing.T) {
	trees := placeBoxes(1)
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(trees)
	player.timePassed = 300 * time.Millisecond
	player.release(ui.ButtonLeft, 5, 5)
	player.update(trees)
	player.timePassed = 200 * time.Millisecond
	player.press(ui.ButtonLeft, 5, 5)
	player.update(trees)
	player.timePassed = time.Second
	player.release(ui.ButtonLeft, 5, 5)

	if told := player.update(trees); len(told) != 3 || told[2].Kind != ui.InteractionDoubleClick {
		t.Errorf("told of %+v, want a double click", told)
	}
}

func TestTheTimeOfADoubleClickIsSet(t *testing.T) {
	trees := placeBoxes(1)
	player := newPlayer(t)
	countAfter := func(duration time.Duration) int {
		player.timePassed = time.Hour
		player.update(trees)
		player.timePassed = 0
		player.press(ui.ButtonLeft, 5, 5)
		player.release(ui.ButtonLeft, 5, 5)
		player.update(trees)
		player.timePassed = duration
		player.press(ui.ButtonLeft, 5, 5)
		player.release(ui.ButtonLeft, 5, 5)
		return len(player.update(trees)) - 3
	}

	player.state.SetDoubleClickTime(time.Second)
	if countAfter(time.Second) != 1 || countAfter(time.Second+1) != 0 {
		t.Error("the time set is not the longest a double click takes")
	}
	player.state.SetDoubleClickTime(0)
	if countAfter(500*time.Millisecond) != 1 || countAfter(501*time.Millisecond) != 0 {
		t.Error("zero is not 500 ms")
	}
	expectPanic(t, "-1ns", func() { player.state.SetDoubleClickTime(-1) })
}

// The drag before it was no click either.
func TestADragIsNoPartOfADoubleClick(t *testing.T) {
	trees := placeDraggables(1)
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 2, 5)
	player.release(ui.ButtonLeft, 2, 5)
	player.press(ui.ButtonLeft, 2, 5)
	player.release(ui.ButtonLeft, 8, 5)
	told := player.update(trees)
	if last := told[len(told)-1]; last.Kind != ui.InteractionUp {
		t.Errorf("a drag after a click ends with %+v, want Up", last)
	}

	player.press(ui.ButtonLeft, 2, 5)
	player.release(ui.ButtonLeft, 2, 5)
	told = player.update(trees)
	if last := told[len(told)-1]; last.Kind != ui.InteractionClick {
		t.Errorf("a click after a drag ends with %+v, want Click", last)
	}
}
