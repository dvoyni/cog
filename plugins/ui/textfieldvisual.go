package ui

import (
	"sort"

	"github.com/dvoyni/cog/libs/m"
	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/canvas"
)

// textFieldVisual is the visual of a text field's text: a label's of the same params, but for
// what a field does not read, which Tree.TextField and ReplaceText leave out, so that every place
// in its text is one of the string's.
type textFieldVisual struct{ textVisual }

var (
	_ engine.TextFieldVisual[Measurer, canvas.CommandList, canvas.Material, TextParams] = textFieldVisual{}
	_ engine.BaselineVisual[Measurer, TextParams]                                       = textFieldVisual{}
)

// Text is the params' own.
func (textFieldVisual) Text(params TextParams) string { return params.Text }

// ReplaceText answers params with text in place of theirs, without what a field does not read.
func (textFieldVisual) ReplaceText(params TextParams, text string) TextParams {
	params.Text = text
	params.Markup = false
	params.Spans = nil
	params.WordWrapping = false
	return params
}

// FindNextCharacter goes by the text's grapheme clusters.
func (textFieldVisual) FindNextCharacter(measurer Measurer, params TextParams, offset int) int {
	layout := layOutCharacters(measurer, params)
	return layout.ClusterStart(min(findCluster(layout, offset)+1, layout.ClusterCount()))
}

// FindPreviousCharacter goes by the text's grapheme clusters.
func (textFieldVisual) FindPreviousCharacter(measurer Measurer, params TextParams, offset int) int {
	layout := layOutCharacters(measurer, params)
	return layout.ClusterStart(max(findCluster(layout, offset-1), 0))
}

// FindCaretRect is before the cluster that offset lies in, the text lying where Draw puts it.
func (textFieldVisual) FindCaretRect(measurer Measurer, params TextParams, size m.Vec2, offset int) (caret, text m.Rect) {
	if params.Size < 0 {
		return m.Rect{}, m.Rect{}
	}
	run := textFromParams(params)
	var pivot canvas.Pivot
	run.WrapWidth, pivot = placeUnwrapped(measurer, run, size.X)
	layout := measurer.LayOutText(run)
	room := size.Sub(layout.Size())
	text = m.Rect{X: (pivot.Fraction.X + 0.5) * room.X, Y: room.Y / 2, Width: layout.Size().X, Height: layout.Size().Y}
	cluster := findCluster(layout, offset)
	lineHeight := text.Height / float32(layout.LineCount())
	caret = m.Rect{
		X:      text.X + layout.ClusterPosition(cluster).X,
		Y:      text.Y + float32(layout.ClusterLine(cluster))*lineHeight,
		Height: lineHeight,
	}
	return caret, text
}

// DrawCaret fills the caret's box with the text's colour.
func (textFieldVisual) DrawCaret(list canvas.CommandList, element DrawnElement, params TextParams) {
	colorVisual{}.Draw(list, element, ColorParams{Color: params.Color})
}

// layOutCharacters answers the text of params laid out to be asked of its clusters, which it has
// at a size below zero too.
func layOutCharacters(measurer Measurer, params TextParams) canvas.TextLayout {
	params.Size = max(params.Size, 0)
	return measurer.LayOutText(textFromParams(params))
}

// findCluster answers the last cluster of layout's text that starts at offset or before it, -1
// where offset is below zero.
func findCluster(layout canvas.TextLayout, offset int) int {
	return sort.Search(layout.ClusterCount()+1, func(cluster int) bool { return layout.ClusterStart(cluster) > offset }) - 1
}
