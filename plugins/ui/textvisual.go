package ui

import (
	"math"

	"github.com/dvoyni/cog/libs/m"
	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/canvas"
)

// TextParams are a label's params, canvas.Text's where they share a name: its
// documentation says more of each. What Spans holds is read at every frame that
// draws the label and not copied, as what any params point to is.
type TextParams struct {
	// Text is the label's text, each newline in it a hard break.
	Text string
	// Markup is whether Text is read as canvas's markup, which colours words, places
	// icons and changes language: \c:red{text}, \i:name, \l:ja{text}. Without it text
	// is drawn as written, as what a player typed is.
	Markup bool
	// Spans, when given, are the text in place of Text: parts of it in colours and
	// languages of their own, and icons.
	Spans []canvas.Span
	// Font is the font set, zero meaning canvas's default one.
	Font canvas.FontSet
	// Size is the text's em, in the screen's units, zero meaning canvas's
	// Config.TextSize. A label of a size below zero has no size and draws nothing.
	Size float32
	// Language is the tag of the language the text is in, such as "ja", empty meaning
	// canvas's current one.
	Language string
	// Color is the text's, and that of its spans that have none of their own, the zero
	// colour meaning white.
	Color m.Color
	// Alignment is how the lines are aligned across the content box. A line's start and
	// end follow the direction of its paragraph, so one in Arabic or Hebrew starts at
	// the right.
	Alignment canvas.TextAlign
	// WordWrapping breaks the text into lines as wide as the label. A MaxWidth on the
	// label, or on what holds it, says how wide that is at most.
	WordWrapping bool
	// LineHeight multiplies the font's line height, zero meaning 1.
	LineHeight float32
	// Tracking is the space added between letters, in em.
	Tracking float32
	// Filter is how the glyphs are read between their texels, zero meaning the font's
	// own.
	Filter canvas.Filter
	// Profile is drawn under the text: an outline, halo, glow or shadow, such as
	// canvas.Outline(2, black), its distances in the font's field texels. The zero one
	// draws nothing. It is the argument of the element's TextMaterial.
	Profile canvas.Profile
}

// Text answers a label's visual and params, for Element.Visual to give them to an
// element declared otherwise.
//
// The text draws in the element's content box, centred down it. It asks for its whole
// line, or with several hard breaks its widest, and cannot be shrunk below that, unless
// it wraps: then it can be shrunk to its longest word, and its height follows its width.
// A label set narrower than that all the same draws past its box from where its line
// starts, or where it wraps, breaks within its words. It sits on its first line's
// baseline.
//
// It is drawn with the element's TextMaterial, canvas's own where none is set, which is
// given the Profile. With one that takes an argument of another type, or none, the label
// is not drawn, reported by canvas as ReportKindArgumentRefused.
func Text(params TextParams) (Visual[TextParams], TextParams) {
	return textVisual{}, params
}

// leftPivot and rightPivot are the middles of the left and right sides of a text's
// layout's box.
var (
	leftPivot  = canvas.Pivot{Fraction: m.Vec2{X: -0.5}}
	rightPivot = canvas.Pivot{Fraction: m.Vec2{X: 0.5}}
)

// textVisual is a label's visual.
type textVisual struct{}

var (
	_ engine.MinimumSizeVisual[Measurer, TextParams]    = textVisual{}
	_ engine.HeightForWidthVisual[Measurer, TextParams] = textVisual{}
	_ engine.BaselineVisual[Measurer, TextParams]       = textVisual{}
)

// DefaultSize is the text's with nothing wrapped.
func (textVisual) DefaultSize(measurer Measurer, params TextParams) m.Vec2 {
	return measureText(measurer, textFromParams(params)).Size()
}

// MinimumSize is the text's, as wide as its longest word where it wraps.
func (textVisual) MinimumSize(measurer Measurer, params TextParams) m.Vec2 {
	layout := measureText(measurer, textFromParams(params))
	size := layout.Size()
	if params.WordWrapping {
		size.X = layout.NarrowestWidth()
	}
	return size
}

// HeightForWidth is the text's at width.
func (textVisual) HeightForWidth(measurer Measurer, params TextParams, width float32) float32 {
	return measureText(measurer, makeTextAtWidth(params, width)).Size().Y
}

// Baseline is the first line's, where Draw puts it: the text is centred down height.
func (textVisual) Baseline(measurer Measurer, params TextParams, width, height float32) (float32, bool) {
	layout := measureText(measurer, makeTextAtWidth(params, width))
	return (height-layout.Size().Y)/2 + layout.Baseline(), params.Size >= 0
}

// Draw draws the text in the content box, at the width its height was asked for, so
// that it draws the layout that was measured.
func (textVisual) Draw(list canvas.CommandList, element DrawnElement, params TextParams) {
	if params.Size < 0 {
		return
	}
	text := makeTextAtWidth(params, element.MeasuredWidth)
	text.Material = element.TextMaterial
	text.Clip = element.ContentClip.Or(m.Rect{})
	text.Pivot = leftPivot
	if !params.WordWrapping {
		text.WrapWidth, text.Pivot = placeUnwrapped(element.Measurer, text, element.MeasuredWidth)
	}
	box := element.ContentBox
	text.Transform = m.Translation2x3(box.X+(text.Pivot.Fraction.X+0.5)*box.Width, box.Y+box.Height/2)
	list.DrawTextWith(text, params.Profile)
}

// measureText answers text laid out, as nothing at all where its size is below zero.
func measureText(measurer Measurer, text canvas.Text) canvas.TextLayout {
	if text.Size < 0 {
		return canvas.TextLayout{}
	}
	return measurer.LayOutText(text)
}

// textFromParams answers the run of text of a label's params, with nothing wrapped, its
// place yet to be found.
func textFromParams(params TextParams) canvas.Text {
	return canvas.Text{
		String:     params.Text,
		Markup:     params.Markup,
		Spans:      params.Spans,
		Font:       params.Font,
		Size:       params.Size,
		Language:   params.Language,
		Align:      params.Alignment,
		LineHeight: params.LineHeight,
		Tracking:   params.Tracking,
		Tint:       params.Color,
		Filter:     params.Filter,
	}
}

// makeTextAtWidth answers the run of text of a label's params, wrapped at width where it
// wraps. canvas takes a width of zero for none, so text with no room is wrapped at the
// least there is.
func makeTextAtWidth(params TextParams, width float32) canvas.Text {
	text := textFromParams(params)
	if params.WordWrapping {
		text.WrapWidth = max(width, math.SmallestNonzeroFloat32)
	}
	return text
}

// placeUnwrapped answers how text, of a label that does not wrap, is placed across its content
// box, whose width as it was told is measuredWidth: the width of the box it is laid out in,
// zero meaning its widest line's, and which side of that box, or its middle, lies on the
// content box's own.
func placeUnwrapped(measurer Measurer, text canvas.Text, measuredWidth float32) (boxWidth float32, pivot canvas.Pivot) {
	if text.Align == canvas.TextAlignCenter {
		return 0, canvas.PivotCenter
	}
	layout := measurer.LayOutText(text)
	if layout.LineCount() > 1 && layout.Size().X <= measuredWidth {
		// Its paragraphs may read either way, so canvas aligns each across the whole
		// content box, which is wide enough to break none of them.
		return measuredWidth, leftPivot
	}
	if isFirstLineRightToLeft(layout) != (text.Align == canvas.TextAlignEnd) {
		return 0, rightPivot
	}
	return 0, leftPivot
}

// isFirstLineRightToLeft answers whether the paragraph of layout's first line reads right
// to left, which a TextLayout tells by where the line ends: to the left of where it
// starts.
func isFirstLineRightToLeft(layout canvas.TextLayout) bool {
	lineEnd := layout.ClusterCount()
	for layout.ClusterLine(lineEnd) > 0 {
		lineEnd--
	}
	return layout.ClusterPosition(lineEnd).X < layout.ClusterPosition(0).X
}
