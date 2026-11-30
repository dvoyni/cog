package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// makeHoverInteraction answers the interaction of hovering, of kind, of the box of
// placeBoxes with id, the pointer at (x, y).
func makeHoverInteraction(id gameID, kind ui.InteractionKind, x, y float32) interaction {
	made := makeInteraction(id, kind, x, y)
	made.Button = ui.ButtonNone
	return made
}

// makeArrival answers the interactions of the pointer coming onto that box.
func makeArrival(id gameID, x, y float32) []interaction {
	return []interaction{makeHoverInteraction(id, ui.InteractionIn, x, y), makeHoverInteraction(id, ui.InteractionHover, x, y)}
}

// placeDisabledBox answers placeBoxes of one, disabled.
func placeDisabledBox() placedTree {
	return placeTreeOf(func(tree *tree) []element {
		return []element{declareBox(tree, 1, 10, 10).State(ui.VisualStateFlagDisabled, 0)}
	})
}

func TestThePointerArrivingStayingAndLeavingIsToldOf(t *testing.T) {
	trees := placeBoxes(2)
	player := newPlayer(t)
	player.moveTo(5, 5)
	player.expect(player.updateAll(trees), makeArrival(1, 5, 5)...)
	player.expect(player.updateAll(trees), makeHoverInteraction(1, ui.InteractionHover, 5, 5))
	player.moveTo(6, 5)
	player.expect(player.updateAll(trees), makeHoverInteraction(1, ui.InteractionHover, 6, 5))

	// v1 told of the one it came to first.
	player.moveTo(15, 5)
	player.expect(player.updateAll(trees),
		makeHoverInteraction(1, ui.InteractionOut, 15, 5),
		makeHoverInteraction(2, ui.InteractionIn, 15, 5),
		makeHoverInteraction(2, ui.InteractionHover, 15, 5),
	)

	player.moveTo(500, 5)
	player.expect(player.updateAll(trees), makeHoverInteraction(2, ui.InteractionOut, 500, 5))
	player.expect(player.updateAll(trees))
}

// Movement is handled once an update: what the pointer passes over within one is not told of.
func TestHoveringIsToldOfWhereThePointerIsAfterAllOfAnUpdatesInput(t *testing.T) {
	trees := placeBoxes(2)
	player := newPlayer(t)
	player.moveTo(5, 5)
	player.update(trees)

	player.moveTo(15, 5)
	player.leave()
	player.enter()
	player.press(ui.ButtonLeft, 15, 5)
	player.release(ui.ButtonLeft, 15, 5)
	player.moveTo(5, 5)

	player.expect(player.updateAll(trees),
		makeInteraction(2, ui.InteractionDown, 15, 5),
		makeInteraction(2, ui.InteractionUp, 15, 5),
		makeInteraction(2, ui.InteractionClick, 15, 5),
		makeHoverInteraction(1, ui.InteractionHover, 5, 5),
	)
}

// v1's TestProcessGivesOverlappingInteractionsToTopmostOnly, whose presses are tested beside
// clicks.
func TestHoveringComesAfterThePressesAndReleasesOfTheUpdate(t *testing.T) {
	trees := placeBoxes(1)
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.expect(player.updateAll(trees),
		makeInteraction(1, ui.InteractionDown, 5, 5),
		makeHoverInteraction(1, ui.InteractionIn, 5, 5),
		makeHoverInteraction(1, ui.InteractionHover, 5, 5),
	)
	player.release(ui.ButtonLeft, 5, 5)
	player.expect(player.updateAll(trees),
		makeInteraction(1, ui.InteractionUp, 5, 5),
		makeInteraction(1, ui.InteractionClick, 5, 5),
		makeHoverInteraction(1, ui.InteractionHover, 5, 5),
	)
}

// A hold keeps the pointer from nothing: what is dragged over is hovered.
func TestAButtonHeldOnAnElementLeavesWhatIsHoveredToThePointer(t *testing.T) {
	trees := placeDraggables(2)
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(trees)

	player.moveTo(15, 5)

	dropTarget := m.Some[gameID](2)
	press := m.Vec2{X: 5, Y: 5}
	player.expect(player.updateAll(trees),
		makeHoverInteraction(1, ui.InteractionOut, 15, 5),
		makeHoverInteraction(2, ui.InteractionIn, 15, 5),
		makeHoverInteraction(2, ui.InteractionHover, 15, 5),
		makeDragInteraction(1, ui.InteractionDragStart, 15, 5, press, m.Vec2{}, dropTarget),
		makeDragInteraction(1, ui.InteractionDrag, 15, 5, press, m.Vec2{X: 10}, dropTarget),
	)
}

// v1's TestProcessGivesOverlappingInteractionsToTopmostOnly, TestProcessIgnoreHitTestFalls-
// ThroughToElementBelow, TestProcessGivesNestedInteractionsToInnermostID, TestAnonymous-
// ElementDerivesInteractionToNearestIDedAncestor, TestAnonymousElementWithoutIDedAncestor-
// BlocksEverythingBelow, TestProcessUsesLayerBeforeNestingForInteractionOrder, Test-
// CoveringElementBlocksElementsBelowIt, TestCoveringElementOnlyBlocksInsideItsRect, Test-
// DisabledElementSuppressesHoverDownAndClick and TestIgnoreClipLetsPopupEscapeParent.
func TestWhatIsHoveredIsThePointersTargetUnlessItIsDisabled(t *testing.T) {
	cases := []struct {
		name    string
		x       float32
		declare func(tree *tree) []element
		// want is the one hovered, zero for none.
		want gameID
	}{
		{"of two, the upper", 5, func(tree *tree) []element {
			return []element{declareBox(tree, 1, 20, 20), declareBox(tree, 2, 10, 10)}
		}, 2},
		{"beside the upper, the lower", 15, func(tree *tree) []element {
			return []element{declareBox(tree, 1, 20, 20), declareBox(tree, 2, 10, 10)}
		}, 1},
		{"under one that ignores hit tests", 15, func(tree *tree) []element {
			return []element{declareBox(tree, 1, 20, 20), tree.Overlay(declareBox(tree, 2, 10, 10)).Width(20).Height(20).IgnoreHitTest()}
		}, 1},
		{"in one that ignores hit tests", 5, func(tree *tree) []element {
			return []element{declareBox(tree, 1, 20, 20), tree.Overlay(declareBox(tree, 2, 10, 10)).Width(20).Height(20).IgnoreHitTest()}
		}, 2},
		{"the innermost with an ID", 5, func(tree *tree) []element {
			return []element{tree.Overlay(declareBox(tree, 2, 10, 10)).ID(1)}
		}, 2},
		{"the nearest with an ID around one with none", 5, func(tree *tree) []element {
			return []element{tree.Overlay(tree.Overlay(tree.NewElement().Width(10).Height(10))).ID(1)}
		}, 1},
		{"under one with no ID", 5, func(tree *tree) []element {
			return []element{declareBox(tree, 1, 10, 10), tree.Overlay(tree.NewElement().Width(10).Height(10))}
		}, 0},
		{"the layer before the nesting", 5, func(tree *tree) []element {
			return []element{tree.Overlay(declareBox(tree, 2, 10, 10).Layer(-1)).ID(1)}
		}, 1},
		{"a disabled one", 5, func(tree *tree) []element {
			return []element{declareBox(tree, 1, 10, 10), declareBox(tree, 2, 10, 10).State(ui.VisualStateFlagDisabled, 0)}
		}, 0},
		{"one in a disabled one that is not", 5, func(tree *tree) []element {
			return []element{tree.Overlay(declareBox(tree, 2, 10, 10).State(0, ui.VisualStateFlagDisabled)).ID(1).
				State(ui.VisualStateFlagDisabled, 0)}
		}, 2},
		{"cut away", 12, func(tree *tree) []element {
			return []element{tree.Overlay(declareBox(tree, 1, 10, 10).Left(8)).Width(10).Height(10)}
		}, 0},
		{"past its parent, free of its clip", 12, func(tree *tree) []element {
			return []element{tree.Overlay(declareBox(tree, 1, 10, 10).Left(8).IgnoreClip()).Width(10).Height(10)}
		}, 1},
	}
	for _, test := range cases {
		player := newPlayer(t)
		player.moveTo(test.x, 5)
		var hovered gameID
		for _, told := range player.updateAll(placeTreeOf(test.declare)) {
			hovered = told.ID
		}
		if hovered != test.want {
			t.Errorf("%s: hovered %d, want %d", test.name, hovered, test.want)
		}
		// It looks so too, in the trees laid out next.
		placed := placeTreeOf(test.declare)
		player.state.SettleVisualStates(placedTrees{placed}, nil)
		for _, inspected := range placed.Tree.Inspect(nil).Elements {
			id, hasID := inspected.ID.Get()
			isHovered := inspected.VisualStates&ui.VisualStateFlagHovered != 0
			if hasID && test.want == id && !isHovered || test.want == 0 && isHovered {
				t.Errorf("%s: the element %d looks hovered: %v", test.name, id, isHovered)
			}
		}
	}
}

// v1's TestCaptureReleasedAfterElementBecomesDisabled.
func TestAnElementDisabledUnderThePointerIsLeft(t *testing.T) {
	enabled := placeBoxes(1)
	disabled := placeDisabledBox()
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(enabled)

	player.expect(player.updateAll(disabled),
		makeInteraction(1, ui.InteractionCancel, 5, 5),
		makeHoverInteraction(1, ui.InteractionOut, 5, 5),
	)
	player.expect(player.updateAll(disabled))

	player.expect(player.updateAll(enabled), makeArrival(1, 5, 5)...)
}

func TestAHoveredElementIsLeftHoweverThePointerComesToBeElsewhere(t *testing.T) {
	trees := placeBoxes(1)
	unreached := placeBoxes(1)
	unreached.TakesPointer = false
	cases := []struct {
		name  string
		do    func(player *player)
		trees []placedTree
	}{
		{"out of the window", func(player *player) { player.leave() }, []placedTree{trees}},
		{"locked", func(player *player) { player.lockedWindows = []windowID{mainWindow} }, []placedTree{trees}},
		{"the window closed", func(player *player) { player.closeWindow() }, []placedTree{trees}},
		{"the tree gone", func(*player) {}, nil},
		{"the element gone", func(*player) {}, []placedTree{placeTreeOf(func(*tree) []element { return nil })}},
		{"the tree out of reach", func(*player) {}, []placedTree{unreached}},
		{"covered", func(*player) {}, []placedTree{placeTreeOf(func(tree *tree) []element {
			return []element{declareBox(tree, 1, 10, 10), tree.NewElement().Width(10).Height(10)}
		})}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			player := newPlayer(t)
			player.moveTo(5, 5)
			player.update(trees)

			test.do(player)

			player.expect(player.updateAll(test.trees...), makeHoverInteraction(1, ui.InteractionOut, 5, 5))
			player.expect(player.updateAll(test.trees...))
		})
	}
}

// The pointer comes back to one it was on before it left the window, and to one under a
// pointer freed.
func TestAnElementIsComeOntoAgain(t *testing.T) {
	trees := placeBoxes(1)
	player := newPlayer(t)
	player.moveTo(5, 5)
	player.update(trees)

	player.leave()
	player.update(trees)
	player.enter()
	player.expect(player.updateAll(trees), makeArrival(1, 5, 5)...)

	player.lockedWindows = []windowID{mainWindow}
	player.update(trees)
	player.lockedWindows = nil
	player.expect(player.updateAll(trees), makeArrival(1, 5, 5)...)
}

// It is told of with where it is now, in the units of its screen, or where it last was.
func TestAnElementLeftIsToldOfWhereItIsOrLastWas(t *testing.T) {
	first := placeBoxes(1)
	moved := placeTreeOf(func(tree *tree) []element { return []element{declareBox(tree, 1, 20, 20).Left(100)} })
	moved.PointsToUnits = m.Scaling2x3(2, 2)
	gone := placeTreeOf(func(*tree) []element { return nil })
	player := newPlayer(t)
	player.moveTo(5, 5)
	player.update(first)
	player.expect(player.updateAll(moved), interaction{
		ID: 1, Kind: ui.InteractionOut, Button: ui.ButtonNone, Position: m.Vec2{X: 10, Y: 10}, Rect: m.Rect{X: 100, Width: 20, Height: 20},
	})

	player.moveTo(55, 5)
	at := interaction{ID: 1, Button: ui.ButtonNone, Position: m.Vec2{X: 110, Y: 10}, Rect: m.Rect{X: 100, Width: 20, Height: 20}}
	in, hover, out := at, at, at
	in.Kind = ui.InteractionIn
	hover.Kind = ui.InteractionHover
	out.Kind = ui.InteractionOut
	out.Position = m.Vec2{X: 112, Y: 10}
	player.expect(player.updateAll(moved), in, hover)
	player.moveTo(56, 5)
	player.expect(player.updateAll(gone), out)
}

func TestElementsWithOneIDAreHoveredAsOne(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element {
		return []element{tree.Horizontal(declareBox(tree, 1, 10, 10), declareBox(tree, 1, 10, 10))}
	})
	player := newPlayer(t)
	player.moveTo(5, 5)
	player.update(trees)

	player.moveTo(15, 5)

	player.expect(player.updateAll(trees), interaction{
		ID: 1, Kind: ui.InteractionHover, Button: ui.ButtonNone, Position: m.Vec2{X: 15, Y: 5}, Rect: m.Rect{X: 10, Width: 10, Height: 10},
	})
}

func TestEachWindowsPointerHoversOnItsOwn(t *testing.T) {
	onMain := placeBoxes(1)
	onOther := placeBoxesElsewhere(2)
	player := newPlayer(t)
	player.moveTo(5, 5)
	player.window = otherWindow
	player.enter()
	player.moveTo(15, 5)
	player.expect(player.updateAll(onMain, onOther),
		makeHoverInteraction(1, ui.InteractionIn, 5, 5),
		makeHoverInteraction(1, ui.InteractionHover, 5, 5),
		makeHoverInteraction(2, ui.InteractionIn, 15, 5),
		makeHoverInteraction(2, ui.InteractionHover, 15, 5),
	)

	player.closeWindow()
	player.expect(player.updateAll(onMain, onOther),
		makeHoverInteraction(1, ui.InteractionHover, 5, 5),
		makeHoverInteraction(2, ui.InteractionOut, 15, 5),
	)

	// Nothing is left of it for a window of that name opened since.
	player.enter()
	arrival := makeArrival(1, 0, 0)
	player.expect(player.updateAll(onOther), append([]interaction{makeHoverInteraction(1, ui.InteractionOut, 5, 5)}, arrival...)...)
}

// v1's TestAnonymousChildrenInheritInteractiveContainerState.
func TestWhatIsUnderThePointerLooksHoveredWithWhatIsInsideItButWhatFloats(t *testing.T) {
	declare := func(tree *tree) []element {
		return []element{tree.Horizontal(
			declareNamed(tree, "hovered").ID(1).Children(tree.Vertical(
				declareNamed(tree, "inside"),
				ui.WithFloating(declareNamed(tree, "anchor"), declareNamed(tree, "floating")),
				declareNamed(tree, "never hovered").State(0, ui.VisualStateFlagHovered),
			)),
			declareNamed(tree, "another").ID(2),
			declareNamed(tree, "of the same ID").ID(1),
		)}
	}
	const hovered = ui.VisualStateFlagHovered
	const pressed = ui.VisualStateFlagPressed
	player := newPlayer(t)
	player.moveTo(5, 5)
	player.update(placeTreeOf(declare))
	expectStates(t, player.settleAndDraw(placeTreeOf(declare)), hovered, hovered, hovered, 0, 0, 0, hovered)

	player.press(ui.ButtonLeft, 5, 5)
	player.update(placeTreeOf(declare))
	expectStates(t, player.settleAndDraw(placeTreeOf(declare)),
		hovered|pressed, hovered|pressed, hovered|pressed, 0, pressed, 0, hovered|pressed)

	// The holder stays pressed, and what the pointer is over is hovered.
	player.moveTo(15, 5)
	player.update(placeTreeOf(declare))
	expectStates(t, player.settleAndDraw(placeTreeOf(declare)), pressed, pressed, pressed, 0, pressed, hovered, pressed)

	player.release(ui.ButtonLeft, 500, 500)
	player.update(placeTreeOf(declare))
	expectStates(t, player.settleAndDraw(placeTreeOf(declare)), 0, 0, 0, 0, 0, 0, 0)
}

// It is found in the trees just laid out, not in those the input was applied to: the pointer
// is told to be over the other only by the next update.
func TestWhatIsLaidOutUnderAStillPointerLooksHoveredAtOnce(t *testing.T) {
	declareAt := func(left float32) func(tree *tree) []element {
		return func(tree *tree) []element {
			return []element{declareNamed(tree, "moving").ID(1).Left(left), declareNamed(tree, "staying").ID(2).Left(100)}
		}
	}
	player := newPlayer(t)
	player.moveTo(5, 5)
	player.expect(player.updateAll(placeTreeOf(declareAt(50))))
	expectStates(t, player.settleAndDraw(placeTreeOf(declareAt(50))), 0, 0)

	expectStates(t, player.settleAndDraw(placeTreeOf(declareAt(0))), ui.VisualStateFlagHovered, 0)

	// As one that moved from under it does not.
	player.expect(player.updateAll(placeTreeOf(declareAt(0))), makeArrival(1, 5, 5)...)
	expectStates(t, player.settleAndDraw(placeTreeOf(declareAt(50))), 0, 0)
}

func TestADisabledElementUnderThePointerLooksHoveredInNothingItsIDHas(t *testing.T) {
	player := newPlayer(t)
	player.moveTo(5, 5)
	declare := func(tree *tree) []element {
		return []element{tree.Horizontal(
			declareNamed(tree, "disabled").ID(1).State(ui.VisualStateFlagDisabled, 0),
			declareNamed(tree, "of the same ID").ID(1),
		)}
	}
	player.update(placeTreeOf(declare))
	expectStates(t, player.settleAndDraw(placeTreeOf(declare)), ui.VisualStateFlagDisabled, 0)

	player.moveTo(15, 5)
	player.update(placeTreeOf(declare))
	expectStates(t, player.settleAndDraw(placeTreeOf(declare)), ui.VisualStateFlagDisabled, ui.VisualStateFlagHovered)
}

func TestNothingLooksHoveredByAPointerOutsideItsWindowOrLocked(t *testing.T) {
	declare := func(tree *tree) []element { return []element{declareNamed(tree, "box").ID(1)} }
	player := newPlayer(t)
	player.moveTo(5, 5)
	player.leave()
	player.update(placeTreeOf(declare))
	expectStates(t, player.settleAndDraw(placeTreeOf(declare)), 0)

	player.enter()
	player.lockedWindows = []windowID{mainWindow}
	player.update(placeTreeOf(declare))
	expectStates(t, player.settleAndDraw(placeTreeOf(declare)), 0)

	player.lockedWindows = nil
	player.update(placeTreeOf(declare))
	expectStates(t, player.settleAndDraw(placeTreeOf(declare)), ui.VisualStateFlagHovered)
	// Each pointer, one window's elements alone.
	elsewhere := placeTreeOf(declare)
	elsewhere.Window = otherWindow
	expectStates(t, player.settleAndDraw(elsewhere), 0)
}

func TestTheParamsForHoveredAreDrawnUnderThePointer(t *testing.T) {
	player := newPlayer(t)
	player.moveTo(5, 5)
	declare := func(tree *tree) []element {
		return []element{declareNamed(tree, "away").ID(1).
			StateParams(ui.VisualStateFlagHovered, pictureParams{name: "under the pointer"})}
	}
	player.update(placeTreeOf(declare))

	expectPicturesDrawn(t, player.settleAndDraw(placeTreeOf(declare)), "under the pointer")
}
