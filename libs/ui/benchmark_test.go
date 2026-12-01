package ui_test

import (
	"fmt"
	"slices"
	"testing"
	"time"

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
	{"scrollbars", declareBenchmarkScrollbars},
	{"text fields", declareBenchmarkFields},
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

// declareBenchmarkScrollbars declares a list of scroll areas of about elementCount elements, each
// area with what it scrolls and the track and the thumb of a scrollbar.
func declareBenchmarkScrollbars(tree *tree, elementCount int) element {
	list := tree.Vertical()
	for area := range gameID(elementCount / 4) {
		list.Children(tree.Overlay(tree.NewElement().Width(50).Height(40)).ID(area).ScrollY().Height(20).
			ScrollbarY(tree.NewElement().Width(5), tree.NewElement()))
	}
	return list
}

// benchmarkFieldText is the text of each field of declareBenchmarkFields.
const benchmarkFieldText = "what was typed"

// declareBenchmarkFields declares a form of about elementCount elements, each row a label and a text
// field with an ID.
func declareBenchmarkFields(tree *tree, elementCount int) element {
	form := tree.Vertical()
	for row := range gameID(elementCount / 3) {
		form.Children(tree.Horizontal(
			tree.Visual(textVisual{}, textParams{text: "name"}).Width(50),
			declareField(tree, row, benchmarkFieldText),
		))
	}
	return form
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

// benchmarkInputs are what BenchmarkApplyInput applies to a screen of each of benchmarkElementCounts.
var benchmarkInputs = [...]struct {
	name    string
	declare func(tree *tree, elementCount int) element
	// plays are what the player does in an update, taking turns.
	plays []func(player *player)
	// hasHappened is whether the first of plays did what is benchmarked, as tree and state are after it
	// and its interactions tell.
	hasHappened func(tree *tree, state *interfaceState, interactions []interaction) bool
}{
	// What is clicked lies at the bottom of a grid that covers the screen.
	{
		"clicking",
		func(tree *tree, elementCount int) element {
			return tree.Grid(declareBoxes(tree, elementCount, 1, 1)...).Columns(20).Fill()
		},
		[]func(player *player){func(player *player) {
			player.click(ui.ButtonLeft, 0, 0)
			player.press(ui.ButtonLeft, 0, 0)
		}},
		func(_ *tree, _ *interfaceState, interactions []interaction) bool {
			return slices.ContainsFunc(interactions, func(told interaction) bool { return told.Kind == ui.InteractionClick })
		},
	},
	// It is dragged up and then back, and each press stops the coast of the drag before.
	{
		"dragging content",
		func(tree *tree, elementCount int) element {
			return declareBenchmarkScrolledList(tree, elementCount).DragScroll()
		},
		[]func(player *player){
			func(player *player) { player.dragBy(10, 150, -50) },
			func(player *player) { player.dragBy(10, 100, 50) },
		},
		isBenchmarkScrolled,
	},
	// The tree stays as it was laid out, with the thumb at the top, from which each drag starts.
	{
		"dragging a thumb",
		func(tree *tree, elementCount int) element {
			return declareBenchmarkScrolledList(tree, elementCount).Width(300).
				ScrollbarY(tree.NewElement().Width(10), tree.NewElement())
		},
		[]func(player *player){
			func(player *player) { player.dragBy(295, 5, 20) },
			func(player *player) { player.dragBy(295, 5, -20) },
		},
		isBenchmarkScrolled,
	},
	// It is clicked in two places by turns, so that no click is a double one, which would select a word.
	// Nothing is selected, as the boxes of that go with the next layout alone.
	{
		"editing a field",
		declareBenchmarkFields,
		[]func(player *player){
			func(player *player) {
				player.click(ui.ButtonLeft, 60, 5)
				player.tapKeys(keyEnd, keyLeft)
			},
			func(player *player) {
				player.click(ui.ButtonLeft, 100, 5)
				player.tapKeys(keyEnd, keyLeft)
			},
		},
		func(_ *tree, state *interfaceState, _ []interaction) bool {
			from, to, isEdited := state.Selection(0)
			return isEdited && from == to && to == len(benchmarkFieldText)-1
		},
	},
}

// isBenchmarkScrolled is whether state has the scroll area of tree with ID 0 away from its start, as
// it lays the tree out to see.
func isBenchmarkScrolled(tree *tree, state *interfaceState, _ []interaction) bool {
	var positions scrollPositions
	state.ReadScrollPositions(&positions)
	tree.SetScrollPositions(&positions)
	tree.LayOut(screen, measurer{})
	position, _, _ := tree.ScrollPosition(0)
	return position.Y != 0
}

// BenchmarkApplyInput benchmarks applying each of benchmarkInputs to its screen, laid out beforehand,
// and settling what it makes of the next layout.
func BenchmarkApplyInput(b *testing.B) {
	for _, benchmarkInput := range benchmarkInputs {
		for _, elementCount := range benchmarkElementCounts {
			b.Run(fmt.Sprintf("%s/elements=%d", benchmarkInput.name, elementCount), func(b *testing.B) {
				tree := newTree()
				tree.Add(0, benchmarkInput.declare(tree, elementCount))
				trees := placedTrees{placeTree(tree)}
				// The events are made once, so that making them is not benchmarked.
				var inputs []ui.Input[windowID]
				for _, play := range benchmarkInput.plays {
					player := newPlayer(nil)
					play(player)
					inputs = append(inputs, ui.Input[windowID]{Events: player.events, TimePassed: time.Second / 60})
				}
				var state interfaceState
				var interactions []interaction
				var cursorShapes []ui.WindowCursorShape[windowID]
				update := func(updateNumber int) {
					interactions = state.ApplyInput(trees, inputs[updateNumber%len(inputs)], measurer{}, interactions[:0])
					cursorShapes = state.SettleVisualStates(trees, cursorShapes[:0])
					state.SettleTextFields(trees, measurer{})
				}
				// For what is kept to have grown.
				update(0)
				update(1)
				b.ReportAllocs()
				for updateNumber := 0; b.Loop(); updateNumber++ {
					update(updateNumber)
				}
				update(0)
				if !benchmarkInput.hasHappened(tree, &state, interactions) {
					b.Fatalf("what is benchmarked did not happen, with the interactions %+v", interactions)
				}
			})
		}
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
