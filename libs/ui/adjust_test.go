package ui_test

import (
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// sliderRect is where placeSlider has the slider.
var sliderRect = m.Rect{X: 100, Y: 100, Width: 10, Height: 10}

// placeSlider answers a tree of the slider, a focusable box with the ID 1 that adjust makes
// adjustable, with a focusable one above it, with the ID 2, and below, left and right of it.
func placeSlider(adjust func(slider element)) placedTree {
	return placeTreeOf(func(tree *tree) []element {
		slider := declareFocusable(tree, 1, 100, 100, 10, 10)
		adjust(slider)
		return []element{
			slider,
			declareFocusable(tree, 2, 100, 50, 10, 10),
			declareFocusable(tree, 3, 100, 150, 10, 10),
			declareFocusable(tree, 4, 50, 100, 10, 10),
			declareFocusable(tree, 5, 150, 100, 10, 10),
		}
	})
}

// makeAdjust answers the interaction of the slider taking direction, the pointer being at
// zero.
func makeAdjust(direction ui.NavigationAction) interaction {
	return interaction{ID: 1, Kind: ui.InteractionAdjust, Button: ui.ButtonNone, Direction: direction, Rect: sliderRect}
}

func TestAnAdjustableElementTakesTheDirectionsOfItsAxes(t *testing.T) {
	cases := []struct {
		name   string
		adjust func(slider element)
		// taken are the directions the slider takes.
		taken []ui.NavigationAction
	}{
		{"along neither", func(element) {}, nil},
		{"along X", func(slider element) { slider.AdjustableX() }, []ui.NavigationAction{ui.NavigationLeft, ui.NavigationRight}},
		{"along Y", func(slider element) { slider.AdjustableY() }, []ui.NavigationAction{ui.NavigationUp, ui.NavigationDown}},
		{"along both", func(slider element) { slider.AdjustableX().AdjustableY() }, []ui.NavigationAction{
			ui.NavigationUp, ui.NavigationDown, ui.NavigationLeft, ui.NavigationRight,
		}},
	}
	neighbors := map[ui.NavigationAction]gameID{
		ui.NavigationUp: 2, ui.NavigationDown: 3, ui.NavigationLeft: 4, ui.NavigationRight: 5,
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			for direction, neighbor := range neighbors {
				trees := placeSlider(test.adjust)
				player := newNavigator(t, 1, trees)
				player.tap(direction)
				told := player.update(trees)
				if slices.Contains(test.taken, direction) {
					player.expect(told, makeAdjust(direction))
					player.expectFocused(1)
				} else {
					player.expectFocused(neighbor)
				}
			}
			trees := placeSlider(test.adjust)
			player := newNavigator(t, 1, trees)
			player.tap(ui.NavigationNext)
			player.update(trees)
			player.expectFocused(2)
		})
	}
}

// Each carries the pointer's position too, as every interaction does.
func TestAnAdjustIsToldOfWithWhereThePointerIs(t *testing.T) {
	trees := placeSlider(func(slider element) { slider.AdjustableX() })
	trees.PointsToUnits = m.Scaling2x3(2, 2)
	player := newNavigator(t, 1, trees)
	player.moveTo(10, 20)
	player.tap(ui.NavigationRight)

	want := makeAdjust(ui.NavigationRight)
	want.Position = m.Vec2{X: 20, Y: 40}
	player.expect(player.update(trees), want)
}

func TestWhatIsAdjustableTakesADirectionOfANamedNeighbor(t *testing.T) {
	trees := placeSlider(func(slider element) { slider.AdjustableX().FocusRight(2) })
	player := newNavigator(t, 1, trees)
	player.tap(ui.NavigationRight)

	player.expect(player.update(trees), makeAdjust(ui.NavigationRight))
}

func TestAHeldDirectionAdjustsAgainAndAgain(t *testing.T) {
	trees := placeSlider(func(slider element) { slider.AdjustableX() })
	player := newNavigator(t, 1, trees)
	player.timePassed = 100 * time.Millisecond
	player.pressAction(ui.NavigationLeft)
	adjust := makeAdjust(ui.NavigationLeft)
	for updateIndex := range 8 {
		told := player.update(trees)
		// It comes again 400 ms after the press, and then each 100 ms.
		if updateIndex == 0 || updateIndex >= 4 {
			player.expect(told, adjust)
		} else {
			player.expect(told)
		}
	}
	player.releaseAction(ui.NavigationLeft)
	player.expect(player.update(trees))
	player.timePassed = time.Second
	player.expect(player.update(trees))

	// A key of the keyboard is repeated by its presses alone.
	for _, isRepeat := range [...]bool{false, true} {
		player.events = append(player.events, ui.InputEvent[windowID]{
			Kind: ui.InputEventNavigationPress, Window: mainWindow, Action: ui.NavigationLeft, RepeatsItself: true, IsRepeat: isRepeat,
		})
	}
	player.expect(player.update(trees), adjust, adjust)
	player.expect(player.update(trees))
}

func TestADisabledElementIsNotAdjustedAndIsMovedFrom(t *testing.T) {
	trees := placeSlider(func(slider element) { slider.AdjustableX().State(ui.VisualStateFlagDisabled, 0) })
	player := newNavigator(t, 1, trees)
	player.tap(ui.NavigationRight)
	player.update(trees)

	player.expectFocused(5)
}

func TestOnlyWhatHasFocusIsAdjusted(t *testing.T) {
	trees := placeSlider(func(slider element) { slider.AdjustableX() })
	player := newNavigator(t, 4, trees)
	player.tap(ui.NavigationRight)
	player.update(trees)
	player.expectFocused(1)

	player = newPlayer(t)
	player.tap(ui.NavigationRight)
	player.expect(player.update(trees))

	// It is not focusable for being adjustable.
	alone := placeTreeOf(func(tree *tree) []element { return []element{declareBox(tree, 1, 10, 10).AdjustableX()} })
	player.settle(player.requestFocus(1), alone)
	player.expectNoFocus()
}

func TestWhileTheLookIsHiddenADirectionAdjustsNothing(t *testing.T) {
	trees := placeSlider(func(slider element) { slider.AdjustableX() })
	player := newPlayer(t)
	player.settle(player.requestFocus(1), trees)
	player.tap(ui.NavigationRight)
	player.expect(player.update(trees))

	player.tap(ui.NavigationRight)
	player.expect(player.update(trees), makeAdjust(ui.NavigationRight))
}

// As while its window is minimized.
func TestWhatAWindowDoesNotShowIsNotAdjusted(t *testing.T) {
	trees := placeSlider(func(slider element) { slider.AdjustableX() })
	player := newNavigator(t, 1, trees)
	trees.TakesPointer = false
	player.tap(ui.NavigationRight)

	player.expect(player.update(trees))
}

func TestAnAdjustableElementIsInspectedByItsAxis(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareBox(tree, 1, 10, 10).AdjustableX(), declareBox(tree, 2, 10, 10).AdjustableY())
	tree.LayOut(screen, measurer{})
	inspected := tree.Inspect(nil)
	first := findInspected(t, inspected, 1).Declaration
	second := findInspected(t, inspected, 2).Declaration
	if !first.AdjustableX || first.AdjustableY || second.AdjustableX || !second.AdjustableY {
		t.Errorf("they were declared as %v and %v", first, second)
	}
}

func TestADialogThatCountsAsFocusedIsAdjusted(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element {
		return []element{declareDialog(tree, 1).Left(100).Top(100).Width(10).Height(10).AdjustableX()}
	})
	player := newPlayer(t)
	player.state.SetAlwaysShowFocus(true)
	player.settle(nil, trees)
	player.tap(ui.NavigationRight)

	player.expect(player.update(trees), makeAdjust(ui.NavigationRight))
}
