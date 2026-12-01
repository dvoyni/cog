package ui_test

import (
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// declareDraggedList declares the wheel's list, its content dragged, and declareLongDraggedList
// one of a hundred rows.
func declareDraggedList(tree *tree) { tree.Add(0, declareList(tree, 10, 100).DragScroll()) }

func declareLongDraggedList(tree *tree) { tree.Add(0, declareList(tree, 100, 100).DragScroll()) }

// declareDisabledDraggedList declares what declareDraggedList does, disabled.
func declareDisabledDraggedList(tree *tree) {
	tree.Add(0, declareList(tree, 10, 100).DragScroll().State(ui.VisualStateFlagDisabled, 0))
}

// declareDraggedCanvas declares an area 100 by 100, size by size inside, dragged both ways.
func declareDraggedCanvas(tree *tree, size float32) {
	tree.Add(0, tree.Overlay(declareBox(tree, 1, size, size)).ID(listID).ScrollX().ScrollY().DragScroll().Width(100).Height(100))
}

// drag has the player press the left button at (x, y) and, 10 ms later, be movement away.
func (p *wheelPlayer) drag(x, y float32, movement m.Vec2) {
	p.press(ui.ButtonLeft, x, y)
	p.update(0)
	p.moveTo(x+movement.X, y+movement.Y)
	p.update(10 * time.Millisecond)
}

// flick has the player do so and release the button there at once: content coasts 25 times as
// far as it was dragged.
func (p *wheelPlayer) flick(x, y float32, movement m.Vec2) {
	p.drag(x, y, movement)
	p.release(ui.ButtonLeft, x+movement.X, y+movement.Y)
	p.update(0)
}

// clickAt has the player click at (x, y), and answers what that tells.
func (p *wheelPlayer) clickAt(x, y float32) []interaction {
	p.click(ui.ButtonLeft, x, y)
	return p.update(0)
}

// expectTold fails t unless what was told of is of the IDs, the kinds and the buttons of want.
func expectTold(t *testing.T, told []interaction, want ...interaction) {
	t.Helper()
	var got []interaction
	for _, one := range told {
		got = append(got, interaction{ID: one.ID, Kind: one.Kind, Button: one.Button})
	}
	if !slices.Equal(got, want) {
		t.Errorf("told of %+v, want %+v", got, want)
	}
}

// expectClick fails t unless what was told of is a click of the element with id.
func expectClick(t *testing.T, told []interaction, id gameID) {
	t.Helper()
	expectTold(t, told,
		interaction{ID: id, Kind: ui.InteractionDown}, interaction{ID: id, Kind: ui.InteractionUp}, interaction{ID: id, Kind: ui.InteractionClick})
}

func TestContentIsDraggedOnceThePointerIsPastTheThreshold(t *testing.T) {
	player := newWheelPlayer(t, declareDraggedList)
	player.press(ui.ButtonLeft, 5, 85)
	expectTold(t, player.update(0), interaction{ID: 5, Kind: ui.InteractionDown})

	// Across it and up to the threshold along it, it is none.
	player.moveTo(50, 81)
	expectTold(t, player.update(0))
	player.expectAt(map[gameID]m.Vec2{listID: {}})

	// What held the button lets go of it, and the content is where the pointer took it.
	player.moveTo(5, 80)
	player.expect(player.update(0), interaction{
		ID: 5, Kind: ui.InteractionCancel, Position: m.Vec2{X: 5, Y: 80}, Rect: m.Rect{Y: 80, Width: 20, Height: 20},
	})
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 5}})

	// Moves are handled together, and outside the window too.
	player.moveTo(5, 70)
	player.moveTo(5, 60)
	expectTold(t, player.update(0))
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 25}})
	player.leave()
	player.moveTo(-5, 40)
	expectTold(t, player.update(0))
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 45}})
	player.enter()

	// Past an end it stays there, and comes back as soon as the pointer does.
	player.moveTo(5, -200)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 100}})
	player.moveTo(5, -190)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 90}})

	// Its release is no click, though it is where it was pressed.
	player.moveTo(5, 85)
	player.release(ui.ButtonLeft, 5, 85)
	expectTold(t, player.update(0))
	player.expectAt(map[gameID]m.Vec2{listID: {}})
	player.moveTo(5, 5)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {}})
}

func TestTheThresholdOfContentIsThatOfADrag(t *testing.T) {
	player := newWheelPlayer(t, declareDraggedList)
	player.state.SetDragThreshold(20)
	player.drag(5, 85, m.Vec2{Y: -20})
	player.expectAt(map[gameID]m.Vec2{listID: {}})
	player.moveTo(5, 64)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 21}})
}

func TestAnElementInContentIsClickedWithinTheThreshold(t *testing.T) {
	player := newWheelPlayer(t, declareDraggedList)
	player.press(ui.ButtonLeft, 5, 85)
	player.release(ui.ButtonLeft, 5, 81)
	expectClick(t, player.update(0), 5)

	// The press is over.
	player.moveTo(5, 20)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {}})
}

func TestOnlyTheLeftButtonDragsContentAndOnlyWhereItIsAskedFor(t *testing.T) {
	player := newWheelPlayer(t, declareDraggedList)
	player.press(ui.ButtonRight, 5, 85)
	player.moveTo(5, 25)
	player.update(0)
	player.release(ui.ButtonRight, 5, 25)
	expectTold(t, player.update(0), interaction{ID: 5, Kind: ui.InteractionUp, Button: ui.ButtonRight})
	player.expectAt(map[gameID]m.Vec2{listID: {}})

	// Another button's press and release leave the left one's drag, and it leaves theirs.
	player.press(ui.ButtonRight, 5, 85)
	player.drag(5, 85, m.Vec2{Y: -20})
	player.release(ui.ButtonRight, 5, 65)
	expectTold(t, player.update(0),
		interaction{ID: 5, Kind: ui.InteractionUp, Button: ui.ButtonRight}, interaction{ID: 5, Kind: ui.InteractionClick, Button: ui.ButtonRight})
	player.moveTo(5, 60)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 25}})

	player = newWheelPlayer(t, declareWheelList)
	player.press(ui.ButtonLeft, 5, 85)
	player.moveTo(5, 25)
	player.update(0)
	player.release(ui.ButtonLeft, 5, 25)
	expectTold(t, player.update(0), interaction{ID: 5, Kind: ui.InteractionUp})
	player.expectAt(map[gameID]m.Vec2{listID: {}})
}

func TestWhatContentIsDraggedFrom(t *testing.T) {
	cases := []struct {
		name string
		// pressed is what the list holds, pressed at (5, 25).
		pressed func(tree *tree) element
		// told are the interactions of a drag of 20 up.
		told []interaction
		// isDragged is whether the content is.
		isDragged bool
	}{
		{"an element", func(tree *tree) element { return declareBox(tree, 1, 20, 300) },
			[]interaction{{ID: 1, Kind: ui.InteractionDown}, {ID: 1, Kind: ui.InteractionCancel}}, true},
		{"the area itself", func(tree *tree) element { return tree.NewElement().Width(20).Height(300) },
			[]interaction{{ID: listID, Kind: ui.InteractionDown}, {ID: listID, Kind: ui.InteractionCancel}}, true},
		{"a disabled element", func(tree *tree) element {
			return declareBox(tree, 1, 20, 300).State(ui.VisualStateFlagDisabled, 0)
		}, nil, true},
		{"a disabled draggable element", func(tree *tree) element {
			return declareBox(tree, 1, 20, 300).Draggable().State(ui.VisualStateFlagDisabled, 0)
		}, nil, true},
		{"a draggable element", func(tree *tree) element { return declareBox(tree, 1, 20, 300).Draggable() }, []interaction{
			{ID: 1, Kind: ui.InteractionDown}, {ID: 1, Kind: ui.InteractionDragStart}, {ID: 1, Kind: ui.InteractionDragEnd}, {ID: 1, Kind: ui.InteractionUp},
		}, false},
		{"what holds the button in a draggable element", func(tree *tree) element {
			return tree.Overlay(declareBox(tree, 2, 20, 300)).ID(1).Draggable()
		}, []interaction{{ID: 2, Kind: ui.InteractionDown}, {ID: 2, Kind: ui.InteractionCancel}}, true},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			player := newWheelPlayer(t, func(tree *tree) {
				tree.Add(0, tree.Vertical(test.pressed(tree)).ID(listID).ScrollY().DragScroll().Height(100))
			})
			player.press(ui.ButtonLeft, 5, 25)
			player.moveTo(5, 5)
			player.release(ui.ButtonLeft, 5, 5)

			expectTold(t, player.update(0), test.told...)

			want := m.Vec2{}
			if test.isDragged {
				want.Y = 20
			}
			player.expectAt(map[gameID]m.Vec2{listID: want})
		})
	}
}

func TestADraggableAreaKeepsThePressesOfItsOwn(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0, tree.Overlay(declareBox(tree, 1, 20, 300)).ID(listID).ScrollY().DragScroll().Draggable().Width(50).Height(100))
	})
	player.drag(30, 50, m.Vec2{Y: -20})
	player.expectAt(map[gameID]m.Vec2{listID: {}})
	player.release(ui.ButtonLeft, 30, 30)
	player.drag(5, 50, m.Vec2{Y: -20})
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 20}})
}

func TestTheInnermostAreaThatCanStillMoveThatWayIsDragged(t *testing.T) {
	cases := []struct {
		name string
		// listPosition is where the list is scrolled to before.
		listPosition float32
		x, y         float32
		movement     m.Vec2
		want         map[gameID]m.Vec2
	}{
		{"the list", 0, 5, 45, m.Vec2{Y: -10}, map[gameID]m.Vec2{listID: {Y: 10}, pageID: {}}},
		{"the list, back", 50, 5, 5, m.Vec2{Y: 10}, map[gameID]m.Vec2{listID: {Y: 40}, pageID: {}}},
		{"the page, the list being at its end", 150, 5, 45, m.Vec2{Y: -10}, map[gameID]m.Vec2{listID: {Y: 150}, pageID: {Y: 10}}},
		{"the list, back from its end", 150, 5, 5, m.Vec2{Y: 10}, map[gameID]m.Vec2{listID: {Y: 140}, pageID: {}}},
		{"neither, both being at their start", 0, 5, 5, m.Vec2{Y: 10}, map[gameID]m.Vec2{listID: {}, pageID: {}}},
		{"the strip", 0, 5, 60, m.Vec2{X: -10}, map[gameID]m.Vec2{stripID: {X: 10}, pageID: {}}},
		{"the page, the strip being at its start", 0, 5, 60, m.Vec2{X: 10, Y: -5}, map[gameID]m.Vec2{stripID: {}, pageID: {Y: 5}}},
		{"the strip, dragged along it the most", 0, 5, 60, m.Vec2{X: -7, Y: -6}, map[gameID]m.Vec2{stripID: {X: 7}, pageID: {}}},
		{"the page, dragged along it the most", 0, 5, 60, m.Vec2{X: -6, Y: -7}, map[gameID]m.Vec2{stripID: {}, pageID: {Y: 7}}},
		{"the strip, the page being at its start", 0, 5, 60, m.Vec2{X: -6, Y: 7}, map[gameID]m.Vec2{stripID: {X: 6}, pageID: {}}},
		{"what lies in the page alone", 0, 5, 90, m.Vec2{X: -20, Y: -10}, map[gameID]m.Vec2{listID: {}, stripID: {}, pageID: {Y: 10}}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			player := newWheelPlayer(t, declareWheelPage)
			player.swipe(5, 5, m.Vec2{Y: test.listPosition})
			player.update(0)
			player.drag(test.x, test.y, test.movement)
			player.expectAt(test.want)
		})
	}
}

// It stays with the one it began with, and is not passed on at its end.
func TestADragOfContentIsOneAreasTillTheRelease(t *testing.T) {
	player := newWheelPlayer(t, declareWheelPage)
	player.drag(5, 45, m.Vec2{Y: -140})
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 140}, pageID: {}})
	player.moveTo(5, -200)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 150}, pageID: {}})
	player.moveTo(-100, -190)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 140}, pageID: {}, stripID: {}})
}

func TestADisabledAreaLeavesTheDragToThatAround(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0, tree.Vertical(
			declareList(tree, 10, 50).ShrinkY(0).DragScroll().State(ui.VisualStateFlagDisabled, 0),
			declareBox(tree, 22, 20, 320),
		).ID(pageID).ScrollY().DragScroll().Width(100).Height(100))
	})
	player.drag(5, 45, m.Vec2{Y: -10})
	player.expectAt(map[gameID]m.Vec2{listID: {}, pageID: {Y: 10}})
}

func TestContentIsDraggedAlongBothAxesWhicheverItBeganAlong(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) { declareDraggedCanvas(tree, 400) })
	player.drag(50, 50, m.Vec2{X: -3, Y: -10})
	player.expectAt(map[gameID]m.Vec2{listID: {X: 3, Y: 10}})
	player.moveTo(30, 60)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {X: 20}})
}

// The screen is seen turned or mirrored, at two points to a unit along X and four along Y: what
// is under the pointer stays there.
func TestContentFollowsThePointerHoweverTheScreenIsSeen(t *testing.T) {
	for _, unitsToPoints := range []m.Mat2x3{
		m.Scaling2x3(2, 4), m.Rotation2x3(1).Mul(m.Scaling2x3(2, 4)), m.Scaling2x3(-2, 4),
	} {
		player := newWheelPlayer(t, func(tree *tree) { declareDraggedCanvas(tree, 400) })
		pointsToUnits, _ := unitsToPoints.Inverse()
		findPoint := func(x, y float32) m.Vec2 {
			player.trees[0].PointsToUnits = pointsToUnits
			player.trees[0].Area = m.Rect{X: -1000, Y: -1000, Width: 2000, Height: 2000}
			return unitsToPoints.TransformPoint(m.Vec2{X: x, Y: y})
		}
		// It begins more than four points along either axis.
		for _, begun := range []m.Vec2{{X: 1.9, Y: 1.1}, {X: 2.1, Y: 0.9}} {
			point := findPoint(50, 50)
			player.press(ui.ButtonLeft, point.X, point.Y)
			player.update(0)
			for _, step := range []struct{ moved, want m.Vec2 }{
				{m.Vec2{X: 1.9, Y: 0.9}, m.Vec2{}},
				{begun, begun},
				{m.Vec2{X: 30, Y: 20}, m.Vec2{X: 30, Y: 20}},
			} {
				point = findPoint(50-step.moved.X, 50-step.moved.Y)
				player.moveTo(point.X, point.Y)
				player.update(0)
				player.expectAt(map[gameID]m.Vec2{listID: step.want})
			}
			point = findPoint(50, 50)
			player.release(ui.ButtonLeft, point.X, point.Y)
			player.update(0)
		}
	}
}

// Another with its ID is in the other window, at another scale.
func TestContentIsDraggedInTheUnitsOfItsWindow(t *testing.T) {
	player := newPlayer(t)
	trees := []*tree{newTree(), newTree()}
	var positions scrollPositions
	layOut := func() placedTrees {
		for _, tree := range trees {
			tree.Reset()
			declareDraggedList(tree)
		}
		placed := updateBy(&positions, &player.state, trees...)
		placed[0].Window = otherWindow
		placed[0].PointsToUnits = m.Scaling2x3(3, 3)
		placed[1].Screen = 1
		return placed
	}
	placed := layOut()
	player.press(ui.ButtonLeft, 5, 85)
	player.update(placed...)
	player.moveTo(5, 75)
	player.update(layOut()...)
	layOut()
	expectPosition(t, trees[1], listID, m.Vec2{Y: 10}, m.Vec2{Y: 100})
}

// It goes from where it is, which is not where a glide is headed.
func TestContentHeadedForItsEndIsDraggedThere(t *testing.T) {
	player := newWheelPlayer(t, declareDraggedList)
	player.wheel(5, 5, m.Vec2{Y: 10})
	player.update(0)
	player.press(ui.ButtonLeft, 5, 85)
	player.moveTo(5, 75)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 10}})
}

func TestContentIsDraggedOnOnceItIsDeclaredAgain(t *testing.T) {
	isDeclared := true
	player := newWheelPlayer(t, func(tree *tree) {
		if isDeclared {
			declareDraggedList(tree)
		}
	})
	player.drag(5, 85, m.Vec2{Y: -10})
	isDeclared = false
	player.update(0)
	player.moveTo(5, 60)
	player.update(0)
	isDeclared = true
	player.update(0)
	player.moveTo(5, 55)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 15}})

	// Released while it is gone, it stays.
	isDeclared = false
	player.update(0)
	player.release(ui.ButtonLeft, 5, 20)
	player.update(10 * time.Millisecond)
	isDeclared = true
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 15}})
}

// The disabled row holds no button.
func TestAPressOnContentHasThePointerUntilItsRelease(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0, tree.Vertical(
			declareBox(tree, 1, 20, 300).State(ui.VisualStateFlagDisabled, 0),
		).ID(listID).ScrollY().DragScroll().Height(100))
	})
	player.press(ui.ButtonLeft, 5, 5)
	player.moveTo(500, 5)
	player.update(0)
	player.expectTaken(mainWindow)
	player.release(ui.ButtonLeft, 500, 5)
	player.update(0)
	player.expectTaken()
}

func TestContentFollowsThePointerOfItsWindow(t *testing.T) {
	player := newPlayer(t)
	tree := newTree()
	var positions scrollPositions
	layOut := func() placedTrees {
		tree.Reset()
		declareDraggedList(tree)
		trees := updateBy(&positions, &player.state, tree)
		trees[0].Window = otherWindow
		return trees
	}
	trees := layOut()
	player.window = otherWindow
	player.enter()
	player.press(ui.ButtonLeft, 5, 85)
	player.update(trees...)
	player.moveTo(5, 75)
	player.window = mainWindow
	player.moveTo(5, 5)
	player.update(layOut()...)
	trees = layOut()
	expectPosition(t, tree, listID, m.Vec2{Y: 10}, m.Vec2{Y: 100})

	// A release names whichever window the system says it is in.
	player.release(ui.ButtonLeft, 5, 5)
	player.update(trees...)
	player.window = otherWindow
	player.moveTo(5, 30)
	player.update(layOut()...)
	layOut()
	expectPosition(t, tree, listID, m.Vec2{Y: 10}, m.Vec2{Y: 100})
}

// Each case is a press lost without a release: no drag comes of it, and one that is on ends with
// no coast.
func TestALostDragOfContentEndsWhereItIs(t *testing.T) {
	cases := []struct {
		name string
		lose func(player *wheelPlayer)
	}{
		{"the release made up", func(player *wheelPlayer) { player.loseButton(ui.ButtonLeft) }},
		{"the cursor locked", func(player *wheelPlayer) { player.lockedWindows = []windowID{mainWindow} }},
		{"the window closed", func(player *wheelPlayer) { player.closeWindow() }},
		{"the area disabled", func(player *wheelPlayer) { player.declare = declareDisabledDraggedList }},
		{"the button pressed again", func(player *wheelPlayer) { player.press(ui.ButtonLeft, 300, 300) }},
	}
	for _, test := range cases {
		for _, isDragged := range []bool{false, true} {
			player := newWheelPlayer(t, declareDraggedList)
			player.press(ui.ButtonLeft, 5, 85)
			player.update(0)
			want := m.Vec2{}
			if isDragged {
				want.Y = 20
				player.moveTo(5, 65)
				player.update(10 * time.Millisecond)
			}
			test.lose(player)
			player.update(0)
			player.moveTo(500, 500)
			player.update(10 * time.Millisecond)
			// A press of an area that is then disabled goes on until its release.
			if isPressLost := isDragged || test.name != "the area disabled"; isPressLost {
				player.expectTaken()
			}
			player.lockedWindows = nil
			player.moveTo(5, 40)
			player.update(10 * time.Millisecond)
			player.release(ui.ButtonLeft, 5, 35)
			player.update(10 * time.Millisecond)
			player.finish()
			if position, _, _ := player.tree.ScrollPosition(listID); position != want {
				t.Errorf("%s, dragged: %v: the list is at %v, want %v", test.name, isDragged, position, want)
			}
		}
	}
}

func TestWhatIsLostElsewhereLosesNoDragOfContent(t *testing.T) {
	for _, lose := range []func(player *wheelPlayer){
		func(player *wheelPlayer) { player.closeWindow() },
		func(player *wheelPlayer) { player.lockedWindows = []windowID{otherWindow} },
		func(player *wheelPlayer) { player.loseButton(ui.ButtonRight) },
	} {
		player := newWheelPlayer(t, declareDraggedList)
		player.drag(5, 85, m.Vec2{Y: -20})
		player.window = otherWindow
		player.enter()
		lose(player)
		player.window = mainWindow
		player.moveTo(5, 60)
		player.update(0)
		player.expectAt(map[gameID]m.Vec2{listID: {Y: 25}})
	}
}

func TestADragEndsTheGlidesOfItsArea(t *testing.T) {
	var ask func(tree *tree)
	player := newWheelPlayer(t, func(tree *tree) {
		declareDraggedCanvas(tree, 400)
		if ask != nil {
			ask(tree)
		}
	})
	player.wheel(5, 5, m.Vec2{X: 1, Y: 1})
	player.update(0)
	// The press alone ends none.
	player.press(ui.ButtonLeft, 50, 50)
	player.update(50 * time.Millisecond)
	player.update(25 * time.Millisecond)
	at := float32(60 - 60*0.25*0.25)
	player.expectAt(map[gameID]m.Vec2{listID: {X: at, Y: at}})
	player.moveTo(50, 40)
	player.update(0)
	player.update(time.Second)
	player.expectAt(map[gameID]m.Vec2{listID: {X: at, Y: at + 10}})

	// While it is dragged neither a notch nor the game glides it, but the game's jump moves it.
	player.wheel(50, 40, m.Vec2{Y: 1})
	ask = func(tree *tree) { tree.ScrollIntoView(1) }
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {X: at, Y: at + 10}})
	ask = func(tree *tree) { tree.ScrollTo(listID, m.Vec2{X: 200, Y: 200}) }
	player.update(0)
	ask = nil
	player.moveTo(50, 35)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {X: 200, Y: 205}})
}

// The pointer moves 500 points a second, so it goes half of the 250 it would have, slowing down
// evenly.
func TestContentReleasedAsItMovesCoasts(t *testing.T) {
	player := newWheelPlayer(t, declareLongDraggedList)
	player.press(ui.ButtonLeft, 5, 85)
	player.update(10 * time.Millisecond)
	for y := float32(80); y >= 35; y -= 5 {
		player.moveTo(5, y)
		player.update(10 * time.Millisecond)
	}
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 50}})
	player.release(ui.ButtonLeft, 5, 30)
	expectTold(t, player.update(10*time.Millisecond))

	// It takes no part in the update that sets it off.
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 55}})
	for _, left := range []float32{0.75, 0.5, 0.25, 0, 0} {
		player.update(125 * time.Millisecond)
		player.expectAt(map[gameID]m.Vec2{listID: {Y: 55 + 125 - 125*left*left}})
	}
}

func TestTheLatestMovementCountsTheMostForACoast(t *testing.T) {
	measure := func(movements ...float32) float32 {
		player := newWheelPlayer(t, func(tree *tree) { tree.Add(0, declareList(tree, 1000, 100).DragScroll()) })
		player.press(ui.ButtonLeft, 5, 85)
		player.update(0)
		y := float32(85)
		for _, movement := range movements {
			y -= movement
			player.moveTo(5, y)
			player.update(10 * time.Millisecond)
		}
		player.release(ui.ButtonLeft, 5, y)
		player.update(0)
		before, _, _ := player.tree.ScrollPosition(listID)
		player.finish()
		after, _, _ := player.tree.ScrollPosition(listID)
		return after.Y - before.Y
	}
	steady := measure(10, 10, 10, 10)
	if steady < 249.9 || steady > 250.1 {
		t.Errorf("at 1000 points a second it coasts %v, want 250", steady)
	}
	// How long the pointer lay still before it moved is none of it.
	if waited := measure(0, 0, 0, 0, 0, 10, 10, 10, 10); waited < 249.9 || waited > 250.1 {
		t.Errorf("after a wait it coasts %v, want %v as without one", waited, steady)
	}
	faster := measure(5, 5, 20, 20)
	slower := measure(20, 20, 5, 5)
	if faster < 310 || slower > 310 || slower < 125 || faster-slower < 30 {
		t.Errorf("sped up it coasts %v and slowed down %v", faster, slower)
	}
	// Back, it goes the way it went last.
	if back := measure(append(append([]float32{200}, make([]float32, 30)...), -10, -10, -10)...); back > -100 {
		t.Errorf("dragged back it coasts %v", back)
	}
	// Lying still before the release leaves it little, and then nothing.
	if stopped := measure(append([]float32{10, 10, 10, 10}, make([]float32, 10)...)...); stopped <= 0 || stopped > steady/4 {
		t.Errorf("stopped for 100 ms, it coasts %v, where it would %v", stopped, steady)
	}
	if stopped := measure(append([]float32{10, 10, 10, 10}, make([]float32, 40)...)...); stopped != 0 {
		t.Errorf("stopped for 400 ms, it coasts %v", stopped)
	}
}

// Within the update of its press, or the next, it took no longer than the update did.
func TestAFlickNoUpdateEndsInCoasts(t *testing.T) {
	for _, isAtOnce := range []bool{true, false} {
		player := newWheelPlayer(t, declareLongDraggedList)
		player.press(ui.ButtonLeft, 5, 85)
		if !isAtOnce {
			player.update(10 * time.Millisecond)
		}
		player.moveTo(5, 80)
		player.release(ui.ButtonLeft, 5, 75)
		if told := player.update(10 * time.Millisecond); len(told) == 0 || told[len(told)-1].Kind != ui.InteractionCancel {
			t.Errorf("told of %+v, want a cancel last", told)
		}
		player.finish()
		player.expectAt(map[gameID]m.Vec2{listID: {Y: 10 + 250}})
	}
}

// With no time passed there is no telling how fast it was.
func TestADragInNoTimeDoesNotCoast(t *testing.T) {
	player := newWheelPlayer(t, declareDraggedList)
	player.press(ui.ButtonLeft, 5, 85)
	player.release(ui.ButtonLeft, 5, 75)
	player.update(0)
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 10}})
}

func TestTheCoastIsSet(t *testing.T) {
	player := newWheelPlayer(t, declareLongDraggedList)
	player.state.SetScrollCoast(100 * time.Millisecond)
	player.flick(5, 85, m.Vec2{Y: -10})
	player.update(50 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 10 + 50*0.75}})
	player.update(50 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 60}})

	player.state.SetInstantScroll(true)
	player.flick(5, 85, m.Vec2{Y: -10})
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 70}})

	player.state.SetInstantScroll(false)
	player.state.SetScrollCoast(0)
	player.flick(5, 85, m.Vec2{Y: -10})
	player.update(250 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 80 + 250*0.75}})

	expectPanic(t, "ui: content", func() { player.state.SetScrollCoast(-1) })
}

func TestContentCoastsAlongBothAxesInItsOwnUnits(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) { declareDraggedCanvas(tree, 4000) })
	player.drag(80, 80, m.Vec2{X: -20, Y: -10})
	player.trees[0].PointsToUnits = m.Scaling2x3(0.5, 2)
	player.release(ui.ButtonLeft, 60, 70)
	player.update(0)
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {X: 20 + 250, Y: 10 + 500}})
}

// One that would go less than a point is none, so that a press is not kept from what it is on.
func TestAShortCoastIsNone(t *testing.T) {
	for _, test := range []struct {
		scale, movement float32
		isCoasting      bool
	}{{1, 3.9, false}, {1, 4.1, true}, {0.1, 3.9, false}, {0.1, 4.1, true}} {
		player := newWheelPlayer(t, declareDraggedList)
		player.drag(5, 85, m.Vec2{Y: -10})
		// By then nothing is left of the speed, and it coasts a quarter of what a second took it.
		player.update(time.Minute)
		player.trees[0].PointsToUnits = m.Scaling2x3(1, test.scale)
		player.moveTo(5, 75-test.movement)
		player.release(ui.ButtonLeft, 5, 75-test.movement)
		player.update(time.Second)
		told := player.clickAt(5, 45)
		if (len(told) == 0) != test.isCoasting {
			t.Errorf("at scale %v, moved by %v, a click told of %+v", test.scale, test.movement, told)
		}
	}
}

func TestACoastStopsAtTheEnds(t *testing.T) {
	player := newWheelPlayer(t, declareDraggedList)
	// At full speed it gets there in 10 ms.
	player.flick(5, 85, m.Vec2{Y: -50})
	player.update(5 * time.Millisecond)
	position, _, _ := player.tree.ScrollPosition(listID)
	if position.Y <= 50 || position.Y >= 100 {
		t.Fatalf("the list is at %v, want it on its way", position)
	}
	player.update(50 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 100}})

	// It has stopped there, so a press is as any other, and what grows stays where it is.
	expectClick(t, player.clickAt(5, 85), 10)
	player.declare = declareLongDraggedList
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 100}})

	// At an end it begins none.
	player.declare = declareDraggedList
	player.update(0)
	player.drag(5, 35, m.Vec2{Y: 5})
	player.moveTo(5, 15)
	player.update(10 * time.Millisecond)
	player.release(ui.ButtonLeft, 5, 15)
	player.update(0)
	player.declare = declareLongDraggedList
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 100}})

	// At its start, the same.
	player.flick(5, 35, m.Vec2{Y: 50})
	player.update(250 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {}})
	expectClick(t, player.clickAt(5, 85), 5)
}

// The second area has no place of its own along X, and is not stopped along Y by that.
func TestACoastAlongOneAxisGoesOnAsTheOtherStops(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0, tree.Overlay(declareBox(tree, 1, 110, 4000)).ID(listID).ScrollX().ScrollY().DragScroll().Width(100).Height(100))
	})
	player.flick(80, 80, m.Vec2{X: -5, Y: -10})
	player.update(250 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {X: 10, Y: 10 + 250*0.75}})
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {X: 10, Y: 260}})
}

func TestAPressOnContentThatCoastsStopsItAndTellsOfNothing(t *testing.T) {
	for _, button := range []ui.PointerButton{ui.ButtonLeft, ui.ButtonRight} {
		// On a row and on the area itself.
		for _, x := range []float32{5, 25} {
			player := newWheelPlayer(t, func(tree *tree) { tree.Add(0, declareList(tree, 100, 100).DragScroll().Width(50)) })
			player.clickAt(5, 50)
			player.flick(5, 85, m.Vec2{Y: -10})
			player.update(250 * time.Millisecond)
			at := m.Vec2{Y: 10 + 250*0.75}
			player.expectAt(map[gameID]m.Vec2{listID: at})

			player.press(button, x, 50)
			expectTold(t, player.update(0))
			player.release(button, x, 50)
			expectTold(t, player.update(0))
			player.finish()
			player.expectAt(map[gameID]m.Vec2{listID: at})
			// The next is as any other.
			expectClick(t, player.clickAt(5, 50), 13)
		}
	}
}

// As on a touch screen, even from what is draggable.
func TestAPressThatStopsACoastDragsTheContentAgain(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0, tree.Vertical(declareBox(tree, 1, 20, 2000).Draggable()).ID(listID).ScrollY().DragScroll().Width(50).Height(100))
	})
	player.flick(30, 85, m.Vec2{Y: -10})
	player.press(ui.ButtonLeft, 5, 50)
	player.update(0)
	player.moveTo(5, 40)
	expectTold(t, player.update(0))
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 20}})
	player.release(ui.ButtonLeft, 5, 40)
	expectTold(t, player.update(0))
}

// Neither on what lies beside it nor on what lies over it.
func TestAPressElsewhereLetsContentCoastOn(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		declareLongDraggedList(tree)
		tree.Add(0, declareBox(tree, 130, 20, 20).Left(200))
		tree.Add(1, declareBox(tree, 131, 20, 20))
	})
	player.flick(5, 85, m.Vec2{Y: -10})
	expectClick(t, player.clickAt(205, 5), 130)
	expectClick(t, player.clickAt(5, 5), 131)
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 260}})
}

func TestAPressStopsTheCoastsOfTheAreasAroundWhatItIsOn(t *testing.T) {
	player := newWheelPlayer(t, declareWheelPage)
	player.flick(5, 90, m.Vec2{Y: -10})
	expectTold(t, player.clickAt(5, 5))
	player.finish()
	player.expectAt(map[gameID]m.Vec2{pageID: {Y: 10}})

	// The list coasts on, as it is not around it.
	player.flick(5, 35, m.Vec2{Y: -10})
	expectClick(t, player.clickAt(5, 90), 22)
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 150}, pageID: {Y: 10}})
}

func TestAPressOnContentThatGlidesIsAsAnyOther(t *testing.T) {
	player := newWheelPlayer(t, declareDraggedList)
	player.wheel(5, 5, m.Vec2{Y: 1})
	player.update(0)
	expectClick(t, player.clickAt(5, 5), 1)
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 60}})
}

// Along its own axis, and notches go on from where it was.
func TestTheWheelStopsACoast(t *testing.T) {
	for _, scroll := range []struct {
		inNotches bool
		delta     m.Vec2
		want      m.Vec2
	}{
		{true, m.Vec2{Y: 1}, m.Vec2{X: 260, Y: 10 + 250*0.75 + 60}},
		{true, m.Vec2{X: -1}, m.Vec2{X: 10 + 250*0.75 - 60, Y: 260}},
		{false, m.Vec2{Y: -5}, m.Vec2{X: 260, Y: 10 + 250*0.75 - 5}},
	} {
		player := newWheelPlayer(t, func(tree *tree) { declareDraggedCanvas(tree, 4000) })
		player.flick(80, 80, m.Vec2{X: -10, Y: -10})
		player.update(250 * time.Millisecond)
		player.scroll(5, 5, scroll.delta, scroll.inNotches)
		player.finish()
		player.expectAt(map[gameID]m.Vec2{listID: scroll.want})
	}
}

func TestTheGameStopsACoast(t *testing.T) {
	var ask func(tree *tree)
	player := newWheelPlayer(t, func(tree *tree) {
		declareLongDraggedList(tree)
		if ask != nil {
			ask(tree)
		}
	})
	flickAndAsk := func(y, movement float32, asked func(tree *tree)) {
		player.flick(5, y, m.Vec2{Y: movement})
		ask = asked
		player.update(0)
		ask = nil
		player.finish()
	}
	flickAndAsk(85, -10, func(tree *tree) { tree.ScrollTo(listID, m.Vec2{Y: 7}) })
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 7}})

	// What it comes to rest on is shown by leaving it, and what it would pass is glided to.
	flickAndAsk(85, -10, func(tree *tree) { tree.ScrollIntoView(15) })
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 267}})
	flickAndAsk(5, 10, func(tree *tree) { tree.ScrollIntoView(14) })
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 180}})
}

func TestADisabledAreaStopsCoasting(t *testing.T) {
	player := newWheelPlayer(t, declareLongDraggedList)
	player.flick(5, 85, m.Vec2{Y: -10})
	player.declare = func(tree *tree) {
		tree.Add(0, declareList(tree, 100, 100).DragScroll().State(ui.VisualStateFlagDisabled, 0))
	}
	player.update(250 * time.Millisecond)
	player.update(250 * time.Millisecond)
	player.declare = declareLongDraggedList
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 10 + 250*0.75}})
}

// It coasts on, held within the content once it is declared again, where it stops.
func TestAnAreaNotDeclaredCoastsOn(t *testing.T) {
	isDeclared := true
	player := newWheelPlayer(t, func(tree *tree) {
		if isDeclared {
			declareDraggedList(tree)
		}
	})
	player.flick(5, 85, m.Vec2{Y: -10})
	isDeclared = false
	player.update(125 * time.Millisecond)
	player.update(0)
	isDeclared = true
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 100}})
	expectClick(t, player.clickAt(5, 85), 10)
}

func TestDragScrollDoesNothingForWhatScrollsNothing(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0,
			tree.Overlay(declareBox(tree, 1, 20, 200)).ID(listID).DragScroll().Height(100),
			// It has no ID, and stays at its start.
			tree.Overlay(declareBox(tree, 2, 20, 200)).ScrollY().DragScroll().Height(100).Left(100),
		)
	})
	for id, x := range map[gameID]float32{1: 5, 2: 105} {
		player.press(ui.ButtonLeft, x, 85)
		player.moveTo(x, 25)
		player.update(0)
		player.release(ui.ButtonLeft, x, 85)
		expectTold(t, player.update(0), interaction{ID: id, Kind: ui.InteractionUp}, interaction{ID: id, Kind: ui.InteractionClick})
	}
}

// One of them is disabled, and one with their ID is no area.
func TestAreasWithOneIDAreDraggedTogether(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		declare := func(id gameID) element {
			return tree.Overlay(declareBox(tree, id, 20, 300)).ID(listID).ScrollY().DragScroll().Height(100)
		}
		tree.Add(0,
			tree.NewElement().ID(listID).Width(5).Height(5).Left(300),
			declare(1).Left(100).State(ui.VisualStateFlagDisabled, 0),
			declare(2),
		)
	})
	player.drag(5, 85, m.Vec2{Y: -10})
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 10}})
}

func TestWhatLetGoOfTheButtonDoesNotLookPressed(t *testing.T) {
	place := func() placedTree {
		return placeTreeOf(func(tree *tree) []element {
			return []element{tree.Vertical(declareNamed(tree, "row").ID(1).Width(20).Height(300)).ID(listID).ScrollY().DragScroll().Height(100)}
		})
	}
	player := newPlayer(t)
	player.pressAndMoveOff(ui.ButtonLeft, 5, 85)
	// Content at its start is dragged nowhere down.
	player.update(place())
	expectStates(t, player.settleAndDraw(place()), ui.VisualStateFlagPressed)
	player.moveTo(500, -500)
	player.update(place())
	expectStates(t, player.settleAndDraw(place()), 0)
}

func TestADragOfContentIsNoPartOfADoubleClick(t *testing.T) {
	player := newWheelPlayer(t, declareDraggedList)
	player.state.SetInstantScroll(true)
	player.clickAt(5, 50)
	player.press(ui.ButtonLeft, 5, 50)
	player.release(ui.ButtonLeft, 5, 45)
	player.update(0)
	expectClick(t, player.clickAt(5, 45), 3)
}

// What NavigationPress holds is no press of the pointer's, and the content's drag leaves it.
func TestAPressOfTheActionIsHeldWhileContentIsDragged(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element {
		return []element{tree.Vertical(declareFocusable(tree, 1, 0, 0, 20, 300)).ID(listID).ScrollY().DragScroll().Height(100)}
	})
	player := newNavigator(t, 1, trees)
	player.pressAction(ui.NavigationPress)
	player.update(trees)
	player.press(ui.ButtonLeft, 5, 85)
	player.update(trees)
	player.moveTo(5, 45)
	expectTold(t, player.update(trees), interaction{ID: 1, Kind: ui.InteractionCancel})
	player.releaseAction(ui.NavigationPress)
	expectTold(t, player.update(trees), interaction{ID: 1, Kind: ui.InteractionUp}, interaction{ID: 1, Kind: ui.InteractionClick})
}
