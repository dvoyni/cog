package ui_test

import (
	"fmt"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

// benchmarkElementCounts are about how many elements BenchmarkUpdateAndFrame declares: a HUD's, a
// busy screen's and a very long list's.
var benchmarkElementCounts = [...]int{50, 400, 4000}

// The IDs of what declareBenchmarkScreen declares.
const (
	benchmarkListID gameID = iota + 1
	benchmarkFieldID
)

// benchmarkFieldText is the text of declareBenchmarkScreen's field.
const benchmarkFieldText = "what was typed"

// declareBenchmarkScreen declares a text field over a list of about elementCount elements, its rows a
// panel, a label and a price at its far end, which is scrolled by a scrollbar and by a drag.
func declareBenchmarkScreen(tree tree, elementCount int) {
	list := tree.Vertical().ID(benchmarkListID).Top(30).Width(200).MaxHeight(200).GapY(2).ChildrenAlignmentX(ui.AlignStretch).
		ScrollY().DragScroll().ScrollbarY(declarePanel(tree, blue, 5, 0), declarePanel(tree, red, 0, 0))
	for range elementCount / 5 {
		list.Children(tree.Horizontal(
			declarePanel(tree, green, 16, 16),
			tree.Label(ui.TextParams{Text: "an item"}),
			tree.Spacer(),
			tree.Label(ui.TextParams{Text: "120"}),
		).Padding(2).GapX(4).ChildrenAlignmentY(ui.AlignCenter))
	}
	tree.Add(0, tree.TextField(benchmarkFieldID, ui.TextParams{Text: benchmarkFieldText}).Width(100), list)
}

// benchmarkPlays are what the player does in each update BenchmarkUpdateAndFrame steps.
var benchmarkPlays = [...]struct {
	name string
	// play queues what is done in the update with a number, counted from 0.
	play func(h *uitest.Harness[gameID], window platform.Window, updateNumber int)
	// hasHappened is whether what is done has been, as the interactions of every second update at least
	// tell.
	hasHappened func(interactions interactions) bool
}{
	{
		"left alone",
		func(*uitest.Harness[gameID], platform.Window, int) {},
		func(interactions interactions) bool {
			_, isDeclared := interactions.Rect(benchmarkListID)
			return isDeclared
		},
	},
	// It is dragged up and then back, and each press stops the coast of the drag before.
	{
		"dragging content",
		func(h *uitest.Harness[gameID], window platform.Window, updateNumber int) {
			startY := float32(150 - updateNumber%2*50)
			pressAt(h, window, 50, startY)
			h.KeyboardMouse().MovePointer(window, platform.Point{X: 50, Y: 250 - startY})
			h.KeyboardMouse().ReleaseKey(window, input.KeyMouseLeft)
		},
		func(interactions interactions) bool {
			position, _, _ := interactions.ScrollPosition(benchmarkListID)
			return position != m.Vec2{}
		},
	},
	{
		"editing a field",
		func(h *uitest.Harness[gameID], window platform.Window, updateNumber int) {
			if updateNumber == 0 {
				clickAt(h, window, 50, 10)
			}
			for _, key := range [...]input.Key{input.KeyEnd, input.KeyLeft} {
				h.KeyboardMouse().PressKey(window, key)
				h.KeyboardMouse().ReleaseKey(window, key)
			}
		},
		func(interactions interactions) bool {
			from, to, isEdited := interactions.Selection(benchmarkFieldID)
			return isEdited && from == to && to == len(benchmarkFieldText)-1
		},
	},
}

// BenchmarkUpdateAndFrame benchmarks an update and a frame, on gfx's recording adapter recording
// nothing, of a screen at each of benchmarkElementCounts, each of benchmarkPlays going on.
func BenchmarkUpdateAndFrame(b *testing.B) {
	for _, benchmarkPlay := range benchmarkPlays {
		for _, elementCount := range benchmarkElementCounts {
			b.Run(fmt.Sprintf("%s/elements=%d", benchmarkPlay.name, elementCount), func(b *testing.B) {
				h := uitest.NewHarness[gameID](b)
				h.RecordNothing()
				happenedCount := 0
				h.Spawn(nil, nil, nil,
					makeDeclaringPlugin(func(tree tree) { declareBenchmarkScreen(tree, elementCount) }),
					makeReadingPlugin(func(interactions interactions) {
						if benchmarkPlay.hasHappened(interactions) {
							happenedCount++
						}
					}),
				)
				window := h.OpenWindow(windowSize)
				h.Step()
				updateNumber := 0
				update := func() {
					benchmarkPlay.play(h, window, updateNumber)
					updateNumber++
					h.Step()
				}
				for range gateWarmStepCount {
					update()
				}
				happenedCount = 0
				b.ReportAllocs()
				for b.Loop() {
					update()
				}
				b.ReportMetric(float64(b.Elapsed().Nanoseconds())/float64(b.N*elementCount), "ns/element")
				if happenedCount < b.N/2 {
					b.Fatalf("what is benchmarked happened in %d updates of %d", happenedCount, b.N)
				}
			})
		}
	}
}
