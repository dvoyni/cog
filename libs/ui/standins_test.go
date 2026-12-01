package ui_test

import (
	"cmp"
	"strings"
	"unicode/utf8"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// notedDrawing is the Draw of the stand-in visuals, of params of type P: it notes
// what it is asked to draw.
type notedDrawing[P any] struct{}

func (notedDrawing[P]) Draw(drawing drawer, element ui.DrawnElement[measurer, material], params P) {
	if drawing.notes != nil {
		*drawing.notes = append(*drawing.notes, drawingNote{element, params})
	}
}

// pictureParams are a stand-in image's: a size of its own and no minimum.
type pictureParams struct {
	name          string
	width, height float32
}

// pictureVisual stands in for an image.
type pictureVisual struct{ notedDrawing[pictureParams] }

func (pictureVisual) DefaultSize(measuring measurer, params pictureParams) m.Vec2 {
	measuring.count(params.name, "DefaultSize")
	return m.Vec2{X: params.width, Y: params.height}
}

// nineSliceParams are a stand-in nine-slice's: a size, and one it cannot go below.
type nineSliceParams struct {
	size, minimum m.Vec2
}

// nineSliceVisual stands in for a nine-slice, whose corners are its minimum.
type nineSliceVisual struct{ notedDrawing[nineSliceParams] }

func (nineSliceVisual) DefaultSize(_ measurer, params nineSliceParams) m.Vec2 { return params.size }

func (nineSliceVisual) MinimumSize(_ measurer, params nineSliceParams) m.Vec2 { return params.minimum }

// The stand-in font is monospace.
const (
	characterWidth = 10
	lineHeight     = 20
	ascent         = 15
)

// textParams are a stand-in label's.
type textParams struct {
	name, text string
	wraps      bool
}

// textVisual stands in for a label: one line unless it wraps, which it does
// between words, its text block centred in its content box.
type textVisual struct{ notedDrawing[textParams] }

func (textVisual) DefaultSize(measuring measurer, params textParams) m.Vec2 {
	measuring.count(params.name, "DefaultSize")
	return m.Vec2{X: float32(len(params.text) * characterWidth), Y: lineHeight}
}

func (textVisual) MinimumSize(measuring measurer, params textParams) m.Vec2 {
	measuring.count(params.name, "MinimumSize")
	longest := len(params.text)
	if params.wraps {
		longest = 0
		for word := range strings.FieldsSeq(params.text) {
			longest = max(longest, len(word))
		}
	}
	return m.Vec2{X: float32(longest * characterWidth), Y: lineHeight}
}

func (textVisual) HeightForWidth(measuring measurer, params textParams, width float32) float32 {
	measuring.count(params.name, "HeightForWidth")
	return float32(lineCount(params, width) * lineHeight)
}

func (textVisual) Baseline(measuring measurer, params textParams, width, height float32) (float32, bool) {
	measuring.count(params.name, "Baseline")
	return (height-float32(lineCount(params, width)*lineHeight))/2 + ascent, true
}

// lineCount is how many lines the text of params takes in width.
func lineCount(params textParams, width float32) int {
	if !params.wraps {
		return 1
	}
	limit := max(int(width/characterWidth), 1)
	count := 1
	used := 0
	for word := range strings.FieldsSeq(params.text) {
		switch {
		case used == 0:
			used = len(word)
		case used+1+len(word) <= limit:
			used += 1 + len(word)
		default:
			count++
			used = len(word)
		}
	}
	return count
}

// makeWords makes a text of exactly count characters, of words of four.
func makeWords(count int) string {
	return strings.Repeat("word ", count/5+1)[:count]
}

// glyphParams are a stand-in line of text of a size, with its baseline ascent
// below the top of its box, which is centred in the content box.
type glyphParams struct {
	width, height, ascent float32
}

// glyphVisual stands in for text of a font.
type glyphVisual struct{ notedDrawing[glyphParams] }

func (glyphVisual) DefaultSize(_ measurer, params glyphParams) m.Vec2 {
	return m.Vec2{X: params.width, Y: params.height}
}

func (glyphVisual) Baseline(_ measurer, params glyphParams, _, height float32) (float32, bool) {
	return (height-params.height)/2 + params.ascent, true
}

// declarePicture declares an element with id that shows an image of a size.
func declarePicture(tree *tree, id gameID, width, height float32) element {
	return tree.Visual(pictureVisual{}, pictureParams{width: width, height: height}).ID(id)
}

// declareImage declares an image as ui's does, keeping its ratio.
func declareImage(tree *tree, id gameID, width, height float32) element {
	return declarePicture(tree, id, width, height).PreserveAspectRatio()
}

// declareWrapped declares an element with id that shows text wrapped between
// its words.
func declareWrapped(tree *tree, id gameID, text string) element {
	return tree.Visual(textVisual{}, textParams{text: text, wraps: true}).ID(id)
}

// fieldParams are a stand-in text field's.
type fieldParams struct {
	name, text string
	// isAtEnd is whether the text lies at the content box's right.
	isAtEnd bool
	// isRightToLeft is whether its paragraphs read right to left, which changes where nothing
	// lies.
	isRightToLeft bool
	size          float32
}

// fieldVisual stands in for a text field's text: a line of the stand-in font, a combining
// accent being one character with the letter before it and as wide as any. Its size, where
// set, takes the place of the font's characterWidth. A word is what lies between spaces and
// commas, and a break at a newline moves what is after it nowhere.
type fieldVisual struct{ notedDrawing[fieldParams] }

func (fieldVisual) DefaultSize(measuring measurer, params fieldParams) m.Vec2 {
	measuring.count(params.name, "DefaultSize")
	return m.Vec2{X: findFieldLength(params, len(params.text)), Y: lineHeight}
}

func (fieldVisual) Baseline(_ measurer, _ fieldParams, _, height float32) (float32, bool) {
	return (height-lineHeight)/2 + ascent, true
}

func (fieldVisual) Text(params fieldParams) string { return params.text }

func (fieldVisual) ReplaceText(params fieldParams, text string) fieldParams {
	params.text = text
	return params
}

func (fieldVisual) FindNextCharacter(_ measurer, params fieldParams, offset int) int {
	for next := offset + 1; next < len(params.text); next++ {
		if isCharacterStart(params.text, next) {
			return next
		}
	}
	return len(params.text)
}

func (fieldVisual) FindPreviousCharacter(_ measurer, params fieldParams, offset int) int {
	for previous := min(offset, len(params.text)) - 1; previous > 0; previous-- {
		if isCharacterStart(params.text, previous) {
			return previous
		}
	}
	return 0
}

func (fieldVisual) AppendCharacterStarts(measuring measurer, params fieldParams, starts []int) []int {
	measuring.count(params.name, "AppendCharacterStarts")
	for offset := range params.text {
		if offset == 0 || isCharacterStart(params.text, offset) {
			starts = append(starts, offset)
		}
	}
	return starts
}

func (fieldVisual) FindNextWordStart(_ measurer, params fieldParams, offset int) int {
	return findWordSide(params.text, offset, func(next int) bool { return !isOfWord(params.text, next-1) && isOfWord(params.text, next) })
}

func (fieldVisual) FindNextWordEnd(_ measurer, params fieldParams, offset int) int {
	return findWordSide(params.text, offset, func(next int) bool { return isOfWord(params.text, next-1) && !isOfWord(params.text, next) })
}

func (fieldVisual) FindPreviousWordStart(_ measurer, params fieldParams, offset int) int {
	for previous := min(offset, len(params.text)) - 1; previous > 0; previous-- {
		if !isOfWord(params.text, previous-1) && isOfWord(params.text, previous) {
			return previous
		}
	}
	return 0
}

func (fieldVisual) FindLine(_ measurer, params fieldParams, _ m.Vec2, offset int) (from, to int, isRightToLeft bool) {
	from = strings.LastIndex(params.text[:offset], "\n") + 1
	to = len(params.text)
	if length := strings.Index(params.text[offset:], "\n"); length >= 0 {
		to = offset + length
	}
	return from, to, params.isRightToLeft
}

// FindPlaceAt goes by the one line there is, whatever the breaks in it.
func (fieldVisual) FindPlaceAt(_ measurer, params fieldParams, size, point m.Vec2) int {
	distanceTo := func(place int) float32 {
		caret, _ := fieldVisual{}.FindCaretRect(measurer{}, params, size, place)
		return max(caret.X-point.X, point.X-caret.X)
	}
	nearest := len(params.text)
	for place := range len(params.text) {
		if isCharacterStart(params.text, place) && distanceTo(place) < distanceTo(nearest) {
			nearest = place
		}
	}
	return nearest
}

func (fieldVisual) FindCharacterUnder(_ measurer, params fieldParams, size, point m.Vec2) int {
	under := 0
	for next := range len(params.text) {
		caret, _ := fieldVisual{}.FindCaretRect(measurer{}, params, size, next)
		if isCharacterStart(params.text, next) && caret.X <= point.X {
			under = next
		}
	}
	return under
}

func (fieldVisual) AppendSelectionRects(_ measurer, params fieldParams, size m.Vec2, from, to int, rects []m.Rect) []m.Rect {
	_, text := fieldVisual{}.FindCaretRect(measurer{}, params, size, 0)
	for index := from; index < to; index++ {
		length := strings.Index(params.text[index:to], "\n")
		if length < 0 {
			length = to - index
		}
		left := findFieldLength(params, index)
		rects = append(rects, m.Rect{X: text.X + left, Y: text.Y, Width: findFieldLength(params, index+length) - left, Height: lineHeight})
		index += length
	}
	return rects
}

func (fieldVisual) DrawSelection(drawing drawer, element ui.DrawnElement[measurer, material], params fieldParams) {
	if drawing.notes != nil {
		*drawing.notes = append(*drawing.notes, drawingNote{element, defaultSelection{params}})
	}
}

func (fieldVisual) FindCaretRect(_ measurer, params fieldParams, size m.Vec2, offset int) (caret, text m.Rect) {
	text = m.Rect{Y: (size.Y - lineHeight) / 2, Width: findFieldLength(params, len(params.text)), Height: lineHeight}
	if params.isAtEnd {
		text.X = size.X - text.Width
	}
	caret = m.Rect{X: text.X + findFieldLength(params, offset), Y: text.Y, Height: lineHeight}
	return caret, text
}

func (fieldVisual) DrawCaret(drawing drawer, element ui.DrawnElement[measurer, material], params fieldParams) {
	if drawing.notes != nil {
		*drawing.notes = append(*drawing.notes, drawingNote{element, defaultCaret{params}})
	}
}

// defaultCaret is what a stand-in field notes of its own caret's being drawn.
type defaultCaret struct{ params fieldParams }

// defaultSelection is what a stand-in field notes of its own selection's being drawn.
type defaultSelection struct{ params fieldParams }

// findWordSide answers the first place in text after offset that is one, its length where none is.
func findWordSide(text string, offset int, isOne func(place int) bool) int {
	for next := offset + 1; next < len(text); next++ {
		if isOne(next) {
			return next
		}
	}
	return len(text)
}

// isOfWord is whether the byte of text at offset is of a word.
func isOfWord(text string, offset int) bool { return !strings.ContainsRune(" ,\n", rune(text[offset])) }

// isCharacterStart is whether a character of text starts at offset: no byte inside a rune, nor
// a combining accent.
func isCharacterStart(text string, offset int) bool {
	return utf8.RuneStart(text[offset]) && !strings.HasPrefix(text[offset:], accent)
}

// accent is a combining accent.
const accent = "\u0301"

// findFieldLength answers how long the text of params is up to offset.
func findFieldLength(params fieldParams, offset int) float32 {
	count := 0
	for index := range params.text[:offset] {
		if isCharacterStart(params.text, index) {
			count++
		}
	}
	return float32(count) * cmp.Or(params.size, characterWidth)
}

// declareField declares a text field with id that shows text, 100 units wide.
func declareField(tree *tree, id gameID, text string) element {
	return tree.TextField(id, fieldVisual{}, fieldParams{text: text}).Width(100)
}
