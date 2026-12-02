package ui

import (
	"sort"

	"github.com/dvoyni/cog/libs/m"
)

// fieldText is what a text field shows its text with, its params bound, whatever their type.
type fieldText[M, D, T any] interface {
	elementVisual[M, D, T]
	// findText answers the field's own text, masked or not.
	findText() string
	// setMultiline has the text wrap, and isMultiline answers whether it does.
	setMultiline()
	isMultiline() bool
	// setMask has the field show its own text as mask does. The places the other methods are told
	// and answer are in the text itself all the same.
	setMask(mask *textMask)
	// findNextCharacter, findPreviousCharacter, appendCharacterStarts, findNextWordStart,
	// findNextWordEnd and findPreviousWordStart answer places in text, which need not be the
	// field's own.
	findNextCharacter(measurer M, text string, offset int) int
	findPreviousCharacter(measurer M, text string, offset int) int
	appendCharacterStarts(measurer M, text string, starts []int) []int
	findNextWordStart(measurer M, text string, offset int) int
	findNextWordEnd(measurer M, text string, offset int) int
	findPreviousWordStart(measurer M, text string, offset int) int
	// findLine, findPlaceAt, findCharacterUnder and findCaretRect go by the params of states, with
	// text, which need not be the field's own.
	findLine(measurer M, states VisualStateFlags, text string, size m.Vec2, offset int) (from, to int, isRightToLeft bool)
	findPlaceAt(measurer M, states VisualStateFlags, text string, size, point m.Vec2) int
	findCharacterUnder(measurer M, states VisualStateFlags, text string, size, point m.Vec2) int
	findCaretRect(measurer M, states VisualStateFlags, text string, size m.Vec2, offset int) (caret, textRect m.Rect)
	// findSize answers the size the field's own params ask for in a content box of width, of no width
	// where the text wraps at that.
	findSize(measurer M, width float32) m.Vec2
	// findTextSize, appendSelectionRects, drawSelection and drawCaret go by the params of states:
	// the first answers ownSize where those are the field's own, which asked for that, and else what
	// findSize would of them.
	findTextSize(measurer M, states VisualStateFlags, width float32, ownSize m.Vec2) m.Vec2
	appendSelectionRects(measurer M, states VisualStateFlags, size m.Vec2, from, to int, rects []m.Rect) []m.Rect
	drawSelection(drawing D, element DrawnElement[M, T])
	drawCaret(drawing D, element DrawnElement[M, T])
}

// boundText is a TextFieldVisual and the params of one field.
type boundText[M, D, T, P any] struct {
	boundVisual[M, D, T, P]
	// fieldVisual is the visual.
	fieldVisual TextFieldVisual[M, D, T, P]
	// mask is how the field's own text shows, which params then have in its place, nil where it
	// shows as it is.
	mask *textMask
	// wraps is whether the field is Element.Multiline, as params have it too.
	wraps bool
}

func (bound *boundText[M, D, T, P]) draw(drawing D, element DrawnElement[M, T]) {
	bound.fieldVisual.Draw(drawing, element, bound.makeParams(element.VisualStates))
}

func (bound *boundText[M, D, T, P]) findText() string {
	if bound.mask != nil {
		return bound.mask.text
	}
	return bound.fieldVisual.Text(bound.params)
}

func (bound *boundText[M, D, T, P]) setMultiline() {
	bound.wraps = true
	bound.params = bound.replaceText(&bound.params, bound.fieldVisual.Text(bound.params))
}

func (bound *boundText[M, D, T, P]) isMultiline() bool { return bound.wraps }

func (bound *boundText[M, D, T, P]) setMask(mask *textMask) {
	bound.mask = mask
	bound.params = bound.replaceText(&bound.params, mask.shown)
}

func (bound *boundText[M, D, T, P]) findNextCharacter(measurer M, text string, offset int) int {
	if bound.mask != nil {
		starts := bound.findMask(measurer, text).characterStarts
		return starts[min(sort.SearchInts(starts, offset+1), len(starts)-1)]
	}
	return bound.fieldVisual.FindNextCharacter(measurer, bound.replaceText(&bound.params, text), offset)
}

func (bound *boundText[M, D, T, P]) findPreviousCharacter(measurer M, text string, offset int) int {
	if bound.mask != nil {
		starts := bound.findMask(measurer, text).characterStarts
		return starts[max(sort.SearchInts(starts, offset)-1, 0)]
	}
	return bound.fieldVisual.FindPreviousCharacter(measurer, bound.replaceText(&bound.params, text), offset)
}

func (bound *boundText[M, D, T, P]) appendCharacterStarts(measurer M, text string, starts []int) []int {
	return bound.fieldVisual.AppendCharacterStarts(measurer, bound.replaceText(&bound.params, text), starts)
}

func (bound *boundText[M, D, T, P]) findNextWordStart(measurer M, text string, offset int) int {
	return bound.findShownPlace(measurer, text, offset, bound.fieldVisual.FindNextWordStart)
}

func (bound *boundText[M, D, T, P]) findNextWordEnd(measurer M, text string, offset int) int {
	return bound.findShownPlace(measurer, text, offset, bound.fieldVisual.FindNextWordEnd)
}

func (bound *boundText[M, D, T, P]) findPreviousWordStart(measurer M, text string, offset int) int {
	return bound.findShownPlace(measurer, text, offset, bound.fieldVisual.FindPreviousWordStart)
}

func (bound *boundText[M, D, T, P]) findLine(
	measurer M, states VisualStateFlags, text string, size m.Vec2, offset int,
) (from, to int, isRightToLeft bool) {
	mask := bound.findMask(measurer, text)
	params := bound.replaceText(bound.findParams(states), mask.show(text))
	from, to, isRightToLeft = bound.fieldVisual.FindLine(measurer, params, size, mask.findShownOffset(offset))
	return mask.findOffset(from), mask.findOffset(to), isRightToLeft
}

func (bound *boundText[M, D, T, P]) findPlaceAt(measurer M, states VisualStateFlags, text string, size, point m.Vec2) int {
	mask := bound.findMask(measurer, text)
	params := bound.replaceText(bound.findParams(states), mask.show(text))
	return mask.findOffset(bound.fieldVisual.FindPlaceAt(measurer, params, size, point))
}

func (bound *boundText[M, D, T, P]) findCharacterUnder(
	measurer M, states VisualStateFlags, text string, size, point m.Vec2,
) int {
	mask := bound.findMask(measurer, text)
	params := bound.replaceText(bound.findParams(states), mask.show(text))
	return mask.findOffset(bound.fieldVisual.FindCharacterUnder(measurer, params, size, point))
}

func (bound *boundText[M, D, T, P]) findCaretRect(
	measurer M, states VisualStateFlags, text string, size m.Vec2, offset int,
) (caret, textRect m.Rect) {
	mask := bound.findMask(measurer, text)
	params := bound.replaceText(bound.findParams(states), mask.show(text))
	return bound.fieldVisual.FindCaretRect(measurer, params, size, mask.findShownOffset(offset))
}

func (bound *boundText[M, D, T, P]) findSize(measurer M, width float32) m.Vec2 {
	return bound.measure(measurer, bound.params, width)
}

func (bound *boundText[M, D, T, P]) findTextSize(
	measurer M, states VisualStateFlags, width float32, ownSize m.Vec2,
) m.Vec2 {
	if bound.findParams(states) == &bound.params {
		return ownSize
	}
	return bound.measure(measurer, bound.makeParams(states), width)
}

func (bound *boundText[M, D, T, P]) appendSelectionRects(
	measurer M, states VisualStateFlags, size m.Vec2, from, to int, rects []m.Rect,
) []m.Rect {
	shownFrom := bound.mask.findShownOffset(from)
	shownTo := bound.mask.findShownOffset(to)
	return bound.fieldVisual.AppendSelectionRects(measurer, bound.makeParams(states), size, shownFrom, shownTo, rects)
}

func (bound *boundText[M, D, T, P]) drawSelection(drawing D, element DrawnElement[M, T]) {
	bound.fieldVisual.DrawSelection(drawing, element, bound.makeParams(element.VisualStates))
}

func (bound *boundText[M, D, T, P]) drawCaret(drawing D, element DrawnElement[M, T]) {
	bound.fieldVisual.DrawCaret(drawing, element, bound.makeParams(element.VisualStates))
}

// findMask answers how the field shows text, which need not be its own, nil where as it is.
func (bound *boundText[M, D, T, P]) findMask(measurer M, text string) *textMask {
	if bound.mask == nil || bound.mask.text == text {
		return bound.mask
	}
	return newTextMask(text, bound.mask.mask, bound.appendCharacterStarts(measurer, text, nil))
}

// findShownPlace answers the place in text that find answers from offset in text as it shows.
func (bound *boundText[M, D, T, P]) findShownPlace(
	measurer M, text string, offset int, find func(measurer M, params P, offset int) int,
) int {
	mask := bound.findMask(measurer, text)
	params := bound.replaceText(&bound.params, mask.show(text))
	return mask.findOffset(find(measurer, params, mask.findShownOffset(offset)))
}

// makeParams answers the params the text is shown with in states: those given for them, or
// else its own, with the field's own text as it shows either way.
func (bound *boundText[M, D, T, P]) makeParams(states VisualStateFlags) P {
	found := bound.findParams(states)
	if found == &bound.params {
		return bound.params
	}
	return bound.replaceText(found, bound.fieldVisual.Text(bound.params))
}

// measure answers the size of the text of params in a content box of width, of no width where it wraps
// at that.
func (bound *boundText[M, D, T, P]) measure(measurer M, params P, width float32) m.Vec2 {
	if visual, ok := bound.visual.(HeightForWidthVisual[M, P]); ok && bound.wraps {
		return m.Vec2{Y: visual.HeightForWidth(measurer, params, width)}
	}
	return bound.fieldVisual.DefaultSize(measurer, params)
}

// replaceText answers params with text in place of theirs, wrapping where the field's does.
func (bound *boundText[M, D, T, P]) replaceText(params *P, text string) P {
	return bound.fieldVisual.ReplaceText(*params, text, bound.wraps)
}
