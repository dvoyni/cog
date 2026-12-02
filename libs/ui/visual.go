package ui

import "github.com/dvoyni/cog/libs/m"

// Visual gives an element its own look and the size that look asks for, such as
// an image, a label or one a game writes. It is stateless: what one element
// shows is in its params, of type P, so one visual serves many elements, and
// Element.Visual takes any with no registration. M is the tree's measuring
// object, which LayOut and Measure are given and hand on, D what its visuals draw
// with, and T the material they are painted by.
//
// An element's size along an axis is its visual's or its children's, whichever
// is larger, plus its padding, so every size a visual answers or is told is of
// the content box, in the screen's units. What it answers is rounded up to a
// whole pixel of the screen's, and a size below zero is zero. A width or height
// it is told stands for the content box's pixels and can be a thousandth of a
// pixel over them, so that it is never less than the visual asked for: compare
// it with that tolerance, not for equality. DrawnElement's MeasuredWidth is the
// width told, for Draw to wrap at.
//
// A visual may answer more by implementing MinimumSizeVisual,
// HeightForWidthVisual and BaselineVisual with the same M and P. One whose
// method differs in its parameters or results implements none of them, so
// assert it where the visual is declared:
//
//	var _ ui.HeightForWidthVisual[*Measurer, TextParams] = textVisual{}
type Visual[M, D, T, P any] interface {
	// DefaultSize is the size the visual asks for with nothing wrapped: a
	// label's whole line, an image's own size.
	DefaultSize(measurer M, params P) m.Vec2
	// Draw draws what element shows with params, into drawing, which Tree.Draw was
	// answered for the element, its layer and clip already in force. It is called every
	// time the tree is drawn, so what params point to is read then. It paints by
	// element's Material, and text by its TextMaterial, so that those set around the
	// element hold. It is not called for an element out of sight, whose box lies wholly
	// outside its clip, so what it draws past the box shows only while some of the box can.
	Draw(drawing D, element DrawnElement[M, T], params P)
}

// MinimumSizeVisual is a Visual with a size it cannot be shrunk below, such as a
// label's longest word or a nine-slice's corners. A visual that is none has a
// minimum of zero.
type MinimumSizeVisual[M, P any] interface {
	MinimumSize(measurer M, params P) m.Vec2
}

// HeightForWidthVisual is a Visual whose height depends on its width, as
// wrapped text's does. Layout asks it once the width is final, and the answer
// replaces the height DefaultSize and MinimumSize gave: the element cannot be
// shrunk below it, unless its author set a size, a minimum or a maximum there.
type HeightForWidthVisual[M, P any] interface {
	HeightForWidth(measurer M, params P, width float32) float32
}

// BaselineVisual is a Visual that sits what it shows on a baseline, which
// AlignBaseline lines up across a horizontal. It answers how far below the top
// of a content box of that width and height its first baseline lies, and false
// when it has none.
//
// It is asked only where a horizontal aligns on it, and told the height the
// element sizes its parent with: an element that ends up another height keeps
// the baseline answered for that one.
type BaselineVisual[M, P any] interface {
	Baseline(measurer M, params P, width, height float32) (float32, bool)
}

// TextFieldVisual is a Visual that shows the text of a text field, as Tree.TextField takes
// one, and answers what the field is edited by. Its DefaultSize is the text's, of which the
// field takes the height, and which is cut to the field where it is larger. Under Element.Mask
// the params it measures, draws and finds words and lines by have the text as it shows. Of the
// optional methods a Visual may have, a field asks Baseline, and one that is Element.Multiline, whose
// text wraps at the width told, HeightForWidth in place of DefaultSize. Its Draw is given the content
// box moved by how far the text is scrolled. The content box of one that is Multiline is as high as
// HeightForWidth answered wherever a method is told of it, and lies at the top of the field's.
//
// A place in the text is told in bytes of it, and a character is one as the player sees it,
// a letter with its accents being one. A rectangle is in the screen's units, from the top
// left of a content box of the size the method is told, whose width is as MeasuredWidth
// says.
type TextFieldVisual[M, D, T, P any] interface {
	Visual[M, D, T, P]
	// Text answers the text of params, and ReplaceText params with text in place of it, which with
	// isMultiline is that of an Element.Multiline field.
	Text(params P) string
	ReplaceText(params P, text string, isMultiline bool) P
	// FindNextCharacter answers where the first character after offset starts in the text
	// of params, the text's length where there is none, and FindPreviousCharacter where the
	// last before offset does, zero where there is none. offset may lie inside a character,
	// which is then the one before it.
	FindNextCharacter(measurer M, params P, offset int) int
	FindPreviousCharacter(measurer M, params P, offset int) int
	// AppendCharacterStarts appends to starts where each character of the text of params starts,
	// the first first, and answers it. The text alone decides it, whatever else is in params: it
	// is asked once of a text Element.Mask hides that stays as it is, and a masked field steps
	// through its characters by it, never asking FindNextCharacter or FindPreviousCharacter, so a
	// visual that answers it without going through the text as it would show it, as ui's does,
	// tells nothing of a hidden text, such as a character no font draws, to whatever it reports to.
	AppendCharacterStarts(measurer M, params P, starts []int) []int
	// FindNextWordStart answers where the first word after offset starts in the text of params,
	// and FindNextWordEnd where the first that ends after it does, the text's length where none
	// does. FindPreviousWordStart answers where the last word before offset starts, zero where
	// there is none.
	FindNextWordStart(measurer M, params P, offset int) int
	FindNextWordEnd(measurer M, params P, offset int) int
	FindPreviousWordStart(measurer M, params P, offset int) int
	// FindLine answers where the line of the character at offset starts and ends, its line break, or
	// the space it wraps at, left out, as the text of params lies in a content box of size, and
	// whether the paragraph it is of reads right to left. A line that wraps with no space ends where
	// the next one starts.
	FindLine(measurer M, params P, size m.Vec2, offset int) (from, to int, isRightToLeft bool)
	// FindPlaceAt answers where a press at point of a content box of size puts the caret in the text
	// of params: the place nearest across on the line that point is on, or is nearest, and the
	// line's end where point is past that. FindCharacterUnder answers where the character that point
	// is inside starts, or the nearest of that line.
	FindPlaceAt(measurer M, params P, size, point m.Vec2) int
	FindCharacterUnder(measurer M, params P, size, point m.Vec2) int
	// FindCaretRect answers where a caret stands before the character at offset, or at the
	// text's end, a rectangle of no width, as high as its line, and where the text lies, which
	// may reach past the content box. An offset inside a character stands for that character's
	// start.
	FindCaretRect(measurer M, params P, size m.Vec2, offset int) (caret, text m.Rect)
	// AppendSelectionRects appends to rects the rectangles covering the text from the character
	// at from up to the one at to, and answers them: each a stretch of one line, as high as that,
	// of which text of both directions may take several on a line. It allocates only where rects
	// has no room.
	AppendSelectionRects(measurer M, params P, size m.Vec2, from, to int, rects []m.Rect) []m.Rect
	// DrawSelection draws a stretch of the selection of a field with no Element.Selection of its
	// own, over element's Box, under the text.
	DrawSelection(drawing D, element DrawnElement[M, T], params P)
	// DrawCaret draws the caret of a field with no Element.Caret of its own, over element's
	// Box.
	DrawCaret(drawing D, element DrawnElement[M, T], params P)
}
