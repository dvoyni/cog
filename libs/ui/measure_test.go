package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// expectMeasure fails t unless measured has the size want on a screen of
// available's size.
func expectMeasure(t *testing.T, tree *tree, measured element, available, want m.Vec2) {
	t.Helper()
	if got := tree.Measure(measured, available, measurer{}); got != want {
		t.Errorf("measured %+v, want %+v", got, want)
	}
}

// v1's TestMeasureResolvesResponsiveRootSize.
func TestMeasureAnswersTheSizeOfARootOnAScreenOfTheAvailableSize(t *testing.T) {
	tree := newTree()
	root := tree.Vertical(tree.NewElement().Width(50).Height(30)).
		WidthRel(0.5).MinWidth(200).MaxWidth(400).Padding(10)

	expectMeasure(t, tree, root, m.Vec2{X: 600, Y: 400}, m.Vec2{X: 300, Y: 50})
	expectMeasure(t, tree, tree.NewElement().StretchX(1).Height(500), m.Vec2{X: 70, Y: 60}, m.Vec2{X: 70, Y: 60})
}

func TestMeasureCountsImagesAndWrappedText(t *testing.T) {
	tree := newTree()
	tooltip := tree.Vertical(
		declareWrapped(tree, 2, makeWords(60)),
		declareImage(tree, 3, 40, 20),
	).ID(1).Padding(6).MaxWidth(220)
	available := screen.Size()

	expectMeasure(t, tree, tooltip, available, m.Vec2{X: 220, Y: 92})
	// Measuring neither places the element nor takes its one place.
	expectNoRect(t, tree, 1, "measured alone")
	tree.Add(0, tooltip)
	tree.LayOut(screen, measurer{})
	expectRect(t, tree, 1, m.Rect{Width: 220, Height: 92})
}

// A child is measured as a root would be, not as its parent will size it.
func TestMeasureOfAChildLeavesItsParentOut(t *testing.T) {
	tree := newTree()
	child := declareImage(tree, 2, 40, 20)
	parent := tree.Vertical(child).Width(100).ChildrenAlignmentX(ui.AlignStretch)

	expectMeasure(t, tree, child, screen.Size(), m.Vec2{X: 40, Y: 20})

	tree.Add(0, parent)
	tree.LayOut(screen, measurer{})
	expectRect(t, tree, 2, m.Rect{Width: 100, Height: 50})
}

func TestTheZeroElementMeasuresNothing(t *testing.T) {
	tree := newTree()

	expectMeasure(t, tree, element{}, screen.Size(), m.Vec2{})
}

func TestMeasureOfWhatItCannotSizePanics(t *testing.T) {
	tree := newTree()
	available := screen.Size()
	expectPanic(t, "another tree", func() { tree.Measure(newTree().NewElement(), available, measurer{}) })

	laidOut := tree.NewElement()
	tree.Add(0, laidOut)
	tree.LayOut(screen, measurer{})
	expectPanic(t, "LayOut has reached", func() { tree.Measure(laidOut, available, measurer{}) })

	tree.Reset()
	expectPanic(t, "Reset", func() { tree.Measure(laidOut, available, measurer{}) })
}

// A root's edges size it on Measure as on LayOut.
func TestMeasureSizesARootByItsEdges(t *testing.T) {
	tree := newTree()
	edgedElement := tree.NewElement().ID(1).Left(10).Right(30).Top(5).Bottom(15)
	edgedImage := declareImage(tree, 2, 40, 20).Left(100).Right(300)

	expectMeasure(t, tree, edgedElement, screen.Size(), m.Vec2{X: 760, Y: 580})
	expectMeasure(t, tree, edgedImage, screen.Size(), m.Vec2{X: 400, Y: 200})

	tree.Add(0, edgedElement, edgedImage)
	tree.LayOut(screen, measurer{})
	expectRect(t, tree, 1, m.Rect{X: 10, Y: 5, Width: 760, Height: 580})
	expectRect(t, tree, 2, m.Rect{X: 100, Width: 400, Height: 200})
}
