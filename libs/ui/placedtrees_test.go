package ui_test

import (
	"fmt"
	"slices"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// windowID is what the tests name a window by.
type windowID int

// The windows of the tests.
const (
	mainWindow windowID = iota + 1
	otherWindow
)

type placedTree = ui.PlacedTree[gameID, windowID, measurer, drawer, material]

type placedTrees = ui.PlacedTrees[gameID, windowID, measurer, drawer, material]

// placeTree answers tree, laid out on a screen of the main window's points at one unit to
// a point.
func placeTree(tree *tree) placedTree {
	tree.LayOut(screen, measurer{})
	return placeLaidOutTree(tree, screen, tree.AppendVisualLayers(nil))
}

// placeLaidOutTree answers tree, laid out on screen, with its visuals drawn on layers, as
// the main window shows it at one unit to a point.
func placeLaidOutTree(tree *tree, screen m.Rect, layers []int32) placedTree {
	return placedTree{
		Tree:          tree,
		Layers:        layers,
		Window:        mainWindow,
		Area:          screen,
		PointsToUnits: m.Translation2x3(0, 0),
		TakesPointer:  true,
		TakesFocus:    true,
	}
}

// placeTreeOf answers a tree of roots on layer 0, as declare makes them, as placeTree
// places it.
func placeTreeOf(declare func(tree *tree) []element) placedTree {
	tree := newTree()
	tree.Add(0, declare(tree)...)
	return placeTree(tree)
}

// expectTarget fails t unless the target at point of the main window is the element with
// id.
func expectTarget(t *testing.T, trees placedTrees, point m.Vec2, id gameID) {
	t.Helper()
	target, isTaken := trees.FindTarget(mainWindow, point)
	if got, ok := target.ID.Get(); !isTaken || !ok || got != id {
		t.Errorf("at %v the target is %d (there is one: %v, the pointer is taken: %v), want %d", point, got, ok, isTaken, id)
	}
}

// expectNoTarget fails t unless the pointer at point of the main window has no target, an
// element taking it only where isTaken says so.
func expectNoTarget(t *testing.T, trees placedTrees, point m.Vec2, isTaken bool) {
	t.Helper()
	target, gotTaken := trees.FindTarget(mainWindow, point)
	if target != (ui.Target[gameID]{}) || gotTaken != isTaken {
		t.Errorf("at %v the target is %+v, the pointer taken: %v, want none, taken: %v", point, target, gotTaken, isTaken)
	}
}

// v1's TestProcessGivesNestedInteractionsToInnermostID and
// TestAnonymousElementDerivesInteractionToNearestIDedAncestor.
func TestTheTargetIsTheTopmostElementOrTheNearestAroundItWithAnID(t *testing.T) {
	trees := placedTrees{placeTreeOf(func(tree *tree) []element {
		return []element{tree.Overlay(
			tree.Overlay(tree.Overlay(declareBox(tree, 2, 10, 10))).Width(30).Height(30),
		).ID(1).Width(50).Height(50)}
	})}

	expectTarget(t, trees, m.Vec2{X: 5, Y: 5}, 2)
	expectTarget(t, trees, m.Vec2{X: 20, Y: 20}, 1)
	expectTarget(t, trees, m.Vec2{X: 40, Y: 40}, 1)
	expectNoTarget(t, trees, m.Vec2{X: 60, Y: 60}, false)
}

// v1's TestAnonymousElementWithoutIDedAncestorBlocksEverythingBelow and
// TestCoveringElementBlocksElementsBelowIt.
func TestAnElementKeepsThePointerFromWhatLiesBeneathWithAnIDOrWithout(t *testing.T) {
	for _, hasID := range []bool{false, true} {
		t.Run(fmt.Sprint(hasID), func(t *testing.T) {
			trees := placedTrees{placeTreeOf(func(tree *tree) []element {
				shade := tree.Overlay(tree.NewElement().Fill()).Fill()
				if hasID {
					shade.ID(2)
				}
				return []element{declareBox(tree, 1, 20, 20), shade}
			})}

			if hasID {
				expectTarget(t, trees, m.Vec2{X: 5, Y: 5}, 2)
			} else {
				expectNoTarget(t, trees, m.Vec2{X: 5, Y: 5}, true)
			}
		})
	}
}

// v1's TestProcessIgnoreHitTestFallsThroughToElementBelow, which now lets the pointer
// through an element with an ID too.
func TestAnElementThatIgnoresHitTestsLetsThePointerThroughWithAnIDOrWithout(t *testing.T) {
	for _, hasID := range []bool{false, true} {
		t.Run(fmt.Sprint(hasID), func(t *testing.T) {
			trees := placedTrees{placeTreeOf(func(tree *tree) []element {
				overlay := tree.Overlay(
					tree.Overlay(tree.NewElement().Fill()).Left(0).Top(40).Width(20).Height(20),
					tree.Overlay(declareBox(tree, 0, 5, 5).IgnoreHitTest()).ID(3).Width(10).Height(10),
				).Fill().IgnoreHitTest()
				if hasID {
					overlay.ID(2)
				}
				return []element{declareBox(tree, 1, 50, 60), overlay}
			})}

			// What is inside it with no ID lets the pointer through too, and what
			// has one does not, with what it holds that ignores hit tests over it.
			expectTarget(t, trees, m.Vec2{X: 30, Y: 30}, 1)
			expectTarget(t, trees, m.Vec2{X: 5, Y: 45}, 1)
			expectTarget(t, trees, m.Vec2{X: 2, Y: 2}, 3)
			expectTarget(t, trees, m.Vec2{X: 8, Y: 8}, 3)
			expectNoTarget(t, trees, m.Vec2{X: 100, Y: 100}, false)
		})
	}
}

// v1's TestProcessUsesLayerBeforeNestingForInteractionOrder.
func TestTheTargetGoesByLayerBeforeTheOrderOfTheTree(t *testing.T) {
	trees := placedTrees{placeTreeOf(func(tree *tree) []element {
		return []element{
			tree.Overlay(declareBox(tree, 2, 20, 20).Layer(-1)).ID(1).Width(20).Height(20),
			tree.Overlay(declareBox(tree, 4, 20, 20).Layer(5)).ID(3).Left(30).Width(20).Height(20),
			declareBox(tree, 5, 20, 20).Left(30),
		}
	})}

	expectTarget(t, trees, m.Vec2{X: 5, Y: 5}, 1)
	expectTarget(t, trees, m.Vec2{X: 35, Y: 5}, 4)
}

func TestAClippedElementIsUnderThePointerOnlyWhereItShows(t *testing.T) {
	trees := placedTrees{placeTreeOf(func(tree *tree) []element {
		return []element{
			tree.Overlay(
				declareBox(tree, 2, 40, 10).Left(10),
				tree.Overlay(declareBox(tree, 4, 10, 10)).ID(3).Left(100).Width(10).Height(10),
				declareBox(tree, 5, 40, 10).Left(10).Top(10).IgnoreClip(),
			).ID(1).Width(20).Height(20),
		}
	})}

	expectTarget(t, trees, m.Vec2{X: 15, Y: 5}, 2)
	expectNoTarget(t, trees, m.Vec2{X: 25, Y: 5}, false)
	expectNoTarget(t, trees, m.Vec2{X: 105, Y: 5}, false)
	expectTarget(t, trees, m.Vec2{X: 25, Y: 15}, 5)
}

func TestAnEdgeTwoElementsShareIsTheLaterOnes(t *testing.T) {
	trees := placedTrees{placeTreeOf(func(tree *tree) []element {
		return []element{tree.Horizontal(declareBox(tree, 1, 10, 10), declareBox(tree, 2, 10, 10))}
	})}

	expectTarget(t, trees, m.Vec2{}, 1)
	expectTarget(t, trees, m.Vec2{X: 9.9}, 1)
	expectTarget(t, trees, m.Vec2{X: 10}, 2)
	expectNoTarget(t, trees, m.Vec2{X: 20}, false)
	expectNoTarget(t, trees, m.Vec2{X: 5, Y: 10}, false)
}

func TestAChildItsGridHasNoCellForTakesNoPointer(t *testing.T) {
	trees := placedTrees{placeTreeOf(func(tree *tree) []element {
		return []element{tree.Grid(declareBox(tree, 1, 10, 10), declareBox(tree, 2, 10, 10)).Columns(1).Rows(1)}
	})}

	expectTarget(t, trees, m.Vec2{X: 5, Y: 5}, 1)
	expectNoTarget(t, trees, m.Vec2{X: 5, Y: 15}, false)
}

func TestTheTargetTellsWhereItLiesAndThePointerInItsScreensUnitsAndWhetherItIsDisabled(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(declareBox(tree, 2, 10, 10)).ID(1).Left(20).Width(30).Height(30).
		State(ui.VisualStateFlagDisabled, 0))
	tree.SetPixelsPerUnit(1.5)
	tree.LayOut(m.Rect{X: 100, Y: 50, Width: 200, Height: 100}, measurer{})
	trees := placedTrees{{
		Tree: tree,
		// The screen is seen in the right half of the window, half as large.
		Window:        mainWindow,
		Area:          m.Rect{X: 400, Width: 400, Height: 200},
		PointsToUnits: m.Translation2x3(100, 50).Mul(m.Scaling2x3(0.5, 0.5)).Mul(m.Translation2x3(-400, 0)),
		TakesPointer:  true,
	}}

	target, isTaken := trees.FindTarget(mainWindow, m.Vec2{X: 480, Y: 50})

	want := ui.Target[gameID]{
		ID:         m.Some(gameID(1)),
		IsDisabled: true,
		Position:   m.Vec2{X: 140, Y: 75},
		Rect:       m.Rect{X: 120, Y: 50, Width: 30, Height: 30},
	}
	if !isTaken || target != want {
		t.Errorf("the target is %+v, taken: %v, want %+v", target, isTaken, want)
	}
	expectNoTarget(t, trees, m.Vec2{X: 430, Y: 10}, false)
}

func TestOfTheTreesOfOneScreenALayerGoesBeforeTheOrderAndOfScreensTheLaterLiesOver(t *testing.T) {
	placeOn := func(screen int, layer int32, id gameID, width float32) placedTree {
		tree := newTree()
		tree.Add(layer, declareBox(tree, id, width, 10))
		placed := placeTree(tree)
		placed.Screen = screen
		return placed
	}
	trees := placedTrees{
		placeOn(7, 900, 1, 100),
		placeOn(3, 5, 2, 30),
		placeOn(3, 4, 3, 50),
		placeOn(3, 4, 4, 40),
	}

	expectTarget(t, trees, m.Vec2{X: 10, Y: 5}, 2)
	expectTarget(t, trees, m.Vec2{X: 35, Y: 5}, 4)
	expectTarget(t, trees, m.Vec2{X: 45, Y: 5}, 3)
	expectTarget(t, trees, m.Vec2{X: 60, Y: 5}, 1)
}

// What lies on top takes the pointer from another tree's target beneath, having none of
// its own.
func TestOfTheTreesOfOneScreenTheTopmostTakesThePointerWithNoID(t *testing.T) {
	covered := placeTreeOf(func(tree *tree) []element { return []element{declareBox(tree, 1, 20, 20)} })
	covering := newTree()
	covering.Add(1, covering.NewElement().Width(10).Height(10))
	trees := placedTrees{placeTree(covering), covered}

	expectNoTarget(t, trees, m.Vec2{X: 5, Y: 5}, true)
	expectTarget(t, trees, m.Vec2{X: 15, Y: 5}, 1)
	// It is found first where it is the later tree, too.
	trees = placedTrees{covered, placeTree(covering)}
	expectNoTarget(t, trees, m.Vec2{X: 5, Y: 5}, true)
}

func TestTreesOfOneScreenApartAndLayersOutOfOrderPanic(t *testing.T) {
	first := placeTree(newTree())
	second := placeTree(newTree())
	second.Screen = 1
	expectPanic(t, "next to each other", func() { placedTrees{first, second, first}.FindTarget(mainWindow, m.Vec2{}) })
	expectPanic(t, "next to each other", func() { newPlayer(t).update(second, first, first, second) })
	first.Layers = []int32{2, 1}
	expectPanic(t, "lowest first", func() { placedTrees{first}.FindTarget(mainWindow, m.Vec2{}) })
}

func TestATreeTakesThePointerOfItsOwnWindowInItsAreaAloneAndNotWhereItTakesNone(t *testing.T) {
	place := func(change func(placed *placedTree)) placedTrees {
		placed := placeTreeOf(func(tree *tree) []element { return []element{declareBox(tree, 1, 100, 100)} })
		change(&placed)
		return placedTrees{placed}
	}

	expectNoTarget(t, place(func(placed *placedTree) { placed.Window = otherWindow }), m.Vec2{X: 5, Y: 5}, false)
	expectNoTarget(t, place(func(placed *placedTree) { placed.TakesPointer = false }), m.Vec2{X: 5, Y: 5}, false)
	half := place(func(placed *placedTree) { placed.Area = m.Rect{X: 10, Y: 20, Width: 30, Height: 40} })
	expectTarget(t, half, m.Vec2{X: 10, Y: 20}, 1)
	expectNoTarget(t, half, m.Vec2{X: 9, Y: 20}, false)
	expectNoTarget(t, half, m.Vec2{X: 40, Y: 30}, false)
	expectNoTarget(t, half, m.Vec2{X: 20, Y: 60}, false)
}

func TestAVisualOnALayerThatIsNotDrawnIsNotThereAndWhatHasNoneIsOnAnyLayer(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(
		declarePicture(tree, 2, 20, 20).Layer(1),
		declarePicture(tree, 3, 20, 20).Layer(2).Left(20),
		tree.NewElement().ID(4).Layer(3).Width(20).Height(20).Left(40),
	).ID(1).Width(60).Height(20))
	placed := placeTree(tree)
	placed.Layers = []int32{0, 2}
	trees := placedTrees{placed}

	expectTarget(t, trees, m.Vec2{X: 10, Y: 10}, 1)
	expectTarget(t, trees, m.Vec2{X: 30, Y: 10}, 3)
	expectTarget(t, trees, m.Vec2{X: 50, Y: 10}, 4)
}

// The element drawn last of those that show at a point and do not ignore hit tests is the
// target there, every element having an ID.
func TestTheTargetOfARandomTreeIsTheOneDrawnLastThatShowsThere(t *testing.T) {
	forEachRandomTree(t, false, func(t *testing.T, random *randomTree, landings []landing) {
		// The zero Element has no ID, so what it is inside is told of in its stead.
		if slices.ContainsFunc(random.elements, func(declared randomElement) bool { return declared.isZero }) {
			return
		}
		trees := placedTrees{placeLaidOutTree(random.tree, random.screen, random.tree.AppendVisualLayers(nil))}
		parents := make([]int, len(random.elements))
		for index := range parents {
			parents[index] = -1
		}
		for index, declared := range random.elements {
			for _, child := range declared.children {
				parents[child] = index
			}
		}
		holds := func(rect m.Rect, point m.Vec2) bool {
			return point.X >= rect.X && point.X < rect.X+rect.Width && point.Y >= rect.Y && point.Y < rect.Y+rect.Height
		}
		for range 20 {
			around := landings[random.random.IntN(len(landings))].rect
			point := m.Vec2{
				X: around.X + random.random.Float32()*around.Width,
				Y: around.Y + random.random.Float32()*around.Height,
			}
			if !holds(random.screen, point) {
				continue
			}
			want := -1
			isNearAnEdge := false
			for index, found := range landings {
				for _, rect := range [...]m.Rect{found.rect, found.clip} {
					grown := rect.Inset(m.Vec2{X: -0.1, Y: -0.1})
					shrunk := rect.Inset(m.Vec2{X: 0.1, Y: 0.1})
					isNearAnEdge = isNearAnEdge || holds(grown, point) != holds(shrunk, point)
				}
				shows := found.isLaidOut && holds(found.rect, point) && (!found.isCut || holds(found.clip, point))
				if !shows || random.elements[index].ignoresHitTest {
					continue
				}
				if want < 0 || found.drawOrder > landings[want].drawOrder {
					want = index
				}
			}
			// What lies on an edge is as float32 leaves it.
			if isNearAnEdge {
				continue
			}
			target, isTaken := trees.FindTarget(mainWindow, point)
			if target.Part != ui.PartNone {
				// A scrollbar's parts are not among the elements.
				continue
			}
			id, ok := target.ID.Get()
			if isTaken != (want >= 0) || want >= 0 && (!ok || id != gameID(want)) {
				t.Errorf("at %v the target is %d (%v, %v), want %d", point, id, ok, isTaken, want)
			}
			player := newPlayer(t)
			player.moveTo(point.X, point.Y)
			player.update(trees...)
			wantShape := noCursorShape
			// The shape is its own or the nearest's around it.
			for around := want; around >= 0 && !wantShape.Present(); around = parents[around] {
				wantShape = random.elements[around].cursor
			}
			player.expectCursorShape(wantShape, trees...)
		}
	})
}
