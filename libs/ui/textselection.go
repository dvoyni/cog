package ui

// textSelection is where the caret is in a text, in bytes, and otherEnd the other end of what is
// selected, which is there too while nothing is.
type textSelection struct {
	caret    int
	otherEnd int
}

// makeCaretSelection answers the selection of nothing with the caret at offset.
func makeCaretSelection(offset int) textSelection {
	return textSelection{caret: offset, otherEnd: offset}
}

// from is where what is selected starts.
func (selection textSelection) from() int { return min(selection.caret, selection.otherEnd) }

// to is where what is selected ends.
func (selection textSelection) to() int { return max(selection.caret, selection.otherEnd) }

// extendTo answers the selection of what is selected and reached together, the caret being at the
// end of reached that is further from it.
func (selection textSelection) extendTo(reached textSelection) textSelection {
	if reached.from() < selection.from() {
		return textSelection{caret: reached.from(), otherEnd: selection.to()}
	}
	return textSelection{caret: max(reached.to(), selection.to()), otherEnd: selection.from()}
}

// cutTo answers the selection as it is in text.
func (selection textSelection) cutTo(text string) textSelection {
	return textSelection{caret: min(selection.caret, len(text)), otherEnd: min(selection.otherEnd, len(text))}
}
