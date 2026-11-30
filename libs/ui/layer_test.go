package ui_test

import (
	"math"
	"testing"

	"github.com/dvoyni/cog/libs/m"
)

// v1's layers: TestPluginProcessesAndClearsEveryUpdate's 3 on a root added on
// 10, and TestProcessSupportsNegativeEdgesAndLayer's -1.
func TestALayerCountsFromTheRootsLayerAndIsInherited(t *testing.T) {
	tree := newTree()
	tree.Add(10, tree.Overlay(
		tree.Overlay(
			tree.Overlay().ID(3),
			tree.Overlay().ID(4).Layer(-1),
		).ID(2).Layer(3),
		tree.Overlay().ID(5),
	).ID(1))
	tree.Add(20, tree.Overlay(tree.Overlay().ID(7)).ID(6).Layer(5))
	tree.LayOut(screen, measurer{})

	expectLayer(t, tree, 1, 10)
	expectLayer(t, tree, 2, 13)
	expectLayer(t, tree, 3, 13)
	expectLayer(t, tree, 4, 9)
	expectLayer(t, tree, 5, 10)
	expectLayer(t, tree, 6, 25)
	expectLayer(t, tree, 7, 25)
}

func TestWithinALayerALaterElementIsOnTop(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Overlay(
		tree.Overlay(tree.Overlay().ID(3)).ID(2),
		tree.Overlay().ID(4),
	).ID(1))
	tree.Add(0, tree.Overlay().ID(5))
	tree.LayOut(screen, measurer{})

	expectDrawn(t, tree, 1, 2, 3, 4, 5)
}

// More elements than a sort that is not stable leaves in their order.
func TestWithinEachOfSeveralLayersALaterElementIsOnTop(t *testing.T) {
	const childCount = 30
	const layerCount = 3
	tree := newTree()
	root := tree.Overlay().ID(childCount)
	for id := range gameID(childCount) {
		root.Children(tree.NewElement().ID(id).Layer(1 + int32(id)%layerCount))
	}
	tree.Add(0, root)
	tree.LayOut(screen, measurer{})

	inOrder := []gameID{childCount}
	for layer := range gameID(layerCount) {
		for id := layer; id < childCount; id += layerCount {
			inOrder = append(inOrder, id)
		}
	}
	expectDrawn(t, tree, inOrder...)
}

func TestALayerPastWhatAnInt32HoldsPanics(t *testing.T) {
	for _, test := range []struct{ rootLayer, offset int32 }{
		{math.MaxInt32, 1}, {math.MinInt32, -1}, {math.MaxInt32, math.MaxInt32},
	} {
		tree := newTree()
		tree.Add(test.rootLayer, tree.Overlay(tree.NewElement().Layer(test.offset)))
		expectPanic(t, "int32", func() { tree.LayOut(screen, measurer{}) })
	}

	tree := newTree()
	tree.Add(math.MaxInt32-1, tree.Overlay(tree.NewElement().ID(2).Layer(1)).ID(1))
	tree.Add(math.MinInt32+1, tree.Overlay(tree.NewElement().ID(4).Layer(-1)).ID(3))
	tree.LayOut(screen, measurer{})
	expectLayer(t, tree, 2, math.MaxInt32)
	expectLayer(t, tree, 4, math.MinInt32)
}

// v1's TestProcessUsesLayerBeforeNestingForInteractionOrder: a child on a lower
// layer lies under its parent. Of the roots added on layers 7 and 3, as v1's
// covering shade and button were on two, the higher layer lies on top.
func TestALayerOrdersBeforeTheTreeDoes(t *testing.T) {
	tree := newTree()
	tree.Add(7, tree.Overlay(tree.Overlay().ID(2).Layer(-1)).ID(1))
	tree.Add(3, tree.Overlay().ID(3))
	tree.Add(7, tree.Overlay().ID(4))
	tree.LayOut(screen, measurer{})

	expectDrawn(t, tree, 3, 2, 1, 4)
}

func TestWhatWasNotLaidOutHasNoLayerAndNoPlaceInTheDrawing(t *testing.T) {
	tree := newTree()
	root := tree.Overlay().ID(1)
	tree.Add(0, root)
	tree.LayOut(screen, measurer{})
	root.Children(tree.Overlay().ID(2))

	if layer, ok := tree.Layer(2); ok {
		t.Errorf("an element added since the layout is on layer %d, want none", layer)
	}
	if order, ok := tree.DrawOrder(2); ok {
		t.Errorf("an element added since the layout is drawn %d, want not at all", order)
	}
	tree.Reset()
	if order, ok := tree.DrawOrder(1); ok {
		t.Errorf("an element of before the reset is drawn %d, want not at all", order)
	}
}

// A second layout of one tree orders it afresh.
func TestLayingATreeOutAgainKeepsItsLayersAndOrder(t *testing.T) {
	tree := newTree()
	tree.Add(4, tree.Overlay(tree.Overlay().ID(2).Layer(1)).ID(1))
	tree.LayOut(screen, measurer{})
	tree.LayOut(m.Rect{Width: 100, Height: 100}, measurer{})

	expectLayer(t, tree, 2, 5)
	expectDrawn(t, tree, 1, 2)
}

// expectLayer fails t unless the element with id was laid out on the layer want.
func expectLayer(t *testing.T, tree *tree, id gameID, want int32) {
	t.Helper()
	got, ok := tree.Layer(id)
	if !ok {
		t.Errorf("element %d was not laid out", id)
		return
	}
	if got != want {
		t.Errorf("element %d is on layer %d, want %d", id, got, want)
	}
}

// expectDrawn fails t unless the elements with ids, which are all the tree's,
// are drawn in that order, the first below the rest.
func expectDrawn(t *testing.T, tree *tree, ids ...gameID) {
	t.Helper()
	for want, id := range ids {
		got, ok := tree.DrawOrder(id)
		if !ok {
			t.Errorf("element %d was not laid out", id)
			continue
		}
		if got != want {
			t.Errorf("element %d is drawn %d, want %d", id, got, want)
		}
	}
}
