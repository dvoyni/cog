package ui_test

import (
	"strings"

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
