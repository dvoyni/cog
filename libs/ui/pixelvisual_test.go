package ui_test

import (
	"math"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// toldSizes are what a recordingVisual was told.
type toldSizes struct {
	heightForWidth, baselineWidth, baselineHeight float32
}

// recordingParams are what a recordingVisual answers with, and where it notes
// what it was told.
type recordingParams struct {
	size   m.Vec2
	ascent float32
	told   *toldSizes
}

// recordingVisual records the widths and heights it is told.
type recordingVisual struct{ notedDrawing[recordingParams] }

func (recordingVisual) DefaultSize(_ measurer, params recordingParams) m.Vec2 { return params.size }

func (recordingVisual) HeightForWidth(_ measurer, params recordingParams, width float32) float32 {
	params.told.heightForWidth = width
	return params.size.Y
}

func (recordingVisual) Baseline(_ measurer, params recordingParams, width, height float32) (float32, bool) {
	params.told.baselineWidth = width
	params.told.baselineHeight = height
	return params.ascent, true
}

// exactWidthVisual stands in for text that takes a second line in any width
// short of its own.
type exactWidthVisual struct{ notedDrawing[float32] }

func (exactWidthVisual) DefaultSize(_ measurer, width float32) m.Vec2 { return m.Vec2{X: width, Y: 20} }

func (exactWidthVisual) HeightForWidth(_ measurer, width, given float32) float32 {
	if given < width {
		return 40
	}
	return 20
}

// 7 by 7 is 10.5 pixels at 150%, so 11: for the size a visual asks for and the
// minimum it cannot be shrunk below.
func TestWhatAVisualAnswersIsScaledAndRoundedUpToWholePixels(t *testing.T) {
	tree := newTreeAt(1.5)
	tree.Add(0, declarePicture(tree, 1, 7, 7))
	tree.Add(0, tree.Overlay(
		tree.Visual(nineSliceVisual{}, nineSliceParams{
			size: m.Vec2{X: 80, Y: 60}, minimum: m.Vec2{X: 7, Y: 7},
		}).ID(2),
	).Width(2).Height(2))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 11 / 1.5, Height: 11 / 1.5})
	expectRect(t, tree, 2, m.Rect{Width: 11 / 1.5, Height: 11 / 1.5})
}

// The content box of 100 by 30 less 1 on every side is 146 by 41 pixels, which
// a visual is told as units.
func TestAVisualIsToldWidthsAndHeightsInUnits(t *testing.T) {
	tree := newTreeAt(1.5)
	told := &toldSizes{}
	tree.Add(0, tree.Horizontal(
		tree.Visual(recordingVisual{}, recordingParams{size: m.Vec2{X: 10, Y: 10}, told: told}).
			Width(100).Height(30).Padding(1),
	).ChildrenAlignmentY(ui.AlignBaseline))
	tree.LayOut(screen, measurer{})

	expectToldUnits(t, "HeightForWidth's width", told.heightForWidth, 146/1.5)
	expectToldUnits(t, "Baseline's width", told.baselineWidth, 146/1.5)
	expectToldUnits(t, "Baseline's height", told.baselineHeight, 41/1.5)
}

// What wraps draws the lines it was measured with at the width it was measured at, to
// the last bit, whatever pixels it lands on.
func TestAVisualIsDrawnToldTheWidthItsHeightWasAskedFor(t *testing.T) {
	for _, pixelsPerUnit := range []float32{1, 1.25, 1.5, 2} {
		tree := newTreeAt(pixelsPerUnit)
		told := make([]toldSizes, 500)
		for index := range told {
			width := 0.7 * float32(index)
			tree.Add(0, tree.Visual(recordingVisual{}, recordingParams{told: &told[index]}).Width(width).PaddingRel(0, 0.1))
		}
		tree.LayOut(screen, measurer{})

		for index, note := range draw(tree) {
			if got, want := note.element.MeasuredWidth, told[index].heightForWidth; got != want {
				t.Errorf("at %v pixels a unit a visual measured at %v was drawn told %v", pixelsPerUnit, want, got)
			}
		}
	}
}

// Of no length there is no thousandth of a pixel over.
func TestAVisualIsToldALengthOfZeroAsZero(t *testing.T) {
	tree := newTreeAt(1.5)
	told := &toldSizes{heightForWidth: -1, baselineWidth: -1, baselineHeight: -1}
	tree.Add(0, tree.Horizontal(
		tree.Visual(recordingVisual{}, recordingParams{size: m.Vec2{X: 10, Y: 10}, told: told}).Width(0).Height(0),
	).ChildrenAlignmentY(ui.AlignBaseline))
	tree.LayOut(screen, measurer{})

	if want := (toldSizes{}); *told != want {
		t.Errorf("the visual was told %+v, want %+v", *told, want)
	}
}

// A glyph box of 20 in a height of 30 has its baseline 5 more down, at 10, which
// is 15 pixels, and the other's 15 is 22.5, so 23.
func TestABaselineIsScaledAndRoundedUpToAWholePixel(t *testing.T) {
	tree := newTreeAt(1.5)
	tree.Add(0, tree.Horizontal(
		declareGlyphs(tree, 2, 20, 5).Height(30),
		declareGlyphs(tree, 3, 20, 15),
	).ID(1).ChildrenAlignmentY(ui.AlignBaseline))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{Y: 8 / 1.5, Width: 10, Height: 30})
	expectRect(t, tree, 3, m.Rect{X: 10, Width: 10, Height: 20})
	expectRect(t, tree, 1, m.Rect{Width: 20, Height: 53 / 1.5})
}

// The design's acceptance case at 150%: what wraps does so at its width in
// units, and its lines are as tall in units as at 100%.
func TestWrappedTextWrapsAtItsWidthInUnits(t *testing.T) {
	tree := newTreeAt(1.5)
	tree.Add(0, tree.Vertical(
		declareWrapped(tree, 2, "Sword"),
		declareWrapped(tree, 3, "Healing potion"),
		declareWrapped(tree, 4, makeWords(50)),
	).ID(1).MaxWidth(300).ChildrenAlignmentX(ui.AlignStretch))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 300, Height: 80})
	expectRect(t, tree, 3, m.Rect{Y: 20, Width: 300, Height: 20})
	expectRect(t, tree, 4, m.Rect{Y: 40, Width: 300, Height: 40})
}

// A width a thousandth of a pixel over a whole one counts as that one. Told its
// width back, a visual is told no less than it asked for all the same.
func TestAVisualIsNeverToldLessThanTheWidthItAskedFor(t *testing.T) {
	for _, pixelsPerUnit := range []float32{1, 1.5} {
		tree := newTreeAt(pixelsPerUnit)
		tree.Add(0, tree.Visual(exactWidthVisual{}, float32(100.0004)).ID(1))
		tree.LayOut(screen, measurer{})

		rect, _ := tree.Rect(1)
		if rect.Height != 20 {
			t.Errorf("at %v pixels a unit text at its own width is %v tall, want one line of 20", pixelsPerUnit, rect.Height)
		}
	}
}

func TestARatioHoldsAtAScale(t *testing.T) {
	tree := newTreeAt(1.5)
	tree.Add(0, tree.Vertical(
		// 5 to 3 is not what 8 pixels are to 5, which the sizes round up to.
		declareImage(tree, 1, 5, 3).Width(60),
		// 150 pixels wide, so 38 of 37.5 tall.
		tree.NewElement().ID(2).AspectRatio(4).Width(100).Padding(10),
		// 120 pixels of content by 60, and the padding.
		declareImage(tree, 3, 40, 20).Width(100).Padding(10),
		declareImage(tree, 4, 40, 20).IgnoreVisualSize().StretchX(1),
		tree.Horizontal(declareImage(tree, 5, 40, 20)).Width(200).Height(30).ChildrenAlignmentY(ui.AlignStretch),
	).Width(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 60, Height: 36})
	expectRect(t, tree, 2, m.Rect{Y: 36, Width: 100, Height: 38 / 1.5})
	expectRect(t, tree, 3, m.Rect{Y: (54 + 38) / 1.5, Width: 100, Height: 60})
	expectRect(t, tree, 4, m.Rect{Y: (54 + 38 + 90) / 1.5, Width: 100, Height: 50})
	expectRect(t, tree, 5, m.Rect{Y: (54 + 38 + 90 + 75) / 1.5, Width: 60, Height: 30})
}

// Measure goes by the pixels set for the next layout, before any LayOut and
// after one at another scale, and answers in units.
func TestMeasureGoesByThePixelsSetAndAnswersInUnits(t *testing.T) {
	tree := newTreeAt(1.5)
	seven := m.Vec2{X: 11 / 1.5, Y: 11 / 1.5}
	expectMeasure(t, tree, declarePicture(tree, 2, 7, 7), screen.Size(), seven)
	tooltip := tree.Vertical(declareWrapped(tree, 3, makeWords(60))).Padding(6).MaxWidth(220)
	expectMeasure(t, tree, tooltip, screen.Size(), m.Vec2{X: 220, Y: 72})
	// The available size is cut to whole pixels, as a screen's is.
	expectMeasure(t, tree, tree.Spacer(), m.Vec2{X: 101, Y: 10}, m.Vec2{X: 151 / 1.5, Y: 10})

	tree.Add(0, declarePicture(tree, 1, 7, 7))
	tree.LayOut(screen, measurer{})
	tree.SetPixelsPerUnit(1)
	expectMeasure(t, tree, declarePicture(tree, 4, 7, 7), screen.Size(), m.Vec2{X: 7, Y: 7})
	// What was laid out is still answered by the pixels it was laid out on.
	expectRect(t, tree, 1, m.Rect{Width: seven.X, Height: seven.Y})

	tree.SetFloatingPointPosition(true)
	expectMeasure(t, tree, declarePicture(tree, 5, 7.25, 7), screen.Size(), m.Vec2{X: 7.25, Y: 7})
}

// expectToldUnits fails t unless a visual was told want, give or take what
// keeps it from being told less than it asked for.
func expectToldUnits(t *testing.T, told string, got, want float32) {
	t.Helper()
	if math.Abs(float64(got-want)) > 0.002 {
		t.Errorf("%s was %v, want %v", told, got, want)
	}
}
