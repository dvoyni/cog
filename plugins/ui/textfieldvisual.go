package ui

import (
	"cmp"
	"math"
	"sort"

	"github.com/dvoyni/cog/libs/m"
	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/canvas"
)

// selectionOpacity is how much of the text's colour a selection of no visual of its own takes.
const selectionOpacity = 0.3

// textFieldVisual is the visual of a text field's text: a label's of the same params, but for
// what a field does not read, which Tree.TextField and ReplaceText leave out, so that every place
// in its text is one of the string's. The params of one that is Multiline wrap, and those of any
// other do not.
type textFieldVisual struct{ textVisual }

var (
	_ engine.TextFieldVisual[Measurer, canvas.CommandList, canvas.Material, TextParams] = textFieldVisual{}
	_ engine.HeightForWidthVisual[Measurer, TextParams]                                 = textFieldVisual{}
	_ engine.BaselineVisual[Measurer, TextParams]                                       = textFieldVisual{}
)

// Text is the params' own.
func (textFieldVisual) Text(params TextParams) string { return params.Text }

// ReplaceText answers params with text in place of theirs, without what a field does not read.
func (textFieldVisual) ReplaceText(params TextParams, text string, isMultiline bool) TextParams {
	params.Text = text
	params.Markup = false
	params.Spans = nil
	params.WordWrapping = isMultiline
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

// AppendCharacterStarts goes by the text's grapheme clusters.
func (textFieldVisual) AppendCharacterStarts(measurer Measurer, params TextParams, starts []int) []int {
	layout := layOutCharacters(measurer, params)
	for cluster := range layout.ClusterCount() {
		starts = append(starts, layout.ClusterStart(cluster))
	}
	return starts
}

// FindNextWordStart goes by the words canvas marks, Unicode's.
func (textFieldVisual) FindNextWordStart(measurer Measurer, params TextParams, offset int) int {
	return findNextPlace(layOutCharacters(measurer, params), offset, canvas.TextLayout.IsWordStart)
}

// FindNextWordEnd goes by the words canvas marks.
func (textFieldVisual) FindNextWordEnd(measurer Measurer, params TextParams, offset int) int {
	return findNextPlace(layOutCharacters(measurer, params), offset, canvas.TextLayout.IsWordEnd)
}

// FindPreviousWordStart goes by the words canvas marks.
func (textFieldVisual) FindPreviousWordStart(measurer Measurer, params TextParams, offset int) int {
	layout := layOutCharacters(measurer, params)
	cluster := max(findCluster(layout, offset-1), 0)
	for cluster > 0 && !layout.IsWordStart(cluster) {
		cluster--
	}
	return layout.ClusterStart(cluster)
}

// FindLine goes by the lines of canvas's layout, and ends each where a press past its end puts the
// caret.
func (textFieldVisual) FindLine(measurer Measurer, params TextParams, size m.Vec2, offset int) (from, to int, isRightToLeft bool) {
	params.Size = max(params.Size, 0)
	layout := measurer.LayOutText(makeTextAtWidth(params, size.X))
	line := layout.ClusterLine(findCluster(layout, offset))
	first := sort.Search(layout.ClusterCount(), func(cluster int) bool { return layout.ClusterLine(cluster) >= line })
	isRightToLeft = layout.IsLineRightToLeft(line)
	pastEnd := m.Vec2{X: math.MaxFloat32, Y: (float32(line) + 0.5) * layout.Size().Y / float32(layout.LineCount())}
	if isRightToLeft {
		pastEnd.X = -pastEnd.X
	}
	return layout.ClusterStart(first), layout.ClusterStart(layout.ClusterAt(pastEnd)), isRightToLeft
}

// FindPlaceAt goes by canvas's, which is where a press puts the caret.
func (textFieldVisual) FindPlaceAt(measurer Measurer, params TextParams, size, point m.Vec2) int {
	return findPlace(measurer, params, size, point, canvas.TextLayout.ClusterAt)
}

// FindCharacterUnder goes by the cluster canvas has a double press select the word of.
func (textFieldVisual) FindCharacterUnder(measurer Measurer, params TextParams, size, point m.Vec2) int {
	return findPlace(measurer, params, size, point, canvas.TextLayout.ClusterUnder)
}

// FindCaretRect is before the cluster that offset lies in.
func (textFieldVisual) FindCaretRect(measurer Measurer, params TextParams, size m.Vec2, offset int) (caret, text m.Rect) {
	if params.Size < 0 {
		return m.Rect{}, m.Rect{}
	}
	layout, text := placeFieldText(measurer, params, size)
	cluster := findCluster(layout, offset)
	lineHeight := text.Height / float32(layout.LineCount())
	caret = m.Rect{
		X:      text.X + layout.ClusterPosition(cluster).X,
		Y:      text.Y + float32(layout.ClusterLine(cluster))*lineHeight,
		Height: lineHeight,
	}
	return caret, text
}

// AppendSelectionRects goes by canvas's, of the clusters that from and to lie in.
func (textFieldVisual) AppendSelectionRects(measurer Measurer, params TextParams, size m.Vec2, from, to int, rects []m.Rect) []m.Rect {
	if params.Size < 0 {
		return rects
	}
	layout, text := placeFieldText(measurer, params, size)
	first := len(rects)
	rects = layout.SelectionRects(findCluster(layout, from), findCluster(layout, to), rects)
	for index := range rects[first:] {
		rects[first+index] = rects[first+index].Translate(text.Min())
	}
	return rects
}

// DrawSelection fills the stretch's box with the text's colour, faded.
func (textFieldVisual) DrawSelection(list canvas.CommandList, element DrawnElement, params TextParams) {
	color := cmp.Or(params.Color, m.White)
	colorVisual{}.Draw(list, element, ColorParams{Color: color.Opacity(selectionOpacity)})
}

// DrawCaret fills the caret's box with the text's colour.
func (textFieldVisual) DrawCaret(list canvas.CommandList, element DrawnElement, params TextParams) {
	colorVisual{}.Draw(list, element, ColorParams{Color: params.Color})
}

// placeFieldText answers the text of params laid out, and where it lies in a content box of size, as
// Draw puts it.
func placeFieldText(measurer Measurer, params TextParams, size m.Vec2) (canvas.TextLayout, m.Rect) {
	run := makeTextAtWidth(params, size.X)
	pivot := leftPivot
	if !params.WordWrapping {
		run.WrapWidth, pivot = placeUnwrapped(measurer, run, size.X)
	}
	layout := measurer.LayOutText(run)
	room := size.Sub(layout.Size())
	return layout, m.Rect{X: (pivot.Fraction.X + 0.5) * room.X, Y: room.Y / 2, Width: layout.Size().X, Height: layout.Size().Y}
}

// findPlace answers where the cluster starts that find answers for point of a content box of size, in
// the text of params, whose end any point is past at a size below zero.
func findPlace(
	measurer Measurer, params TextParams, size, point m.Vec2, find func(layout canvas.TextLayout, point m.Vec2) int,
) int {
	if params.Size < 0 {
		return len(params.Text)
	}
	layout, text := placeFieldText(measurer, params, size)
	return layout.ClusterStart(find(layout, point.Sub(text.Min())))
}

// layOutCharacters answers the text of params laid out to be asked of its clusters, which it has
// at a size below zero too.
func layOutCharacters(measurer Measurer, params TextParams) canvas.TextLayout {
	params.Size = max(params.Size, 0)
	return measurer.LayOutText(textFromParams(params))
}

// findNextPlace answers where the first cluster of layout's text after the one that starts at offset
// or before it starts that isPlace is true of, the text's end where it is true of none.
func findNextPlace(layout canvas.TextLayout, offset int, isPlace func(layout canvas.TextLayout, cluster int) bool) int {
	cluster := min(findCluster(layout, offset)+1, layout.ClusterCount())
	for cluster < layout.ClusterCount() && !isPlace(layout, cluster) {
		cluster++
	}
	return layout.ClusterStart(cluster)
}

// findCluster answers the last cluster of layout's text that starts at offset or before it, -1
// where offset is below zero.
func findCluster(layout canvas.TextLayout, offset int) int {
	return sort.Search(layout.ClusterCount()+1, func(cluster int) bool { return layout.ClusterStart(cluster) > offset }) - 1
}
