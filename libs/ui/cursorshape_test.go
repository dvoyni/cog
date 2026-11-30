package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// expectCursorShape fails the test unless the shape of the player's window's pointer over
// trees is want, the zero Maybe for none.
func (p *player) expectCursorShape(want m.Maybe[ui.CursorShape], trees ...placedTree) {
	p.t.Helper()
	var got m.Maybe[ui.CursorShape]
	for _, found := range p.state.SettleVisualStates(trees, nil) {
		if found.Window != p.window {
			continue
		}
		if got.Present() {
			p.t.Errorf("the window is given shape %d beside another", found.Shape)
		}
		got = m.Some(found.Shape)
	}
	if got != want {
		p.t.Errorf("the cursor's shape is %+v, want %+v", got, want)
	}
}

// noCursorShape is that no element gives the pointer a shape.
var noCursorShape m.Maybe[ui.CursorShape]

func TestTheCursorsShapeIsThatOfTheTopmostElementUnderThePointer(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element {
		box := func(left float32) element { return tree.NewElement().Width(10).Height(10).Left(left) }
		return []element{
			tree.Overlay(
				// Inherited, its own, and the default as its own.
				box(0).ID(1),
				box(10).Cursor(ui.CursorShapeText),
				box(20).Cursor(ui.CursorShapeDefault),
				tree.Overlay(tree.Overlay(box(0))).Left(30).State(ui.VisualStateFlagDisabled, 0),
				ui.WithFloating(box(40), box(10)),
			).Width(100).Height(10).Cursor(ui.CursorShapeMove).Left(0),
			box(100),
			// One beneath gives none where what lies over it has none.
			box(110).Cursor(ui.CursorShapeWait),
			box(110).ID(2),
			box(120).Cursor(ui.CursorShapeWait),
			box(120).Cursor(ui.CursorShapeCrosshair).IgnoreHitTest(),
		}
	})
	player := newPlayer(t)
	for x, want := range map[float32]m.Maybe[ui.CursorShape]{
		5:   m.Some(ui.CursorShapeMove),
		15:  m.Some(ui.CursorShapeText),
		25:  m.Some(ui.CursorShapeDefault),
		35:  m.Some(ui.CursorShapeMove),
		45:  m.Some(ui.CursorShapeMove),
		55:  m.Some(ui.CursorShapeMove),
		95:  m.Some(ui.CursorShapeMove),
		105: noCursorShape,
		115: noCursorShape,
		125: m.Some(ui.CursorShapeWait),
		200: noCursorShape,
	} {
		player.moveTo(x, 5)
		player.update(trees)
		player.expectCursorShape(want, trees)
	}

	// Over nothing outside the window, and where the window locks the pointer.
	player.moveTo(5, 5)
	player.leave()
	player.update(trees)
	player.expectCursorShape(noCursorShape, trees)
	player.enter()
	player.lockedWindows = []windowID{mainWindow}
	player.update(trees)
	player.expectCursorShape(noCursorShape, trees)
	player.lockedWindows = nil
	player.update(trees)
	player.expectCursorShape(m.Some(ui.CursorShapeMove), trees)

	player.window = otherWindow
	player.expectCursorShape(noCursorShape, trees)
}

// It is found in the trees just laid out, not in those the input was applied to.
func TestTheCursorsShapeIsFoundInTheTreesGiven(t *testing.T) {
	player := newPlayer(t)
	player.moveTo(5, 5)
	player.update(placeBoxes(1))

	player.expectCursorShape(m.Some(ui.CursorShapeText), placeTreeOf(func(tree *tree) []element {
		return []element{declareBox(tree, 1, 10, 10).Cursor(ui.CursorShapeText)}
	}))
}

func TestWhileAButtonIsHeldTheCursorsShapeIsItsHolders(t *testing.T) {
	place := func(shape ui.CursorShape) placedTree {
		return placeTreeOf(func(tree *tree) []element {
			boxes := declareBoxes(tree, 3, 10, 10)
			boxes[1].Cursor(ui.CursorShapeText)
			return []element{tree.Horizontal(tree.Horizontal(boxes[0]).Cursor(shape), boxes[1], boxes[2])}
		})
	}
	moving := place(ui.CursorShapeMove)
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.moveTo(15, 5)
	player.update(moving)
	player.expectCursorShape(m.Some(ui.CursorShapeMove), moving)

	// Outside the window, and of the first pressed of two.
	player.press(ui.ButtonRight, 15, 5)
	player.leave()
	player.update(moving)
	player.expectCursorShape(m.Some(ui.CursorShapeMove), moving)

	// As it is declared now, and the last it had once it is gone.
	waiting := place(ui.CursorShapeWait)
	player.expectCursorShape(m.Some(ui.CursorShapeWait), waiting)
	player.update(waiting)
	player.expectCursorShape(m.Some(ui.CursorShapeWait))
	player.update()
	player.expectCursorShape(m.Some(ui.CursorShapeWait))

	player.release(ui.ButtonLeft, 15, 5)
	player.update(moving)
	player.expectCursorShape(m.Some(ui.CursorShapeText), moving)

	// A holder with none has none, whatever the pointer is over.
	player.enter()
	player.release(ui.ButtonRight, 15, 5)
	player.press(ui.ButtonLeft, 25, 5)
	player.moveTo(15, 5)
	player.update(moving)
	player.expectCursorShape(noCursorShape, moving)
	player.release(ui.ButtonLeft, 15, 5)
	player.update(moving)
	player.expectCursorShape(m.Some(ui.CursorShapeText), moving)
}

// A holder gone by the update after its press.
func TestAHoldersShapeIsKnownFromItsPress(t *testing.T) {
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(placeTreeOf(func(tree *tree) []element {
		return []element{declareBox(tree, 1, 10, 10).Cursor(ui.CursorShapeMove)}
	}))

	player.expectCursorShape(m.Some(ui.CursorShapeMove), placeTreeOf(func(tree *tree) []element { return nil }))
}

// A tree declared anew has none of the shapes declared before.
func TestAResetTreeGivesTheCursorNoShape(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareBox(tree, 1, 10, 10).Cursor(ui.CursorShapeText))
	player := newPlayer(t)
	player.moveTo(5, 5)
	first := placeTree(tree)
	player.update(first)
	player.expectCursorShape(m.Some(ui.CursorShapeText), placeBoxesElsewhere(1), first)

	tree.Reset()
	tree.Add(0, declareBox(tree, 1, 10, 10))
	player.expectCursorShape(noCursorShape, placeTree(tree))
}

func TestAnUnknownCursorShapePanics(t *testing.T) {
	expectPanic(t, "cursor shape 11", func() { newTree().NewElement().Cursor(ui.CursorShapeWait + 1) })
}

func TestEveryCursorShapeIsInspectedByItsName(t *testing.T) {
	names := map[ui.CursorShape]string{
		ui.CursorShapeDefault:                  "CursorShapeDefault",
		ui.CursorShapePointer:                  "CursorShapePointer",
		ui.CursorShapeText:                     "CursorShapeText",
		ui.CursorShapeCrosshair:                "CursorShapeCrosshair",
		ui.CursorShapeMove:                     "CursorShapeMove",
		ui.CursorShapeResizeNorthSouth:         "CursorShapeResizeNorthSouth",
		ui.CursorShapeResizeEastWest:           "CursorShapeResizeEastWest",
		ui.CursorShapeResizeNorthwestSoutheast: "CursorShapeResizeNorthwestSoutheast",
		ui.CursorShapeResizeNortheastSouthwest: "CursorShapeResizeNortheastSouthwest",
		ui.CursorShapeNotAllowed:               "CursorShapeNotAllowed",
		ui.CursorShapeWait:                     "CursorShapeWait",
	}
	if len(names) != int(ui.CursorShapeWait)+1 {
		t.Fatalf("the test names %d shapes, want all", len(names))
	}
	for shape, name := range names {
		tree := newTree()
		inspected := inspectAlone(t, tree, tree.NewElement().Cursor(shape))
		if got := inspected.Declaration.Cursor; got != m.Some(shape) {
			t.Errorf("%s is inspected as %+v", name, got)
		}
		if text := inspected.Declaration.String(); text != "Cursor("+name+")" {
			t.Errorf("%s is written as %q", name, text)
		}
	}
}
