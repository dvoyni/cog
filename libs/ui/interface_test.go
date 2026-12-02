package ui_test

import (
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

type interaction = ui.Interaction[gameID]

// player is a player's input to an interface: it applies an update's at a time.
type player struct {
	t             *testing.T
	state         ui.Interface[gameID, windowID, measurer, drawer, material]
	window        windowID
	events        []ui.InputEvent[windowID]
	lockedWindows []windowID
	// timePassed is what every update takes.
	timePassed   time.Duration
	interactions []interaction
	// measuring is what input is applied with.
	measuring measurer
}

// newPlayer answers a player whose pointer is in the main window.
func newPlayer(t *testing.T) *player {
	player := &player{t: t, window: mainWindow}
	player.enter()
	return player
}

func (p *player) enter() {
	p.events = append(p.events, ui.InputEvent[windowID]{Kind: ui.InputEventPointerEnter, Window: p.window})
}

func (p *player) leave() {
	p.events = append(p.events, ui.InputEvent[windowID]{Kind: ui.InputEventPointerLeave, Window: p.window})
}

func (p *player) moveTo(x, y float32) {
	p.events = append(p.events, ui.InputEvent[windowID]{Kind: ui.InputEventPointerMove, Window: p.window, Position: m.Vec2{X: x, Y: y}})
}

func (p *player) press(button ui.PointerButton, x, y float32) {
	p.events = append(p.events, ui.InputEvent[windowID]{Kind: ui.InputEventPress, Window: p.window, Position: m.Vec2{X: x, Y: y}, Button: button})
}

func (p *player) release(button ui.PointerButton, x, y float32) {
	p.events = append(p.events, ui.InputEvent[windowID]{Kind: ui.InputEventRelease, Window: p.window, Position: m.Vec2{X: x, Y: y}, Button: button})
}

// click presses button at (x, y) and releases it there, in one update.
func (p *player) click(button ui.PointerButton, x, y float32) {
	p.press(button, x, y)
	p.release(button, x, y)
}

// dragBy presses the left button at (x, y), moves the pointer by distance along Y and releases it, in
// one update.
func (p *player) dragBy(x, y, distance float32) {
	p.press(ui.ButtonLeft, x, y)
	p.moveTo(x, y+distance)
	p.release(ui.ButtonLeft, x, y+distance)
}

// wheel scrolls by delta notches, the pointer at (x, y).
func (p *player) wheel(x, y float32, delta m.Vec2) { p.scroll(x, y, delta, true) }

// swipe scrolls by delta points, the pointer at (x, y).
func (p *player) swipe(x, y float32, delta m.Vec2) { p.scroll(x, y, delta, false) }

func (p *player) scroll(x, y float32, delta m.Vec2, inNotches bool) {
	p.events = append(p.events, ui.InputEvent[windowID]{
		Kind: ui.InputEventScroll, Window: p.window, Position: m.Vec2{X: x, Y: y}, ScrollDelta: delta, InNotches: inNotches,
	})
}

// pushStick scrolls by delta points by navigation.
func (p *player) pushStick(delta m.Vec2) {
	p.events = append(p.events, ui.InputEvent[windowID]{Kind: ui.InputEventNavigationScroll, Window: p.window, ScrollDelta: delta})
}

// pressAndMoveOff presses button at (x, y) and moves over nothing, so that what is pressed is
// not hovered too.
func (p *player) pressAndMoveOff(button ui.PointerButton, x, y float32) {
	p.press(button, x, y)
	p.moveTo(500, 500)
}

func (p *player) closeWindow() {
	p.events = append(p.events, ui.InputEvent[windowID]{Kind: ui.InputEventWindowClose, Window: p.window})
}

// update applies what the player did since the last update to trees, and answers the
// interactions but for those of hovering.
func (p *player) update(trees ...placedTree) []interaction {
	return slices.DeleteFunc(slices.Clone(p.updateAll(trees...)), func(told interaction) bool {
		return told.Kind == ui.InteractionIn || told.Kind == ui.InteractionHover || told.Kind == ui.InteractionOut
	})
}

// updateAll applies what the player did since the last update to trees, and answers the
// interactions, which the next update overwrites.
func (p *player) updateAll(trees ...placedTree) []interaction {
	input := ui.Input[windowID]{Events: p.events, LockedWindows: p.lockedWindows, TimePassed: p.timePassed}
	p.interactions = p.state.ApplyInput(trees, input, p.measuring, p.interactions[:0])
	p.events = p.events[:0]
	return p.interactions
}

// expect fails the test unless the interactions, of one update, are want.
func (p *player) expect(interactions []interaction, want ...interaction) {
	p.t.Helper()
	if !slices.Equal(interactions, want) {
		p.t.Errorf("the interactions are %+v, want %+v", interactions, want)
	}
}

// expectTaken fails the test unless the interface had the pointers of the windows want, and
// of no others, as the last update ended.
func (p *player) expectTaken(want ...windowID) {
	p.t.Helper()
	var taken []windowID
	for _, window := range [...]windowID{mainWindow, otherWindow} {
		if p.state.IsPointerTaken(window) {
			taken = append(taken, window)
		}
	}
	if !slices.Equal(taken, want) {
		p.t.Errorf("the pointers of windows %v are the interface's, want those of %v", taken, want)
	}
}

// placeBoxes answers a tree of boxes of 10 by 10 side by side with IDs from 1 up.
func placeBoxes(count int) placedTree {
	return placeTreeOf(func(tree *tree) []element {
		return []element{tree.Horizontal(declareBoxes(tree, count, 10, 10)...)}
	})
}

// placeBoxesElsewhere answers what placeBoxes does in the other window, on a screen of its
// own.
func placeBoxesElsewhere(count int) placedTree {
	placed := placeBoxes(count)
	placed.Window = otherWindow
	placed.Screen = 1
	return placed
}

// makeInteraction answers the interaction of the left button on the box of placeBoxes
// with id, the pointer at (x, y).
func makeInteraction(id gameID, kind ui.InteractionKind, x, y float32) interaction {
	rect := m.Rect{X: float32(id-1) * 10, Width: 10, Height: 10}
	return interaction{ID: id, Kind: kind, Position: m.Vec2{X: x, Y: y}, Rect: rect}
}

func TestAPressAndAReleaseOverTheSameElementAreAClickInOneUpdateOrTwo(t *testing.T) {
	trees := placeBoxes(2)

	inOne := newPlayer(t)
	inOne.press(ui.ButtonLeft, 15, 5)
	inOne.release(ui.ButtonLeft, 16, 6)
	inOne.expect(inOne.update(trees),
		makeInteraction(2, ui.InteractionDown, 15, 5),
		makeInteraction(2, ui.InteractionUp, 16, 6),
		makeInteraction(2, ui.InteractionClick, 16, 6),
	)

	inTwo := newPlayer(t)
	inTwo.press(ui.ButtonLeft, 15, 5)
	inTwo.expect(inTwo.update(trees), makeInteraction(2, ui.InteractionDown, 15, 5))
	inTwo.expect(inTwo.update(trees))
	inTwo.release(ui.ButtonLeft, 16, 6)
	inTwo.expect(inTwo.update(trees),
		makeInteraction(2, ui.InteractionUp, 16, 6),
		makeInteraction(2, ui.InteractionClick, 16, 6),
	)
}

// v1's TestPluginSeesAScriptedDragAsADrag.
func TestAReleaseOverSomethingElseIsNoClickAndIsTheHoldersUp(t *testing.T) {
	trees := placeBoxes(2)
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(trees)

	player.release(ui.ButtonLeft, 15, 5)
	player.expect(player.update(trees), makeInteraction(1, ui.InteractionUp, 15, 5))

	player.press(ui.ButtonLeft, 5, 5)
	player.release(ui.ButtonLeft, 500, 400)
	player.expect(player.update(trees),
		makeInteraction(1, ui.InteractionDown, 5, 5),
		makeInteraction(1, ui.InteractionUp, 500, 400),
	)
}

// v1's TestProcessGivesOverlappingInteractionsToTopmostOnly.
func TestAPressIsTheTopmostElementsAlone(t *testing.T) {
	tree := newTree()
	tree.Add(3, declareBox(tree, 1, 20, 20))
	tree.Add(7, declareBox(tree, 2, 10, 10))
	trees := placeTree(tree)
	player := newPlayer(t)

	player.press(ui.ButtonLeft, 5, 5)
	player.expect(player.update(trees), interaction{ID: 2, Kind: ui.InteractionDown, Position: m.Vec2{X: 5, Y: 5}, Rect: m.Rect{Width: 10, Height: 10}})
}

func TestAPressOverNothingOrOverWhatHasNoIDHoldsNothing(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element {
		return []element{declareBox(tree, 1, 10, 10), tree.NewElement().Left(20).Width(10).Height(10)}
	})
	player := newPlayer(t)

	player.press(ui.ButtonLeft, 25, 5)
	player.release(ui.ButtonLeft, 5, 5)
	player.press(ui.ButtonLeft, 100, 100)
	player.release(ui.ButtonLeft, 5, 5)
	player.release(ui.ButtonLeft, 5, 5)

	player.expect(player.update(trees))
}

func TestEachButtonIsHeldOnItsOwn(t *testing.T) {
	trees := placeBoxes(2)
	makeRight := func(id gameID, kind ui.InteractionKind, x, y float32) interaction {
		made := makeInteraction(id, kind, x, y)
		made.Button = ui.ButtonRight
		return made
	}
	player := newPlayer(t)

	player.press(ui.ButtonLeft, 5, 5)
	player.press(ui.ButtonRight, 15, 5)
	player.release(ui.ButtonLeft, 6, 5)
	player.update(trees)
	player.release(ui.ButtonRight, 16, 5)

	player.expect(player.update(trees), makeRight(2, ui.InteractionUp, 16, 5), makeRight(2, ui.InteractionClick, 16, 5))
}

func TestTheButtonsAreNumberedAsV1s(t *testing.T) {
	numbers := []ui.PointerButton{ui.ButtonNone, ui.ButtonLeft, ui.ButtonRight, ui.ButtonMiddle, ui.Button4, ui.Button5}
	if !slices.Equal(numbers, []ui.PointerButton{-1, 0, 1, 2, 3, 4}) {
		t.Errorf("the buttons are %v", numbers)
	}
}

// A press whose release never came loses its hold to the next press of the button.
func TestAButtonPressedAgainIsHeldWhereItWasPressedLast(t *testing.T) {
	trees := placeBoxes(2)
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.press(ui.ButtonLeft, 15, 5)
	player.expect(player.update(trees),
		makeInteraction(1, ui.InteractionDown, 5, 5),
		makeInteraction(1, ui.InteractionCancel, 15, 5),
		makeInteraction(2, ui.InteractionDown, 15, 5),
	)

	player.release(ui.ButtonLeft, 15, 5)

	player.expect(player.update(trees), makeInteraction(2, ui.InteractionUp, 15, 5), makeInteraction(2, ui.InteractionClick, 15, 5))
}

// v1's TestDisabledElementSuppressesHoverDownAndClick.
func TestADisabledTargetTakesThePressAndReportsNothing(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element {
		return []element{
			declareBox(tree, 1, 20, 20),
			tree.Button(2).Width(10).Height(10).State(ui.VisualStateFlagDisabled, 0),
		}
	})
	player := newPlayer(t)

	player.press(ui.ButtonLeft, 5, 5)
	player.release(ui.ButtonLeft, 5, 5)

	player.expect(player.update(trees))
	player.expectTaken(mainWindow)
}

// A disabled container's child that is not disabled is pressed, and one that inherits it
// is not.
func TestAnElementIsDisabledAsItsVisualStatesSay(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element {
		return []element{tree.Horizontal(
			declareBox(tree, 1, 10, 10),
			declareBox(tree, 2, 10, 10).State(0, ui.VisualStateFlagDisabled),
		).State(ui.VisualStateFlagDisabled, 0)}
	})
	player := newPlayer(t)

	player.press(ui.ButtonLeft, 5, 5)
	player.press(ui.ButtonLeft, 15, 5)

	player.expect(player.update(trees), makeInteraction(2, ui.InteractionDown, 15, 5))
}

// v1's TestCaptureReleasedAfterElementBecomesDisabled, whose hold is now lost before the
// release.
func TestAReleaseOverAHolderDisabledSinceIsNoClick(t *testing.T) {
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(placeBoxes(1))

	player.release(ui.ButtonLeft, 5, 5)

	player.expect(player.update(placeDisabledBox()), makeInteraction(1, ui.InteractionCancel, 5, 5))
}

func TestAHolderThatMovedIsToldOfWhereItIsNow(t *testing.T) {
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(placeBoxes(1))

	player.release(ui.ButtonLeft, 5, 5)

	player.expect(player.update(placeTreeOf(func(tree *tree) []element {
		return []element{declareBox(tree, 1, 20, 20).Left(100)}
	})), interaction{ID: 1, Kind: ui.InteractionUp, Position: m.Vec2{X: 5, Y: 5}, Rect: m.Rect{X: 100, Width: 20, Height: 20}})
}

// v1's TestPluginProcessesAndClearsEveryUpdate among them.
func TestAHoldStaysWithAnElementNoLongerDeclaredWithTheLastRectangleItHad(t *testing.T) {
	moved := placeTreeOf(func(tree *tree) []element { return []element{declareBox(tree, 1, 20, 20).Left(2)} })
	gone := placeTreeOf(func(tree *tree) []element { return nil })
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(placeBoxes(1))
	player.update(moved)
	player.update(gone)
	player.expectTaken(mainWindow)

	player.release(ui.ButtonLeft, 5, 5)
	player.expect(player.update(gone), interaction{ID: 1, Kind: ui.InteractionUp, Position: m.Vec2{X: 5, Y: 5}, Rect: m.Rect{X: 2, Width: 20, Height: 20}})
	player.expectTaken()

	// Declared again in time, it is clicked.
	player.press(ui.ButtonLeft, 5, 5)
	player.update(placeBoxes(1))
	player.update(gone)
	player.release(ui.ButtonLeft, 5, 5)
	player.expect(player.update(placeBoxes(1)), makeInteraction(1, ui.InteractionUp, 5, 5), makeInteraction(1, ui.InteractionClick, 5, 5))
}

// Where another tree has an element with the holder's ID, in another window or where the
// pointer does not reach, the holder is told of in its own.
func TestAHolderIsFollowedInItsOwnWindow(t *testing.T) {
	held := placeBoxes(1)
	elsewhere := placeTreeOf(func(tree *tree) []element { return []element{declareBox(tree, 1, 30, 30).Left(300)} })
	elsewhere.Window = otherWindow
	unreached := elsewhere
	unreached.Window = mainWindow
	unreached.TakesPointer = false
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(elsewhere, unreached, held)

	player.release(ui.ButtonLeft, 50, 5)

	player.expect(player.update(elsewhere, unreached, held), makeInteraction(1, ui.InteractionUp, 50, 5))
}

func TestAHoldersScreenMayMoveInItsWindow(t *testing.T) {
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(placeBoxes(1))
	moved := placeBoxes(1)
	moved.PointsToUnits = m.Scaling2x3(2, 2)

	player.release(ui.ButtonLeft, 50, 5)

	player.expect(player.update(moved), makeInteraction(1, ui.InteractionUp, 100, 10))
}

func TestElementsWithOneIDAreOneTarget(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element {
		return []element{tree.Horizontal(declareBox(tree, 1, 10, 10), declareBox(tree, 1, 10, 10))}
	})
	player := newPlayer(t)

	player.press(ui.ButtonLeft, 5, 5)
	player.release(ui.ButtonLeft, 15, 5)

	// Each is told of with the rectangle of the one the pointer was on.
	second := interaction{ID: 1, Position: m.Vec2{X: 15, Y: 5}, Rect: m.Rect{X: 10, Width: 10, Height: 10}}
	up := second
	up.Kind = ui.InteractionUp
	click := second
	click.Kind = ui.InteractionClick
	player.expect(player.update(trees), makeInteraction(1, ui.InteractionDown, 5, 5), up, click)
}

// The position an event carries is inside the window all the same.
func TestAPressOrAReleaseWhileThePointerIsOutsideItsWindowIsOverNothing(t *testing.T) {
	trees := placeBoxes(1)
	player := newPlayer(t)

	player.leave()
	player.press(ui.ButtonLeft, 5, 5)
	player.enter()
	player.release(ui.ButtonLeft, 5, 5)
	player.expect(player.update(trees))

	player.press(ui.ButtonLeft, 5, 5)
	player.leave()
	player.release(ui.ButtonLeft, 6, 6)
	player.expect(player.update(trees),
		makeInteraction(1, ui.InteractionDown, 5, 5),
		makeInteraction(1, ui.InteractionUp, 6, 6),
	)
	player.expectTaken()
}

func TestAWindowWhosePointerIsLockedGivesTheInterfaceNone(t *testing.T) {
	trees := placeBoxes(1)
	player := newPlayer(t)
	player.lockedWindows = []windowID{mainWindow}

	player.press(ui.ButtonLeft, 5, 5)
	player.release(ui.ButtonLeft, 5, 5)

	player.expect(player.update(trees))
	player.expectTaken()
}

func TestEachWindowsPointerIsItsOwn(t *testing.T) {
	onMain := placeBoxes(1)
	onOther := placeBoxesElsewhere(2)
	player := newPlayer(t)

	player.moveTo(5, 5)
	player.window = otherWindow
	// The pointer is in the main window alone until it enters.
	player.press(ui.ButtonLeft, 15, 5)
	player.expect(player.update(onMain, onOther))
	player.expectTaken(mainWindow)
	player.enter()
	player.press(ui.ButtonLeft, 15, 5)
	player.expect(player.update(onMain, onOther), makeInteraction(2, ui.InteractionDown, 15, 5))
	player.window = mainWindow
	player.moveTo(500, 500)
	player.update(onMain, onOther)
	player.expectTaken(otherWindow)

	// A release names whichever window the system says it is in.
	player.window = mainWindow
	player.release(ui.ButtonLeft, 5, 5)
	player.expect(player.update(onMain, onOther), makeInteraction(2, ui.InteractionUp, 15, 5))
}

func TestAClosedWindowsPointerAndHoldsAreLetGoOf(t *testing.T) {
	trees := placeBoxes(1)
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(trees)

	player.closeWindow()
	player.expect(player.update(trees), makeInteraction(1, ui.InteractionCancel, 5, 5))
	player.expectTaken()

	player.release(ui.ButtonLeft, 5, 5)
	player.expect(player.update(trees))
}

func TestThePointerIsTakenWhileItIsOverAnElementOrHoldsAButtonForOne(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element {
		return []element{declareBox(tree, 1, 10, 10), tree.NewElement().Left(20).Width(10).Height(10)}
	})
	player := newPlayer(t)
	steps := []struct {
		name  string
		do    func()
		taken bool
	}{
		{"over nothing", func() { player.moveTo(100, 100) }, false},
		{"over an element", func() { player.moveTo(5, 5) }, true},
		{"over one with no ID", func() { player.moveTo(25, 5) }, true},
		{"pressed over nothing", func() { player.press(ui.ButtonLeft, 100, 100) }, false},
		{"pressed over an element", func() { player.press(ui.ButtonRight, 5, 5) }, true},
		{"held and moved off", func() { player.moveTo(100, 100) }, true},
		{"held outside the window", func() { player.leave() }, true},
		{"released there", func() { player.release(ui.ButtonRight, -5, -5) }, false},
		{"back over an element", func() { player.enter(); player.moveTo(5, 5) }, true},
		{"the tree gone", nil, false},
	}
	for _, step := range steps {
		trees := []placedTree{trees}
		if step.do == nil {
			trees = nil
		} else {
			step.do()
		}
		player.update(trees...)
		if got := player.state.IsPointerTaken(mainWindow); got != step.taken {
			t.Errorf("%s, the pointer is taken: %v, want %v", step.name, got, step.taken)
		}
	}
}

func TestWhatWasAppliedIsAppendedToTheInteractionsGiven(t *testing.T) {
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	kept := interaction{ID: 9, Kind: ui.InteractionClick}

	got := player.state.ApplyInput(placedTrees{placeBoxes(1)}, ui.Input[windowID]{Events: player.events}, measurer{}, []interaction{kept})

	player.expect(got, append([]interaction{kept, makeInteraction(1, ui.InteractionDown, 5, 5)}, makeArrival(1, 5, 5)...)...)
}

// settleAndDraw answers what drawing placed, laid out anew, draws in the visual states the
// player gives it.
func (p *player) settleAndDraw(placed placedTree) []drawingNote {
	p.state.SettleVisualStates(placedTrees{placed}, nil)
	return draw(placed.Tree)
}

func TestWhatHoldsAButtonLooksPressedWithWhatIsInsideItButWhatFloats(t *testing.T) {
	declare := func(tree *tree) []element {
		return []element{tree.Horizontal(
			declareNamed(tree, "pressed").ID(1).Children(tree.Vertical(
				declareNamed(tree, "inside"),
				ui.WithFloating(declareNamed(tree, "anchor"), declareNamed(tree, "floating")),
				declareNamed(tree, "never pressed").State(0, ui.VisualStateFlagPressed),
			)),
			declareNamed(tree, "another").ID(2),
			declareNamed(tree, "of the same ID").ID(1),
		)}
	}
	const pressed = ui.VisualStateFlagPressed
	player := newPlayer(t)
	player.pressAndMoveOff(ui.ButtonMiddle, 5, 5)
	player.update(placeTreeOf(declare))

	expectStates(t, player.settleAndDraw(placeTreeOf(declare)), pressed, pressed, pressed, 0, 0, 0, pressed)

	// After it has left the window too.
	player.leave()
	player.update(placeTreeOf(declare))
	expectStates(t, player.settleAndDraw(placeTreeOf(declare)), pressed, pressed, pressed, 0, 0, 0, pressed)

	player.release(ui.ButtonMiddle, 500, 500)
	player.update(placeTreeOf(declare))
	expectStates(t, player.settleAndDraw(placeTreeOf(declare)), 0, 0, 0, 0, 0, 0, 0)
}

func TestADisabledElementDoesNotLookPressedAndWhatItHoldsMay(t *testing.T) {
	player := newPlayer(t)
	player.pressAndMoveOff(ui.ButtonLeft, 5, 5)
	player.update(placeBoxes(1))

	notes := player.settleAndDraw(placeTreeOf(func(tree *tree) []element {
		return []element{
			declareNamed(tree, "disabled").ID(1).State(ui.VisualStateFlagDisabled, 0).Children(
				declareNamed(tree, "inside"),
				declareNamed(tree, "held too").ID(1).State(0, ui.VisualStateFlagDisabled),
			),
		}
	}))

	expectStates(t, notes, ui.VisualStateFlagDisabled, ui.VisualStateFlagDisabled, ui.VisualStateFlagPressed)
}

func TestAHolderThatRemovesTheStateDoesNotLookPressed(t *testing.T) {
	player := newPlayer(t)
	player.pressAndMoveOff(ui.ButtonLeft, 5, 5)
	player.update(placeBoxes(1))

	notes := player.settleAndDraw(placeTreeOf(func(tree *tree) []element {
		return []element{declareNamed(tree, "held").ID(1).State(0, ui.VisualStateFlagPressed).
			Children(declareNamed(tree, "inside"))}
	}))

	expectStates(t, notes, 0, 0)
}

// Laid out again too.
func TestEveryElementWithTheHoldersIDLooksPressed(t *testing.T) {
	player := newPlayer(t)
	player.pressAndMoveOff(ui.ButtonLeft, 5, 5)
	placed := placeTreeOf(func(tree *tree) []element {
		return []element{tree.Horizontal(
			declareNamed(tree, "first").ID(1),
			declareNamed(tree, "second").ID(1),
			declareNamed(tree, "third").ID(1),
			declareNamed(tree, "other").ID(2),
		)}
	})
	player.update(placed)

	for range 2 {
		placed.Tree.LayOut(screen, measurer{})
		expectStates(t, player.settleAndDraw(placed), ui.VisualStateFlagPressed, ui.VisualStateFlagPressed, ui.VisualStateFlagPressed, 0)
	}
}

// Nothing is left of a press in a tree laid out again without it.
func TestLayingOutAgainLeavesNothingPressed(t *testing.T) {
	player := newPlayer(t)
	player.pressAndMoveOff(ui.ButtonLeft, 5, 5)
	placed := placeTreeOf(func(tree *tree) []element {
		return []element{declareNamed(tree, "pressed").ID(1).Children(declareNamed(tree, "inside"))}
	})
	player.update(placed)
	expectStates(t, player.settleAndDraw(placed), ui.VisualStateFlagPressed, ui.VisualStateFlagPressed)

	expectStates(t, layOutAndDraw(placed.Tree), 0, 0)
}

func TestTheParamsForPressedAreDrawnWhileAButtonIsHeld(t *testing.T) {
	player := newPlayer(t)
	player.pressAndMoveOff(ui.ButtonLeft, 5, 5)
	declare := func(tree *tree) []element {
		return []element{declareNamed(tree, "up").ID(1).
			StateParams(ui.VisualStateFlagPressed, pictureParams{name: "down"})}
	}
	player.update(placeTreeOf(declare))

	expectPicturesDrawn(t, player.settleAndDraw(placeTreeOf(declare)), "down")
}
