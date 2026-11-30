package ui_test

import (
	"fmt"
	"testing"

	"github.com/dvoyni/cog/libs/ui"
)

// benchmarkElementCounts are about how many elements the benchmarks of growing
// screens declare: a HUD's, a busy screen's and a very long list's.
var benchmarkElementCounts = [...]int{50, 400, 4000}

// benchmarkScreens are the screens declared and laid out at each of
// benchmarkElementCounts.
var benchmarkScreens = [...]struct {
	name    string
	declare func(tree *tree, elementCount int) element
}{
	{"list", declareBenchmarkList},
	{"wrapped text", declareBenchmarkText},
	{"grid", declareBenchmarkGrid},
	{"shrinking line", declareBenchmarkShrinkingLine},
	{"scrolled list", declareBenchmarkScrolledList},
}

// declareBenchmarkList declares a list of rows of about elementCount elements,
// each an image, a label and a price at the row's far end.
func declareBenchmarkList(tree *tree, elementCount int) element {
	list := tree.Vertical().MaxWidth(300).Padding(8).GapY(2).ChildrenAlignmentX(ui.AlignStretch)
	for range elementCount / 5 {
		list.Children(tree.Horizontal(
			tree.Visual(pictureVisual{}, pictureParams{width: 16, height: 16}).PreserveAspectRatio(),
			tree.Visual(textVisual{}, textParams{text: "an item"}),
			tree.Spacer(),
			tree.Visual(textVisual{}, textParams{text: "120"}),
		).Padding(2).GapX(4).ChildrenAlignmentY(ui.AlignCenter))
	}
	return list
}

// declareBenchmarkText declares a list of about elementCount elements, half of
// them texts that wrap in it.
func declareBenchmarkText(tree *tree, elementCount int) element {
	list := tree.Vertical().MaxWidth(300).Padding(8).GapY(2).ChildrenAlignmentX(ui.AlignStretch)
	for range elementCount / 2 {
		list.Children(tree.Horizontal(
			tree.Visual(textVisual{}, textParams{text: "text long enough to wrap in its list", wraps: true}),
		).Padding(2))
	}
	return list
}

// declareBenchmarkGrid declares a grid of about elementCount elements of
// differing sizes, in columns narrower than they ask for.
func declareBenchmarkGrid(tree *tree, elementCount int) element {
	grid := tree.Grid().Columns(20).Width(400).GapX(2).GapY(2)
	for cell := range elementCount {
		grid.Children(tree.NewElement().Width(float32(10 + cell%23)).Height(float32(10 + cell%7)))
	}
	return grid
}

// declareBenchmarkShrinkingLine declares a horizontal too narrow for its
// elementCount children, each of a width of its own, so that they come down to
// each other's one width at a time.
func declareBenchmarkShrinkingLine(tree *tree, elementCount int) element {
	row := tree.Horizontal().Width(100)
	for child := range elementCount {
		row.Children(tree.NewElement().Width(float32(10 + child)))
	}
	return row
}

// declareBenchmarkScrolledList declares what declareBenchmarkList does, in a scroll area that
// shows the start of it.
func declareBenchmarkScrolledList(tree *tree, elementCount int) element {
	return declareBenchmarkList(tree, elementCount).ID(0).ScrollY().MaxHeight(200)
}

// BenchmarkDeclare benchmarks declaring each of benchmarkScreens anew, in a tree
// that has grown, and reports the time an element.
func BenchmarkDeclare(b *testing.B) {
	forEachBenchmarkScreen(b, func(b *testing.B, tree *tree, declare func()) {
		for b.Loop() {
			declare()
		}
	})
}

// BenchmarkLayOut benchmarks laying out each of benchmarkScreens, declared
// beforehand, and reports the time an element.
func BenchmarkLayOut(b *testing.B) {
	forEachBenchmarkScreen(b, func(b *testing.B, tree *tree, _ func()) {
		for b.Loop() {
			tree.LayOut(screen, measurer{})
		}
	})
}

// forEachBenchmarkScreen runs measure in a benchmark for each of
// benchmarkScreens at each count of elements, with the tree it is declared in,
// grown and laid out once, and what declares it anew.
func forEachBenchmarkScreen(b *testing.B, measure func(b *testing.B, tree *tree, declare func())) {
	for _, benchmarkScreen := range benchmarkScreens {
		for _, elementCount := range benchmarkElementCounts {
			b.Run(fmt.Sprintf("%s/elements=%d", benchmarkScreen.name, elementCount), func(b *testing.B) {
				tree := newTree()
				declare := func() {
					tree.Reset()
					tree.Add(0, benchmarkScreen.declare(tree, elementCount))
				}
				declare()
				tree.LayOut(screen, measurer{})
				b.ReportAllocs()
				measure(b, tree, declare)
				b.ReportMetric(float64(b.Elapsed().Nanoseconds())/float64(b.N*elementCount), "ns/element")
			})
		}
	}
}

// BenchmarkApplyInput benchmarks clicking what lies at the bottom of a grid that covers
// the screen, the pointer staying over it, each of its cells having an ID, and settling
// what a press makes of the next layout.
func BenchmarkApplyInput(b *testing.B) {
	for _, elementCount := range benchmarkElementCounts {
		b.Run(fmt.Sprintf("elements=%d", elementCount), func(b *testing.B) {
			tree := newTree()
			grid := tree.Grid(declareBoxes(tree, elementCount, 1, 1)...).Columns(20).Fill()
			tree.Add(0, grid)
			trees := placedTrees{placeTree(tree)}
			events := []ui.InputEvent[windowID]{
				{Kind: ui.InputEventPointerEnter, Window: mainWindow},
				{Kind: ui.InputEventPress, Window: mainWindow},
				{Kind: ui.InputEventRelease, Window: mainWindow},
				{Kind: ui.InputEventPress, Window: mainWindow},
			}
			var state ui.Interface[gameID, windowID, measurer, drawer, material]
			var interactions []interaction
			var cursorShapes []ui.WindowCursorShape[windowID]
			b.ReportAllocs()
			for b.Loop() {
				interactions = state.ApplyInput(trees, ui.Input[windowID]{Events: events}, measurer{}, interactions[:0])
				cursorShapes = state.SettleVisualStates(trees, cursorShapes[:0])
			}
		})
	}
}

// nestedWrapDepth is how deep BenchmarkLayOutNestedWrapping nests verticals, and
// nestedWrapChildCount how many texts each holds beside the next.
const (
	nestedWrapDepth      = 8
	nestedWrapChildCount = 50
)

// BenchmarkLayOutNestedWrapping benchmarks laying out wrapping verticals of a
// set height, one inside another, each of which goes by the heights of what is
// inside it with nothing wrapped.
func BenchmarkLayOutNestedWrapping(b *testing.B) {
	tree := newTree()
	nested := tree.NewElement().Width(10).Height(10)
	for depth := range nestedWrapDepth {
		column := tree.Vertical(nested).Wrap().Height(float32(100 + 10*depth))
		for range nestedWrapChildCount {
			column.Children(tree.Visual(textVisual{}, textParams{text: "a tag", wraps: true}))
		}
		nested = column
	}
	tree.Add(0, nested)
	tree.LayOut(screen, measurer{})
	b.ReportAllocs()
	for b.Loop() {
		tree.LayOut(screen, measurer{})
	}
}
