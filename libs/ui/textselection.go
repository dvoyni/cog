package ui

import "github.com/dvoyni/cog/libs/m"

// textSelection is where the caret is in a text, in bytes, and otherEnd the other end of what is
// selected, which is there too while nothing is.
type textSelection struct {
	caret    int
	otherEnd int
	// lineMoveX is how far from the left of the field's content box the first of several moves up or
	// down started, which the next goes by, absent where the last move was no such one.
	lineMoveX m.Maybe[float32]
}

// makeCaretSelection answers the selection of nothing with the caret at offset.
func makeCaretSelection(offset int) textSelection {
	return textSelection{caret: offset, otherEnd: offset}
}

// from is where what is selected starts.
func (selection textSelection) from() int { return min(selection.caret, selection.otherEnd) }

// to is where what is selected ends.
func (selection textSelection) to() int { return max(selection.caret, selection.otherEnd) }

// extendTo answers the selection of what is selected and reached together, the caret being at its
// start where reached is further only there.
func (selection textSelection) extendTo(reached textSelection) textSelection {
	from := min(reached.from(), selection.from())
	to := max(reached.to(), selection.to())
	if from < selection.from() && to == selection.to() {
		return textSelection{caret: from, otherEnd: to}
	}
	return textSelection{caret: to, otherEnd: from}
}

// cutTo answers the selection as it is in text.
func (selection textSelection) cutTo(text string) textSelection {
	return textSelection{caret: min(selection.caret, len(text)), otherEnd: min(selection.otherEnd, len(text))}
}
