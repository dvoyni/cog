package ui

import "github.com/dvoyni/cog/libs/m"

// fieldText is what a text field shows its text with, its params bound, whatever their type.
type fieldText[M, D, T any] interface {
	elementVisual[M, D, T]
	// findText answers the field's own text.
	findText() string
	// findNextCharacter, findPreviousCharacter, findNextWordStart, findNextWordEnd and
	// findPreviousWordStart answer places in text, which need not be the field's own.
	findNextCharacter(measurer M, text string, offset int) int
	findPreviousCharacter(measurer M, text string, offset int) int
	findNextWordStart(measurer M, text string, offset int) int
	findNextWordEnd(measurer M, text string, offset int) int
	findPreviousWordStart(measurer M, text string, offset int) int
	// findLine, findPlaceAt and findCharacterUnder go by the params of states, with text, which need
	// not be the field's own.
	findLine(measurer M, states VisualStateFlags, text string, size m.Vec2, offset int) (from, to int, isRightToLeft bool)
	findPlaceAt(measurer M, states VisualStateFlags, text string, size, point m.Vec2) int
	findCharacterUnder(measurer M, states VisualStateFlags, text string, size, point m.Vec2) int
	// findTextSize, findCaretRect, appendSelectionRects, drawSelection and drawCaret go by the
	// params of states: the first answers ownSize where those are the field's own, which asked
	// for that.
	findTextSize(measurer M, states VisualStateFlags, ownSize m.Vec2) m.Vec2
	findCaretRect(measurer M, states VisualStateFlags, size m.Vec2, offset int) (caret, text m.Rect)
	appendSelectionRects(measurer M, states VisualStateFlags, size m.Vec2, from, to int, rects []m.Rect) []m.Rect
	drawSelection(drawing D, element DrawnElement[M, T])
	drawCaret(drawing D, element DrawnElement[M, T])
}

// boundText is a TextFieldVisual and the params of one field.
type boundText[M, D, T, P any] struct {
	boundVisual[M, D, T, P]
	// fieldVisual is the visual.
	fieldVisual TextFieldVisual[M, D, T, P]
}

func (bound *boundText[M, D, T, P]) draw(drawing D, element DrawnElement[M, T]) {
	bound.fieldVisual.Draw(drawing, element, bound.makeParams(element.VisualStates))
}

func (bound *boundText[M, D, T, P]) findText() string { return bound.fieldVisual.Text(bound.params) }

func (bound *boundText[M, D, T, P]) findNextCharacter(measurer M, text string, offset int) int {
	return bound.fieldVisual.FindNextCharacter(measurer, bound.fieldVisual.ReplaceText(bound.params, text), offset)
}

func (bound *boundText[M, D, T, P]) findPreviousCharacter(measurer M, text string, offset int) int {
	return bound.fieldVisual.FindPreviousCharacter(measurer, bound.fieldVisual.ReplaceText(bound.params, text), offset)
}

func (bound *boundText[M, D, T, P]) findNextWordStart(measurer M, text string, offset int) int {
	return bound.fieldVisual.FindNextWordStart(measurer, bound.fieldVisual.ReplaceText(bound.params, text), offset)
}

func (bound *boundText[M, D, T, P]) findNextWordEnd(measurer M, text string, offset int) int {
	return bound.fieldVisual.FindNextWordEnd(measurer, bound.fieldVisual.ReplaceText(bound.params, text), offset)
}

func (bound *boundText[M, D, T, P]) findPreviousWordStart(measurer M, text string, offset int) int {
	return bound.fieldVisual.FindPreviousWordStart(measurer, bound.fieldVisual.ReplaceText(bound.params, text), offset)
}

func (bound *boundText[M, D, T, P]) findLine(
	measurer M, states VisualStateFlags, text string, size m.Vec2, offset int,
) (from, to int, isRightToLeft bool) {
	params := bound.fieldVisual.ReplaceText(*bound.findParams(states), text)
	return bound.fieldVisual.FindLine(measurer, params, size, offset)
}

func (bound *boundText[M, D, T, P]) findPlaceAt(measurer M, states VisualStateFlags, text string, size, point m.Vec2) int {
	params := bound.fieldVisual.ReplaceText(*bound.findParams(states), text)
	return bound.fieldVisual.FindPlaceAt(measurer, params, size, point)
}

func (bound *boundText[M, D, T, P]) findCharacterUnder(
	measurer M, states VisualStateFlags, text string, size, point m.Vec2,
) int {
	params := bound.fieldVisual.ReplaceText(*bound.findParams(states), text)
	return bound.fieldVisual.FindCharacterUnder(measurer, params, size, point)
}

func (bound *boundText[M, D, T, P]) findTextSize(measurer M, states VisualStateFlags, ownSize m.Vec2) m.Vec2 {
	if bound.findParams(states) == &bound.params {
		return ownSize
	}
	return bound.fieldVisual.DefaultSize(measurer, bound.makeParams(states))
}

func (bound *boundText[M, D, T, P]) findCaretRect(
	measurer M, states VisualStateFlags, size m.Vec2, offset int,
) (caret, text m.Rect) {
	return bound.fieldVisual.FindCaretRect(measurer, bound.makeParams(states), size, offset)
}

func (bound *boundText[M, D, T, P]) appendSelectionRects(
	measurer M, states VisualStateFlags, size m.Vec2, from, to int, rects []m.Rect,
) []m.Rect {
	return bound.fieldVisual.AppendSelectionRects(measurer, bound.makeParams(states), size, from, to, rects)
}

func (bound *boundText[M, D, T, P]) drawSelection(drawing D, element DrawnElement[M, T]) {
	bound.fieldVisual.DrawSelection(drawing, element, bound.makeParams(element.VisualStates))
}

func (bound *boundText[M, D, T, P]) drawCaret(drawing D, element DrawnElement[M, T]) {
	bound.fieldVisual.DrawCaret(drawing, element, bound.makeParams(element.VisualStates))
}

// makeParams answers the params the text is shown with in states: those given for them, or
// else its own, with the field's own text either way.
func (bound *boundText[M, D, T, P]) makeParams(states VisualStateFlags) P {
	found := bound.findParams(states)
	if found == &bound.params {
		return bound.params
	}
	return bound.fieldVisual.ReplaceText(*found, bound.findText())
}
