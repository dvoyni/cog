package ui_test

import (
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

type focusRequest = ui.FocusRequest[gameID, windowID]

func (p *player) pressAction(action ui.NavigationAction) {
	p.events = append(p.events, ui.InputEvent[windowID]{Kind: ui.InputEventNavigationPress, Window: p.window, Action: action})
}

func (p *player) releaseAction(action ui.NavigationAction) {
	p.events = append(p.events, ui.InputEvent[windowID]{Kind: ui.InputEventNavigationRelease, Window: p.window, Action: action})
}

// tap presses action and releases it, in one update.
func (p *player) tap(action ui.NavigationAction) {
	p.pressAction(action)
	p.releaseAction(action)
}

// settle settles focus in trees, laid out anew, once requests are met, and answers the
// interactions of the update after it, in which the player does nothing.
func (p *player) settle(requests []focusRequest, trees ...placedTree) []interaction {
	p.settleFocus(requests, trees...)
	return p.update(trees...)
}

// settleFocus settles focus in trees, laid out anew, once requests are met.
func (p *player) settleFocus(requests []focusRequest, trees ...placedTree) {
	var settled ui.SettledFocus[gameID, windowID]
	p.state.SettleFocus(trees, requests, &settled)
	p.state.TakeFocus(&settled)
}

// requestFocus answers the request for focus on id, asked in the player's window.
func (p *player) requestFocus(id gameID) []focusRequest {
	return []focusRequest{{ID: m.Some(id), Window: p.window}}
}

// requestNoFocus answers the request for no focus in the player's window.
func (p *player) requestNoFocus() []focusRequest { return []focusRequest{{Window: p.window}} }

// expectFocused fails the test unless the element with want has the focus of the player's
// window.
func (p *player) expectFocused(want gameID) {
	p.t.Helper()
	if got, ok := p.state.Focused(p.window); !ok || got != want {
		p.t.Errorf("%d has focus (there is one: %v), want %d", got, ok, want)
	}
}

// expectNoFocus fails the test unless nothing has the focus of the player's window.
func (p *player) expectNoFocus() {
	p.t.Helper()
	if got, ok := p.state.Focused(p.window); ok {
		p.t.Errorf("%d has focus, want nothing to", got)
	}
}

// newNavigator answers a player who uses navigation, focus being on the element with id in
// trees, and who was told of it.
func newNavigator(t *testing.T, id gameID, trees ...placedTree) *player {
	player := newPlayer(t)
	player.state.SetAlwaysShowFocus(true)
	player.settle(player.requestFocus(id), trees...)
	player.expectFocused(id)
	return player
}

// declareFocusable declares a focusable box at (x, y) of its parent.
func declareFocusable(tree *tree, id gameID, x, y, width, height float32) element {
	return declareBox(tree, id, width, height).Left(x).Top(y).Focusable()
}

// makeFocusInteraction answers the interaction of focus with the element with id, at rect,
// the pointer being at zero.
func makeFocusInteraction(id gameID, kind ui.InteractionKind, rect m.Rect) interaction {
	return interaction{ID: id, Kind: kind, Button: ui.ButtonNone, Rect: rect}
}

func TestAFocusableElementIsFocusedWhenAskedAndTheNextUpdateIsToldFirst(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element {
		return []element{declareFocusable(tree, 1, 0, 0, 10, 10), declareFocusable(tree, 2, 20, 0, 10, 10)}
	})
	player := newPlayer(t)
	player.expectNoFocus()

	player.settleFocus(player.requestFocus(1), trees)
	player.expectFocused(1)
	player.press(ui.ButtonLeft, 25, 5)
	down := makeInteraction(2, ui.InteractionDown, 25, 5)
	down.Rect = m.Rect{X: 20, Width: 10, Height: 10}
	focusIn := makeFocusInteraction(1, ui.InteractionFocusIn, m.Rect{Width: 10, Height: 10})
	player.expect(player.update(trees), focusIn, down)

	player.release(ui.ButtonLeft, 500, 500)
	player.update(trees)
	player.moveTo(0, 0)
	player.update(trees)
	player.expect(player.settle(player.requestFocus(2), trees),
		makeFocusInteraction(1, ui.InteractionFocusOut, m.Rect{Width: 10, Height: 10}),
		makeFocusInteraction(2, ui.InteractionFocusIn, m.Rect{X: 20, Width: 10, Height: 10}),
	)
	player.expect(player.settle(nil, trees))

	player.expect(player.settle(player.requestNoFocus(), trees), makeFocusInteraction(2, ui.InteractionFocusOut, m.Rect{X: 20, Width: 10, Height: 10}))
	player.expectNoFocus()
}

// Of several requests each is met in turn, and what the last leaves is told of alone.
func TestRequestsForFocusAreMetInTheirOrder(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element {
		return []element{declareFocusable(tree, 1, 0, 0, 10, 10), declareFocusable(tree, 2, 20, 0, 10, 10)}
	})
	player := newPlayer(t)

	told := player.settle(slices.Concat(player.requestFocus(1), player.requestNoFocus(), player.requestFocus(2)), trees)

	player.expect(told, makeFocusInteraction(2, ui.InteractionFocusIn, m.Rect{X: 20, Width: 10, Height: 10}))
	player.settle(slices.Concat(player.requestFocus(1), player.requestNoFocus()), trees)
	player.expectNoFocus()
}

func TestFocusGoesOnlyToWhatIsDeclaredFocusableAndIsThere(t *testing.T) {
	tree := newTree()
	tree.Add(0,
		declareBox(tree, 1, 10, 10),
		tree.Grid(declareBox(tree, 3, 10, 10), declareFocusable(tree, 2, 0, 0, 10, 10)).Columns(1).Rows(1),
		declareFocusable(tree, 5, 0, 0, 10, 10),
		declareNamed(tree, "unseen").ID(6).Focusable().Layer(9),
		tree.NewElement().Focusable(),
	)
	tree.LayOut(screen, measurer{})
	trees := placeLaidOutTree(tree, screen, nil)

	for _, id := range []gameID{0, 1, 2, 6, 99} {
		player := newPlayer(t)
		player.expect(player.settle(player.requestFocus(id), trees))
		player.expectNoFocus()
	}
	newNavigator(t, 5, trees)
}

func TestATreeThatTakesNoFocusHasNone(t *testing.T) {
	onTexture := placeTreeOf(func(tree *tree) []element { return []element{declareFocusable(tree, 1, 0, 0, 10, 10)} })
	onTexture.TakesFocus = false
	player := newPlayer(t)

	player.settle(player.requestFocus(1), onTexture)

	player.expectNoFocus()
}

// placeInOtherWindow answers placed as the other window shows it.
func placeInOtherWindow(placed placedTree) placedTree {
	placed.Window = otherWindow
	placed.Screen = 1
	return placed
}

func TestEachWindowHasItsOwnFocus(t *testing.T) {
	declare := func(tree *tree) []element {
		return []element{declareFocusable(tree, 1, 0, 0, 10, 10), declareFocusable(tree, 2, 20, 0, 10, 10)}
	}
	onMain := placeTreeOf(declare)
	onOther := placeInOtherWindow(placeTreeOf(declare))
	alone := placeInOtherWindow(placeTreeOf(func(tree *tree) []element {
		return []element{declareFocusable(tree, 3, 0, 0, 10, 10)}
	}))
	alone.Screen = 2
	player := newNavigator(t, 1, onMain, onOther, alone)
	player.window = otherWindow
	player.expectNoFocus()

	// Of two with the ID, the one in the window asked in.
	player.settle(player.requestFocus(1), onMain, onOther, alone)
	player.tap(ui.NavigationRight)
	player.update(onMain, onOther, alone)
	player.expectFocused(2)
	player.window = mainWindow
	player.expectFocused(1)

	// One that is in another window alone takes that one's.
	player.settle(player.requestFocus(3), onMain, onOther, alone)
	player.expectFocused(1)
	player.window = otherWindow
	player.expectFocused(3)

	// Clearing one window's leaves the other's.
	player.settle(player.requestNoFocus(), onMain, onOther, alone)
	player.expectNoFocus()
	player.window = mainWindow
	player.expectFocused(1)
}

// Of trees with the ID, the first drawn of those in the window asked in has it, or else the
// first drawn of any.
func TestFocusGoesToTheFirstTreeDrawnThatHasTheElement(t *testing.T) {
	makeTree := func(screen int, window windowID, x float32) placedTree {
		placed := placeTreeOf(func(tree *tree) []element { return []element{declareFocusable(tree, 1, x, 0, 10, 10)} })
		placed.Screen = screen
		placed.Window = window
		return placed
	}
	player := newPlayer(t)

	player.expect(player.settle(player.requestFocus(1), makeTree(0, otherWindow, 10), makeTree(1, mainWindow, 20), makeTree(2, mainWindow, 30)),
		makeFocusInteraction(1, ui.InteractionFocusIn, m.Rect{X: 20, Width: 10, Height: 10}))

	player = newPlayer(t)
	player.expect(player.settle(player.requestFocus(1), makeTree(0, otherWindow, 10), makeTree(1, otherWindow+1, 20)),
		makeFocusInteraction(1, ui.InteractionFocusIn, m.Rect{X: 10, Width: 10, Height: 10}))
	player.window = otherWindow
	player.expectFocused(1)
}

func TestAWindowThatClosesLosesItsFocus(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element { return []element{declareFocusable(tree, 1, 0, 0, 10, 10)} })
	player := newNavigator(t, 1, trees)

	player.closeWindow()
	player.expect(player.update(trees), makeFocusInteraction(1, ui.InteractionFocusOut, m.Rect{Width: 10, Height: 10}))
	player.expectNoFocus()
	player.expect(player.settle(nil, trees))

	// One of its name opened after knows nothing of how it was used.
	player.state.SetAlwaysShowFocus(false)
	declare := func(tree *tree) []element { return []element{declareNamed(tree, "box").ID(1).Focusable()} }
	player.settle(player.requestFocus(1), placeTreeOf(declare))
	player.tap(ui.NavigationRight)
	player.update(placeTreeOf(declare))
	player.closeWindow()
	player.update(placeTreeOf(declare))
	player.settle(player.requestFocus(1), placeTreeOf(declare))
	expectStates(t, player.drawFocus(declare), 0)
}

func TestWhileNothingIsFocusedNavigationDoesNothing(t *testing.T) {
	declare := func(tree *tree) []element {
		return []element{declareNamed(tree, "first").ID(1).Focusable(), declareNamed(tree, "second").ID(2).Focusable().Left(20)}
	}
	trees := placeTreeOf(declare)
	player := newPlayer(t)
	player.pressAction(ui.NavigationRight)
	player.expect(player.update(trees))
	player.expectNoFocus()

	// The look stays hidden, and what was pressed then is not held.
	player.settleFocus(player.requestFocus(1), trees)
	expectStates(t, draw(trees.Tree), 0, 0)
	player.timePassed = time.Hour
	player.update(trees)
	player.expectFocused(1)

	// So it does once focus was cleared.
	player.settle(player.requestNoFocus(), trees)
	player.tap(ui.NavigationRight)
	player.update(trees)
	trees = placeTreeOf(declare)
	player.settle(player.requestFocus(1), trees)
	expectStates(t, draw(trees.Tree), 0, 0)
}

// The zero ID is an ID as any other.
func TestAnElementWithTheZeroIDTakesFocus(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element { return []element{declareFocusable(tree, 0, 0, 0, 10, 10)} })
	player := newPlayer(t)

	player.expect(player.settle(player.requestFocus(0), trees), makeFocusInteraction(0, ui.InteractionFocusIn, m.Rect{Width: 10, Height: 10}))
	player.expectFocused(0)
	player.expect(player.settle(player.requestNoFocus(), trees), makeFocusInteraction(0, ui.InteractionFocusOut, m.Rect{Width: 10, Height: 10}))
}

func TestOfElementsWithOneIDTheFirstThatIsFocusableIsFocused(t *testing.T) {
	for _, firstFocusable := range []int{0, 1, 2} {
		trees := placeTreeOf(func(tree *tree) []element {
			row := tree.Horizontal()
			for index := range 4 {
				box := declareBox(tree, 1, 10, 10)
				if index >= firstFocusable {
					box.Focusable()
				}
				row.Children(box)
			}
			return []element{row}
		})
		player := newPlayer(t)

		player.expect(player.settle(player.requestFocus(1), trees),
			makeFocusInteraction(1, ui.InteractionFocusIn, m.Rect{X: 10 * float32(firstFocusable), Width: 10, Height: 10}))
	}
}

// Laying out settles focus for TakeFocus alone, so what reads the Interface meanwhile, and
// a layout that fails, know of none of it.
func TestFocusIsWhereItWasUntilWhatALayoutSettledIsTaken(t *testing.T) {
	declare := func(tree *tree) []element {
		return []element{declareFocusable(tree, 1, 0, 0, 10, 10), declareFocusable(tree, 2, 20, 0, 10, 10)}
	}
	trees := placedTrees{placeTreeOf(declare)}
	player := newPlayer(t)
	var settled ui.SettledFocus[gameID, windowID]
	player.state.SettleFocus(trees, player.requestFocus(1), &settled)
	player.expectNoFocus()
	player.state.TakeFocus(&settled)
	player.expectFocused(1)

	player.state.SettleFocus(trees, player.requestFocus(2), &settled)
	player.expectFocused(1)
	player.state.SettleFocus(trees, nil, &settled)
	player.state.TakeFocus(&settled)
	player.expectFocused(1)
}

// What focus leaves as a layout moves it is told of where that layout put it.
func TestFocusLeavingAnElementThatMovedIsToldOfWhereItIsNow(t *testing.T) {
	player := newNavigator(t, 1, placeTreeOf(func(tree *tree) []element {
		return []element{declareFocusable(tree, 1, 0, 0, 10, 10), declareFocusable(tree, 2, 20, 0, 10, 10)}
	}))
	moved := placeTreeOf(func(tree *tree) []element {
		return []element{declareFocusable(tree, 1, 100, 0, 10, 10), declareFocusable(tree, 2, 20, 0, 10, 10)}
	})

	player.expect(player.settle(player.requestFocus(2), moved),
		makeFocusInteraction(1, ui.InteractionFocusOut, m.Rect{X: 100, Width: 10, Height: 10}),
		makeFocusInteraction(2, ui.InteractionFocusIn, m.Rect{X: 20, Width: 10, Height: 10}),
	)
}

// A tree of the window that takes no focus, or shows nothing in it, is left out.
func TestNavigationMovesOntoNothingOfATreeThatTakesNoFocusOrShowsNothing(t *testing.T) {
	declare := func(tree *tree) []element {
		return []element{declareNamed(tree, "another").ID(2).Focusable().Left(20), declareNamed(tree, "of the same ID").ID(1).Focusable()}
	}
	trees := placeTreeOf(func(tree *tree) []element { return []element{declareFocusable(tree, 1, 0, 0, 10, 10)} })
	unfocusable := placeTreeOf(declare)
	unfocusable.Screen = 1
	unfocusable.TakesFocus = false
	unseen := placeTreeOf(func(tree *tree) []element { return []element{declareNamed(tree, "another").ID(3).Focusable().Left(20)} })
	unseen.Screen = 2
	unseen.TakesPointer = false
	player := newNavigator(t, 1, trees, unfocusable, unseen)

	expectStates(t, draw(unfocusable.Tree), 0, 0)
	for _, action := range []ui.NavigationAction{ui.NavigationRight, ui.NavigationNext, ui.NavigationPrevious} {
		player.tap(action)
		player.expect(player.update(trees, unfocusable, unseen))
	}
}

// navigationCase is where a direction, next or previous moves focus from element 1.
type navigationCase struct {
	name string
	// rects are the focusable elements', those of IDs from 1 up.
	rects  []m.Rect
	action ui.NavigationAction
	// want is the ID of what has focus then.
	want gameID
}

func TestADirectionMovesFocusToTheNearestThatWayPreferablyInLine(t *testing.T) {
	from := m.Rect{X: 100, Y: 100, Width: 20, Height: 20}
	cases := []navigationCase{
		{"nothing else", []m.Rect{from}, ui.NavigationRight, 1},
		{"right", []m.Rect{from, {X: 140, Y: 100, Width: 20, Height: 20}}, ui.NavigationRight, 2},
		{"left", []m.Rect{from, {X: 60, Y: 100, Width: 20, Height: 20}}, ui.NavigationLeft, 2},
		{"up", []m.Rect{from, {X: 100, Y: 60, Width: 20, Height: 20}}, ui.NavigationUp, 2},
		{"down", []m.Rect{from, {X: 100, Y: 140, Width: 20, Height: 20}}, ui.NavigationDown, 2},
		{"nothing that way, and no wrapping", []m.Rect{from, {X: 140, Y: 100, Width: 20, Height: 20}}, ui.NavigationLeft, 1},
		{"the nearest of two in line", []m.Rect{from, {X: 200, Y: 100, Width: 20, Height: 20}, {X: 140, Y: 100, Width: 20, Height: 20}}, ui.NavigationRight, 3},
		{"the one in line, the other nearer", []m.Rect{from, {X: 125, Y: 125, Width: 20, Height: 20}, {X: 300, Y: 110, Width: 20, Height: 20}}, ui.NavigationRight, 3},
		{"one out of line where none is in it", []m.Rect{from, {X: 200, Y: 200, Width: 20, Height: 20}, {X: 140, Y: 130, Width: 20, Height: 20}}, ui.NavigationRight, 3},
		{"out of line, straight distance counts", []m.Rect{from, {X: 130, Y: 300, Width: 20, Height: 20}, {X: 160, Y: 140, Width: 20, Height: 20}}, ui.NavigationRight, 3},
		{"touching corners are not in line", []m.Rect{from, {X: 120, Y: 120, Width: 20, Height: 20}, {X: 200, Y: 100, Width: 20, Height: 20}}, ui.NavigationRight, 3},
		{"one a little below is in no line down", []m.Rect{from, {X: 140, Y: 110, Width: 20, Height: 20}}, ui.NavigationDown, 1},
		{"in line it may overlap", []m.Rect{from, {X: 110, Y: 110, Width: 20, Height: 20}}, ui.NavigationRight, 2},
		{"as near, the one whose middle is", []m.Rect{{X: 100, Y: 100, Width: 20, Height: 100}, {X: 140, Y: 100, Width: 20, Height: 20}, {X: 140, Y: 140, Width: 20, Height: 20}, {X: 140, Y: 180, Width: 20, Height: 20}}, ui.NavigationRight, 3},
		{"as near in every way, the first", []m.Rect{from, {X: 140, Y: 90, Width: 20, Height: 20}, {X: 140, Y: 110, Width: 20, Height: 20}}, ui.NavigationRight, 2},
		{"not a wider one below, starting level", []m.Rect{from, {X: 100, Y: 140, Width: 60, Height: 20}}, ui.NavigationRight, 1},
		{"nor one beside it, starting level", []m.Rect{from, {X: 100, Y: 110, Width: 60, Height: 20}}, ui.NavigationRight, 1},
		{"nor one inside it", []m.Rect{{X: 100, Y: 100, Width: 100, Height: 100}, {X: 150, Y: 110, Width: 20, Height: 20}}, ui.NavigationRight, 1},
		{"not one around it", []m.Rect{from, {X: 50, Y: 50, Width: 200, Height: 200}}, ui.NavigationRight, 1},
		{"next", []m.Rect{from, {X: 60, Y: 60, Width: 20, Height: 20}, {X: 140, Y: 100, Width: 20, Height: 20}}, ui.NavigationNext, 2},
		{"next, with no other", []m.Rect{from}, ui.NavigationNext, 1},
		{"previous, wrapping", []m.Rect{from, {X: 60, Y: 60, Width: 20, Height: 20}, {X: 140, Y: 100, Width: 20, Height: 20}}, ui.NavigationPrevious, 3},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			trees := placeTreeOf(func(tree *tree) []element {
				overlay := tree.Overlay().Fill()
				for index, rect := range test.rects {
					overlay.Children(declareFocusable(tree, gameID(index+1), rect.X, rect.Y, rect.Width, rect.Height))
				}
				return []element{overlay}
			})
			player := newNavigator(t, 1, trees)

			player.tap(test.action)

			told := player.update(trees)
			player.expectFocused(test.want)
			if test.want == 1 {
				player.expect(told)
				return
			}
			player.expect(told,
				makeFocusInteraction(1, ui.InteractionFocusOut, test.rects[0]),
				makeFocusInteraction(test.want, ui.InteractionFocusIn, test.rects[test.want-1]),
			)
		})
	}
}

// Both directions there and back, and both orders, skip what is disabled, has no ID, is not
// focusable or is not seen.
func TestNavigationMovesOnlyOntoWhatCanHaveFocusAndIsNotDisabled(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareBox(tree, 1, 10, 10).Focusable(),
		declareBox(tree, 2, 10, 10).Focusable().State(ui.VisualStateFlagDisabled, 0),
		tree.NewElement().Width(10).Height(10).Focusable(),
		declareBox(tree, 3, 10, 10),
		declareNamed(tree, "unseen").ID(4).Focusable(),
		declareBox(tree, 1, 10, 10).Focusable(),
		declareBox(tree, 5, 10, 10).Focusable(),
	))
	tree.LayOut(screen, measurer{})
	trees := placeLaidOutTree(tree, screen, nil)
	player := newNavigator(t, 1, trees)

	for _, action := range []ui.NavigationAction{
		ui.NavigationRight, ui.NavigationLeft, ui.NavigationNext, ui.NavigationPrevious, ui.NavigationPrevious, ui.NavigationNext,
	} {
		focused, _ := player.state.Focused(mainWindow)
		player.tap(action)
		player.update(trees)
		player.expectFocused(6 - focused)
	}
}

func TestANamedNeighborIsMovedToInPlaceOfTheNearestThatWay(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element {
		return []element{tree.Horizontal(
			declareBox(tree, 1, 10, 10).Focusable().FocusUp(2).FocusDown(3).FocusLeft(4).FocusRight(5),
			declareBox(tree, 2, 10, 10).Focusable().FocusRight(2),
			declareBox(tree, 3, 10, 10).Focusable().FocusRight(6),
			declareBox(tree, 4, 10, 10).Focusable().FocusRight(7),
			declareBox(tree, 5, 10, 10).Focusable().FocusRight(99),
			declareBox(tree, 6, 10, 10).Focusable().State(ui.VisualStateFlagDisabled, 0),
			declareBox(tree, 7, 10, 10),
			declareBox(tree, 8, 10, 10).Focusable(),
		)}
	})
	cases := []struct {
		from   gameID
		action ui.NavigationAction
		want   gameID
	}{
		{1, ui.NavigationUp, 2},
		{1, ui.NavigationDown, 3},
		{1, ui.NavigationLeft, 4},
		{1, ui.NavigationRight, 5},
		{1, ui.NavigationNext, 2},
		// The element itself keeps focus, and one that cannot be moved to names nothing.
		{2, ui.NavigationRight, 2},
		{2, ui.NavigationLeft, 1},
		{3, ui.NavigationRight, 4},
		{4, ui.NavigationRight, 5},
		{5, ui.NavigationRight, 8},
	}
	for _, test := range cases {
		player := newNavigator(t, test.from, trees)
		player.tap(test.action)
		player.update(trees)
		player.expectFocused(test.want)
	}
}

// What is scrolled out of sight or covered can be moved onto.
func TestNavigationMovesOntoWhatIsCutAway(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element {
		return []element{tree.Overlay(
			declareFocusable(tree, 1, 0, 0, 10, 10),
			declareFocusable(tree, 2, 0, 40, 10, 10),
		).Width(20).Height(20), tree.NewElement().Fill()}
	})
	player := newNavigator(t, 1, trees)

	player.tap(ui.NavigationDown)
	player.update(trees)

	player.expectFocused(2)
}

// Two trees of one window, the second at two units to a point and half a window right.
func TestNavigationComparesRectanglesInWindowPointsAcrossScreens(t *testing.T) {
	near := placeTreeOf(func(tree *tree) []element {
		return []element{declareFocusable(tree, 1, 0, 0, 10, 10), declareFocusable(tree, 2, 300, 0, 10, 10)}
	})
	scaled := placeTreeOf(func(tree *tree) []element {
		return []element{declareFocusable(tree, 3, 40, 0, 20, 20), declareFocusable(tree, 4, 480, 0, 20, 20)}
	})
	scaled.Screen = 1
	scaled.PointsToUnits = m.TRS2x3(m.Vec2{X: -400}, 0, m.Vec2{X: 2, Y: 2})
	elsewhere := placeInOtherWindow(placeTreeOf(func(tree *tree) []element {
		return []element{declareFocusable(tree, 5, 20, 0, 10, 10)}
	}))
	elsewhere.Screen = 2
	player := newNavigator(t, 1, near, scaled, elsewhere)

	// In points element 3 lies at 220 and element 4 at 440.
	for _, want := range []gameID{3, 2, 4, 4} {
		player.tap(ui.NavigationRight)
		player.update(near, scaled, elsewhere)
		player.expectFocused(want)
	}
	for _, want := range []gameID{1, 2, 3, 4, 1} {
		player.tap(ui.NavigationNext)
		player.update(near, scaled, elsewhere)
		player.expectFocused(want)
	}
	for _, want := range []gameID{4, 3, 2, 1, 4} {
		player.tap(ui.NavigationPrevious)
		player.update(near, scaled, elsewhere)
		player.expectFocused(want)
	}
}

// A tap between two updates is a press and a release that both come, and several are
// several moves.
func TestNoTapBetweenTwoUpdatesIsLost(t *testing.T) {
	trees := placeFocusableBoxes(5)
	player := newNavigator(t, 1, trees)

	player.tap(ui.NavigationRight)
	player.tap(ui.NavigationRight)
	player.tap(ui.NavigationLeft)
	player.tap(ui.NavigationRight)
	told := player.update(trees)

	player.expectFocused(3)
	if len(told) != 8 {
		t.Errorf("the update was told of %+v, want each of four moves", told)
	}
}

// placeFocusableBoxes answers a tree of focusable boxes of 10 by 10 side by side with IDs
// from 1 up.
func placeFocusableBoxes(count int) placedTree {
	return placeTreeOf(func(tree *tree) []element {
		row := tree.Horizontal()
		for id := range gameID(count) {
			row.Children(declareBox(tree, id+1, 10, 10).Focusable())
		}
		return []element{row}
	})
}

func TestAHeldActionActsAgainAfterTheDelayAndThenAtEachInterval(t *testing.T) {
	trees := placeFocusableBoxes(40)
	cases := []struct {
		name            string
		delay, interval time.Duration
		step            time.Duration
		// want are the boxes focused after the update that presses and each after it.
		want []gameID
	}{
		{"as zero means", 0, 0, 50 * time.Millisecond, []gameID{2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 4, 4, 5}},
		{"as the options say", 100 * time.Millisecond, 30 * time.Millisecond, 20 * time.Millisecond, []gameID{2, 2, 2, 2, 2, 3, 3, 4, 5, 5, 6}},
		{"once an update at most", 100 * time.Millisecond, 10 * time.Millisecond, 100 * time.Millisecond, []gameID{2, 3, 4, 5}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			player := newNavigator(t, 1, trees)
			player.state.SetFocusRepeatDelay(test.delay)
			player.state.SetFocusRepeatInterval(test.interval)
			player.timePassed = test.step
			player.pressAction(ui.NavigationRight)
			var got []gameID
			for range test.want {
				player.update(trees)
				focused, _ := player.state.Focused(mainWindow)
				got = append(got, focused)
			}
			if !slices.Equal(got, test.want) {
				t.Errorf("the boxes focused are %v, want %v", got, test.want)
			}

			player.releaseAction(ui.NavigationRight)
			player.timePassed = time.Hour
			player.update(trees)
			player.expectFocused(test.want[len(test.want)-1])
		})
	}
}

// What a long update missed is not made up for.
func TestAfterALongUpdateAHeldActionActsAgainAnIntervalLater(t *testing.T) {
	trees := placeFocusableBoxes(5)
	player := newNavigator(t, 1, trees)
	player.pressAction(ui.NavigationRight)
	player.update(trees)
	player.timePassed = time.Hour
	player.update(trees)
	player.expectFocused(3)

	player.timePassed = 10 * time.Millisecond
	for range 9 {
		player.update(trees)
	}
	player.expectFocused(3)
	player.update(trees)
	player.expectFocused(4)
}

func TestAReleaseLetsGoOfWhatIsHeldInItsWindow(t *testing.T) {
	trees := placeFocusableBoxes(5)
	player := newNavigator(t, 1, trees)
	player.pressAction(ui.NavigationRight)
	player.window = otherWindow
	player.releaseAction(ui.NavigationRight)
	player.window = mainWindow
	player.update(trees)
	player.timePassed = time.Second

	player.update(trees)

	player.expectFocused(3)
}

func TestAnActionThatRepeatsItselfIsRepeatedByItsPressesAlone(t *testing.T) {
	trees := placeFocusableBoxes(5)
	player := newNavigator(t, 1, trees)
	press := ui.InputEvent[windowID]{Kind: ui.InputEventNavigationPress, Window: mainWindow, Action: ui.NavigationRight, RepeatsItself: true}

	player.events = append(player.events, press)
	player.update(trees)
	player.timePassed = time.Hour
	player.update(trees)
	player.expectFocused(2)

	player.events = append(player.events, press, press)
	player.update(trees)
	player.expectFocused(4)
}

// A key that repeats itself beside a button held for the same action.
func TestAPressThatRepeatsItselfLeavesWhatIsHeldHeld(t *testing.T) {
	trees := placeFocusableBoxes(9)
	player := newNavigator(t, 1, trees)
	player.pressAction(ui.NavigationRight)
	player.events = append(player.events, ui.InputEvent[windowID]{Kind: ui.InputEventNavigationPress, Window: mainWindow, Action: ui.NavigationRight, RepeatsItself: true})
	player.update(trees)
	player.expectFocused(3)
	player.timePassed = time.Second

	player.update(trees)

	player.expectFocused(4)
}

func TestWhatIsHeldIsLetGoOfOnceNothingHasFocus(t *testing.T) {
	trees := placeFocusableBoxes(5)
	player := newNavigator(t, 1, trees)
	player.pressAction(ui.NavigationRight)
	player.update(trees)
	player.settle(player.requestNoFocus(), trees)
	player.settle(player.requestFocus(1), trees)

	player.timePassed = time.Hour
	player.update(trees)

	player.expectFocused(1)
}

func TestWhatIsHeldIsLetGoOfAsAWindowLosesTheKeys(t *testing.T) {
	trees := placeFocusableBoxes(5)
	player := newNavigator(t, 1, trees)
	player.pressAction(ui.NavigationRight)
	player.events = append(player.events, ui.InputEvent[windowID]{Kind: ui.InputEventFocusLoss, Window: mainWindow})
	player.update(trees)
	player.timePassed = time.Second

	player.update(trees)

	player.expectFocused(2)
}

func TestEachActionHeldIsRepeatedOnItsOwn(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element {
		grid := tree.Grid().Columns(3)
		for id := range gameID(9) {
			grid.Children(declareBox(tree, id+1, 10, 10).Focusable())
		}
		return []element{grid}
	})
	player := newNavigator(t, 1, trees)
	player.pressAction(ui.NavigationRight)
	player.pressAction(ui.NavigationDown)
	player.update(trees)
	player.expectFocused(5)
	player.releaseAction(ui.NavigationRight)
	player.timePassed = time.Second

	player.update(trees)

	player.expectFocused(8)
}

// drawFocus answers the visual states of what trees draw, laid out anew by declare, as the
// player's focus settles them.
func (p *player) drawFocus(declare func(tree *tree) []element) []drawingNote {
	placed := placeTreeOf(declare)
	p.settleFocus(nil, placed)
	return draw(placed.Tree)
}

func TestTheFocusedLookShowsWhileNavigationWasUsedLast(t *testing.T) {
	declare := func(tree *tree) []element {
		return []element{tree.Horizontal(
			declareNamed(tree, "first").ID(1).Focusable().Children(declareNamed(tree, "inside")),
			declareNamed(tree, "second").ID(2).Focusable(),
		)}
	}
	trees := placeTreeOf(declare)
	const focused = ui.VisualStateFlagFocused
	player := newPlayer(t)
	player.moveTo(300, 300)
	player.settle(player.requestFocus(1), trees)
	expectStates(t, player.drawFocus(declare), 0, 0, 0)

	steps := []struct {
		name  string
		do    func()
		shown bool
		id    gameID
	}{
		{"the first press only shows it", func() { player.tap(ui.NavigationRight) }, true, 1},
		{"the next moves", func() { player.tap(ui.NavigationRight) }, true, 2},
		{"nothing happens", func() {}, true, 2},
		{"a move of none", func() { player.moveTo(300, 300) }, true, 2},
		{"the pointer moves", func() { player.moveTo(301, 300) }, false, 2},
		{"next only shows it", func() { player.tap(ui.NavigationNext) }, true, 2},
		{"a press", func() { player.press(ui.ButtonLeft, 301, 300) }, false, 2},
		{"previous only shows it, with no press of the pointer's since", func() { player.tap(ui.NavigationPrevious) }, true, 2},
		{"a release", func() { player.release(ui.ButtonLeft, 301, 300) }, true, 2},
		{"moved and then navigated", func() { player.moveTo(302, 300); player.tap(ui.NavigationLeft) }, true, 2},
		{"navigated and then moved", func() { player.tap(ui.NavigationLeft); player.moveTo(303, 300) }, false, 1},
		{"shown by two presses", func() { player.tap(ui.NavigationLeft); player.tap(ui.NavigationRight) }, true, 2},
		{"moved outside the window", func() { player.leave(); player.moveTo(-5, 300) }, true, 2},
		{"moved while it is locked", func() {
			player.enter()
			player.lockedWindows = []windowID{mainWindow}
			player.moveTo(20, 300)
		}, true, 2},
	}
	for _, step := range steps {
		step.do()
		player.update(placeTreeOf(declare))
		player.expectFocused(step.id)
		want := []ui.VisualStateFlags{0, 0, 0}
		switch {
		case step.shown && step.id == 1:
			want = []ui.VisualStateFlags{focused, focused, 0}
		case step.shown:
			want = []ui.VisualStateFlags{0, 0, focused}
		}
		t.Log(step.name)
		expectStates(t, player.drawFocus(declare), want...)
	}
}

func TestTheFocusedLookIsAlwaysShownWhereTheOptionsSay(t *testing.T) {
	declare := func(tree *tree) []element {
		return []element{tree.Horizontal(declareNamed(tree, "first").ID(1).Focusable(), declareNamed(tree, "second").ID(2).Focusable())}
	}
	player := newNavigator(t, 1, placeTreeOf(declare))
	expectStates(t, player.drawFocus(declare), ui.VisualStateFlagFocused, 0)

	player.moveTo(10, 10)
	player.tap(ui.NavigationRight)
	player.moveTo(20, 10)
	player.update(placeTreeOf(declare))

	player.expectFocused(2)
	expectStates(t, player.drawFocus(declare), 0, ui.VisualStateFlagFocused)
}

// Elements that share the focused ID look focused in its window alone.
func TestTheFocusedLookIsThatOfItsWindow(t *testing.T) {
	declare := func(tree *tree) []element { return []element{declareNamed(tree, "box").ID(1).Focusable()} }
	onMain := placeTreeOf(declare)
	onOther := placeInOtherWindow(placeTreeOf(declare))
	player := newNavigator(t, 1, onMain, onOther)

	expectStates(t, draw(onMain.Tree), ui.VisualStateFlagFocused)
	expectStates(t, draw(onOther.Tree), 0)

	// And the pointer's use in a window hides its own.
	player.state.SetAlwaysShowFocus(false)
	player.tap(ui.NavigationNext)
	player.update(onMain, onOther)
	player.window = otherWindow
	player.enter()
	player.moveTo(5, 5)
	player.update(onMain, onOther)
	onMain = placeTreeOf(declare)
	player.settle(nil, onMain, onOther)
	expectStates(t, draw(onMain.Tree), ui.VisualStateFlagFocused)
}

func TestADisabledElementKeepsFocusWithItsLookAndIsMovedFrom(t *testing.T) {
	disabled := ui.VisualStateFlags(0)
	declare := func(tree *tree) []element {
		return []element{tree.Horizontal(
			declareNamed(tree, "first").ID(1).Focusable().State(disabled, 0),
			declareNamed(tree, "second").ID(2).Focusable(),
		)}
	}
	player := newNavigator(t, 1, placeTreeOf(declare))
	disabled = ui.VisualStateFlagDisabled

	expectStates(t, player.drawFocus(declare), ui.VisualStateFlagDisabled|ui.VisualStateFlagFocused, 0)
	player.expectFocused(1)
	for _, action := range []ui.NavigationAction{ui.NavigationRight, ui.NavigationLeft, ui.NavigationNext, ui.NavigationPrevious} {
		player.tap(action)
		player.update(placeTreeOf(declare))
		player.expectFocused(2)
	}

	// Asked for, it is focused all the same.
	player.settle(player.requestFocus(1), placeTreeOf(declare))
	player.expectFocused(1)
}

func TestFocusPassesFromAnElementNoLongerThereToTheNearest(t *testing.T) {
	gone := m.Rect{X: 100, Y: 100, Width: 20, Height: 20}
	cases := []struct {
		name    string
		declare func(tree *tree) []element
		want    gameID
	}{
		{"the nearest", func(tree *tree) []element {
			return []element{declareFocusable(tree, 2, 10, 100, 20, 20), declareFocusable(tree, 3, 100, 140, 20, 20)}
		}, 3},
		{"the nearest, across", func(tree *tree) []element {
			return []element{declareFocusable(tree, 2, 100, 300, 20, 20), declareFocusable(tree, 3, 150, 100, 20, 20)}
		}, 3},
		{"of two as near, the one whose middle is", func(tree *tree) []element {
			return []element{declareFocusable(tree, 2, 120, 100, 90, 20), declareFocusable(tree, 3, 110, 110, 20, 20)}
		}, 3},
		{"not one that is disabled", func(tree *tree) []element {
			return []element{declareFocusable(tree, 2, 100, 100, 20, 20).State(ui.VisualStateFlagDisabled, 0), declareFocusable(tree, 3, 300, 300, 20, 20)}
		}, 3},
		{"declared, and not focusable", func(tree *tree) []element {
			return []element{declareBox(tree, 1, 20, 20), declareFocusable(tree, 3, 300, 300, 20, 20)}
		}, 3},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			player := newNavigator(t, 1, placeTreeOf(func(tree *tree) []element {
				return []element{declareFocusable(tree, 1, gone.X, gone.Y, gone.Width, gone.Height)}
			}))
			trees := placeTreeOf(test.declare)

			told := player.settle(nil, trees)

			player.expectFocused(test.want)
			rect, _ := trees.Tree.Rect(test.want)
			player.expect(told, makeFocusInteraction(1, ui.InteractionFocusOut, gone), makeFocusInteraction(test.want, ui.InteractionFocusIn, rect))
		})
	}

	player := newNavigator(t, 1, placeFocusableBoxes(1))
	player.expect(player.settle(nil, placeTreeOf(func(*tree) []element { return nil })),
		makeFocusInteraction(1, ui.InteractionFocusOut, m.Rect{Width: 10, Height: 10}))
	player.expectNoFocus()
}

// It moves while it has focus, and is gone from there.
func TestTheNearestIsToWhereTheElementWasLast(t *testing.T) {
	makeRow := func(x float32) func(tree *tree) []element {
		return func(tree *tree) []element { return []element{declareFocusable(tree, 1, x, 0, 10, 10)} }
	}
	player := newNavigator(t, 1, placeTreeOf(makeRow(0)))
	player.settle(nil, placeTreeOf(makeRow(500)))

	player.settle(nil, placeTreeOf(func(tree *tree) []element {
		return []element{declareFocusable(tree, 2, 0, 0, 10, 10), declareFocusable(tree, 3, 490, 0, 10, 10)}
	}))

	player.expectFocused(3)
}

// As while its window is minimized.
func TestAnElementKeepsFocusWhileItsTreeShowsNothing(t *testing.T) {
	trees := placeFocusableBoxes(3)
	hidden := trees
	hidden.TakesPointer = false
	hidden.PointsToUnits = m.Mat2x3{}
	player := newNavigator(t, 1, trees)

	player.expect(player.settle(nil, hidden))
	player.expectFocused(1)
	player.tap(ui.NavigationRight)
	player.update(hidden)
	player.expectFocused(1)

	player.settle(nil, trees)
	player.tap(ui.NavigationRight)
	player.update(trees)
	player.expectFocused(2)

	// The nearest is to where it last showed.
	player.settle(player.requestFocus(3), trees)
	player.settle(nil, hidden)
	player.settle(nil, placeFocusableBoxes(2))
	player.expectFocused(2)
}

// The interactions carry where the pointer is in the units of the target's screen.
func TestFocusIsToldOfWithWhereThePointerIs(t *testing.T) {
	trees := placeFocusableBoxes(1)
	trees.PointsToUnits = m.Scaling2x3(2, 2)
	player := newPlayer(t)
	player.moveTo(30, 40)
	player.update(trees)

	want := makeFocusInteraction(1, ui.InteractionFocusIn, m.Rect{Width: 10, Height: 10})
	want.Position = m.Vec2{X: 60, Y: 80}
	player.expect(player.settle(player.requestFocus(1), trees), want)
}

func TestNextGoesThroughEveryElementOfARandomTreeInItsOrderAndPreviousBack(t *testing.T) {
	forEachRandomTree(t, false, func(t *testing.T, random *randomTree, landings []landing) {
		trees := placeLaidOutTree(random.tree, random.screen, random.tree.AppendVisualLayers(nil))
		var order []gameID
		for _, inspected := range random.tree.Inspect(nil).Elements {
			if inspected.Active && inspected.Declaration.Focusable && inspected.VisualStates&ui.VisualStateFlagDisabled == 0 {
				order = append(order, inspected.ID.Or(0))
			}
		}
		if len(order) < 2 {
			return
		}
		player := newNavigator(t, order[0], trees)
		for _, id := range append(slices.Clone(order[1:]), order[0]) {
			player.tap(ui.NavigationNext)
			player.update(trees)
			player.expectFocused(id)
		}
		for _, id := range slices.Backward(order) {
			player.tap(ui.NavigationPrevious)
			player.update(trees)
			player.expectFocused(id)
		}
	})
}

func TestMovingFocusByAHeldActionAllocatesNothing(t *testing.T) {
	const boxCount = 2 * gateMeasuredRunCount
	trees := placedTrees{placeFocusableBoxes(boxCount)}
	player := newNavigator(t, 1, trees...)
	player.pressAction(ui.NavigationRight)
	player.update(trees...)
	var settled ui.SettledFocus[gameID, windowID]
	update := func() {
		player.interactions = player.state.ApplyInput(trees, ui.Input[windowID]{TimePassed: time.Second}, player.interactions[:0])
		player.state.SettleFocus(trees, nil, &settled)
		player.state.TakeFocus(&settled)
	}
	for range 3 {
		update()
	}

	allocations := testing.AllocsPerRun(gateMeasuredRunCount, update)

	player.expectFocused(2 + 3 + gateMeasuredRunCount + 1)
	if allocations != 0 && !raceEnabled {
		t.Errorf("moving focus allocated %v times an update, want none", allocations)
	}
}
