package ui_test

import (
	"fmt"
	"math"
	"reflect"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/canvas/font"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

// sentence is a text of several words, which wraps.
const sentence = "The quick brown fox jumps over the lazy dog, and over it again."

// rightToLeftMark makes the paragraph it starts read right to left. It draws nothing,
// and needs no font to have it.
const rightToLeftMark = "‏"

func TestALabelIsAsLargeAsItsTextAndDrawsItCentredDownItsContentBox(t *testing.T) {
	layout := layOutTexts(t, canvas.Text{String: "Potion", Size: 20})[0]
	size := roundUpSize(layout.Size())
	h := newHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(0,
			tree.Label(ui.TextParams{Text: "Potion", Size: 20}).ID(1).Padding(1, 2, 3, 4),
			tree.Overlay().Visual(ui.Text(ui.TextParams{Text: "Potion", Size: 20})).Left(100).Padding(10, 0, 20, 0).Height(130),
		)
	})

	h.Step()

	expectRect(t, h, 1, m.Rect{Width: size.X + 6, Height: size.Y + 4})
	texts := expectTexts(t, h, 2)
	for index, want := range []m.Vec2{{X: 4, Y: 1 + size.Y/2}, {X: 100, Y: 10 + 100/2}} {
		block := findBlock(texts[index], layout)
		if !isNear(block.X, want.X) || !isNear(block.Y+block.Height/2, want.Y) {
			t.Errorf("label %d drew its block at %+v, want its left middle at %+v", index, block, want)
		}
	}
}

// v1's TestTextWithoutAFontPathDrawsWithTheBuiltInFont and TestTextWithoutASizeDrawsNothing,
// whose size of none v2 decided is canvas's default.
func TestNoFontAndNoSizeAreCanvassDefaultsAndASizeBelowZeroIsNothing(t *testing.T) {
	size := roundUpSize(layOutTexts(t, canvas.Text{String: "Label", Size: 30})[0].Size())
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, &canvas.Config{TextSize: 30}, nil)
	h.OpenWindow(windowSize)
	h.Declare(func(tree tree) {
		tree.Add(0,
			tree.Label(ui.TextParams{Text: "Label"}).ID(1),
			tree.Label(ui.TextParams{Text: "Label", Size: -1}).ID(2),
			tree.Horizontal(tree.Label(ui.TextParams{Text: "Label", Size: -1, WordWrapping: true}).ID(3)).
				ChildrenAlignmentY(ui.AlignBaseline),
		)
	})

	h.Step()

	expectRect(t, h, 1, m.Rect{Width: size.X, Height: size.Y})
	expectRect(t, h, 2, m.Rect{})
	expectRect(t, h, 3, m.Rect{})
	if texts := expectTexts(t, h, 1); texts[0].Font != (canvas.FontSet{}) || texts[0].Size != 0 {
		t.Errorf("drew %+v, want it in canvas's default set and size", texts[0])
	}
}

func TestAllOfCanvassTextReachesIt(t *testing.T) {
	var set canvas.FontSet
	h := newHarness(t, testPlugin{name: "making a set", init: func(configurator *kernel.Configurator) {
		joinReacting(configurator, configurator.RegisterTask2(func(_ *kernel.Kernel, _ kernel.NoArg, fonts kernel.Write[canvas.FontLibrary], files kernel.Read[platform.FS]) kernel.NoResult {
			if set == (canvas.FontSet{}) {
				set = canvas.ElevateFontLibrary(fonts, files).MakeFontSet(font.SetDescriptor{})
			}
			return kernel.NoResult{}
		}), kernel.NoArg{})
	}})
	// No font of the set has the ideograph, and no icon is registered.
	h.Harness.ExpectReport(canvas.ReportKindCharacterMissing)
	h.Harness.ExpectReport(canvas.ReportKindIconNotRegistered)
	spans := []canvas.Span{{Text: "fire", Tint: red}, {Text: "今", Language: "ja"}, {Icon: "button-a"}}
	h.Declare(func(tree tree) {
		tree.Add(0,
			tree.Label(ui.TextParams{
				Text: `\c:#f00{red}`, Markup: true, Font: set, Size: 24, Language: "ja", Color: green,
				Alignment: canvas.TextAlignEnd, LineHeight: 1.5, Tracking: 0.1, Filter: canvas.FilterNearest,
			}),
			tree.Label(ui.TextParams{Text: "unread", Spans: spans}).Top(100),
		)
	})

	h.Step()

	texts := expectTexts(t, h, 2)
	marked := texts[0]
	want := canvas.Text{
		// Markup is drawn as the spans it is read as.
		String: `\c:#f00{red}`, Markup: true, Spans: []canvas.Span{{Text: "red", Tint: red}},
		Font: set, Size: 24, Language: "ja", Tint: green,
		Align: canvas.TextAlignEnd, LineHeight: 1.5, Tracking: 0.1, Filter: canvas.FilterNearest,
		Transform: marked.Transform, Pivot: marked.Pivot,
	}
	if !reflect.DeepEqual(marked, want) {
		t.Errorf("drew %+v, want %+v", marked, want)
	}
	if !reflect.DeepEqual(texts[1].Spans, spans) {
		t.Errorf("drew the spans %+v, want %+v", texts[1].Spans, spans)
	}
}

// Text lies in a content box 200 wide from 100, or one 10 wide, narrower than it.
func TestTextIsAlignedByItsParagraphsDirection(t *testing.T) {
	const start, end = canvas.TextAlignStart, canvas.TextAlignEnd
	cases := []struct {
		name      string
		text      string
		alignment canvas.TextAlign
		width     float32
		// lines are, of each line, the side or middle its place is of, 0 for its left
		// and 1 for its right, and that place.
		lines [][2]float32
	}{
		{"left to right, from its start", "Potion", start, 200, [][2]float32{{0, 100}}},
		{"to its end", "Potion", end, 200, [][2]float32{{1, 300}}},
		{"centred", "Potion", canvas.TextAlignCenter, 200, [][2]float32{{0.5, 200}}},
		{"right to left, from its start", rightToLeftMark + "Potion", start, 200, [][2]float32{{1, 300}}},
		{"to its end", rightToLeftMark + "Potion", end, 200, [][2]float32{{0, 100}}},
		{"one paragraph each way", "Potion\n" + rightToLeftMark + "Elixirs", start, 200, [][2]float32{{0, 100}, {1, 300}}},
		{"to their ends", "Potion\n" + rightToLeftMark + "Elixirs", end, 200, [][2]float32{{1, 300}, {0, 100}}},
		{"centred", "Potion\n" + rightToLeftMark + "Elixirs", canvas.TextAlignCenter, 200, [][2]float32{{0.5, 200}, {0.5, 200}}},
		{"wider than its box, from its start", "Potion", start, 10, [][2]float32{{0, 100}}},
		{"to its end", "Potion", end, 10, [][2]float32{{1, 110}}},
		{"centred", "Potion", canvas.TextAlignCenter, 10, [][2]float32{{0.5, 105}}},
		{"right to left, from its start", rightToLeftMark + "Potion", start, 10, [][2]float32{{1, 110}}},
		{"to its end", rightToLeftMark + "Potion", end, 10, [][2]float32{{0, 100}}},
		{"two lines, from their start", "Potion\nElixirs", start, 10, [][2]float32{{0, 100}, {0, 100}}},
		{"right to left", rightToLeftMark + "Potion\n" + rightToLeftMark + "Elixirs", start, 10, [][2]float32{{1, 110}, {1, 110}}},
		// With no room to align them apart, they lie as the first does.
		{"one paragraph each way, to the first's end", "Ale\n" + rightToLeftMark + "Elixirs", end, 10, [][2]float32{{1, 110}, {1, 110}}},
	}
	for _, isWrapping := range []bool{false, true} {
		for _, test := range cases {
			if isWrapping && test.width < 200 {
				// It breaks within its words instead.
				continue
			}
			t.Run(fmt.Sprintf("wrapping %v, %v wide, %s", isWrapping, test.width, test.name), func(t *testing.T) {
				h := newHarness(t)
				h.Declare(func(tree tree) {
					tree.Add(0, tree.Label(ui.TextParams{Text: test.text, Alignment: test.alignment, WordWrapping: isWrapping}).
						Left(100).Width(test.width))
				})

				h.Step()

				text := expectTexts(t, h, 1)[0]
				lines := findLines(text, layOutTexts(t, text)[0])
				if len(lines) != len(test.lines) {
					t.Fatalf("drew the lines %+v, want %d", lines, len(test.lines))
				}
				for index, want := range test.lines {
					if got := lines[index].X + want[0]*lines[index].Width; !isNear(got, want[1]) {
						t.Errorf("line %d lies at %+v, want the point %v across it at %v", index, lines[index], want[0], want[1])
					}
				}
			})
		}
	}
}

func TestALabelWrapsAtItsCapAndGrowsWhatHoldsIt(t *testing.T) {
	layouts := layOutTexts(t, canvas.Text{String: sentence, WrapWidth: 120}, canvas.Text{String: "Sword"})
	height := roundUpAt(1, layouts[0].Size().Y)
	lineHeight := roundUpAt(1, layouts[1].Size().Y)
	if layouts[0].LineCount() < 3 {
		t.Fatalf("the sentence takes %d lines, want several", layouts[0].LineCount())
	}
	h := newHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(0, tree.Vertical(
			tree.Label(ui.TextParams{Text: sentence, WordWrapping: true}).ID(2).MaxWidth(120),
			tree.Label(ui.TextParams{Text: "Sword", WordWrapping: true}).ID(3),
		).ID(1))
		// A maximum around it does as well.
		tree.Add(0, tree.Vertical(tree.Label(ui.TextParams{Text: sentence, WordWrapping: true}).ID(5)).ID(4).MaxWidth(128).Padding(4))
	})

	h.Step()

	expectRect(t, h, 2, m.Rect{Width: 120, Height: height})
	expectRect(t, h, 3, m.Rect{Y: height, Width: roundUpAt(1, layouts[1].Size().X), Height: lineHeight})
	expectRect(t, h, 1, m.Rect{Width: 120, Height: height + lineHeight})
	expectRect(t, h, 5, m.Rect{X: 4, Y: 4, Width: 120, Height: height})
	expectRect(t, h, 4, m.Rect{Width: 128, Height: height + 8})
}

func TestALabelsMinimumIsItsLongestWordWhereItWrapsAndItsLineWhereItDoesNot(t *testing.T) {
	layout := layOutTexts(t, canvas.Text{String: sentence})[0]
	h := newHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(0,
			tree.Horizontal(tree.Label(ui.TextParams{Text: sentence, WordWrapping: true}).ID(1)).Width(1),
			tree.Horizontal(tree.Label(ui.TextParams{Text: sentence}).ID(2)).Width(1),
			tree.Vertical(tree.Label(ui.TextParams{Text: sentence}).ID(3)).Height(1),
		)
	})

	h.Step()

	if rect, _ := h.Rect(1); rect.Width != roundUpAt(1, layout.NarrowestWidth()) {
		t.Errorf("a label that wraps was shrunk to %v, want its longest word's %v", rect.Width, layout.NarrowestWidth())
	}
	size := roundUpSize(layout.Size())
	line := m.Rect{Width: size.X, Height: size.Y}
	expectRect(t, h, 2, line)
	expectRect(t, h, 3, line)
}

// Drawn at its box's width, which is up to a thousandth of a pixel under the one its
// height was asked for, a label could take a line more than it was given room for, and
// every label would be laid out twice.
func TestAWrappingLabelDrawsTheLayoutItWasMeasuredWith(t *testing.T) {
	const widthCount = 400
	for _, pixelsPerUnit := range []float32{1, 1.25, 1.5, 2} {
		t.Run(fmt.Sprintf("%v pixels to a unit", pixelsPerUnit), func(t *testing.T) {
			h := newHarness(t)
			h.Declare(func(tree tree) {
				tree.SetCamera(makeCameraAt(pixelsPerUnit))
				for index := range gameID(widthCount) {
					tree.Add(0, tree.Label(ui.TextParams{Text: sentence, WordWrapping: true}).ID(index).Width(60+1.3*float32(index)))
				}
			})

			h.Step()

			texts := expectTexts(t, h, widthCount)
			widths := map[float32]struct{}{}
			for _, text := range texts {
				widths[text.WrapWidth] = struct{}{}
			}
			madeWidths := map[float32]int{}
			for _, made := range lastFrame(t, h).MadeLayouts {
				madeWidths[made.WrapWidth]++
			}
			// The one not wrapped is the default size's.
			if len(madeWidths) != len(widths)+1 || madeWidths[0] != 1 {
				t.Errorf("%d layouts were made for %d widths drawn at and the default size", len(madeWidths), len(widths))
			}
			for index, layout := range layOutTexts(t, texts...) {
				rect, _ := h.Rect(gameID(index))
				if want := roundUpAt(pixelsPerUnit, layout.Size().Y); rect.Height != want {
					t.Errorf("a label %v wide is %v tall and draws %d lines, %v tall", rect.Width, rect.Height, layout.LineCount(), want)
				}
			}
		})
	}
}

// Sized by its own text, a label never wraps, and shrunk as far as it goes, no word of it
// is split.
func TestNoWidthALabelAsksForBreaksItsText(t *testing.T) {
	const textCount = len(sentence) - 1
	for _, pixelsPerUnit := range []float32{1, 1.25, 1.5, 2} {
		t.Run(fmt.Sprintf("%v pixels to a unit", pixelsPerUnit), func(t *testing.T) {
			h := newHarness(t)
			h.Declare(func(tree tree) {
				tree.SetCamera(makeCameraAt(pixelsPerUnit))
				for length := range textCount {
					size := 8 + 0.37*float32(length)
					// One as wide as it asks to be, and one shrunk as far as it goes.
					tree.Add(0,
						tree.Label(ui.TextParams{Text: sentence[:length+1] + ".", Size: size, WordWrapping: true}).ShrinkX(0),
						tree.Horizontal(tree.Label(ui.TextParams{Text: "Constantinople", Size: size, WordWrapping: true})).Width(1),
					)
				}
			})

			h.Step()

			texts := expectTexts(t, h, 2*textCount)
			for index, layout := range layOutTexts(t, texts...) {
				if layout.LineCount() != 1 {
					t.Errorf("%q of size %v was drawn on %d lines, want one", texts[index].String, texts[index].Size, layout.LineCount())
				}
			}
		})
	}
}

func TestALabelOfNoTextIsALineTallAndDrawsNothing(t *testing.T) {
	size := roundUpSize(layOutTexts(t, canvas.Text{String: "Label"})[0].Size())
	h := newHarness(t)
	h.Declare(func(tree tree) { tree.Add(0, tree.Label(ui.TextParams{}).ID(1)) })

	h.Step()

	expectRect(t, h, 1, m.Rect{Height: size.Y})
	expectTexts(t, h, 0)
}

func TestALabelWithNoWidthWrapsAfterEachCharacter(t *testing.T) {
	layout := layOutTexts(t, canvas.Text{String: "Sword"})[0]
	h := newHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(0, tree.Label(ui.TextParams{Text: "Sword", WordWrapping: true}).ID(1).Width(0))
	})

	h.Step()

	expectRect(t, h, 1, m.Rect{Height: roundUpAt(1, 5*layout.Size().Y)})
	expectTexts(t, h, 1)
}

func TestMeasureCountsALabelsText(t *testing.T) {
	layouts := layOutTexts(t, canvas.Text{String: sentence}, canvas.Text{String: sentence, WrapWidth: 120})
	var line, wrapped m.Vec2
	h := newHarness(t)
	h.Declare(func(tree tree) {
		line = tree.Measure(tree.Label(ui.TextParams{Text: sentence}).Padding(2), m.Vec2{X: 1000, Y: 1000})
		wrapped = tree.Measure(tree.Label(ui.TextParams{Text: sentence, WordWrapping: true}), m.Vec2{X: 120, Y: 1000})
	})

	h.Step()

	if want := roundUpSize(layouts[0].Size()).AddS(4); line != want {
		t.Errorf("a label measures %v, want %v", line, want)
	}
	if want := (m.Vec2{X: 120, Y: roundUpAt(1, layouts[1].Size().Y)}); wrapped != want {
		t.Errorf("one that wraps measures %v, want %v", wrapped, want)
	}
}

// v1's TestProcessAlignsRowChildrenOnTheirBaselines, with labels: their first lines' sit on
// one line, whatever their sizes and heights.
func TestLabelsInARowSitOnOneBaseline(t *testing.T) {
	h := newHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(0, tree.Horizontal(
			tree.Label(ui.TextParams{Text: "Large", Size: 40}),
			tree.Label(ui.TextParams{Text: "Small", Size: 12}),
			tree.Label(ui.TextParams{Text: sentence, WordWrapping: true}).Width(120),
			tree.Label(ui.TextParams{Text: "Padded"}).Padding(9, 0, 3, 0).Height(60),
		).ChildrenAlignmentY(ui.AlignBaseline))
	})

	h.Step()

	texts := expectTexts(t, h, 4)
	var baselines []float32
	for index, layout := range layOutTexts(t, texts...) {
		baselines = append(baselines, findBlock(texts[index], layout).Y+layout.Baseline())
	}
	for _, baseline := range baselines {
		// Each is rounded to a whole pixel.
		if math.Abs(float64(baseline-baselines[0])) > 1 {
			t.Errorf("the labels' baselines lie at %v, want one line", baselines)
		}
	}
}

// A state changes no size, so the text it draws is placed and wrapped in the box its own
// params gave: larger than it, or fewer lines.
func TestALabelIsDrawnWithTheParamsOfItsStateInTheBoxOfItsOwn(t *testing.T) {
	wrapped := ui.TextParams{Text: sentence, WordWrapping: true}
	declareRows := func(tree tree) {
		declare := func(id gameID) element {
			return tree.Horizontal(
				tree.Label(ui.TextParams{Text: "Potion"}).ID(id).
					StateParams(ui.VisualStateFlagHovered, ui.TextParams{Text: "Potion, hovered", Size: 24, Color: red}),
				tree.Label(wrapped).ID(id+1).MaxWidth(120).
					StateParams(ui.VisualStateFlagHovered, ui.TextParams{Text: sentence, Size: 12, WordWrapping: true, Alignment: canvas.TextAlignEnd}),
			)
		}
		tree.Add(0, tree.Vertical(declare(1).State(ui.VisualStateFlagHovered, 0), declare(3)))
	}
	h := newHarness(t)
	h.Declare(declareRows)

	h.Step()

	for id := range gameID(2) {
		hovered, _ := h.Rect(1 + id)
		idle, _ := h.Rect(3 + id)
		if hovered.Size() != idle.Size() {
			t.Errorf("label %d is %v in its state and %v in none", id, hovered.Size(), idle.Size())
		}
	}
	texts := expectTexts(t, h, 4)
	layouts := layOutTexts(t, texts...)
	if line := findLines(texts[0], layouts[0]); texts[0].Tint != red || len(line) != 1 || !isNear(line[0].X, 0) || line[0].Width < 100 {
		t.Errorf("the hovered label drew %+v on the lines %+v, want its state's params on one line from its start", texts[0], line)
	}
	if texts[1].Size != 12 || texts[1].WrapWidth != texts[3].WrapWidth || layouts[1].LineCount() >= layouts[3].LineCount() {
		t.Errorf("the hovered label that wraps drew %+v, want smaller text wrapped at the same width, %v", texts[1], texts[3].WrapWidth)
	}
	wrappedRect, _ := h.Rect(2)
	block := findBlock(texts[1], layouts[1])
	if !isNear(block.Y+block.Height/2, wrappedRect.Y+wrappedRect.Height/2) {
		t.Errorf("it lies at %+v, want it centred down %+v", block, wrappedRect)
	}
}

// measuringVisual is a game's own visual that shows text at half its own size, measured
// as it is drawn too.
type measuringVisual struct{}

func (measuringVisual) DefaultSize(measurer ui.Measurer, text string) m.Vec2 {
	return measurer.LayOutText(canvas.Text{String: text}).Size()
}

func (measuringVisual) Draw(list canvas.CommandList, element ui.DrawnElement, text string) {
	size := element.Measurer.LayOutText(canvas.Text{String: text}).Size()
	list.DrawShape(canvas.Shape{Rect: m.Rect{X: element.ContentBox.X, Y: element.ContentBox.Y, Width: size.X / 2, Height: size.Y / 2}})
}

var _ ui.Visual[string] = measuringVisual{}

func TestAGamesOwnVisualMeasuresTextAsItIsLaidOutAndDrawn(t *testing.T) {
	size := layOutTexts(t, canvas.Text{String: "Potion"})[0].Size()
	h := newHarness(t)
	h.Declare(func(tree tree) { tree.Add(0, tree.Visual(measuringVisual{}, "Potion").ID(1)) })

	h.Step()

	rounded := roundUpSize(size)
	expectRect(t, h, 1, m.Rect{Width: rounded.X, Height: rounded.Y})
	shapes := shapesOf(lastFrame(t, h).Cameras[1])
	if len(shapes) != 1 || shapes[0].Rect != (m.Rect{Width: size.X / 2, Height: size.Y / 2}) {
		t.Errorf("drew %+v, want half the text's size", shapes)
	}
}

// layOutTexts answers texts laid out in canvas's font library, by a harness of its own.
func layOutTexts(t testing.TB, texts ...canvas.Text) []canvas.TextLayout {
	t.Helper()
	var layouts []canvas.TextLayout
	h := newHarness(t, testPlugin{name: "measuring", init: func(configurator *kernel.Configurator) {
		joinReacting(configurator, configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, fonts kernel.Read[canvas.FontLibrary]) kernel.NoResult {
			for _, text := range texts {
				layouts = append(layouts, fonts.Get().Layout(text))
			}
			return kernel.NoResult{}
		}), kernel.NoArg{})
	}})
	h.Step()
	return layouts
}

// expectTexts answers the runs of text the last frame drew, in the order they were drawn,
// and fails t unless there are count.
func expectTexts(t testing.TB, h *uitest.Harness[gameID], count int) []canvas.Text {
	t.Helper()
	texts := textsOf(lastFrame(t, h))
	if len(texts) != count {
		t.Fatalf("drew %d runs of text, want %d", len(texts), count)
	}
	return texts
}

// textsOf answers the runs of text frame drew, in the order they were drawn.
func textsOf(frame canvas.Inspection) []canvas.Text {
	var texts []canvas.Text
	for _, camera := range frame.Cameras {
		for _, batch := range camera.Batches {
			for _, entry := range batch.Entries {
				if entry.Kind == canvas.EntryKindText {
					texts = append(texts, entry.Text)
				}
			}
		}
	}
	return texts
}

// findBlock answers the rectangle of layout's box, of text as it was drawn.
func findBlock(text canvas.Text, layout canvas.TextLayout) m.Rect {
	size := layout.Size()
	origin := text.Transform.TransformPoint(m.Vec2{})
	return m.Rect{
		X:      origin.X - (text.Pivot.Fraction.X+0.5)*size.X,
		Y:      origin.Y - (text.Pivot.Fraction.Y+0.5)*size.Y,
		Width:  size.X,
		Height: size.Y,
	}
}

// findLines answers the rectangle of each line of layout's, of text as it was drawn.
func findLines(text canvas.Text, layout canvas.TextLayout) []m.Rect {
	block := findBlock(text, layout)
	lines := layout.SelectionRects(0, layout.ClusterCount(), nil)
	for index := range lines {
		lines[index] = lines[index].Translate(m.Vec2{X: block.X, Y: block.Y})
	}
	return lines
}

// roundUpAt answers length, in units, rounded up to whole pixels, pixelsPerUnit of them to
// a unit, as layout rounds what a visual answers.
func roundUpAt(pixelsPerUnit, length float32) float32 {
	pixels := math.Ceil(float64(length*pixelsPerUnit) - 0.001)
	return float32(pixels / float64(pixelsPerUnit))
}

// roundUpSize answers size rounded up to whole units, a pixel each.
func roundUpSize(size m.Vec2) m.Vec2 {
	return m.Vec2{X: roundUpAt(1, size.X), Y: roundUpAt(1, size.Y)}
}

// makeCameraAt answers a camera of layer 0 that shows pixelsPerUnit pixels to a unit from
// the window's top left.
func makeCameraAt(pixelsPerUnit float32) canvas.Camera {
	return canvas.Camera{Pivot: m.Vec2{X: -0.5, Y: -0.5}, Zoom: pixelsPerUnit, Layers: canvas.MakeLayer(0)}
}

// isNear answers whether two places are the same but for what rounding leaves.
func isNear(left, right float32) bool { return math.Abs(float64(left-right)) <= 0.01 }
