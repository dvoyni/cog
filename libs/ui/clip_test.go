package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/libs/m"
)

// v1's TestProcessResolvesPivotsAndClipsChildren, for its clip: v1 clipped
// every element, and v2 only what sticks out.
func TestAClipIsSetOnlyWhereSomethingSticksOut(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(
		tree.NewElement().ID(2).Width(20).Height(10).Left(90),
		tree.NewElement().ID(3).Width(20).Height(10).Left(80),
		tree.NewElement().ID(4).Fill(),
		tree.NewElement().ID(5).Width(20).Height(10).Top(-1),
		tree.NewElement().ID(6).Width(20).Height(10).Left(-1),
		tree.NewElement().ID(7).Width(20).Height(10).Bottom(-1),
	).ID(1).Width(100).Height(80).Left(20).Top(30).PivotLeft(10).PivotTop(5))
	tree.LayOut(screen, measurer{})

	parent := m.Rect{X: 10, Y: 25, Width: 100, Height: 80}
	expectRect(t, tree, 2, m.Rect{X: 100, Y: 25, Width: 20, Height: 10})
	expectNoClip(t, tree, 1)
	expectClip(t, tree, 2, parent)
	expectNoClip(t, tree, 3)
	expectNoClip(t, tree, 4)
	expectClip(t, tree, 5, parent)
	expectClip(t, tree, 6, parent)
	expectClip(t, tree, 7, parent)
}

// What an element is cut to is what all those around it leave, not its parent
// alone: the third and fourth fit their parent and stick out of theirs.
func TestAClipIsWhatEveryElementAroundLeaves(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(
		tree.Overlay(
			tree.NewElement().ID(2).Width(20).Height(20),
			tree.NewElement().ID(3).Width(20).Height(20).Left(40),
			tree.Overlay(
				tree.NewElement().ID(5).Width(20).Height(20).Left(70),
			).ID(4).Width(100).Height(20),
		).ID(1).Width(100).Height(100).Left(50),
	).Width(100).Height(100))
	tree.LayOut(screen, measurer{})

	visible := m.Rect{X: 50, Width: 50, Height: 100}
	expectClip(t, tree, 1, m.Rect{Width: 100, Height: 100})
	expectNoClip(t, tree, 2)
	expectClip(t, tree, 3, visible)
	expectClip(t, tree, 4, visible)
	expectClip(t, tree, 5, m.Rect{X: 50, Width: 50, Height: 20})
}

// The screen shows nothing outside itself on its own, so what sticks out of the
// screen alone is not cut by ui: a root partly off it, and what fits that root.
func TestWhatOnlyTheScreenCutsHasNoClip(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(
		tree.NewElement().ID(2).Width(20).Height(10),
		tree.NewElement().ID(3).Width(60).Height(10).ShrinkX(0),
	).ID(1).Width(40).Height(20).Left(-30))
	tree.LayOut(screen, measurer{})

	expectNoClip(t, tree, 1)
	expectNoClip(t, tree, 2)
	// This one sticks out of the root, and is cut to what of it is on screen.
	expectClip(t, tree, 3, m.Rect{Width: 10, Height: 20})
}

// A clip is a rectangle of the screen's units, as a rectangle is.
func TestAClipLiesWhereTheScreenDoes(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(
		tree.NewElement().ID(2).Width(60).Height(10).ShrinkX(0),
	).Width(40).Height(20))
	tree.LayOut(m.Rect{X: 10, Y: 20, Width: 800, Height: 600}, measurer{})

	expectClip(t, tree, 2, m.Rect{X: 10, Y: 20, Width: 40, Height: 20})
}

// What sticks out on one screen need not on the next.
func TestAClipIsFoundAnewByEachLayout(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(tree.NewElement().ID(1).Width(100).Height(10).ShrinkX(0)).WidthRel(1))
	tree.LayOut(m.Rect{Width: 50, Height: 50}, measurer{})
	expectClip(t, tree, 1, m.Rect{Width: 50, Height: 10})

	tree.LayOut(m.Rect{Width: 200, Height: 50}, measurer{})
	expectNoClip(t, tree, 1)
}

// v1's TestIgnoreClipLetsPopupEscapeParent. v1 cut the popup to the screen, and
// v2 sets no clip for what the screen alone cuts.
func TestIgnoreClipLetsAPopupEscapeItsParent(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(
		tree.NewElement().ID(2).Width(10).Height(10).Left(8),
		tree.Overlay(
			tree.NewElement().ID(4).Width(10).Height(10),
			tree.NewElement().ID(5).Width(10).Height(10).Left(5),
		).ID(3).Width(10).Height(10).Left(8).IgnoreClip(),
	).ID(1).Width(10).Height(10))
	tree.LayOut(screen, measurer{})

	expectClip(t, tree, 2, m.Rect{Width: 10, Height: 10})
	expectNoClip(t, tree, 3)
	// What is inside the popup is cut by the popup again, and by nothing around
	// it.
	expectNoClip(t, tree, 4)
	expectClip(t, tree, 5, m.Rect{X: 8, Width: 10, Height: 10})
}

// expectClip fails t unless the element with id is cut to want.
func expectClip(t *testing.T, tree *tree, id gameID, want m.Rect) {
	t.Helper()
	got, ok := tree.Clip(id)
	if !ok {
		t.Errorf("element %d is not cut, want it cut to %+v", id, want)
		return
	}
	if got != want {
		t.Errorf("element %d is cut to %+v, want %+v", id, got, want)
	}
}

// expectNoClip fails t unless the element with id was laid out and is not cut.
func expectNoClip(t *testing.T, tree *tree, id gameID) {
	t.Helper()
	if _, ok := tree.Rect(id); !ok {
		t.Errorf("element %d was not laid out", id)
		return
	}
	if got, ok := tree.Clip(id); ok {
		t.Errorf("element %d is cut to %+v, want no clip", id, got)
	}
}
