package ui_test

import (
	"fmt"
	"math"
	"math/rand/v2"
	"testing"
	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// The IDs of the scroll areas these tests declare beside listID, the list.
const (
	pageID gameID = 110
	// The zero ID is one like any other.
	stripID gameID = 0
)

// wheelPlayer is a player who scrolls what declare declares.
type wheelPlayer struct {
	*player
	tree    *tree
	trees   placedTrees
	declare func(tree *tree)
	// positions are used again by each update.
	positions scrollPositions
}

// newWheelPlayer answers a player before whom what declare declares is laid out.
func newWheelPlayer(t *testing.T, declare func(tree *tree)) *wheelPlayer {
	p := &wheelPlayer{player: newPlayer(t), tree: newTree(), declare: declare}
	p.update(0)
	return p
}

// update applies what the player did, timePassed after the last update, declares and lays out
// the screen anew, and settles focus in it. It answers the interactions but for those of
// hovering.
func (p *wheelPlayer) update(timePassed time.Duration) []interaction {
	p.timePassed = timePassed
	told := p.player.update(p.trees...)
	p.tree.Reset()
	p.declare(p.tree)
	p.trees = updateBy(&p.positions, &p.state, p.tree)
	p.settleFocus(nil, p.trees...)
	return told
}

// finish updates until everything that glides is where it is headed.
func (p *wheelPlayer) finish() {
	p.update(0)
	p.update(time.Minute)
}

// expectAt fails the test unless the areas with the IDs are at positions.
func (p *wheelPlayer) expectAt(positions map[gameID]m.Vec2) {
	p.t.Helper()
	for id, want := range positions {
		if got, _, ok := p.tree.ScrollPosition(id); !ok || got.Distance(want) > 0.001 {
			p.t.Errorf("the area %d is at %v, declared: %v, want %v", id, got, ok, want)
		}
	}
}

// declareWheelList declares the list: ten rows of 20 by 20, of which five show, with ten times
// as far to go as a notch of 10 points.
func declareWheelList(tree *tree) { tree.Add(0, declareList(tree, 10, 100)) }

// declareStrip declares a strip that scrolls sideways, 200 wide inside, of which 100 show.
func declareStrip(tree *tree) element {
	return tree.Horizontal(declareBox(tree, 20, 100, 30), declareBox(tree, 21, 100, 30)).ID(stripID).ScrollX().Width(100)
}

// declareWheelPage declares a page 100 by 100, 400 high inside, that starts with the list, 200
// high inside, of which 50 show, and then has the strip, the content of all three dragged.
func declareWheelPage(tree *tree) {
	tree.Add(0, tree.Vertical(
		declareList(tree, 10, 50).ShrinkY(0).DragScroll(),
		declareStrip(tree).DragScroll(),
		declareBox(tree, 22, 20, 320),
	).ID(pageID).ScrollY().DragScroll().Width(100).Height(100))
}

func TestANotchGlidesAStepAndSlowsDown(t *testing.T) {
	player := newWheelPlayer(t, declareWheelList)
	player.wheel(5, 5, m.Vec2{Y: 1})

	// What was passed came before it.
	player.update(time.Second)
	player.expectAt(map[gameID]m.Vec2{listID: {}})
	for _, want := range []float32{60 - 60*0.75*0.75, 60 - 60*0.5*0.5, 60 - 60*0.25*0.25, 60, 60} {
		player.update(25 * time.Millisecond)
		player.expectAt(map[gameID]m.Vec2{listID: {Y: want}})
	}
	if rect, _ := player.tree.Rect(1); rect.Y != -60 {
		t.Errorf("the first row lies at %v, want it moved", rect)
	}

	// Up again, past its start, where it slows down too.
	player.wheel(5, 5, m.Vec2{Y: -1.5})
	player.update(0)
	player.update(50 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 15}})
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {}})
}

func TestFurtherNotchesAddToWhereAGlideIsHeaded(t *testing.T) {
	player := newWheelPlayer(t, declareWheelList)
	player.state.SetScrollStep(20)
	player.wheel(5, 5, m.Vec2{Y: 1})
	player.wheel(5, 5, m.Vec2{Y: 0.5})
	player.update(0)
	player.update(50 * time.Millisecond)
	at := float32(30 - 30*0.25)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: at}})

	// It takes its whole time again.
	player.wheel(5, 5, m.Vec2{Y: 1})
	player.update(0)
	player.update(50 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 50 - (50-at)*0.25}})
	player.update(50 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 50}})
}

func TestTheStepAndTheGlideAreSet(t *testing.T) {
	player := newWheelPlayer(t, declareWheelList)
	player.state.SetScrollStep(10)
	player.state.SetScrollGlide(time.Second)
	player.wheel(5, 5, m.Vec2{Y: 4})
	player.update(0)
	player.update(time.Second / 2)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 30}})
	player.update(time.Second / 2)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 40}})

	player.state.SetInstantScroll(true)
	player.wheel(5, 5, m.Vec2{Y: 4})
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 80}})

	player.state.SetInstantScroll(false)
	player.state.SetScrollStep(0)
	player.state.SetScrollGlide(0)
	player.wheel(5, 5, m.Vec2{Y: -1})
	player.update(0)
	player.update(50 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 20 + 60*0.25}})
}

func TestSettersOfScrollingRefuseWhatIsNone(t *testing.T) {
	var state interfaceState
	expectPanic(t, "points", func() { state.SetScrollStep(-1) })
	expectPanic(t, "SetScrollStep", func() { state.SetScrollStep(float32(math.NaN())) })
	expectPanic(t, "SetScrollStep", func() { state.SetScrollStep(float32(math.Inf(1))) })
	expectPanic(t, "glide", func() { state.SetScrollGlide(-1) })
}

func TestTouchpadPointsApplyAtOnce(t *testing.T) {
	player := newWheelPlayer(t, declareWheelList)
	player.swipe(5, 5, m.Vec2{Y: 12.5})
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 12.5}})
	player.swipe(5, 5, m.Vec2{Y: -2})
	player.swipe(5, 5, m.Vec2{Y: -100})
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {}})
	player.swipe(5, 5, m.Vec2{Y: 200})
	player.swipe(5, 5, m.Vec2{Y: -30})
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 70}})
	player.swipe(5, 5, m.Vec2{Y: -70})
	player.update(0)

	// They end a glide where it is.
	player.wheel(5, 5, m.Vec2{Y: 1})
	player.update(0)
	player.update(50 * time.Millisecond)
	player.swipe(5, 5, m.Vec2{Y: 1})
	player.update(0)
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 46}})
}

// Those of other areas and along the other axis go on.
func TestTouchpadPointsEndOneGlideAlone(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0,
			tree.Overlay(declareBox(tree, 1, 400, 400)).ID(listID).ScrollX().ScrollY().Width(100).Height(100),
			tree.Overlay(declareBox(tree, 2, 400, 400)).ID(pageID).ScrollY().Width(100).Height(100).Left(200),
		)
	})
	player.wheel(5, 5, m.Vec2{X: 1, Y: 1})
	player.wheel(205, 5, m.Vec2{Y: 1})
	player.update(0)
	player.swipe(5, 5, m.Vec2{Y: 1})
	player.finish()

	player.expectAt(map[gameID]m.Vec2{listID: {X: 60, Y: 1}, pageID: {Y: 60}})
}

// The screen is seen turned, at two points to a unit along X and four along Y.
func TestWhatIsScrolledIsInTheWindowsPoints(t *testing.T) {
	for _, turn := range []float32{0, 1, math.Pi} {
		t.Run(fmt.Sprint(turn), func(t *testing.T) {
			player := newWheelPlayer(t, func(tree *tree) {
				tree.Add(0, tree.Overlay(declareBox(tree, 1, 400, 400)).ID(listID).ScrollX().ScrollY().Width(100).Height(100))
			})
			unitsToPoints := m.Rotation2x3(turn).Mul(m.Scaling2x3(2, 4))
			pointsToUnits, _ := unitsToPoints.Inverse()
			player.trees[0].PointsToUnits = pointsToUnits
			player.trees[0].Area = m.Rect{X: -1000, Y: -1000, Width: 2000, Height: 2000}
			point := unitsToPoints.TransformPoint(m.Vec2{X: 50, Y: 50})
			player.swipe(point.X, point.Y, m.Vec2{X: 30, Y: 60})
			player.update(0)

			player.expectAt(map[gameID]m.Vec2{listID: {X: 15, Y: 15}})
		})
	}
}

func TestAListPassesTheWheelOnAtItsEnd(t *testing.T) {
	player := newWheelPlayer(t, declareWheelPage)
	player.wheel(5, 5, m.Vec2{Y: 2})
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 120}, pageID: {}})

	// What reaches its end passes nothing of it on, and what starts there does. That is told
	// from where it is headed.
	player.wheel(5, 5, m.Vec2{Y: 1})
	player.wheel(5, 5, m.Vec2{Y: 1})
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 150}, pageID: {Y: 60}})

	// The page is headed for its start, and the list is below the pointer again.
	player.wheel(5, 60, m.Vec2{Y: -1})
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 150}, pageID: {}})
	player.wheel(5, 5, m.Vec2{Y: -2.5})
	player.wheel(5, 5, m.Vec2{Y: -1})
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {}, pageID: {}})

	// It goes up from what the pointer is over, not from what lies beneath that.
	player.declare = func(tree *tree) {
		declareWheelPage(tree)
		tree.Add(0, declareBox(tree, 30, 20, 20))
	}
	player.update(0)
	player.wheel(5, 5, m.Vec2{Y: 1})
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {}, pageID: {}})
	player.wheel(5, 25, m.Vec2{Y: 1})
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 60}, pageID: {}})
}

// What ignores hit tests lets the wheel through, and what has no ID of its own passes it up.
func TestTheWheelGoesUpFromTheTopmostElementUnderThePointer(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0,
			tree.Vertical(tree.Overlay(tree.NewElement().Width(20).Height(300))).ID(listID).ScrollY().Height(100),
			tree.Overlay(tree.NewElement().Fill()).Fill().IgnoreHitTest(),
		)
	})
	player.wheel(5, 5, m.Vec2{Y: 1})
	player.finish()

	player.expectAt(map[gameID]m.Vec2{listID: {Y: 60}})
}

func TestAnAreaWithNoIDPassesTheWheelUp(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0, tree.Vertical(
			tree.Vertical(declareBox(tree, 1, 20, 300)).ScrollY().Height(50).ShrinkY(0),
			declareBox(tree, 2, 20, 300),
		).ID(pageID).ScrollY().Height(100))
	})
	player.wheel(5, 5, m.Vec2{Y: 1})
	player.finish()

	player.expectAt(map[gameID]m.Vec2{pageID: {Y: 60}})
}

func TestAVerticalWheelMovesASidewaysAreaWhereNothingUnderThePointerScrollsVertically(t *testing.T) {
	cases := []struct {
		name    string
		declare func(tree *tree)
		// wheels are how many notches are scrolled, one after another.
		wheels []float32
		want   map[gameID]m.Vec2
	}{
		{"alone", func(tree *tree) { tree.Add(0, declareStrip(tree)) }, []float32{1}, map[gameID]m.Vec2{stripID: {X: 60}}},
		{"alone, back", func(tree *tree) { tree.Add(0, declareStrip(tree)) }, []float32{1, -0.5}, map[gameID]m.Vec2{stripID: {X: 30}}},
		{"in a page that fits", func(tree *tree) {
			tree.Add(0, tree.Vertical(declareStrip(tree)).ID(pageID).ScrollY().Height(100))
		}, []float32{1}, map[gameID]m.Vec2{stripID: {X: 60}, pageID: {}}},
		{"in a page at its end", func(tree *tree) {
			tree.Add(0, tree.Vertical(declareStrip(tree), declareBox(tree, 22, 20, 80)).ID(pageID).ScrollY().Height(100))
		}, []float32{0.1, 0.1, 0.1}, map[gameID]m.Vec2{stripID: {}, pageID: {Y: 10}}},
		{"in a disabled page", func(tree *tree) {
			tree.Add(0, tree.Vertical(
				declareStrip(tree).State(0, ui.VisualStateFlagDisabled), declareBox(tree, 22, 20, 80),
			).ID(pageID).ScrollY().Height(100).State(ui.VisualStateFlagDisabled, 0))
		}, []float32{1}, map[gameID]m.Vec2{stripID: {X: 60}, pageID: {}}},
		{"that scrolls vertically too", func(tree *tree) {
			tree.Add(0, tree.Overlay(declareBox(tree, 20, 200, 110)).ID(stripID).ScrollX().ScrollY().Width(100).Height(100))
		}, []float32{1, 1}, map[gameID]m.Vec2{stripID: {Y: 10}}},
		{"around a list at its end", func(tree *tree) {
			tree.Add(0, tree.Horizontal(
				declareList(tree, 10, 100), declareBox(tree, 21, 100, 30),
			).ID(stripID).ScrollX().Width(100))
		}, []float32{2, 1}, map[gameID]m.Vec2{listID: {Y: 100}, stripID: {}}},
		{"around a list that fits", func(tree *tree) {
			tree.Add(0, tree.Horizontal(
				declareList(tree, 3, 100), declareBox(tree, 21, 100, 30),
			).ID(stripID).ScrollX().Width(100))
		}, []float32{0.25}, map[gameID]m.Vec2{listID: {}, stripID: {X: 15}}},
		{"around a disabled list", func(tree *tree) {
			tree.Add(0, tree.Horizontal(
				declareList(tree, 10, 100).State(ui.VisualStateFlagDisabled, 0), declareBox(tree, 21, 100, 30),
			).ID(stripID).ScrollX().Width(100))
		}, []float32{0.25}, map[gameID]m.Vec2{listID: {}, stripID: {X: 15}}},
		{"around another at its end", func(tree *tree) {
			tree.Add(0, tree.Horizontal(
				tree.Horizontal(declareBox(tree, 20, 100, 30)).ID(listID).ScrollX().Width(90).ShrinkX(0), declareBox(tree, 21, 100, 30),
			).ID(stripID).ScrollX().Width(100))
		}, []float32{1, 1}, map[gameID]m.Vec2{listID: {X: 10}, stripID: {X: 60}}},
		{"inside another", func(tree *tree) {
			tree.Add(0, tree.Horizontal(
				declareStrip(tree).ShrinkX(0), declareBox(tree, 22, 100, 30),
			).ID(pageID).ScrollX().Width(100))
		}, []float32{1}, map[gameID]m.Vec2{stripID: {X: 60}, pageID: {}}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			player := newWheelPlayer(t, test.declare)
			for _, notches := range test.wheels {
				player.wheel(5, 5, m.Vec2{Y: notches})
				player.finish()
			}
			player.expectAt(test.want)
		})
	}
}

// Each axis goes to the first that scrolls along it, and only notches go sideways.
func TestAxesAreRoutedSeparately(t *testing.T) {
	player := newWheelPlayer(t, declareWheelPage)
	player.swipe(5, 60, m.Vec2{X: 7, Y: 9})
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{stripID: {X: 7}, pageID: {Y: 9}, listID: {}})
	player.wheel(5, 60, m.Vec2{X: 0.5, Y: 0.5})
	player.finish()
	player.expectAt(map[gameID]m.Vec2{stripID: {X: 37}, pageID: {Y: 39}, listID: {}})
	// At the strip's end nothing around it scrolls sideways.
	player.swipe(5, 25, m.Vec2{X: 100})
	player.swipe(5, 25, m.Vec2{X: 100})
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{stripID: {X: 100}, pageID: {Y: 39}, listID: {}})

	player = newWheelPlayer(t, func(tree *tree) { tree.Add(0, declareStrip(tree)) })
	player.swipe(5, 5, m.Vec2{Y: 9})
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{stripID: {}})
}

func TestADisabledAreaPassesTheWheelUpAndStopsAsThePlayerGlidesIt(t *testing.T) {
	isDisabled := false
	player := newWheelPlayer(t, func(tree *tree) {
		list := declareList(tree, 10, 50).ShrinkY(0)
		if isDisabled {
			list.State(ui.VisualStateFlagDisabled, 0)
		}
		// What shares its ID and scrolls nothing is none of it.
		tree.Add(0, tree.Vertical(list, declareBox(tree, 22, 20, 320)).ID(pageID).ScrollY().Height(100), tree.NewElement().ID(listID))
	})
	player.wheel(5, 5, m.Vec2{Y: 1})
	player.update(0)
	isDisabled = true
	player.update(50 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 45}})
	player.update(50 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 45}})

	player.wheel(5, 5, m.Vec2{Y: 1})
	player.swipe(5, 5, m.Vec2{Y: 1})
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 45}, pageID: {Y: 1}})
}

// They share their position too, so a notch over one glides both.
func TestAnAreaGlidesThoughAnotherWithItsIDIsDisabled(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0,
			tree.Overlay(declareBox(tree, 1, 20, 300)).ID(listID).ScrollY().Height(100).Left(100).State(ui.VisualStateFlagDisabled, 0),
			tree.Overlay(declareBox(tree, 2, 20, 300)).ID(listID).ScrollY().Height(100),
		)
	})
	player.wheel(5, 5, m.Vec2{Y: 1})
	player.finish()

	player.expectAt(map[gameID]m.Vec2{listID: {Y: 60}})
}

func TestTheWheelScrollsNothingWhileThePointerIsOutsideItsWindowOrLocked(t *testing.T) {
	player := newWheelPlayer(t, declareWheelList)
	player.leave()
	player.wheel(5, 5, m.Vec2{Y: 1})
	player.enter()
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {}})

	player.lockedWindows = []windowID{mainWindow}
	player.wheel(5, 5, m.Vec2{Y: 1})
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {}})
	player.lockedWindows = nil

	player.window = otherWindow
	player.enter()
	player.wheel(5, 5, m.Vec2{Y: 1})
	player.window = mainWindow
	player.wheel(5, 105, m.Vec2{Y: 1})
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {}})

	// What is done in the order it happened, a leave after it included, is done.
	player.wheel(5, 5, m.Vec2{Y: 1})
	player.leave()
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 60}})
}

// The pointer's own place is told of by a move alone, which hides the focused look.
func TestAScrollMovesNoPointer(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		declareWheelList(tree)
		tree.Add(0, declareBox(tree, 30, 10, 10).Left(200))
	})
	player.moveTo(205, 5)
	player.update(0)
	player.expectTaken(mainWindow)
	player.wheel(300, 300, m.Vec2{Y: 1})
	player.update(0)
	player.expectTaken(mainWindow)
}

func TestAWheelOverAnElementThatScrollsNothingIsTheInterfaces(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) { tree.Add(0, tree.NewElement().Width(10).Height(10)) })
	player.wheel(5, 5, m.Vec2{Y: 1})
	player.moveTo(5, 5)
	player.update(0)
	player.expectTaken(mainWindow)
	player.wheel(50, 5, m.Vec2{Y: 1})
	player.moveTo(50, 5)
	player.update(0)
	player.expectTaken()
}

func TestScrollToStopsAGlide(t *testing.T) {
	var asked *m.Vec2
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0, tree.Overlay(declareBox(tree, 1, 400, 400)).ID(listID).ScrollX().ScrollY().Width(100).Height(100))
		if asked != nil {
			tree.ScrollTo(listID, *asked)
		}
	})
	player.wheel(5, 5, m.Vec2{X: 1, Y: 1})
	player.update(0)
	asked = &m.Vec2{X: 5, Y: 7}
	player.update(50 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {X: 5, Y: 7}})
	asked = nil
	player.update(50 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {X: 5, Y: 7}})
}

// It glides there though it is not declared meanwhile, along each axis from where it is headed:
// the player's glide along X would take the element out of sight.
func TestScrollIntoViewGlides(t *testing.T) {
	var shown gameID
	isDeclared := true
	player := newWheelPlayer(t, func(tree *tree) {
		if isDeclared {
			tree.Add(0, tree.Overlay(declareBox(tree, 1, 400, 400), declareBox(tree, 2, 10, 10).Top(290)).
				ID(listID).ScrollX().ScrollY().Width(100).Height(100))
		}
		if shown != 0 {
			tree.ScrollIntoView(shown)
		}
	})
	player.wheel(5, 5, m.Vec2{X: 1})
	player.update(0)
	shown = 2
	player.update(0)
	shown = 0
	player.expectAt(map[gameID]m.Vec2{listID: {}})
	if rect, _ := player.tree.Rect(2); rect.Y != 290 {
		t.Errorf("what is to be shown lies at %v, before any time passed", rect)
	}
	player.update(50 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 150}})
	isDeclared = false
	player.update(50 * time.Millisecond)
	isDeclared = true
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 200}})
}

// A game may show the same element in every update: the glide it set off goes on, and ends when
// it would have.
func TestScrollIntoViewAskedAgainGoesOn(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		declareWheelList(tree)
		tree.ScrollIntoView(10)
	})
	for _, want := range []float32{75, 100, 100} {
		player.update(50 * time.Millisecond)
		player.expectAt(map[gameID]m.Vec2{listID: {Y: want}})
	}
	// Nor does one that cannot be shown whole set off anything.
	player.declare = func(tree *tree) {
		declareWheelList(tree)
		tree.ScrollIntoView(1)
		tree.ScrollIntoView(10)
	}
	player.update(0)
	player.update(50 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 100}})
}

// What cannot be shown whole, as it hangs past the end of the content, is asked for no further
// than that end.
func TestScrollIntoViewGlidesNoFurtherThanTheEnd(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		rows := declareRows(tree, 10)
		rows[9].Children(declareBox(tree, 11, 5, 5).IgnoreLayout().Top(50))
		tree.Add(0, tree.Vertical(rows...).ID(listID).ScrollY().MaxHeight(100))
		tree.ScrollIntoView(11)
	})
	for _, want := range []float32{75, 100} {
		player.update(50 * time.Millisecond)
		player.expectAt(map[gameID]m.Vec2{listID: {Y: want}})
	}
}

func TestScrollIntoViewGoesOnFromWhereAnotherIsHeaded(t *testing.T) {
	shown := gameID(8)
	player := newWheelPlayer(t, func(tree *tree) {
		declareWheelList(tree)
		tree.ScrollIntoView(shown)
	})
	player.update(50 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 45}})
	shown = 10
	player.update(0)
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 100}})
	shown = 2
	player.update(0)
	player.update(50 * time.Millisecond)
	shown = 1
	player.update(0)
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {}})

	// One that is at once where it is shown ends the glide.
	shown = 10
	player.update(0)
	player.state.SetInstantScroll(true)
	shown = 4
	player.update(50 * time.Millisecond)
	shown = 99
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 60}})
}

// The player's notch adds to where the game sends an area, and takes it over.
func TestANotchAddsToAGlideOfTheGames(t *testing.T) {
	isAsked := true
	player := newWheelPlayer(t, func(tree *tree) {
		declareWheelList(tree)
		if isAsked {
			tree.ScrollIntoView(7)
		}
	})
	isAsked = false
	player.state.SetScrollStep(10)
	player.wheel(5, 5, m.Vec2{Y: 1})
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 50}})
}

// What shrinks while it glides is at its new end, and passes the wheel on there.
func TestAGlidePastAnEndThatCameNearerStopsThere(t *testing.T) {
	rowCount := 10
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0, tree.Vertical(declareList(tree, rowCount, 50).ShrinkY(0), declareBox(tree, 22, 20, 320)).
			ID(pageID).ScrollY().Height(100))
	})
	player.wheel(5, 5, m.Vec2{Y: 2})
	player.update(0)
	rowCount = 4
	player.update(90 * time.Millisecond)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 30}})
	player.wheel(5, 5, m.Vec2{Y: 1})
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 30}, pageID: {Y: 60}})

	// Back from there, it goes from the end, not from where it was headed.
	rowCount = 10
	player.update(0)
	player.wheel(5, 5, m.Vec2{Y: -1})
	player.finish()
	player.update(0)
	player.wheel(5, 5, m.Vec2{Y: 2})
	player.update(0)
	rowCount = 4
	player.update(90 * time.Millisecond)
	player.wheel(5, 5, m.Vec2{Y: -0.25})
	player.finish()
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 15}, pageID: {}})
}

func TestAnAreaOfAnotherTreeGlides(t *testing.T) {
	player := newPlayer(t)
	first := newTree()
	second := newTree()
	lay := func() placedTrees {
		first.Reset()
		second.Reset()
		first.Add(0, declareBox(first, 1, 10, 10).Left(300))
		declareWheelList(second)
		return update(&player.state, first, second)
	}
	trees := lay()
	player.wheel(5, 5, m.Vec2{Y: 1})
	player.update(trees...)
	trees = lay()
	player.timePassed = time.Second
	player.update(trees...)
	lay()

	expectPosition(t, second, listID, m.Vec2{Y: 60}, m.Vec2{Y: 100})
}

func TestAnAreaIsNeverPastAnEndWhateverMovesIt(t *testing.T) {
	random := rand.New(rand.NewPCG(1, 1))
	var asked []func(tree *tree)
	player := newWheelPlayer(t, func(tree *tree) {
		declareWheelPage(tree)
		for _, ask := range asked {
			ask(tree)
		}
	})
	ids := []gameID{listID, pageID, stripID}
	for range 2000 {
		asked = asked[:0]
		delta := m.Vec2{X: float32(random.IntN(9) - 4), Y: float32(random.IntN(9) - 4)}
		x := float32(random.IntN(100))
		y := float32(random.IntN(100))
		switch random.IntN(8) {
		case 0:
			player.wheel(x, y, delta)
		case 1:
			player.swipe(x, y, delta.MulS(10))
		case 2:
			asked = append(asked, func(tree *tree) { tree.ScrollTo(ids[random.IntN(len(ids))], delta.MulS(50)) })
		case 3:
			asked = append(asked, func(tree *tree) { tree.ScrollIntoView(gameID(1 + random.IntN(22))) })
		case 4:
			player.press(ui.ButtonLeft, x, y)
		case 5:
			player.moveTo(x, y)
		case 6:
			player.release(ui.ButtonLeft, x, y)
		}
		player.update(time.Duration(random.IntN(60)) * time.Millisecond)
		for _, id := range ids {
			position, furthest, _ := player.tree.ScrollPosition(id)
			if !(position.X >= 0 && position.Y >= 0 && position.X <= furthest.X && position.Y <= furthest.Y) {
				t.Fatalf("the area %d is at %v of %v", id, position, furthest)
			}
		}
	}
}
