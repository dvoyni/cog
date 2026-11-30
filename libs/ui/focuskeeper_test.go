package ui_test

import (
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// declareDialog declares an element with id that keeps focus inside it, with children side by
// side.
func declareDialog(tree *tree, id gameID, children ...element) element {
	return tree.Horizontal(children...).ID(id).MinWidth(5).MinHeight(5).KeepFocusInside()
}

// declareFocusableBox declares a focusable box of 10 by 10.
func declareFocusableBox(tree *tree, id gameID) element {
	return declareBox(tree, id, 10, 10).Focusable()
}

// placeMenu answers the menu of boxes 1 and 2, and under it, at (0, 20) and then each 20
// lower, the dialogs.
func placeMenu(dialogs ...func(tree *tree) element) placedTree {
	return placeTreeOf(func(tree *tree) []element {
		roots := []element{tree.Horizontal(declareFocusableBox(tree, 1), declareFocusableBox(tree, 2))}
		for index, declare := range dialogs {
			roots = append(roots, declare(tree).Top(float32(index+1)*20))
		}
		return roots
	})
}

// declareFirstDialog declares the dialog 10 of boxes 11 and 12.
func declareFirstDialog(tree *tree) element {
	return declareDialog(tree, 10, declareFocusableBox(tree, 11), declareFocusableBox(tree, 12))
}

// declareSecondDialog declares the dialog 20 of boxes 21 and 22.
func declareSecondDialog(tree *tree) element {
	return declareDialog(tree, 20, declareFocusableBox(tree, 21), declareFocusableBox(tree, 22))
}

// declareEmptyDialog declares the dialog 30, with nothing focusable inside.
func declareEmptyDialog(tree *tree) element {
	return declareDialog(tree, 30, declareBox(tree, 31, 10, 10))
}

// expectDismissed fails the test unless the dismissing action tells want alone of it.
func (p *player) expectDismissed(want gameID, trees ...placedTree) {
	p.t.Helper()
	p.update(trees...)
	p.tap(ui.NavigationDismiss)
	told := p.update(trees...)
	if len(told) != 1 || told[0].Kind != ui.InteractionDismiss || told[0].ID != want || told[0].Button != ui.ButtonNone {
		p.t.Errorf("dismissing tells of %+v, want of %d", told, want)
	}
}

// expectNotDismissed fails the test unless the dismissing action tells of nothing.
func (p *player) expectNotDismissed(trees ...placedTree) {
	p.t.Helper()
	p.update(trees...)
	p.tap(ui.NavigationDismiss)
	p.expect(p.update(trees...))
}

func TestFocusMovesIntoADialogAndBackOnceItGoes(t *testing.T) {
	player := newNavigator(t, 2, placeMenu())

	player.expect(player.settle(nil, placeMenu(declareFirstDialog)),
		makeFocusInteraction(2, ui.InteractionFocusOut, m.Rect{X: 10, Width: 10, Height: 10}),
		makeFocusInteraction(11, ui.InteractionFocusIn, m.Rect{Y: 20, Width: 10, Height: 10}),
	)
	player.expect(player.settle(nil, placeMenu(declareFirstDialog)))
	player.tap(ui.NavigationRight)
	player.update(placeMenu(declareFirstDialog))
	player.expectFocused(12)
	// It is not moved anew to the first while the dialog stays.
	player.settle(nil, placeMenu(declareFirstDialog))
	player.expectFocused(12)

	player.expect(player.settle(nil, placeMenu()),
		makeFocusInteraction(12, ui.InteractionFocusOut, m.Rect{X: 10, Y: 20, Width: 10, Height: 10}),
		makeFocusInteraction(2, ui.InteractionFocusIn, m.Rect{X: 10, Width: 10, Height: 10}),
	)
	player.expectNotDismissed(placeMenu())
}

// The player has not used navigation, so the look stays hidden.
func TestADialogTakesFocusWhereNothingHasItAndLeavesNothingWithIt(t *testing.T) {
	player := newPlayer(t)

	placed := placeMenu(declareFirstDialog)
	player.settle(nil, placed)
	player.expectFocused(11)
	for _, inspected := range placed.Tree.Inspect(nil).Elements {
		if inspected.VisualStates != 0 {
			t.Errorf("%v is in states %b", inspected.ID, inspected.VisualStates)
		}
	}

	player.settle(nil, placeMenu())
	player.expectNoFocus()
}

func TestADialogsFirstElementIsThatMarkedOrElseTheFirstInTheTree(t *testing.T) {
	cases := []struct {
		name    string
		declare func(tree *tree) element
		want    gameID
	}{
		{"the first in the tree, whatever its layer", func(tree *tree) element {
			return declareDialog(tree, 10, declareFocusableBox(tree, 11).Layer(3), declareFocusableBox(tree, 12))
		}, 11},
		{"the one marked", func(tree *tree) element {
			return declareDialog(tree, 10, declareFocusableBox(tree, 11), declareFocusableBox(tree, 12).FocusFirst(), declareFocusableBox(tree, 13))
		}, 12},
		{"the first of those marked", func(tree *tree) element {
			return declareDialog(tree, 10,
				declareFocusableBox(tree, 11), declareFocusableBox(tree, 12).FocusFirst().Layer(1), declareFocusableBox(tree, 13).FocusFirst())
		}, 12},
		{"none that is disabled or cannot have focus, marked or not", func(tree *tree) element {
			return declareDialog(tree, 10,
				declareFocusableBox(tree, 11).FocusFirst().State(ui.VisualStateFlagDisabled, 0),
				declareBox(tree, 12, 10, 10).FocusFirst(), tree.NewElement().Focusable().FocusFirst(), declareFocusableBox(tree, 13))
		}, 13},
		{"one that is deep inside, and not one outside that is marked", func(tree *tree) element {
			return tree.Horizontal(
				declareFocusableBox(tree, 5).FocusFirst(),
				declareDialog(tree, 10, tree.Vertical(tree.Vertical(declareFocusableBox(tree, 11)))),
			)
		}, 11},
		{"one that floats on what is inside", func(tree *tree) element {
			return declareDialog(tree, 10, ui.WithFloating(declareBox(tree, 11, 10, 10), declareFocusableBox(tree, 12)))
		}, 12},
		{"none its grid has no cell for", func(tree *tree) element {
			return declareDialog(tree, 10,
				tree.Grid(tree.NewElement(), declareFocusableBox(tree, 11)).Columns(1).Rows(1), declareFocusableBox(tree, 12))
		}, 12},
		{"what is inside before itself", func(tree *tree) element {
			return declareDialog(tree, 10, declareFocusableBox(tree, 11)).Focusable().FocusFirst()
		}, 11},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			player := newPlayer(t)
			player.settle(nil, placeMenu(test.declare))
			player.expectFocused(test.want)
		})
	}
}

func TestNavigationStaysInsideADialog(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element {
		return []element{
			declareFocusable(tree, 1, 0, 0, 10, 10),
			declareDialog(tree, 10,
				declareFocusableBox(tree, 11).FocusUp(1).FocusDown(12),
				declareFocusableBox(tree, 12),
			).Left(20).Top(0),
			declareFocusable(tree, 2, 50, 0, 10, 10),
			declareFocusable(tree, 3, 25, 20, 10, 10),
		}
	})
	cases := []struct {
		from, to gameID
		action   ui.NavigationAction
	}{
		{11, 11, ui.NavigationLeft},
		{12, 12, ui.NavigationRight},
		{12, 12, ui.NavigationDown},
		{11, 12, ui.NavigationRight},
		{11, 11, ui.NavigationUp},
		{11, 12, ui.NavigationDown},
		{12, 11, ui.NavigationNext},
		{11, 12, ui.NavigationPrevious},
	}
	for _, test := range cases {
		player := newNavigator(t, test.from, trees)
		player.tap(test.action)
		player.update(trees)
		if got, _ := player.state.Focused(mainWindow); got != test.to {
			t.Errorf("from %d, action %d moves focus to %d, want %d", test.from, test.action, got, test.to)
		}
	}
}

// An element inside that goes passes focus to what is nearest inside, though something
// outside is nearer.
func TestFocusPassesToTheNearestInsideADialog(t *testing.T) {
	declare := func(isWhole bool) placedTree {
		return placeTreeOf(func(tree *tree) []element {
			dialog := declareDialog(tree, 10, declareFocusableBox(tree, 11), tree.NewElement().Width(50)).Left(20)
			if isWhole {
				dialog.Children(declareFocusableBox(tree, 12))
			}
			return []element{dialog, declareFocusable(tree, 1, 80, 10, 10, 10)}
		})
	}
	player := newNavigator(t, 12, declare(true))

	player.settle(nil, declare(false))

	player.expectFocused(11)
}

func TestAClickTakesNoFocusOutsideADialog(t *testing.T) {
	trees := placeMenu(declareFirstDialog)
	player := newNavigator(t, 11, trees)
	click := func(x, y float32) []interaction {
		player.click(ui.ButtonLeft, x, y)
		return player.update(trees)
	}

	// The pointer is not kept inside: what is outside is clicked all the same.
	if told := click(15, 5); len(told) != 3 || told[2].Kind != ui.InteractionClick {
		t.Errorf("told of %+v", told)
	}
	player.expectFocused(11)
	click(15, 25)
	player.expectFocused(12)
}

func TestDismissTellsTheDialogWithWhereItIsAndWhereThePointerIs(t *testing.T) {
	trees := placeMenu(declareFirstDialog)
	player := newPlayer(t)
	player.settle(nil, trees)
	player.moveTo(7, 8)
	player.update(trees)

	// It acts at once, though the look is hidden, and shows it.
	player.pressAction(ui.NavigationDismiss)
	want := makeFocusInteraction(10, ui.InteractionDismiss, m.Rect{Y: 20, Width: 20, Height: 10})
	want.Position = m.Vec2{X: 7, Y: 8}
	player.expect(player.update(trees), want)

	// Held, it acts once.
	player.timePassed = time.Second
	player.expect(player.update(trees))
	player.releaseAction(ui.NavigationDismiss)
	player.expect(player.update(trees))
	player.tap(ui.NavigationPress)
	if told := player.update(trees); len(told) != 3 {
		t.Errorf("the look does not show: the press tells of %+v", told)
	}
}

func TestWithNoDialogDismissDoesNothing(t *testing.T) {
	player := newPlayer(t)
	player.settle(player.requestFocus(1), placeMenu())
	player.expectNotDismissed(placeMenu())
	// It is none of the interface's, so the look stays hidden.
	player.tap(ui.NavigationPress)
	player.expect(player.update(placeMenu()))
}

func TestADisabledDialogIsNotDismissedAndKeepsFocus(t *testing.T) {
	trees := placeMenu(func(tree *tree) element {
		return declareFirstDialog(tree).State(ui.VisualStateFlagDisabled, 0)
	})
	player := newPlayer(t)

	player.settle(nil, trees)

	player.expectFocused(10)
	player.expectNotDismissed(trees)
}

func TestDialogsStack(t *testing.T) {
	one := placeMenu(declareFirstDialog)
	two := placeMenu(declareFirstDialog, declareSecondDialog)
	player := newNavigator(t, 2, placeMenu())
	player.settle(nil, one)
	player.tap(ui.NavigationRight)
	player.update(one)
	player.settle(nil, two)
	player.expectFocused(21)
	player.expectDismissed(20, two)

	player.tap(ui.NavigationUp)
	player.update(two)
	player.expectFocused(21)

	player.settle(nil, one)
	player.expectFocused(12)
	player.expectDismissed(10, one)
	player.settle(nil, placeMenu())
	player.expectFocused(2)
}

func TestDialogsThatGoTogetherGiveFocusBackToWhatHadItBeforeBoth(t *testing.T) {
	player := newNavigator(t, 2, placeMenu())
	player.settle(nil, placeMenu(declareFirstDialog))
	player.settle(nil, placeMenu(declareFirstDialog, declareSecondDialog))

	player.settle(nil, placeMenu())

	player.expectFocused(2)
}

// The inner one stays, and gives focus back to what the outer one would have.
func TestADialogThatGoesBeforeTheOneAfterItLeavesFocusThere(t *testing.T) {
	player := newNavigator(t, 2, placeMenu())
	player.settle(nil, placeMenu(declareFirstDialog))
	player.settle(nil, placeMenu(declareFirstDialog, declareSecondDialog))

	second := placeMenu(declareSecondDialog)
	player.settle(nil, second)
	player.expectFocused(21)
	player.expectDismissed(20, second)

	player.settle(nil, placeMenu())
	player.expectFocused(2)
}

// Whatever the order of their declaration, the one that appeared later is inside.
func TestTheDialogThatAppearedLastIsTheInnermost(t *testing.T) {
	second := placeMenu(declareSecondDialog)
	player := newNavigator(t, 2, placeMenu())
	player.settle(nil, second)

	both := placeMenu(declareFirstDialog, declareSecondDialog)
	player.settle(nil, both)
	player.expectFocused(11)
	player.expectDismissed(10, both)

	player.settle(nil, second)
	player.expectFocused(21)
}

func TestOfDialogsThatAppearAtOnceTheLaterIsTheInnermost(t *testing.T) {
	both := placeMenu(declareFirstDialog, declareSecondDialog)
	player := newNavigator(t, 2, placeMenu())

	player.settle(nil, both)

	player.expectFocused(21)
	player.expectDismissed(20, both)
	player.settle(nil, placeMenu(declareFirstDialog))
	player.expectFocused(11)

	// So it is across trees.
	onTop := placeTreeOf(func(tree *tree) []element { return []element{declareSecondDialog(tree).Top(300)} })
	player = newPlayer(t)
	player.settle(nil, placeMenu(declareFirstDialog), onTop)
	player.expectFocused(21)
}

// placeNested answers the menu and, as outer and inner say, a panel keeping focus inside
// with a box and a popup inside it keeping it too.
func placeNested(isOuterKeeping, isInnerDeclared bool) placedTree {
	return placeMenu(func(tree *tree) element {
		outer := tree.Horizontal(declareFocusableBox(tree, 11)).ID(10)
		if isOuterKeeping {
			outer.KeepFocusInside()
		}
		if isInnerDeclared {
			outer.Children(declareDialog(tree, 20, declareFocusableBox(tree, 21)))
		}
		return outer
	})
}

func TestADialogInsideAnotherIsTheInnermostWheneverTheOuterAppeared(t *testing.T) {
	arrivals := map[string][]placedTree{
		"at once":         {placeNested(true, true)},
		"the outer first": {placeNested(true, false), placeNested(true, true)},
		"the inner first": {placeNested(false, true), placeNested(true, true)},
	}
	for name, arrival := range arrivals {
		t.Run(name, func(t *testing.T) {
			player := newNavigator(t, 2, placeMenu())
			for _, trees := range arrival {
				player.settle(nil, trees)
			}
			player.expectFocused(21)
			player.expectDismissed(20, placeNested(true, true))

			// What is outside the inner one is not moved to, and is once that goes.
			player.tap(ui.NavigationLeft)
			player.update(placeNested(true, true))
			player.expectFocused(21)
			player.settle(nil, placeNested(true, false))
			player.expectFocused(11)
			player.expectDismissed(10, placeNested(true, false))

			player.settle(nil, placeMenu())
			player.expectFocused(2)
		})
	}
}

func TestWithNothingToFocusInsideADialogCountsAsFocusedItself(t *testing.T) {
	trees := placeMenu(declareEmptyDialog)
	player := newNavigator(t, 2, placeMenu())

	player.expect(player.settle(nil, trees),
		makeFocusInteraction(2, ui.InteractionFocusOut, m.Rect{X: 10, Width: 10, Height: 10}),
		makeFocusInteraction(30, ui.InteractionFocusIn, m.Rect{Y: 20, Width: 10, Height: 10}),
	)
	player.expectFocused(30)
	for _, action := range []ui.NavigationAction{ui.NavigationUp, ui.NavigationNext, ui.NavigationPrevious} {
		player.tap(action)
		player.expect(player.update(trees))
	}
	player.expect(player.settle(nil, trees))
	player.expectDismissed(30, trees)

	// It is pressed as what has focus is, and looks so.
	player.pressAction(ui.NavigationPress)
	player.update(trees)
	player.state.SettleVisualStates(placedTrees{trees}, nil)
	dialog := findInspected(t, trees.Tree.Inspect(nil), 30)
	if want := ui.VisualStateFlagPressed | ui.VisualStateFlagFocused; dialog.VisualStates != want {
		t.Errorf("the dialog is in states %b", dialog.VisualStates)
	}

	player.settle(nil, placeMenu())
	player.expectFocused(2)
}

func TestADialogThatCountsAsFocusedPassesFocusToWhatAppearsInside(t *testing.T) {
	player := newPlayer(t)
	player.settle(nil, placeMenu(declareEmptyDialog))

	filled := placeMenu(func(tree *tree) element {
		return declareDialog(tree, 30, declareFocusableBox(tree, 31), declareFocusableBox(tree, 32).FocusFirst())
	})
	player.settle(nil, filled)
	player.expectFocused(32)

	// And has it again once there is nothing.
	player.settle(nil, placeMenu(declareEmptyDialog))
	player.expectFocused(30)
}

// It leaves from where it is now.
func TestADialogThatCountsAsFocusedIsToldOfWhereItIs(t *testing.T) {
	player := newPlayer(t)
	player.settle(nil, placeMenu(declareEmptyDialog))
	nothing := func(tree *tree) element { return tree.NewElement() }

	player.expect(player.settle(nil, placeMenu(nothing, declareEmptyDialog, declareSecondDialog)),
		makeFocusInteraction(30, ui.InteractionFocusOut, m.Rect{Y: 40, Width: 10, Height: 10}),
		makeFocusInteraction(21, ui.InteractionFocusIn, m.Rect{Y: 60, Width: 10, Height: 10}),
	)
}

// What asks for focus outside, as a menu that does until it has it, says what has it next.
func TestARequestOutsideADialogIsMetOnceTheDialogGoes(t *testing.T) {
	trees := placeMenu(declareFirstDialog)
	player := newPlayer(t)
	player.settle(player.requestFocus(1), trees)
	player.expectFocused(11)
	player.expect(player.settle(player.requestFocus(2), trees))
	player.expectFocused(11)
	player.expectDismissed(10, trees)
	player.settle(nil, placeMenu())
	player.expectFocused(2)

	// Focus cleared is cleared once it goes.
	player.settle(nil, trees)
	player.settle(player.requestNoFocus(), trees)
	player.expectFocused(11)
	player.settle(nil, placeMenu())
	player.expectNoFocus()

	// In the update it goes in, it is outside no more.
	player.settle(nil, trees)
	player.settle(player.requestFocus(1), placeMenu())
	player.expectFocused(1)
	player.settle(nil, trees)
	player.settle(player.requestNoFocus(), placeMenu())
	player.expectNoFocus()

	// And in that it appears in, what is inside it is.
	player.settle(player.requestFocus(12), trees)
	player.expectFocused(12)
}

func TestARequestIsMetByTheDialogItsElementIsIn(t *testing.T) {
	two := placeMenu(declareFirstDialog, declareSecondDialog)
	player := newNavigator(t, 2, placeMenu())
	player.settle(nil, placeMenu(declareFirstDialog))
	player.settle(nil, two)

	player.settle(player.requestFocus(22), two)
	player.expectFocused(22)
	player.settle(player.requestFocus(12), two)
	player.settle(player.requestFocus(1), two)
	player.expectFocused(22)
	player.settle(nil, placeMenu(declareFirstDialog))
	player.expectFocused(12)
	player.settle(nil, placeMenu())
	player.expectFocused(1)

	// Inside one that is inside another.
	nested := placeNested(true, true)
	player.settle(nil, nested)
	player.settle(player.requestFocus(21), nested)
	player.expectFocused(21)
	player.settle(player.requestFocus(11), nested)
	player.expectFocused(21)
	player.settle(nil, placeNested(true, false))
	player.expectFocused(11)
}

// The dialog itself is asked for, focusable or not: focus stays inside.
func TestARequestForADialogItselfLeavesFocusInside(t *testing.T) {
	for _, isFocusable := range []bool{false, true} {
		trees := placeMenu(func(tree *tree) element {
			dialog := declareFirstDialog(tree)
			if isFocusable {
				dialog.Focusable()
			}
			return dialog
		})
		player := newNavigator(t, 2, placeMenu())
		player.settle(nil, trees)

		player.settle(player.requestFocus(10), trees)

		player.expectFocused(11)
		player.settle(nil, placeMenu())
		player.expectFocused(2)
	}
}

// One that is declared outside from now on has left the dialog.
func TestAnElementThatLeavesADialogLeavesFocusInside(t *testing.T) {
	player := newNavigator(t, 2, placeMenu())
	player.settle(nil, placeMenu(declareFirstDialog))

	player.settle(nil, placeMenu(declareSecondDialog, func(tree *tree) element {
		return tree.Horizontal(declareFocusableBox(tree, 11))
	}))
	player.expectFocused(21)
	player.settle(nil, placeMenu(func(tree *tree) element {
		return tree.Horizontal(declareFocusableBox(tree, 21), declareDialog(tree, 20, declareFocusableBox(tree, 22)))
	}))

	player.expectFocused(22)
}

// What had focus went meanwhile, so the nearest to where it was has it.
func TestFocusGoesBackToTheNearestWhereWhatHadItIsGone(t *testing.T) {
	menu := func(ids ...gameID) placedTree {
		return placeTreeOf(func(tree *tree) []element {
			var roots []element
			for _, id := range ids {
				roots = append(roots, declareFocusable(tree, id, float32(id)*20, 0, 10, 10))
			}
			return roots
		})
	}
	dialog := placeTreeOf(func(tree *tree) []element { return []element{declareFirstDialog(tree).Top(300)} })
	player := newNavigator(t, 2, menu(1, 2, 3, 4))
	player.settle(nil, menu(1, 2, 3, 4), dialog)
	player.settle(nil, menu(1, 3, 4), dialog)

	player.settle(nil, menu(1, 4))

	player.expectFocused(1)
}

// An element that keeps focus inside no longer, and is declared still, has gone.
func TestAnElementThatKeepsFocusNoLongerGivesItBack(t *testing.T) {
	player := newNavigator(t, 2, placeMenu())
	player.settle(nil, placeNested(true, false))
	player.expectFocused(11)

	player.settle(nil, placeNested(false, false))

	player.expectFocused(2)
}

func TestADialogWithNoIDKeepsNothingAndIsReported(t *testing.T) {
	trees := placeMenu(func(tree *tree) element {
		return tree.Horizontal(declareFocusableBox(tree, 11)).KeepFocusInside()
	})
	player := newNavigator(t, 2, placeMenu())
	player.settle(nil, trees)
	player.expectFocused(2)
	if reports := trees.Tree.AppendReports(nil); !slices.Equal(reports, []error{ui.ErrFocusKeeperWithoutID}) {
		t.Errorf("the reports are %v", reports)
	}

	// It is of the last layout alone, and of none whose element has an ID.
	trees.Tree.Reset()
	trees.Tree.Add(0, declareFirstDialog(trees.Tree))
	trees.Tree.LayOut(screen, measurer{})
	if reports := trees.Tree.AppendReports(nil); len(reports) != 0 {
		t.Errorf("the reports are %v", reports)
	}
}

// Neither one its camera does not draw, one its grid has no cell for, nor one in a tree
// drawn into a texture takes focus.
func TestADialogThatIsNotThereKeepsNothing(t *testing.T) {
	onTexture := placeMenu(declareFirstDialog)
	onTexture.TakesFocus = false
	unseen := newTree()
	unseen.Add(0, declareNamed(unseen, "unseen").ID(10).Layer(9).KeepFocusInside().Children(declareFocusableBox(unseen, 11)))
	unseen.LayOut(screen, measurer{})
	withoutCell := placeTreeOf(func(tree *tree) []element {
		return []element{tree.Grid(tree.NewElement(), declareFirstDialog(tree)).Columns(1).Rows(1)}
	})
	for name, trees := range map[string]placedTree{
		"on a texture": onTexture, "unseen": placeLaidOutTree(unseen, screen, nil), "without a cell": withoutCell,
	} {
		player := newPlayer(t)
		player.settle(nil, trees)
		if got, ok := player.state.Focused(mainWindow); ok {
			t.Errorf("%s: %d has focus", name, got)
		}
	}
}

// Only what keeps focus has anything inside it, whatever else has its ID.
func TestAnElementThatSharesADialogsIDHasNothingInsideTheDialog(t *testing.T) {
	trees := placeMenu(declareFirstDialog, func(tree *tree) element {
		return tree.Horizontal(declareFocusableBox(tree, 13)).ID(10)
	})
	player := newNavigator(t, 1, placeMenu())
	player.settle(nil, trees)

	player.tap(ui.NavigationDown)

	player.update(trees)
	player.expectFocused(11)
}

// It is drawn into a texture from now on.
func TestADialogThatIsThereNoMoreGivesFocusBack(t *testing.T) {
	dialog := placeTreeOf(func(tree *tree) []element { return []element{declareFirstDialog(tree).Top(20)} })
	player := newNavigator(t, 2, placeMenu())
	player.settle(nil, placeMenu(), dialog)
	player.expectFocused(11)

	dialog.TakesFocus = false
	player.settle(nil, placeMenu(), dialog)

	player.expectFocused(2)
}

func TestATreeDeclaredAnewHasNoneOfTheDialogsItHad(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareFirstDialog(tree))
	tree.LayOut(screen, measurer{})
	tree.Reset()
	tree.Add(0, tree.NewElement(), tree.NewElement(), tree.NewElement().ID(10).Children(declareFocusableBox(tree, 11)))
	tree.LayOut(screen, measurer{})
	player := newPlayer(t)

	player.settle(nil, placeLaidOutTree(tree, screen, nil))

	player.expectNoFocus()
}

// The other window's, with the same IDs, appeared later.
func TestADialogGivesFocusBackInItsOwnWindow(t *testing.T) {
	menu := placeMenu()
	one := placeMenu(declareFirstDialog)
	two := placeMenu(declareFirstDialog, declareSecondDialog)
	onOther := placeInOtherWindow(placeMenu(declareFirstDialog))
	player := newNavigator(t, 2, menu)
	player.settle(nil, one)
	player.settle(nil, two)
	player.settle(nil, two, onOther)

	player.settle(player.requestFocus(12), two, onOther)
	player.expectFocused(21)
	player.settle(nil, one, onOther)
	player.expectFocused(12)
	player.settle(nil, menu, onOther)
	player.expectFocused(2)
	player.window = otherWindow
	player.expectFocused(11)
	player.settle(nil, menu, placeInOtherWindow(placeMenu()))
	player.expectNoFocus()
}

func TestEachWindowHasItsOwnDialogs(t *testing.T) {
	menu := placeMenu()
	onOther := placeInOtherWindow(placeMenu(declareFirstDialog))
	player := newNavigator(t, 2, menu)

	player.settle(nil, menu, onOther)
	player.expectFocused(2)
	player.tap(ui.NavigationLeft)
	player.update(menu, onOther)
	player.expectFocused(1)
	player.expectNotDismissed(menu, onOther)
	player.window = otherWindow
	player.expectFocused(11)
	player.expectDismissed(10, menu, onOther)

	// The same dialog in a window of its own.
	onMain := placeMenu(declareFirstDialog)
	player.settle(nil, onMain, onOther)
	player.window = mainWindow
	player.expectFocused(11)
	player.settle(nil, menu, onOther)
	player.expectFocused(1)
	player.window = otherWindow
	player.expectFocused(11)
}

// The dialog of a window that closes has gone, and so it has as the window opens again.
func TestAWindowThatClosesForgetsItsDialogs(t *testing.T) {
	trees := placeMenu(declareFirstDialog)
	player := newNavigator(t, 2, placeMenu())
	player.settle(nil, trees)
	player.closeWindow()
	player.update(trees)
	player.expectNoFocus()

	player.settle(nil, trees)
	player.expectFocused(11)
	player.settle(nil, placeMenu())
	player.expectNoFocus()
}

// A minimized window's dialog keeps its focus, and one that appears takes it once it shows.
func TestADialogKeepsFocusWhileItsWindowShowsNothing(t *testing.T) {
	hide := func(trees placedTree) placedTree {
		trees.TakesPointer = false
		return trees
	}
	player := newNavigator(t, 2, placeMenu())
	player.settle(nil, placeMenu(declareFirstDialog))
	player.tap(ui.NavigationRight)
	player.update(placeMenu(declareFirstDialog))
	player.settle(nil, hide(placeMenu(declareFirstDialog)))
	player.expectFocused(12)

	player.settle(nil, hide(placeMenu(declareFirstDialog, declareSecondDialog)))
	player.expectFocused(20)
	player.settle(nil, placeMenu(declareFirstDialog, declareSecondDialog))
	player.expectFocused(21)
	player.settle(nil, hide(placeMenu(declareFirstDialog)))
	player.settle(nil, placeMenu())
	player.expectFocused(2)
}

// What a layout settles of dialogs is taken with the rest.
func TestADialogTakesFocusOnlyOnceWhatALayoutSettledIsTaken(t *testing.T) {
	player := newNavigator(t, 2, placeMenu())
	var settled ui.SettledFocus[gameID, windowID]
	with := placedTrees{placeMenu(declareFirstDialog)}

	player.state.SettleFocus(with, nil, &settled)
	player.expectFocused(2)
	player.state.SettleFocus(with, nil, &settled)
	player.state.TakeFocus(&settled)
	player.expectFocused(11)

	player.state.SettleFocus(placedTrees{placeMenu()}, nil, &settled)
	player.expectFocused(11)
	player.state.SettleFocus(with, nil, &settled)
	player.state.TakeFocus(&settled)
	player.expectFocused(11)
	player.expectDismissed(10, with...)
}

// findNavigable answers the elements of a random tree, laid out, that navigation can move
// onto, in the order of the tree: those inside the last declared to keep focus inside it,
// which comes first, where one is, and all of them otherwise.
func findNavigable(tree *tree) (keeper m.Maybe[inspectedElement], navigable []inspectedElement) {
	elements := tree.Inspect(nil).Elements
	keeperIndex := -1
	for index, inspected := range elements {
		if inspected.Active && inspected.Declaration.KeepFocusInside {
			keeperIndex = index
			keeper = m.Some(inspected)
		}
	}
	for _, inspected := range elements {
		isInside := keeperIndex < 0
		for around := inspected.ParentIndex; around >= 0 && !isInside; around = elements[around].ParentIndex {
			isInside = around == keeperIndex
		}
		isDisabled := inspected.VisualStates&ui.VisualStateFlagDisabled != 0
		if isInside && inspected.Active && inspected.Declaration.Focusable && !isDisabled {
			navigable = append(navigable, inspected)
		}
	}
	return keeper, navigable
}

func TestFocusMovesToTheFirstInsideTheInnermostDialogOfARandomTree(t *testing.T) {
	forEachRandomTree(t, false, func(t *testing.T, random *randomTree, landings []landing) {
		trees := placeLaidOutTree(random.tree, random.screen, random.tree.AppendVisualLayers(nil))
		player := newPlayer(t)
		player.settle(nil, trees)
		dialog, inside := findNavigable(random.tree)
		keeper, ok := dialog.Get()
		if !ok {
			player.expectNoFocus()
			return
		}
		want := keeper.ID
		for _, isMarked := range []bool{false, true} {
			index := slices.IndexFunc(inside, func(inspected inspectedElement) bool { return inspected.Declaration.FocusFirst || !isMarked })
			if index >= 0 {
				want = inside[index].ID
			}
		}
		player.expectFocused(want.Or(0))
		if keeper.VisualStates&ui.VisualStateFlagDisabled == 0 {
			player.expectDismissed(keeper.ID.Or(0), trees)
		}
	})
}

func TestADialogThatComesAndGoesAllocatesNothing(t *testing.T) {
	screens := [...]placedTrees{{placeMenu(declareFirstDialog, declareEmptyDialog)}, {placeMenu()}}
	player := newNavigator(t, 2, screens[1]...)
	var settled ui.SettledFocus[gameID, windowID]
	update := func() {
		player.pressAction(ui.NavigationDismiss)
		for _, trees := range screens {
			player.state.SettleFocus(trees, nil, &settled)
			player.state.TakeFocus(&settled)
			player.updateAll(trees...)
		}
	}
	for range 3 {
		update()
	}

	allocations := testing.AllocsPerRun(gateMeasuredRunCount, update)

	player.expectFocused(2)
	if allocations != 0 && !raceEnabled {
		t.Errorf("a dialog coming and going allocated %v times, want none", allocations)
	}
}
