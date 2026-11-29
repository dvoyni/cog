package ui_test

import (
	"maps"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// v1's TestProcessAddsPaddingToVisualIntrinsicSize.
func TestAnElementIsAsLargeAsItsVisualWithItsPadding(t *testing.T) {
	tree := newTree()
	tree.Add(0, declarePicture(tree, 1, 20, 10).Padding(1, 2, 3, 4))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 26, Height: 14})
}

func TestAnElementIsAsLargeAsItsVisualOrItsChildrenWhicheverIsLarger(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declarePicture(tree, 1, 50, 10).Children(tree.NewElement().Width(20).Height(30)).Padding(2),
		// Set on an element, a visual is as one the tree declares.
		tree.Vertical(tree.NewElement().Width(5).Height(5)).ID(2).
			Visual(pictureVisual{}, pictureParams{width: 3, height: 8}),
	).ID(3))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 54, Height: 34})
	expectRect(t, tree, 2, m.Rect{X: 54, Width: 5, Height: 8})
	expectRect(t, tree, 3, m.Rect{Width: 59, Height: 34})
}

func TestASizeSetReplacesWhatTheVisualGivesAndWhatAVisualAnswersIsRoundedUp(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		declarePicture(tree, 1, 40, 20).Width(10),
		declarePicture(tree, 2, 40.2, 19.5),
		declarePicture(tree, 3, -4, -4),
	))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 10, Height: 20})
	expectRect(t, tree, 2, m.Rect{Y: 20, Width: 41, Height: 20})
	expectRect(t, tree, 3, m.Rect{Y: 40})
}

func TestAVisualsMinimumSizeIsAsFarAsItShrinksWithItsPadding(t *testing.T) {
	tree := newTree()
	nineSlice := nineSliceParams{size: m.Vec2{X: 80, Y: 60}, minimum: m.Vec2{X: 24, Y: 16}}
	tree.Add(0, tree.Overlay(
		tree.Visual(nineSliceVisual{}, nineSlice).ID(1).Padding(1),
		// A visual that answers no minimum has none.
		declarePicture(tree, 2, 80, 60),
	).Width(10).Height(10))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 26, Height: 18})
	expectRect(t, tree, 2, m.Rect{Width: 10, Height: 10})
}

func TestIgnoreVisualSizeLeavesAnElementItsOtherSizes(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declarePicture(tree, 1, 400, 200).IgnoreVisualSize().
			Children(tree.NewElement().Width(20).Height(30)).Padding(2),
		tree.Visual(nineSliceVisual{}, nineSliceParams{size: m.Vec2{X: 80, Y: 60}, minimum: m.Vec2{X: 24, Y: 16}}).
			ID(2).IgnoreVisualSize(),
		declareWrapped(tree, 3, "two words").IgnoreVisualSize().Width(30),
	).ID(4))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 24, Height: 34})
	expectRect(t, tree, 2, m.Rect{X: 24, Width: 0, Height: 0})
	expectRect(t, tree, 3, m.Rect{X: 24, Width: 30, Height: 0})
}

func TestVisualOfNoVisualPanics(t *testing.T) {
	tree := newTree()
	expectPanic(t, "no visual", func() { tree.Visual[pictureParams](nil, pictureParams{}) })
}

func TestEachSizeCallIsAskedOnceAnElementALayoutAndABaselineOnlyWhereARowAligns(t *testing.T) {
	tree := newTree()
	declareNamedText := func(name string, id gameID) element {
		return tree.Visual(textVisual{}, textParams{name: name, text: makeWords(30), wraps: true}).ID(id)
	}
	// A row on baselines inside another: both ask for what the inner row's
	// children sit on.
	tree.Add(0, tree.Vertical(
		tree.Horizontal(
			tree.Horizontal(declareNamedText("inner first", 1), declareNamedText("inner second", 2)).ChildrenAlignmentY(ui.AlignBaseline),
			tree.Vertical(declareNamedText("column first", 3), declareNamedText("column second", 4)),
			declareNamedText("stretched", 5).StretchY(1),
		).ChildrenAlignmentY(ui.AlignBaseline),
		tree.Horizontal(
			declareNamedText("centred", 6),
			tree.Visual(pictureVisual{}, pictureParams{name: "ratio alone", width: 40, height: 20}).
				ID(7).IgnoreVisualSize().PreserveAspectRatio().Width(30),
			declareNamedText("ignored", 8).IgnoreVisualSize(),
		).ChildrenAlignmentY(ui.AlignCenter),
	).Width(500))
	callCounts := map[sizeCall]int{}
	readRects := func() (all [8]m.Rect) {
		for index := range all {
			all[index], _ = tree.Rect(gameID(index + 1))
		}
		return all
	}

	tree.LayOut(screen, measurer{callCounts: callCounts})

	want := map[sizeCall]int{{"ratio alone", "DefaultSize"}: 1}
	for _, name := range []string{"inner first", "inner second", "column first", "column second", "stretched", "centred"} {
		for _, call := range []string{"DefaultSize", "MinimumSize", "HeightForWidth"} {
			want[sizeCall{name, call}] = 1
		}
	}
	for _, name := range []string{"inner first", "inner second", "column first"} {
		want[sizeCall{name, "Baseline"}] = 1
	}
	if !maps.Equal(callCounts, want) {
		t.Errorf("the calls were %v, want %v", callCounts, want)
	}
	firstRects := readRects()

	clear(callCounts)
	tree.LayOut(screen, measurer{callCounts: callCounts})

	if !maps.Equal(callCounts, want) {
		t.Errorf("laid out again the calls were %v, want %v", callCounts, want)
	}
	if secondRects := readRects(); secondRects != firstRects {
		t.Errorf("laid out again the rectangles are %v, want %v", secondRects, firstRects)
	}
}
