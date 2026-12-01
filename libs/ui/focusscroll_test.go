package ui_test

import (
	"fmt"
	"testing"
	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// newScrollNavigator answers a player who uses navigation, focus being on the element with id
// in what declare declares.
func newScrollNavigator(t *testing.T, id gameID, declare func(tree *tree)) *wheelPlayer {
	t.Helper()
	p := newWheelPlayer(t, declare)
	p.state.SetAlwaysShowFocus(true)
	p.settleFocus(p.requestFocus(id), p.trees...)
	p.expectFocused(id)
	return p
}

// tapAndFinish taps action, and updates until everything that glides is where it is headed.
func (p *wheelPlayer) tapAndFinish(action ui.NavigationAction) {
	p.tap(action)
	p.finish()
}

// expectMoved fails the test if the element with id has focus.
func (p *wheelPlayer) expectMoved(id gameID) {
	p.t.Helper()
	if focused, ok := p.state.Focused(p.window); !ok || focused == id {
		p.t.Errorf("focus is on %d (%v), want it on another", focused, ok)
	}
}

// declareFocusableRows answers count focusable boxes 20 by 20 with the IDs from 1 up.
func declareFocusableRows(tree *tree, count int) []element {
	rows := declareRows(tree, count)
	for _, row := range rows {
		row.Focusable()
	}
	return rows
}

// declareFocusableList declares a list of ten focusable rows, of which five show.
func declareFocusableList(tree *tree) {
	tree.Add(0, tree.Vertical(declareFocusableRows(tree, 10)...).ID(listID).ScrollY().MaxHeight(100))
}

func TestMovingFocusBringsTheElementIntoViewJustFarEnough(t *testing.T) {
	player := newScrollNavigator(t, 5, declareFocusableList)
	player.tap(ui.NavigationDown)
	player.update(0)
	player.expectFocused(6)
	player.expectAt(map[gameID]m.Vec2{listID: {}})
	// It glides, as the wheel has it do.
	player.update(50 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 15}})
	player.update(50 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 20}})

	// What shows moves nothing.
	for range 4 {
		player.tapAndFinish(ui.NavigationUp)
	}
	player.expectFocused(2)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 20}})
	player.tapAndFinish(ui.NavigationUp)
	player.expectAt(map[gameID]m.Vec2{listID: {}})

	// Previous wraps to the last, and next back to the first.
	player.tapAndFinish(ui.NavigationPrevious)
	player.expectFocused(10)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 100}})
	player.tapAndFinish(ui.NavigationNext)
	player.expectFocused(1)
	player.expectAt(map[gameID]m.Vec2{listID: {}})
}

// Several moves of an update go on from where those before are headed, and so do repeats.
func TestMovesOfFocusAddUp(t *testing.T) {
	player := newScrollNavigator(t, 5, declareFocusableList)
	for range 3 {
		player.tap(ui.NavigationDown)
	}
	player.finish()
	player.expectFocused(8)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 60}})

	player.pressAction(ui.NavigationDown)
	player.update(0)
	player.update(400 * time.Millisecond)
	player.releaseAction(ui.NavigationDown)
	player.finish()
	player.expectFocused(10)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 100}})
}

// What the update scrolled before the move is gone on from.
func TestAMoveOfFocusGoesOnFromWhereTheListIs(t *testing.T) {
	player := newScrollNavigator(t, 5, declareFocusableList)
	player.swipe(5, 5, m.Vec2{Y: 70})
	player.tap(ui.NavigationUp)
	player.finish()

	player.expectFocused(4)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 60}})
}

func TestAMoveOfFocusScrollsAtOnceWhereNothingGlides(t *testing.T) {
	player := newScrollNavigator(t, 5, declareFocusableList)
	player.state.SetInstantScroll(true)
	player.tap(ui.NavigationDown)
	player.tap(ui.NavigationDown)
	player.update(0)

	player.expectAt(map[gameID]m.Vec2{listID: {Y: 40}})
}

// The page shows 40 of its height, and the list in it, from (0, 80) on, 50 by 50 of its four
// boxes.
func TestAMoveOfFocusScrollsEveryAreaAround(t *testing.T) {
	player := newScrollNavigator(t, 10, func(tree *tree) {
		list := tree.Grid().Columns(2).ID(listID).ScrollX().ScrollY().Width(50).Height(50).ShrinkX(0).ShrinkY(0)
		for id := range gameID(4) {
			list.Children(declareBox(tree, 1+id, 50, 50).Focusable())
		}
		tree.Add(0, tree.Vertical(
			declareBox(tree, 10, 20, 80).Focusable(), list, declareBox(tree, 11, 20, 300),
		).ID(pageID).ScrollY().Width(100).Height(40))
	})
	player.tapAndFinish(ui.NavigationDown)
	player.expectFocused(1)
	player.expectAt(map[gameID]m.Vec2{pageID: {Y: 80}, listID: {}})
	player.tapAndFinish(ui.NavigationRight)
	player.expectFocused(2)
	player.expectAt(map[gameID]m.Vec2{pageID: {Y: 80}, listID: {X: 50}})
	player.tapAndFinish(ui.NavigationDown)
	player.expectFocused(4)
	player.expectAt(map[gameID]m.Vec2{pageID: {Y: 80}, listID: {X: 50, Y: 50}})
}

// A move onto what is to show where a glide ends leaves that glide as it is.
func TestAMoveOfFocusThatScrollsNothingLeavesAGlide(t *testing.T) {
	player := newScrollNavigator(t, 5, declareFocusableList)
	player.wheel(5, 5, m.Vec2{Y: 0.5})
	player.update(0)
	player.update(50 * time.Millisecond)
	player.tap(ui.NavigationUp)
	player.update(0)
	player.update(50 * time.Millisecond)

	player.expectFocused(4)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 30}})
}

// At one and a half pixels a unit a row of 21 is 32 pixels, and the list 60.
func TestAMoveOfFocusBringsIntoViewByWholePixels(t *testing.T) {
	player := newScrollNavigator(t, 1, func(tree *tree) {
		tree.SetPixelsPerUnit(1.5)
		tree.Add(0, tree.Vertical(
			declareBox(tree, 1, 20, 21).Focusable(), declareBox(tree, 2, 20, 21).Focusable(), declareBox(tree, 3, 20, 21).Focusable(),
		).ID(listID).ScrollY().Height(40))
	})
	player.tapAndFinish(ui.NavigationDown)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 4 / 1.5}})
	player.tapAndFinish(ui.NavigationDown)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 36 / 1.5}})
}

// A disabled area does not scroll for the player, and one with no ID not at all. The page around
// it brings into view what the area shows of the element, which is none of it: its end.
func TestAMoveOfFocusScrollsNoAreaThePlayerMayNot(t *testing.T) {
	for name, setUp := range map[string]func(list element){
		"disabled":   func(list element) { list.ID(listID).State(ui.VisualStateFlagDisabled, 0) },
		"with no ID": func(element) {},
	} {
		t.Run(name, func(t *testing.T) {
			player := newScrollNavigator(t, 1, func(tree *tree) {
				list := tree.Vertical().ScrollY().Height(20).ShrinkY(0)
				for _, row := range declareFocusableRows(tree, 2) {
					list.Children(row.State(0, ui.VisualStateFlagDisabled))
				}
				setUp(list)
				tree.Add(0, tree.Vertical(declareBox(tree, 20, 20, 90), list, declareBox(tree, 21, 20, 300)).
					ID(pageID).ScrollY().Height(100))
				// It has the zero ID, which one with none is not.
				tree.Add(0, tree.Vertical(declareBox(tree, 22, 20, 200)).ID(stripID).ScrollY().Height(20).Left(300))
			})
			player.state.SetInstantScroll(true)
			player.tapAndFinish(ui.NavigationDown)
			player.expectFocused(2)
			player.expectAt(map[gameID]m.Vec2{pageID: {Y: 10}, stripID: {}})
			if name == "disabled" {
				player.expectAt(map[gameID]m.Vec2{listID: {}})
			}
		})
	}
}

// Only navigation brings what it moves focus onto into view.
func TestAClickAndTheGameBringNothingIntoView(t *testing.T) {
	player := newScrollNavigator(t, 5, declareFocusableList)
	player.settleFocus(player.requestFocus(9), player.trees...)
	player.finish()
	player.expectFocused(9)
	player.expectAt(map[gameID]m.Vec2{listID: {}})

	player.swipe(5, 5, m.Vec2{Y: 10})
	player.update(0)
	player.click(ui.ButtonLeft, 5, 5)
	player.finish()
	player.expectFocused(1)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 10}})
}

// newCoastingNavigator answers a player who has focus on the fifth row of a focusable list whose
// content was dragged by 30 and coasts on from there.
func newCoastingNavigator(t *testing.T) *wheelPlayer {
	t.Helper()
	player := newScrollNavigator(t, 5, func(tree *tree) {
		tree.Add(0, tree.Vertical(declareFocusableRows(tree, 10)...).ID(listID).ScrollY().DragScroll().MaxHeight(100))
	})
	player.press(ui.ButtonLeft, 5, 90)
	player.update(100 * time.Millisecond)
	player.moveTo(5, 60)
	player.update(100 * time.Millisecond)
	player.release(ui.ButtonLeft, 5, 60)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 30}})
	return player
}

// The coast goes on to the content's end, where the first five rows are out of sight.
func TestAMoveOfFocusGoesByWhereACoastEnds(t *testing.T) {
	player := newCoastingNavigator(t)
	player.tapAndFinish(ui.NavigationUp)
	player.expectFocused(4)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 60}})

	player = newCoastingNavigator(t)
	for range 2 {
		player.tap(ui.NavigationDown)
	}
	player.finish()
	player.expectFocused(7)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 100}})
}

func TestAStickAPageAndAStepEndACoast(t *testing.T) {
	player := newCoastingNavigator(t)
	player.pushStick(m.Vec2{Y: 5})
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 35}})

	player = newCoastingNavigator(t)
	player.tapAndFinish(ui.NavigationPageUp)
	player.expectAt(map[gameID]m.Vec2{listID: {}})
}

// declareStickPage declares a page 100 by 100, 400 high inside, of a focusable box, a list of
// focusable rows and a strip that scrolls sideways, of a focusable box and another.
func declareStickPage(tree *tree) {
	tree.Add(0, tree.Vertical(
		declareBox(tree, 30, 20, 20).Focusable(),
		tree.Vertical(declareFocusableRows(tree, 10)...).ID(listID).ScrollY().Height(50).ShrinkY(0),
		tree.Horizontal(declareBox(tree, 20, 100, 30).Focusable(), declareBox(tree, 21, 100, 30)).ID(stripID).ScrollX().Width(100),
		declareBox(tree, 22, 20, 300),
	).ID(pageID).ScrollY().Width(100).Height(100))
}

func TestAStickScrollsTheInnermostAreaAroundFocusAlongEachAxis(t *testing.T) {
	player := newScrollNavigator(t, 1, declareStickPage)
	player.pushStick(m.Vec2{X: 7, Y: 9})
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 9}, pageID: {}, stripID: {}})
	player.pushStick(m.Vec2{Y: -4})
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 5}})
	// At its end it passes nothing on.
	player.pushStick(m.Vec2{Y: 500})
	player.pushStick(m.Vec2{Y: 500})
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 150}, pageID: {}})

	player = newScrollNavigator(t, 20, declareStickPage)
	player.pushStick(m.Vec2{X: 7, Y: 9})
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {}, pageID: {Y: 9}, stripID: {X: 7}})

	player = newScrollNavigator(t, 30, declareStickPage)
	player.pushStick(m.Vec2{X: 7, Y: 9})
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {}, pageID: {Y: 9}, stripID: {}})
}

func TestAStickPassesOverAnAreaItCannotScroll(t *testing.T) {
	for name, setUp := range map[string]func(list element){
		"all shows":  func(list element) { list.ID(listID).ScrollY().Height(200) },
		"disabled":   func(list element) { list.ID(listID).ScrollY().Height(50).State(ui.VisualStateFlagDisabled, 0) },
		"with no ID": func(list element) { list.ScrollY().Height(50) },
		"sideways":   func(list element) { list.ID(listID).ScrollX().Height(50).Width(5) },
	} {
		t.Run(name, func(t *testing.T) {
			player := newScrollNavigator(t, 1, func(tree *tree) {
				list := tree.Vertical(declareFocusableRows(tree, 10)...).ShrinkY(0)
				setUp(list)
				tree.Add(0, tree.Vertical(list, declareBox(tree, 22, 20, 300)).ID(pageID).ScrollY().Height(100))
			})
			player.pushStick(m.Vec2{Y: 9})
			player.update(0)
			player.expectAt(map[gameID]m.Vec2{pageID: {Y: 9}})
		})
	}
}

func TestAStickScrollsTheAreaThatHasFocusItself(t *testing.T) {
	player := newScrollNavigator(t, listID, func(tree *tree) { tree.Add(0, declareList(tree, 10, 100).Focusable()) })
	player.pushStick(m.Vec2{Y: 9})
	player.update(0)

	player.expectAt(map[gameID]m.Vec2{listID: {Y: 9}})
}

func TestAStickScrollsByTheWindowsPointsAndEndsAGlide(t *testing.T) {
	player := newScrollNavigator(t, 1, declareFocusableList)
	player.trees[0].PointsToUnits = m.Scaling2x3(0.5, 0.5)
	player.wheel(5, 5, m.Vec2{Y: 1})
	player.pushStick(m.Vec2{Y: 30})
	player.finish()

	player.expectAt(map[gameID]m.Vec2{listID: {Y: 15}})
}

func TestAStickLeavesAGlideAlongTheOtherAxis(t *testing.T) {
	player := newScrollNavigator(t, 1, func(tree *tree) {
		tree.Add(0, tree.Overlay(declareBox(tree, 1, 400, 400).Focusable()).ID(listID).ScrollX().ScrollY().Width(100).Height(100))
	})
	player.wheel(5, 5, m.Vec2{Y: 1})
	player.pushStick(m.Vec2{X: 30})
	player.finish()

	player.expectAt(map[gameID]m.Vec2{listID: {X: 30, Y: 60}})
}

// It shows the look of what it scrolls around too.
func TestScrollingByNavigationActsWhileTheLookIsHidden(t *testing.T) {
	for name, scroll := range map[string]func(player *wheelPlayer){
		"by stick": func(player *wheelPlayer) { player.pushStick(m.Vec2{Y: 100}) },
		"by page":  func(player *wheelPlayer) { player.tap(ui.NavigationPageDown) },
	} {
		t.Run(name, func(t *testing.T) {
			player := newScrollNavigator(t, 1, declareFocusableList)
			player.state.SetAlwaysShowFocus(false)
			scroll(player)
			player.finish()
			player.expectAt(map[gameID]m.Vec2{listID: {Y: 100}})
			player.tap(ui.NavigationDown)
			player.update(0)
			player.expectFocused(2)
		})
	}
}

func TestScrollingByNavigationDoesNothingWhereNothingThatShowsHasFocus(t *testing.T) {
	scroll := func(player *wheelPlayer) {
		player.pushStick(m.Vec2{Y: 9})
		player.tap(ui.NavigationPageDown)
		player.finish()
	}
	player := newScrollNavigator(t, 1, declareFocusableList)
	player.trees[0].TakesPointer = false
	scroll(player)
	player.expectAt(map[gameID]m.Vec2{listID: {}})

	player.settleFocus(player.requestNoFocus(), player.trees...)
	scroll(player)
	player.expectAt(map[gameID]m.Vec2{listID: {}})

	player.settleFocus(player.requestFocus(1), player.trees...)
	player.window = otherWindow
	scroll(player)
	player.expectAt(map[gameID]m.Vec2{listID: {}})

	// Focus may be on what is in no area at all.
	player = newScrollNavigator(t, 1, func(tree *tree) { tree.Add(0, declareFocusableBox(tree, 1)) })
	scroll(player)
	player.expectFocused(1)
}

func TestAPageScrollsByWhatShows(t *testing.T) {
	player := newScrollNavigator(t, 1, func(tree *tree) {
		tree.SetPixelsPerUnit(2)
		tree.Add(0, tree.Vertical(declareFocusableRows(tree, 13)...).ID(listID).ScrollY().Height(100).Padding(5))
	})
	player.tap(ui.NavigationPageDown)
	player.update(0)
	player.update(50 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 67.5}})
	player.expectFocused(1)
	// Another goes on from where it is headed.
	player.tapAndFinish(ui.NavigationPageDown)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 170}})
	player.tapAndFinish(ui.NavigationPageUp)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 80}})
	player.tapAndFinish(ui.NavigationPageUp)
	player.expectAt(map[gameID]m.Vec2{listID: {}})

	// Held, it goes on.
	player.pressAction(ui.NavigationPageDown)
	player.update(0)
	player.update(399 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 90}})
	player.update(time.Millisecond)
	player.releaseAction(ui.NavigationPageDown)
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 170}})
}

// A page goes along Y, and along X only where nothing around focus scrolls along Y.
func TestAPageGoesSidewaysWhereNothingAroundFocusScrollsVertically(t *testing.T) {
	player := newScrollNavigator(t, 20, declareStickPage)
	player.tapAndFinish(ui.NavigationPageDown)
	player.expectAt(map[gameID]m.Vec2{stripID: {}, pageID: {Y: 100}})

	player = newScrollNavigator(t, 20, func(tree *tree) {
		tree.Add(0, tree.Horizontal(declareBox(tree, 20, 100, 30).Focusable(), declareBox(tree, 21, 100, 30)).
			ID(stripID).ScrollX().Width(60))
	})
	player.tapAndFinish(ui.NavigationPageDown)
	player.expectAt(map[gameID]m.Vec2{stripID: {X: 60}})
	player.tapAndFinish(ui.NavigationPageUp)
	player.expectAt(map[gameID]m.Vec2{stripID: {}})
}

// newReader answers a player who has focus on a focusable area of text, 100 by 100 and 230 high
// inside, as change changes it, between two focusable boxes, with another right of it.
func newReader(t *testing.T, change func(tree *tree, text element)) *wheelPlayer {
	t.Helper()
	return newScrollNavigator(t, listID, func(tree *tree) {
		text := tree.Vertical(declareBox(tree, 20, 100, 230)).ID(listID).Focusable().ScrollY().Width(100).Height(100)
		if change != nil {
			change(tree, text)
		}
		tree.Add(0,
			tree.Vertical(declareBox(tree, 1, 20, 20).Focusable(), text, declareBox(tree, 2, 20, 20).Focusable()),
			declareFocusable(tree, 3, 200, 60, 10, 10),
		)
	})
}

func TestAFocusableAreaOfNothingFocusableIsScrolledByTheDirectionsUntilItsEnd(t *testing.T) {
	player := newReader(t, nil)
	// It glides a step of the wheel.
	player.tap(ui.NavigationDown)
	player.update(0)
	player.update(50 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 45}})
	player.update(50 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 60}})
	player.tapAndFinish(ui.NavigationDown)
	player.tap(ui.NavigationDown)
	player.update(0)
	player.expectFocused(listID)
	// Its end is told from where it is headed.
	player.tapAndFinish(ui.NavigationDown)
	player.expectFocused(2)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 130}})

	player.tapAndFinish(ui.NavigationUp)
	player.expectFocused(listID)
	for range 3 {
		player.tapAndFinish(ui.NavigationUp)
		player.expectFocused(listID)
	}
	player.expectAt(map[gameID]m.Vec2{listID: {}})
	player.tapAndFinish(ui.NavigationUp)
	player.expectFocused(1)

	// Along an axis it does not scroll, and to the next, focus moves.
	for _, action := range []ui.NavigationAction{ui.NavigationRight, ui.NavigationNext} {
		player.settleFocus(player.requestFocus(listID), player.trees...)
		player.tapAndFinish(action)
		player.expectMoved(listID)
		player.expectAt(map[gameID]m.Vec2{listID: {}})
	}
}

func TestTheDirectionsScrollByTheStepSetAndTheWindowsPoints(t *testing.T) {
	player := newReader(t, nil)
	player.state.SetScrollStep(10)
	player.trees[0].PointsToUnits = m.Scaling2x3(0.5, 0.5)
	player.tapAndFinish(ui.NavigationDown)

	player.expectAt(map[gameID]m.Vec2{listID: {Y: 5}})
}

func TestAHeldDirectionScrollsOnAndThenMovesFocus(t *testing.T) {
	player := newReader(t, nil)
	player.pressAction(ui.NavigationDown)
	player.update(0)
	for range 3 {
		player.update(400 * time.Millisecond)
	}
	player.releaseAction(ui.NavigationDown)
	player.finish()

	player.expectFocused(2)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 130}})
}

func TestWhichFocusedAreasTheDirectionsScroll(t *testing.T) {
	cases := []struct {
		name    string
		change  func(tree *tree, text element)
		scrolls bool
	}{
		{"something focusable inside", func(tree *tree, text element) {
			text.Children(tree.Vertical(declareBox(tree, 21, 10, 10).Focusable()))
		}, false},
		// Focus could not move onto it.
		{"something disabled inside", func(tree *tree, text element) {
			text.Children(declareBox(tree, 21, 10, 10).Focusable().State(ui.VisualStateFlagDisabled, 0))
		}, true},
		{"disabled", func(_ *tree, text element) { text.State(ui.VisualStateFlagDisabled, 0) }, false},
		{"all shows", func(_ *tree, text element) { text.Height(230) }, false},
		{"adjustable along the other axis", func(_ *tree, text element) { text.AdjustableX() }, true},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			player := newReader(t, test.change)
			player.tapAndFinish(ui.NavigationDown)
			if test.scrolls {
				player.expectFocused(listID)
				player.expectAt(map[gameID]m.Vec2{listID: {Y: 60}})
			} else {
				player.expectMoved(listID)
				player.expectAt(map[gameID]m.Vec2{listID: {}})
			}
		})
	}
}

func TestAnAdjustableAreaIsAdjustedAndNotScrolled(t *testing.T) {
	player := newReader(t, func(_ *tree, text element) { text.AdjustableY() })
	player.tapAndFinish(ui.NavigationDown)

	player.expectFocused(listID)
	player.expectAt(map[gameID]m.Vec2{listID: {}})
}

func TestWhileTheLookIsHiddenADirectionScrollsNothing(t *testing.T) {
	player := newReader(t, nil)
	player.state.SetAlwaysShowFocus(false)
	player.tapAndFinish(ui.NavigationDown)
	player.expectAt(map[gameID]m.Vec2{listID: {}})

	player.tapAndFinish(ui.NavigationDown)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 60}})
}

// As a message too long to show, with nothing to focus.
func TestADialogThatCountsAsFocusedIsScrolledByTheDirections(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0, tree.Vertical(declareBox(tree, 20, 100, 230)).ID(listID).KeepFocusInside().ScrollY().Height(100))
	})
	player.state.SetAlwaysShowFocus(true)
	player.update(0)
	player.expectFocused(listID)
	player.tapAndFinish(ui.NavigationDown)

	player.expectAt(map[gameID]m.Vec2{listID: {Y: 60}})
}

func TestFocusIsInUseFromNavigationUntilAPointersUse(t *testing.T) {
	trees := placeFocusableBoxes(3)
	steps := []struct {
		name    string
		do      func(player *player)
		isInUse bool
	}{
		{"at first", func(*player) {}, false},
		{"a direction", func(player *player) { player.tap(ui.NavigationRight) }, true},
		{"nothing", func(*player) {}, true},
		{"the pointer moves", func(player *player) { player.moveTo(300, 300) }, false},
		{"a press of the action", func(player *player) { player.tap(ui.NavigationPress) }, true},
		{"a press of the pointer", func(player *player) { player.press(ui.ButtonRight, 300, 300) }, false},
		{"a stick scrolls nothing", func(player *player) { player.pushStick(m.Vec2{Y: 1}) }, true},
		{"the wheel", func(player *player) { player.wheel(300, 300, m.Vec2{Y: 1}) }, true},
		{"the pointer of another window moves", func(player *player) {
			player.window = otherWindow
			player.enter()
			player.moveTo(1, 1)
			player.window = mainWindow
		}, false},
		{"a direction again", func(player *player) { player.tap(ui.NavigationLeft) }, true},
		{"both, the pointer last", func(player *player) { player.tap(ui.NavigationRight); player.moveTo(301, 300) }, false},
		{"both, the pointer first", func(player *player) { player.moveTo(302, 300); player.tap(ui.NavigationRight) }, true},
	}
	for _, alwaysShowsFocus := range []bool{false, true} {
		player := newPlayer(t)
		player.state.SetAlwaysShowFocus(alwaysShowsFocus)
		player.settle(player.requestFocus(1), trees)
		for _, step := range steps {
			step.do(player)
			player.update(trees)
			want := gameID(0)
			if step.isInUse {
				want, _ = player.state.Focused(mainWindow)
			}
			if id, isInUse := player.state.FocusInUse(); id != want || isInUse != step.isInUse {
				t.Errorf("%s, always showing it: %v: focus in use is on %d (%v), want %d (%v)", step.name, alwaysShowsFocus, id, isInUse, want, step.isInUse)
			}
		}
		player.settle(player.requestNoFocus(), trees)
		if id, isInUse := player.state.FocusInUse(); isInUse {
			t.Errorf("with nothing focused, focus is in use on %d", id)
		}
	}
}

func TestFocusInUseIsThatOfTheWindowNavigatedLast(t *testing.T) {
	onMain := placeFocusableBoxes(3)
	onOther := placeInOtherWindow(placeTreeOf(func(tree *tree) []element {
		return []element{declareFocusable(tree, 9, 0, 0, 10, 10)}
	}))
	player := newPlayer(t)
	player.settle(player.requestFocus(1), onMain, onOther)
	player.settle(player.requestFocus(9), onMain, onOther)
	for _, window := range []windowID{mainWindow, otherWindow, mainWindow} {
		player.window = window
		player.tap(ui.NavigationUp)
		player.update(onMain, onOther)
		want := map[windowID]gameID{mainWindow: 1, otherWindow: 9}[window]
		if id, isInUse := player.state.FocusInUse(); id != want || !isInUse {
			t.Errorf("focus in use is on %d (%v), want %d", id, isInUse, want)
		}
	}
}

// A dialog that takes focus brings what has it into view, as moving focus does.
func TestADialogThatTakesFocusBringsItIntoView(t *testing.T) {
	isOpen := false
	declare := func(tree *tree) {
		tree.Add(0, declareFocusable(tree, 70, 200, 0, 20, 20))
		if isOpen {
			rows := declareFocusableRows(tree, 10)
			rows[7].FocusFirst()
			tree.Add(0, tree.Vertical(rows...).ID(listID).ScrollY().MaxHeight(100).KeepFocusInside())
		}
	}
	player := newWheelPlayer(t, declare)
	player.settleFocus(player.requestFocus(70), player.trees...)
	player.update(0)
	isOpen = true
	player.update(0)
	player.expectFocused(8)
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 60}})

	// It does so once: what the player scrolls off stays off.
	player.swipe(5, 5, m.Vec2{Y: -60})
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {}})

	// The focus it gives back is not brought into view, nor is what the game focuses in it as it
	// appears.
	isOpen = false
	player.update(0)
	isOpen = true
	player.update(0)
	player.settleFocus(player.requestFocus(10), player.trees...)
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {}})
}

func TestTheGamesFocusAndFocusPassedOnBringNothingIntoView(t *testing.T) {
	isOpen := false
	isLastDeclared := true
	declare := func(tree *tree) {
		rows := declareFocusableRows(tree, 10)
		if !isLastDeclared {
			rows = rows[:9]
		}
		tree.Add(0, tree.Vertical(rows...).ID(listID).ScrollY().MaxHeight(100))
		if isOpen {
			tree.Add(0, tree.Overlay(declareFocusable(tree, 70, 200, 0, 20, 20)).ID(71).KeepFocusInside())
		}
	}
	player := newWheelPlayer(t, declare)
	player.settleFocus(player.requestFocus(10), player.trees...)
	player.finish()
	player.expectFocused(10)
	player.expectAt(map[gameID]m.Vec2{listID: {}})

	// Passed on from what goes.
	isLastDeclared = false
	player.finish()
	player.expectFocused(9)
	player.expectAt(map[gameID]m.Vec2{listID: {}})

	// Given back by a dialog that goes, and by what is clicked.
	isOpen = true
	player.finish()
	player.expectFocused(70)
	isOpen = false
	player.finish()
	player.expectFocused(9)
	player.expectAt(map[gameID]m.Vec2{listID: {}})
	player.clickAt(5, 99)
	player.expectFocused(5)
	player.swipe(5, 5, m.Vec2{Y: 10})
	player.update(0)
	player.clickAt(5, 99)
	player.expectFocused(6)
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 10}})
}

// The game's Focus in the layout a dialog appears in says what has focus, so nothing is brought
// into view.
func TestTheGamesFocusInADialogThatAppearsBringsNothingIntoView(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(declareFocusableRows(tree, 10)...).ID(listID).ScrollY().MaxHeight(100).KeepFocusInside())
	player := newPlayer(t)
	trees := update(&player.state, tree)
	player.settleFocus(player.requestFocus(10), trees...)
	player.expectFocused(10)
	player.update(trees...)
	player.timePassed = time.Second
	player.update(trees...)
	update(&player.state, tree)

	expectPosition(t, tree, listID, m.Vec2{}, m.Vec2{Y: 100})
}

// The press that only shows the focused look brings what has focus into view.
func TestThePressThatOnlyShowsTheLookBringsFocusIntoView(t *testing.T) {
	for _, action := range []ui.NavigationAction{ui.NavigationDown, ui.NavigationNext, ui.NavigationPress} {
		t.Run(fmt.Sprint(action), func(t *testing.T) {
			player := newWheelPlayer(t, declareFocusableList)
			player.settleFocus(player.requestFocus(8), player.trees...)
			player.tapAndFinish(action)
			player.expectFocused(8)
			player.expectAt(map[gameID]m.Vec2{listID: {Y: 60}})

			// OK on what shows presses it where it is.
			player.swipe(5, 5, m.Vec2{Y: -60})
			player.tapAndFinish(ui.NavigationPress)
			player.expectAt(map[gameID]m.Vec2{listID: {}})
		})
	}
}
