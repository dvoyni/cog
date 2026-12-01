package ui

import (
	"math"
	"sort"
	"strings"
	"unicode"
	"unicode/utf8"

	"github.com/dvoyni/cog/libs/m"
)

// editedText is the text of a text field as the update's input has changed it, which what the
// player does goes through. A place in it is told in bytes.
type editedText[M, D, T any] struct {
	text     string
	measurer M
	// field is the field, states its states, size that of its content box, and shownHeight how high
	// what shows of that is, both in units.
	field       *textField[M, D, T]
	states      VisualStateFlags
	size        m.Vec2
	shownHeight float32
	// jumpsToWordStart is whether going forward by a word goes to where the next one starts,
	// and not to where one ends.
	jumpsToWordStart bool
	// movesToTextEnd is whether going up from the first line goes to the text's start, and down
	// from the last to its end.
	movesToTextEnd bool
}

// findCharacter answers where the character that offset is in or before starts, the text's length
// where offset is there or past it.
func (edited *editedText[M, D, T]) findCharacter(offset int) int {
	if offset >= len(edited.text) {
		return len(edited.text)
	}
	return edited.findCharacterBeside(edited.findCharacterBeside(offset, true), false)
}

// findSelection answers selection, which may reach past the text's end or into a character, as it
// is in the text.
func (edited *editedText[M, D, T]) findSelection(selection textSelection) textSelection {
	selection.caret = edited.findCharacter(selection.caret)
	selection.otherEnd = edited.findCharacter(selection.otherEnd)
	return selection
}

// findSelectionAt answers what a press at point of the field's content box, with its text not
// scrolled, selects, being the clickCount-th of as many clicks: nothing, with the caret there, or
// the word that point is in, the one before it where it is in none, or from the third on the line.
// The caret is at its end.
func (edited *editedText[M, D, T]) findSelectionAt(point m.Vec2, clickCount int) textSelection {
	if clickCount == 1 {
		return makeCaretSelection(edited.field.text.findPlaceAt(edited.measurer, edited.states, edited.text, edited.size, point))
	}
	character := edited.field.text.findCharacterUnder(edited.measurer, edited.states, edited.text, edited.size, point)
	if clickCount > 2 {
		from, to, _ := edited.findLine(character)
		return textSelection{caret: to, otherEnd: from}
	}
	from := edited.findWordBeside(edited.findCharacterBeside(character, true), false)
	to := edited.field.text.findNextWordEnd(edited.measurer, edited.text, from)
	return textSelection{caret: to, otherEnd: from}
}

// move answers what selection becomes as action moves the caret and, where it selects, leaves the
// other end. Where it does not, a move by a character leaves a selection at its end that way.
func (edited *editedText[M, D, T]) move(selection textSelection, action EditingAction, selects bool) textSelection {
	isByCharacter := action == EditingActionMoveLeft || action == EditingActionMoveRight
	switch {
	case action == EditingActionSelectAll:
		return textSelection{caret: len(edited.text)}
	case action == EditingActionMoveUp || action == EditingActionMoveDown || action.isMoveByPage():
		return edited.moveByLines(selection, action, selects)
	case selects:
		return textSelection{caret: edited.findDestination(action, selection.caret), otherEnd: selection.otherEnd}
	case selection.caret == selection.otherEnd || !isByCharacter:
		return makeCaretSelection(edited.findDestination(action, selection.caret))
	case edited.goesForward(selection.caret, action == EditingActionMoveRight):
		return makeCaretSelection(selection.to())
	}
	return makeCaretSelection(selection.from())
}

// moveByLines is move for a move up or down, which action is.
func (edited *editedText[M, D, T]) moveByLines(selection textSelection, action EditingAction, selects bool) textSelection {
	caret, text := edited.findCaretRect(selection.caret)
	isDown := action == EditingActionMoveDown || action == EditingActionMovePageDown
	distance := caret.Height
	if action.isMoveByPage() {
		distance *= max(float32(math.Floor(float64(edited.shownHeight/caret.Height))), 1)
	}
	if !isDown {
		distance = -distance
	}
	point := m.Vec2{X: selection.lineMoveX.Or(caret.X), Y: caret.Y + caret.Height/2 + distance}
	if action.isMoveByPage() {
		point.Y = m.Clamp(point.Y, text.Y+caret.Height/2, text.Y+text.Height-caret.Height/2)
	}
	destination := selection.caret
	switch {
	case point.Y > caret.Y && point.Y < caret.Y+caret.Height:
		// A page leads nowhere from the first line, or the last.
	case point.Y > text.Y && point.Y < text.Y+text.Height:
		destination = edited.findPlaceOnLine(point)
	case edited.movesToTextEnd && isDown:
		destination = len(edited.text)
	case edited.movesToTextEnd:
		destination = 0
	}
	moved := textSelection{caret: destination, otherEnd: selection.otherEnd, lineMoveX: m.Some(point.X)}
	if !selects {
		moved.otherEnd = destination
	}
	return moved
}

// findPlaceOnLine answers the place nearest across to point on the line point is on, which the one
// behind the last character of a line that wraps with no space is not.
func (edited *editedText[M, D, T]) findPlaceOnLine(point m.Vec2) int {
	place := edited.field.text.findPlaceAt(edited.measurer, edited.states, edited.text, edited.size, point)
	if caret, _ := edited.findCaretRect(place); caret.Y > point.Y {
		return edited.findCharacterBeside(place, false)
	}
	return place
}

// change has the text be changed, with selection in it, by a deletion, which action is, or with
// EditingActionNone by inserting inserted, and answers the selection after that, and whether
// anything changed.
func (edited *editedText[M, D, T]) change(
	selection textSelection, action EditingAction, inserted string,
) (textSelection, bool) {
	selection = edited.findSelection(selection)
	switch {
	case action == EditingActionNone:
		inserted = edited.findInsertable(selection, inserted)
		if inserted == "" {
			return selection, false
		}
	case selection.caret == selection.otherEnd:
		selection.otherEnd = edited.findDestination(action, selection.caret)
		if selection.caret == selection.otherEnd {
			return selection, false
		}
	}
	from := selection.from()
	edited.text = edited.text[:from] + inserted + edited.text[selection.to():]
	return makeCaretSelection(from + len(inserted)), true
}

// findInsertable answers what of inserted the field takes in place of selection.
func (edited *editedText[M, D, T]) findInsertable(selection textSelection, inserted string) string {
	inserted = strings.Map(func(character rune) rune {
		if !edited.canHold(character) || edited.field.allowsRune != nil && !edited.field.allowsRune(character) {
			return -1
		}
		return character
	}, inserted)
	maxLength, isLimited := edited.field.maxLength.Get()
	if !isLimited {
		return inserted
	}
	from := selection.from()
	var starts []int
	for inserted != "" {
		text := edited.text[:from] + inserted + edited.text[selection.to():]
		starts = edited.field.text.appendCharacterStarts(edited.measurer, text, starts[:0])
		excess := len(starts) - maxLength
		if excess <= 0 {
			break
		}
		// Characters of inserted alone are left out, the last first, each whole.
		first := sort.SearchInts(starts, from)
		kept := sort.SearchInts(starts, from+len(inserted)) - excess
		if kept < first {
			return ""
		}
		inserted = inserted[:starts[kept]-from]
	}
	return inserted
}

// findDestination answers where action, a move or a deletion, goes from offset.
func (edited *editedText[M, D, T]) findDestination(action EditingAction, offset int) int {
	switch action {
	case EditingActionMoveLeft, EditingActionMoveRight:
		return edited.findCharacterBeside(offset, edited.goesForward(offset, action == EditingActionMoveRight))
	case EditingActionMoveWordLeft, EditingActionMoveWordRight:
		return edited.findWordBeside(offset, edited.goesForward(offset, action == EditingActionMoveWordRight))
	case EditingActionMoveLineLeft, EditingActionMoveLineRight:
		return edited.findLineSide(offset, edited.goesForward(offset, action == EditingActionMoveLineRight))
	case EditingActionDeleteBackward, EditingActionDeleteForward:
		return edited.findCharacterBeside(offset, action == EditingActionDeleteForward)
	case EditingActionDeleteWordBackward, EditingActionDeleteWordForward:
		return edited.findWordBeside(offset, action == EditingActionDeleteWordForward)
	case EditingActionMoveToLineStart, EditingActionMoveToLineEnd, EditingActionDeleteToLineStart:
		return edited.findLineSide(offset, action == EditingActionMoveToLineEnd)
	case EditingActionMoveToTextEnd:
		return len(edited.text)
	}
	return 0
}

// goesForward is whether going to the right, or to the left, from offset goes on in the text's
// reading order, which the paragraph of the line it is on decides.
func (edited *editedText[M, D, T]) goesForward(offset int, isRight bool) bool {
	_, _, isRightToLeft := edited.findLine(offset)
	return isRight != isRightToLeft
}

// findCharacterBeside answers where the next character after offset starts, or the one before it.
func (edited *editedText[M, D, T]) findCharacterBeside(offset int, isForward bool) int {
	if isForward {
		return edited.field.text.findNextCharacter(edited.measurer, edited.text, offset)
	}
	return edited.field.text.findPreviousCharacter(edited.measurer, edited.text, offset)
}

// findWordBeside answers where going by a word leads from offset.
func (edited *editedText[M, D, T]) findWordBeside(offset int, isForward bool) int {
	switch {
	case !isForward:
		return edited.field.text.findPreviousWordStart(edited.measurer, edited.text, offset)
	case edited.jumpsToWordStart:
		return edited.field.text.findNextWordStart(edited.measurer, edited.text, offset)
	}
	return edited.field.text.findNextWordEnd(edited.measurer, edited.text, offset)
}

// findLineSide answers where the line that offset is on ends, or starts.
func (edited *editedText[M, D, T]) findLineSide(offset int, isEnd bool) int {
	from, to, _ := edited.findLine(offset)
	if isEnd {
		return to
	}
	return from
}

// findLine answers where the line that offset is on starts and ends, and whether its paragraph
// reads right to left.
func (edited *editedText[M, D, T]) findLine(offset int) (from, to int, isRightToLeft bool) {
	return edited.field.text.findLine(edited.measurer, edited.states, edited.text, edited.size, offset)
}

// findCaretRect answers where a caret stands at offset, and where the text lies.
func (edited *editedText[M, D, T]) findCaretRect(offset int) (caret, text m.Rect) {
	return edited.field.text.findCaretRect(edited.measurer, edited.states, edited.text, edited.size, offset)
}

// canHold is whether character may be inserted in the text: one that can be typed, or a line break
// where the field is multi-line.
func (edited *editedText[M, D, T]) canHold(character rune) bool {
	return isTypable(character) || character == '\n' && edited.field.text.isMultiline()
}

// isTypable is whether character can be typed: any but a control character or a line break.
func isTypable(character rune) bool {
	return utf8.ValidRune(character) && !unicode.In(character, unicode.Cc, unicode.Zl, unicode.Zp)
}
