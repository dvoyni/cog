package ui_test

import (
	"testing"
	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// makeFocusMove answers the interactions of focus moving from a box of placeBoxes to
// another, the pointer at (x, y).
func makeFocusMove(from, to gameID, x, y float32) []interaction {
	move := []interaction{
		makeFocusInteraction(from, ui.InteractionFocusOut, m.Rect{X: float32(from-1) * 10, Width: 10, Height: 10}),
		makeFocusInteraction(to, ui.InteractionFocusIn, m.Rect{X: float32(to-1) * 10, Width: 10, Height: 10}),
	}
	for index := range move {
		move[index].Position = m.Vec2{X: x, Y: y}
	}
	return move
}

func TestAPressOfTheActionIsALeftPressOfWhatHasFocusAndItsReleaseAClick(t *testing.T) {
	trees := placeFocusableBoxes(3)
	player := newNavigator(t, 2, trees)
	player.moveTo(25, 5)
	player.update(trees)

	// The pointer is over another, and is told of where it is.
	player.pressAction(ui.NavigationPress)
	player.expect(player.update(trees), makeInteraction(2, ui.InteractionDown, 25, 5))
	player.expect(player.update(trees))
	player.moveTo(26, 6)
	player.releaseAction(ui.NavigationPress)
	player.update(trees)

	// The second, in one update, comes soon after the first, which makes it a double one.
	player.tap(ui.NavigationPress)
	player.expect(player.update(trees),
		makeInteraction(2, ui.InteractionDown, 26, 6),
		makeInteraction(2, ui.InteractionUp, 26, 6),
		makeInteraction(2, ui.InteractionClick, 26, 6),
		makeInteraction(2, ui.InteractionDoubleClick, 26, 6),
	)
	player.expect(player.update(trees))
}

// The hold's rectangle and the units of its screen are those of the last layout.
func TestAPressByTheActionFollowsItsElement(t *testing.T) {
	player := newNavigator(t, 1, placeFocusableBoxes(1))
	player.moveTo(40, 8)
	player.pressAction(ui.NavigationPress)
	player.update(placeFocusableBoxes(1))
	moved := placeTreeOf(func(tree *tree) []element { return []element{declareFocusable(tree, 1, 20, 0, 10, 10)} })
	moved.PointsToUnits = m.Scaling2x3(0.5, 0.5)
	player.settle(nil, moved)

	player.releaseAction(ui.NavigationPress)

	want := interaction{ID: 1, Kind: ui.InteractionUp, Position: m.Vec2{X: 20, Y: 4}, Rect: m.Rect{X: 20, Width: 10, Height: 10}}
	click := want
	click.Kind = ui.InteractionClick
	player.expect(player.update(moved), want, click)
}

func TestWhatTheActionPressesLooksPressedUntilItIsReleased(t *testing.T) {
	declare := func(tree *tree) []element {
		return []element{tree.Horizontal(
			declareNamed(tree, "first").ID(1).Focusable(), declareNamed(tree, "second").ID(2).Focusable(),
		)}
	}
	player := newNavigator(t, 1, placeTreeOf(declare))
	player.moveTo(500, 500)
	drawn := func() []drawingNote {
		placed := placeTreeOf(declare)
		player.settleFocus(nil, placed)
		return player.settleAndDraw(placed)
	}

	player.pressAction(ui.NavigationPress)
	player.update(placeTreeOf(declare))
	expectStates(t, drawn(), ui.VisualStateFlagPressed|ui.VisualStateFlagFocused, 0)

	// Focus moved away leaves it held.
	player.tap(ui.NavigationRight)
	player.update(placeTreeOf(declare))
	expectStates(t, drawn(), ui.VisualStateFlagPressed, ui.VisualStateFlagFocused)

	player.releaseAction(ui.NavigationPress)
	player.update(placeTreeOf(declare))
	expectStates(t, drawn(), 0, ui.VisualStateFlagFocused)
}

func TestAReleaseOfTheActionClicksOnlyWhileTheElementHasFocus(t *testing.T) {
	trees := placeFocusableBoxes(3)

	// It was moved off it.
	player := newNavigator(t, 2, trees)
	player.pressAction(ui.NavigationPress)
	player.tap(ui.NavigationRight)
	player.releaseAction(ui.NavigationPress)
	want := []interaction{makeInteraction(2, ui.InteractionDown, 0, 0)}
	want = append(want, makeFocusMove(2, 3, 0, 0)...)
	player.expect(player.update(trees), append(want, makeInteraction(2, ui.InteractionUp, 0, 0))...)

	// And back.
	player.tap(ui.NavigationLeft)
	player.update(trees)
	player.pressAction(ui.NavigationPress)
	player.tap(ui.NavigationRight)
	player.tap(ui.NavigationLeft)
	player.update(trees)
	player.releaseAction(ui.NavigationPress)
	player.expect(player.update(trees), makeInteraction(2, ui.InteractionUp, 0, 0), makeInteraction(2, ui.InteractionClick, 0, 0))

	// Nothing has it any more.
	player.pressAction(ui.NavigationPress)
	player.update(trees)
	player.settle(player.requestNoFocus(), trees)
	player.releaseAction(ui.NavigationPress)
	player.expect(player.update(trees), makeInteraction(2, ui.InteractionUp, 0, 0))

	// The element went, and focus passed on.
	player = newNavigator(t, 2, trees)
	player.pressAction(ui.NavigationPress)
	player.update(trees)
	player.settle(nil, placeFocusableBoxes(1))
	player.releaseAction(ui.NavigationPress)
	player.expect(player.update(placeFocusableBoxes(1)), makeInteraction(2, ui.InteractionUp, 0, 0))
}

func TestWhileTheLookIsHiddenThePressOnlyShowsIt(t *testing.T) {
	declare := func(tree *tree) []element { return []element{declareNamed(tree, "focused").ID(1).Focusable()} }
	trees := placeTreeOf(declare)
	player := newPlayer(t)
	player.settle(player.requestFocus(1), trees)

	player.tap(ui.NavigationPress)
	player.expect(player.update(trees))
	expectStates(t, player.drawFocus(declare), ui.VisualStateFlagFocused)

	player.tap(ui.NavigationPress)
	if told := player.update(trees); len(told) != 3 {
		t.Errorf("the second press tells of %+v", told)
	}

	// The pointer hides it again, the press it was held by clicking all the same.
	player.pressAction(ui.NavigationPress)
	player.update(trees)
	player.moveTo(300, 300)
	player.releaseAction(ui.NavigationPress)
	if told := player.update(trees); len(told) < 2 || told[1].Kind != ui.InteractionClick {
		t.Errorf("the release tells of %+v", told)
	}
	player.tap(ui.NavigationPress)
	player.expect(player.update(trees))
}

func TestADisabledElementIsNotPressedByTheAction(t *testing.T) {
	declare := func(tree *tree) []element {
		return []element{declareFocusable(tree, 1, 0, 0, 10, 10).State(ui.VisualStateFlagDisabled, 0)}
	}
	trees := placeTreeOf(declare)
	player := newNavigator(t, 1, trees)

	player.tap(ui.NavigationPress)

	player.expect(player.update(trees))
}

// What cannot be seen is not pressed: the look of a minimized window's focus is kept.
func TestWhatAWindowDoesNotShowIsNotPressedByTheAction(t *testing.T) {
	trees := placeFocusableBoxes(1)
	player := newNavigator(t, 1, trees)
	trees.TakesPointer = false

	player.tap(ui.NavigationPress)

	player.expect(player.update(trees))
}

func TestWhileNothingIsFocusedThePressDoesNothing(t *testing.T) {
	trees := placeFocusableBoxes(1)
	player := newPlayer(t)
	player.state.SetAlwaysShowFocus(true)
	player.moveTo(5, 5)
	player.update(trees)

	player.tap(ui.NavigationPress)

	player.expect(player.update(trees))
}

func TestAPressByTheActionLostEndsWithOneCancel(t *testing.T) {
	disabled := placeTreeOf(func(tree *tree) []element {
		return []element{declareFocusable(tree, 1, 0, 0, 10, 10).State(ui.VisualStateFlagDisabled, 0)}
	})
	cases := []struct {
		name  string
		lose  func(player *player)
		trees placedTree
	}{
		{"the release made up", func(player *player) { player.loseAction(ui.NavigationPress) }, placeFocusableBoxes(1)},
		{"the element disabled", func(*player) {}, disabled},
		{"the window closed", func(player *player) { player.closeWindow() }, placeFocusableBoxes(1)},
	}
	for _, test := range cases {
		player := newNavigator(t, 1, placeFocusableBoxes(1))
		player.pressAction(ui.NavigationPress)
		player.update(placeFocusableBoxes(1))

		test.lose(player)
		told := player.update(test.trees)

		if len(told) == 0 || told[0] != makeInteraction(1, ui.InteractionCancel, 0, 0) {
			t.Errorf("%s: told of %+v", test.name, told)
		}
		player.releaseAction(ui.NavigationPress)
		if told := player.update(test.trees); len(told) != 0 {
			t.Errorf("%s: after it, told of %+v", test.name, told)
		}
	}
}

func TestAPressByTheActionOutlivesTheMadeUpReleasesOfOthers(t *testing.T) {
	trees := placeFocusableBoxes(1)
	player := newNavigator(t, 1, trees)
	player.pressAction(ui.NavigationPress)
	player.update(trees)

	player.loseButton(ui.ButtonLeft)
	player.loseAction(ui.NavigationDismiss)
	player.window = otherWindow
	player.loseAction(ui.NavigationPress)
	player.window = mainWindow
	player.expect(player.update(trees))

	player.releaseAction(ui.NavigationPress)
	player.expect(player.update(trees), makeInteraction(1, ui.InteractionUp, 0, 0), makeInteraction(1, ui.InteractionClick, 0, 0))
}

// A game that locks the pointer all the time has its menus pressed all the same.
func TestALockedPointerLeavesWhatTheActionPressesHeld(t *testing.T) {
	trees := placeFocusableBoxes(1)
	player := newNavigator(t, 1, trees)
	player.lockedWindows = []windowID{mainWindow}
	player.pressAction(ui.NavigationPress)
	player.update(trees)

	player.releaseAction(ui.NavigationPress)

	player.expect(player.update(trees), makeInteraction(1, ui.InteractionUp, 0, 0), makeInteraction(1, ui.InteractionClick, 0, 0))
}

func TestAPressOfTheActionHeldAlreadyIsMadeAnew(t *testing.T) {
	trees := placeFocusableBoxes(1)
	player := newNavigator(t, 1, trees)
	player.pressAction(ui.NavigationPress)
	player.update(trees)

	player.tap(ui.NavigationPress)

	player.expect(player.update(trees),
		makeInteraction(1, ui.InteractionCancel, 0, 0),
		makeInteraction(1, ui.InteractionDown, 0, 0),
		makeInteraction(1, ui.InteractionUp, 0, 0),
		makeInteraction(1, ui.InteractionClick, 0, 0),
	)
}

// A key held makes presses by itself, and those press nothing.
func TestARepeatOfAPressPressesNothing(t *testing.T) {
	trees := placeFocusableBoxes(1)
	player := newNavigator(t, 1, trees)
	repeatPress := func(action ui.NavigationAction) {
		player.pressAction(action)
		player.events[len(player.events)-1].RepeatsItself = true
		player.events[len(player.events)-1].IsRepeat = true
	}
	player.pressAction(ui.NavigationPress)
	repeatPress(ui.NavigationPress)
	player.expect(player.update(trees), makeInteraction(1, ui.InteractionDown, 0, 0))
	repeatPress(ui.NavigationPress)
	player.releaseAction(ui.NavigationPress)
	player.expect(player.update(trees), makeInteraction(1, ui.InteractionUp, 0, 0), makeInteraction(1, ui.InteractionClick, 0, 0))

	trees = placeMenu(declareFirstDialog)
	player.settle(nil, trees)
	repeatPress(ui.NavigationDismiss)
	player.expect(player.update(trees))
}

// Held for long, it neither presses again nor moves anything.
func TestAPressOfTheActionHeldActsOnce(t *testing.T) {
	trees := placeFocusableBoxes(2)
	player := newNavigator(t, 1, trees)
	player.timePassed = time.Second
	player.pressAction(ui.NavigationPress)
	player.update(trees)

	for range 3 {
		player.expect(player.update(trees))
	}
}

func TestEachWindowsActionIsHeldOnItsOwn(t *testing.T) {
	onMain := placeFocusableBoxes(1)
	onOther := placeInOtherWindow(placeFocusableBoxes(2))
	player := newNavigator(t, 1, onMain, onOther)
	player.window = otherWindow
	player.settle(player.requestFocus(2), onMain, onOther)
	player.pressAction(ui.NavigationPress)
	player.window = mainWindow
	player.pressAction(ui.NavigationPress)
	player.update(onMain, onOther)

	player.releaseAction(ui.NavigationPress)
	player.expect(player.update(onMain, onOther), makeInteraction(1, ui.InteractionUp, 0, 0), makeInteraction(1, ui.InteractionClick, 0, 0))
	player.releaseAction(ui.NavigationPress)
	player.expect(player.update(onMain, onOther))

	player.window = otherWindow
	player.releaseAction(ui.NavigationPress)
	player.expect(player.update(onMain, onOther), makeInteraction(2, ui.InteractionUp, 0, 0), makeInteraction(2, ui.InteractionClick, 0, 0))
}

// Both press the left button, and neither knows of the other's.
func TestThePointersButtonAndTheActionAreHeldApart(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element {
		return []element{tree.Horizontal(
			declareBox(tree, 1, 10, 10).Focusable().Draggable().Cursor(ui.CursorShapeText),
			declareBox(tree, 2, 10, 10).Cursor(ui.CursorShapePointer),
		)}
	})
	player := newNavigator(t, 1, trees)
	player.leave()
	player.pressAction(ui.NavigationPress)
	player.update(trees)
	player.expectTaken()
	player.enter()
	player.moveTo(15, 5)
	player.expect(player.update(trees))
	player.expectCursorShape(m.Some(ui.CursorShapePointer), trees)

	player.click(ui.ButtonLeft, 15, 5)
	player.expect(player.update(trees),
		makeInteraction(2, ui.InteractionDown, 15, 5),
		makeInteraction(2, ui.InteractionUp, 15, 5),
		makeInteraction(2, ui.InteractionClick, 15, 5),
	)

	// A drag is the pointer's alone.
	player.moveTo(300, 300)
	player.expect(player.update(trees))
	player.releaseAction(ui.NavigationPress)
	player.expect(player.update(trees), makeInteraction(1, ui.InteractionUp, 300, 300), makeInteraction(1, ui.InteractionClick, 300, 300))
}

func TestAClickByThePointerAndOneByTheActionMakeNoDoubleOne(t *testing.T) {
	trees := placeFocusableBoxes(1)
	player := newNavigator(t, 1, trees)
	for range 2 {
		player.tap(ui.NavigationPress)
		player.click(ui.ButtonLeft, 1, 1)
	}

	for _, told := range player.update(trees) {
		if told.Kind == ui.InteractionDoubleClick {
			t.Errorf("told of %+v", told)
		}
	}
}

// The pointer's place is nothing to the action's double click, however far it moves.
func TestClicksByTheActionAreDoubleWhereverThePointerIs(t *testing.T) {
	trees := placeFocusableBoxes(1)
	player := newNavigator(t, 1, trees)
	player.tap(ui.NavigationPress)
	player.update(trees)
	player.moveTo(300, 300)
	player.tap(ui.NavigationPress)
	if told := player.update(trees); len(told) != 4 || told[3].Kind != ui.InteractionDoubleClick {
		t.Errorf("told of %+v", told)
	}

	// Too late for one.
	player.timePassed = time.Second
	player.update(trees)
	player.tap(ui.NavigationPress)
	player.update(trees)
	player.tap(ui.NavigationPress)
	if told := player.update(trees); len(told) != 3 {
		t.Errorf("told of %+v", told)
	}
}

func TestAClickMovesFocusOnlyWhereSomethingHasIt(t *testing.T) {
	trees := placeFocusableBoxes(2)
	click := func(player *player, button ui.PointerButton) []interaction {
		player.click(button, 15, 5)
		return player.update(trees)
	}
	player := newPlayer(t)
	click(player, ui.ButtonLeft)
	player.expectNoFocus()

	for _, button := range []ui.PointerButton{ui.ButtonLeft, ui.ButtonRight} {
		player.settle(player.requestFocus(1), trees)
		told := click(player, button)
		player.expectFocused(2)
		player.expect(told[len(told)-2:], makeFocusMove(1, 2, 15, 5)...)
	}

	// A second click, a double one, moves it nowhere.
	if told := click(player, ui.ButtonRight); len(told) != 4 {
		t.Errorf("told of %+v", told)
	}

	// No click, no move.
	player.settle(player.requestFocus(1), trees)
	player.press(ui.ButtonLeft, 15, 5)
	player.update(trees)
	player.release(ui.ButtonLeft, 300, 300)
	player.update(trees)
	player.expectFocused(1)
}

func TestAClickMovesFocusOnlyOntoWhatIsFocusable(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element {
		return []element{tree.Horizontal(
			declareBox(tree, 1, 10, 10).Focusable(),
			declareBox(tree, 2, 10, 10),
			declareBox(tree, 3, 10, 10).Focusable().Children(declareBox(tree, 4, 10, 10)),
		)}
	})
	player := newNavigator(t, 1, trees)

	for _, x := range []float32{15, 25, 300} {
		player.click(ui.ButtonLeft, x, 5)
		player.update(trees)
		player.expectFocused(1)
	}

	// Nor onto what takes no focus.
	trees = placeFocusableBoxes(2)
	trees.TakesFocus = false
	player = newNavigator(t, 1, placeFocusableBoxes(2))
	player.click(ui.ButtonLeft, 15, 5)
	player.update(trees)
	player.expectFocused(1)
}

// A click is in the window that shows what it clicks, and moves that one's focus.
func TestAClickMovesTheFocusOfItsWindow(t *testing.T) {
	onMain := placeFocusableBoxes(2)
	onOther := placeInOtherWindow(placeFocusableBoxes(2))
	player := newNavigator(t, 1, onMain, onOther)
	player.window = otherWindow
	player.settle(player.requestFocus(1), onMain, onOther)
	player.enter()
	player.click(ui.ButtonLeft, 15, 5)
	player.update(onMain, onOther)

	player.expectFocused(2)
	player.window = mainWindow
	player.expectFocused(1)
}

func TestAButtonIsFocusableByItself(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element {
		return []element{tree.Horizontal(tree.Button(1).Width(10).Height(10), tree.Button(2).Width(10).Height(10))}
	})
	player := newNavigator(t, 1, trees)

	player.tap(ui.NavigationRight)

	player.update(trees)
	player.expectFocused(2)
}

// The list is a dialog, whose marked row is out of sight and scrolled into view as it takes
// focus. The row is pressed and let go of while the list glides there, and while the wheel
// glides it back.
func TestWhatTheActionPressesIsClickedWhereAGlideHasIt(t *testing.T) {
	const markedID gameID = 50
	isShown := true
	player := newWheelPlayer(t, func(tree *tree) {
		list := declareList(tree, 10, 100).KeepFocusInside()
		tree.Add(0, list.Children(declareFocusableBox(tree, markedID).FocusFirst()))
		if isShown {
			tree.ScrollIntoView(markedID)
		}
	})
	isShown = false
	player.state.SetAlwaysShowFocus(true)
	player.settleFocus(nil, player.trees...)
	player.expectFocused(markedID)
	start, _ := player.tree.Rect(markedID)

	expectClicked := func() m.Rect {
		t.Helper()
		player.pressAction(ui.NavigationPress)
		player.update(25 * time.Millisecond)
		player.settleFocus(nil, player.trees...)
		player.update(25 * time.Millisecond)
		player.settleFocus(nil, player.trees...)
		rect, _ := player.tree.Rect(markedID)
		player.releaseAction(ui.NavigationPress)
		player.timePassed = 0
		player.expect(player.player.update(player.trees...),
			interaction{ID: markedID, Kind: ui.InteractionUp, Rect: rect},
			interaction{ID: markedID, Kind: ui.InteractionClick, Rect: rect},
		)
		player.expectFocused(markedID)
		return rect
	}
	shown := expectClicked()
	if shown.Y >= start.Y {
		t.Errorf("the row lies at %+v, and before it glided at %+v", shown, start)
	}
	player.finish()
	ended, _ := player.tree.Rect(markedID)
	player.wheel(5, 5, m.Vec2{Y: -1})
	player.update(0)
	if back := expectClicked(); back.Y <= ended.Y {
		t.Errorf("the row lies at %+v, and before the wheel at %+v", back, ended)
	}
}
