package ui_test

import "testing"

// gateRowCount is how many rows the gate's screen lists, enough for its
// elements to outgrow those a tree starts with.
const gateRowCount = 400

// gateMeasuredRunCount is how many times the gate declares its screen while it
// counts, besides AllocsPerRun's own warm-up run: its count a run is rounded
// down, so fewer allocations than this over them all, made by the runtime or
// the test framework meanwhile, count none.
const gateMeasuredRunCount = 10

// declareGateScreen declares a screen through every constructor and setter: a
// header over a list of rows added in a loop, an overlay on another layer, and
// the zero Element as a child and a root.
func declareGateScreen(tree *tree) {
	list := tree.Vertical().Width(300).Height(400).GapY(2)
	for row := range gameID(gateRowCount) {
		list.Children(tree.Horizontal(
			tree.Overlay().Width(16).Height(16),
			tree.Spacer().Width(8),
			tree.NewElement().Width(100).Height(16),
			element{},
		).ID(100 + row).Height(20).GapX(4).Padding(2))
	}
	tree.Add(0, tree.Vertical(
		tree.Horizontal(tree.Overlay().Width(40).Height(40)).ID(1).Height(48).
			PaddingTop(4).PaddingRight(4).PaddingBottom(4).PaddingLeft(4),
		list,
	).Width(320).Height(480).Padding(8, 10).GapY(4), element{})
	tree.Add(1000, tree.Overlay(tree.Overlay().ID(2).Width(10).Height(10)).Padding(1, 2, 3))
}

func TestDeclaringAndLayingOutAnUnchangedScreenAllocatesNothing(t *testing.T) {
	tree := newTree()
	update := func() {
		tree.Reset()
		declareGateScreen(tree)
		tree.LayOut(screen)
		if _, ok := tree.Rect(100 + gateRowCount - 1); !ok {
			t.Fatal("the list's last row was not laid out")
		}
	}
	update()

	allocations := testing.AllocsPerRun(gateMeasuredRunCount, update)
	if allocations != 0 && !raceEnabled {
		t.Errorf("declaring and laying out an unchanged screen allocated %v times, want none", allocations)
	}
}
