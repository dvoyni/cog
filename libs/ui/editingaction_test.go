package ui_test

import (
	"slices"
	"strings"
	"testing"
	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// newEditingTypist answers a typist editing the field of newFieldTypist's, with the caret at the
// end of text.
func newEditingTypist(t *testing.T, text string) *typist {
	typist := newFieldTypist(t, text)
	typist.press(ui.ButtonLeft, 5, 5)
	typist.expectStep("start 1")
	return typist
}

// expectSelection fails the test unless the field with ID 1 is edited with its caret at caret and
// its text selected between from and to, as it is told, to the caret, and as it is shown.
func (typist *typist) expectSelection(doing string, caret, from, to int) {
	typist.t.Helper()
	gotFrom, gotTo, isEdited := typist.state.Selection(1)
	edit, _ := typist.findEdit(1)
	if !isEdited || gotTo != caret || min(gotFrom, gotTo) != from || max(gotFrom, gotTo) != to {
		typist.t.Errorf("%s: selected is from %d to %d (edited: %v), want between %d and %d, to %d", doing, gotFrom, gotTo, isEdited, from, to, caret)
	}
	if edit.CaretOffset != caret || edit.SelectionFrom != from || edit.SelectionTo != to {
		typist.t.Errorf("%s: shown are the caret at %d, selected from %d to %d, want %d, from %d to %d",
			doing, edit.CaretOffset, edit.SelectionFrom, edit.SelectionTo, caret, from, to)
	}
}

func TestTheKeysMoveTheCaret(t *testing.T) {
	const text = "ab, ce" + accent + "d  ef\nxyz ij"
	place := func(of string) int { return strings.Index(text, of) }
	moves := map[string]struct {
		from int
		key  int32
		want int
		// wantJumpingToStart is where it goes where a word jumps to the next one's start, want
		// where that is zero.
		wantJumpingToStart int
	}{
		"left":                           {from: 2, key: keyLeft, want: 1},
		"left over an accent":            {from: place("d "), key: keyLeft, want: place("e" + accent)},
		"left at the start":              {from: 0, key: keyLeft, want: 0},
		"left over a break":              {from: place("x"), key: keyLeft, want: place("\n")},
		"right":                          {from: 1, key: keyRight, want: 2},
		"right over an accent":           {from: place("e" + accent), key: keyRight, want: place("d ")},
		"right at the end":               {from: len(text), key: keyRight, want: len(text)},
		"a word left in a word":          {from: place("d "), key: keyWordLeft, want: place("ce")},
		"a word left at its start":       {from: place("ce"), key: keyWordLeft, want: 0},
		"a word left between words":      {from: place(" ef"), key: keyWordLeft, want: place("ce")},
		"a word left at the start":       {from: 0, key: keyWordLeft, want: 0},
		"a word left over a break":       {from: place("xyz"), key: keyWordLeft, want: place("ef")},
		"a word right in a word":         {from: 1, key: keyWordRight, want: 2, wantJumpingToStart: place("ce")},
		"a word right at its end":        {from: 2, key: keyWordRight, want: place("  ef"), wantJumpingToStart: place("ce")},
		"a word right at its start":      {from: place("ef"), key: keyWordRight, want: place("\n"), wantJumpingToStart: place("xyz")},
		"a word right from the last":     {from: place("ij"), key: keyWordRight, want: len(text)},
		"a word right at the end":        {from: len(text), key: keyWordRight, want: len(text)},
		"the line's left":                {from: 4, key: keyLineLeft, want: 0},
		"the line's right":               {from: 4, key: keyLineRight, want: place("\n")},
		"the line's start":               {from: place("yz"), key: keyHome, want: place("xyz")},
		"the line's end":                 {from: 0, key: keyEnd, want: place("\n")},
		"the last line's end":            {from: place("yz"), key: keyEnd, want: len(text)},
		"the line's start from its end":  {from: place("\n"), key: keyHome, want: 0},
		"the text's start":               {from: place("yz"), key: keyTextStart, want: 0},
		"the text's end":                 {from: 1, key: keyTextEnd, want: len(text)},
		"the text's end from there":      {from: len(text), key: keyTextEnd, want: len(text)},
		"a shortcut the field knows not": {from: 3, key: keyShortcut, want: 3},
	}
	for name, move := range moves {
		for _, jumpsToStart := range [...]bool{false, true} {
			typist := newEditingTypist(t, text)
			typist.state.SetWordJumpToStart(jumpsToStart)
			want := move.want
			if jumpsToStart && move.wantJumpingToStart != 0 {
				want = move.wantJumpingToStart
			}
			typist.putCaret(move.from)
			typist.tapKey(move.key)
			typist.expectStep()
			typist.expectSelection(name, want, want, want)

			typist.putCaret(move.from)
			typist.tapKeysWithShift(move.key)
			typist.expectStep()
			typist.expectSelection(name+" with Shift", want, min(move.from, want), max(move.from, want))
		}
	}
}

// putCaret puts the caret of the field with ID 1 at offset, with nothing selected.
func (typist *typist) putCaret(offset int) {
	typist.t.Helper()
	typist.tapKey(keyTextStart)
	for at := 0; at < offset; {
		typist.tapKey(keyRight)
		typist.expectStep()
		next, _, _ := typist.state.Selection(1)
		if next == at {
			typist.t.Fatalf("the caret does not get to %d", offset)
		}
		at = next
	}
	typist.expectStep()
}

// Without Shift a character's move leaves a selection at its side that way, and any other move
// goes on from the caret.
func TestAMoveWithoutShiftSelectsNothingAnyMore(t *testing.T) {
	const text = "ab cd ef gh"
	for name, move := range map[string]struct {
		key  int32
		want int
	}{
		"left":       {keyLeft, 3},
		"right":      {keyRight, 8},
		"word left":  {keyWordLeft, 0},
		"word right": {keyWordRight, 5},
		"home":       {keyHome, 0},
		"end":        {keyEnd, len(text)},
	} {
		typist := newEditingTypist(t, text)
		typist.putCaret(8)
		typist.tapKeysWithShift(keyWordLeft, keyWordLeft)
		typist.expectStep()
		typist.expectSelection("selected backwards", 3, 3, 8)
		typist.tapKey(move.key)
		typist.expectStep()
		typist.expectSelection(name, move.want, move.want, move.want)
	}
}

func TestTheSelectionGrowsAndShrinksFromWhereItStarted(t *testing.T) {
	typist := newEditingTypist(t, "abcdef")
	typist.putCaret(3)
	typist.tapKeysWithShift(keyLeft, keyLeft)
	typist.expectStep()
	typist.expectSelection("to the left", 1, 1, 3)
	typist.tapKeysWithShift(keyEnd)
	typist.expectStep()
	typist.expectSelection("to the end", 6, 3, 6)
	typist.tapKeysWithShift(keyLeft, keyLeft, keyLeft)
	typist.expectStep()
	typist.expectSelection("back", 3, 3, 3)
}

func TestSelectingAllSelectsTheWholeText(t *testing.T) {
	typist := newEditingTypist(t, "ab\ncd")
	typist.tapKeys(keyLeft, keySelectAll)
	typist.expectStep()
	typist.expectSelection("all", 5, 0, 5)
	typist.tapKeysWithShift(keyLeft)
	typist.expectStep()
	typist.expectSelection("less of it", 4, 0, 4)
	typist.tapKey(keySelectAll)
	typist.tapKey(keyLeft)
	typist.expectStep()
	typist.expectSelection("none", 0, 0, 0)
}

// Arrows go the way they point, and so the other way through text that reads right to left, where
// Home and Backspace, which point nowhere, do as ever.
func TestArrowsAreMirroredInAParagraphThatReadsRightToLeft(t *testing.T) {
	const text = "ab cd ef"
	for name, move := range map[string]struct {
		key     int32
		want    int
		deletes string
	}{
		"left":           {key: keyLeft, want: 5},
		"right":          {key: keyRight, want: 3},
		"a word left":    {key: keyWordLeft, want: 5},
		"a word right":   {key: keyWordRight, want: 3},
		"the line left":  {key: keyLineLeft, want: len(text)},
		"the line right": {key: keyLineRight, want: 0},
		"home":           {key: keyHome, want: 0},
		"end":            {key: keyEnd, want: len(text)},
		"backspace":      {key: keyBackspace, want: 3, deletes: "ab d ef"},
		"delete":         {key: keyDelete, want: 4, deletes: "ab c ef"},
	} {
		typist := newTypist(t, map[gameID]string{1: text}, func(tree *tree, texts map[gameID]string) []element {
			return []element{tree.TextField(1, fieldVisual{}, fieldParams{text: texts[1], isRightToLeft: true}).Width(100)}
		})
		typist.press(ui.ButtonLeft, 5, 5)
		typist.tapKeys(keyHome, keyLeft, keyLeft, keyLeft, keyLeft)
		typist.expectStep("start 1")
		typist.tapKey(move.key)
		if move.deletes != "" {
			typist.expectStep("edit 1 " + move.deletes)
		} else {
			typist.expectStep()
		}
		typist.expectSelection(name, move.want, move.want, move.want)
		if move.deletes != "" {
			continue
		}

		// Of a selection, a character's move leaves the side it points to.
		typist.tapKeys(keyHome, keyLeft)
		typist.tapKeysWithShift(keyLeft, keyLeft)
		typist.tapKey(move.key)
		typist.expectStep()
		if want, ok := map[string]int{"left": 3, "right": 1}[name]; ok {
			typist.expectSelection(name+" of a selection", want, want, want)
		}
	}
}

func TestDeletingByWordAndByLine(t *testing.T) {
	const text = "ab, cd  ef"
	for name, deletion := range map[string]struct {
		from  int
		key   int32
		want  string
		caret int
		// wantJumpingToStart is what is left where a word jumps to the next one's start, want where
		// that is empty.
		wantJumpingToStart string
	}{
		"a word backward":          {from: 5, key: keyWordBackspace, want: "ab, d  ef", caret: 4},
		"a word between words":     {from: 7, key: keyWordBackspace, want: "ab,  ef", caret: 4},
		"a word forward":           {from: 4, key: keyWordDelete, want: "ab,   ef", caret: 4, wantJumpingToStart: "ab, ef"},
		"a word forward at an end": {from: 6, key: keyWordDelete, want: "ab, cd", caret: 6, wantJumpingToStart: "ab, cdef"},
		"to the line's start":      {from: 6, key: keyLineBackspace, want: "  ef", caret: 0},
	} {
		for _, jumpsToStart := range [...]bool{false, true} {
			typist := newEditingTypist(t, text)
			typist.state.SetWordJumpToStart(jumpsToStart)
			typist.putCaret(deletion.from)
			typist.tapKey(deletion.key)
			want := deletion.want
			if jumpsToStart && deletion.wantJumpingToStart != "" {
				want = deletion.wantJumpingToStart
			}
			typist.expectStep("edit 1 " + want)
			typist.expectSelection(name, deletion.caret, deletion.caret, deletion.caret)
		}
	}
	typist := newEditingTypist(t, text)
	typist.tapKey(keyWordDelete)
	typist.tapKeys(keyHome, keyWordBackspace, keyLineBackspace)
	typist.expectStep()
}

func TestWhatIsSelectedIsReplacedByWhatIsTypedAndRemovedByAnyDeletion(t *testing.T) {
	for name, change := range map[string]struct {
		change func(typist *typist)
		want   string
		caret  int
	}{
		"typed":                  {func(typist *typist) { typist.typeText("x") }, "axef", 2},
		"backspace":              {func(typist *typist) { typist.tapKey(keyBackspace) }, "aef", 1},
		"delete":                 {func(typist *typist) { typist.tapKey(keyDelete) }, "aef", 1},
		"a word backward":        {func(typist *typist) { typist.tapKey(keyWordBackspace) }, "aef", 1},
		"a word forward":         {func(typist *typist) { typist.tapKey(keyWordDelete) }, "aef", 1},
		"to the line's start":    {func(typist *typist) { typist.tapKey(keyLineBackspace) }, "aef", 1},
		"a backspace with Shift": {func(typist *typist) { typist.tapKeysWithShift(keyBackspace) }, "aef", 1},
	} {
		for _, selectsForward := range [...]bool{false, true} {
			typist := newEditingTypist(t, "abcdef")
			typist.putCaret(1)
			if selectsForward {
				typist.tapKeysWithShift(keyRight, keyRight, keyRight)
			} else {
				typist.tapKeys(keyRight, keyRight, keyRight)
				typist.tapKeysWithShift(keyLeft, keyLeft, keyLeft)
			}
			typist.expectStep()
			change.change(typist)
			typist.expectStep("edit 1 " + change.want)
			typist.expectSelection(name, change.caret, change.caret, change.caret)
		}
	}
}

func TestHeldKeysMoveAndSelectAgainAsTheyAreRepeated(t *testing.T) {
	typist := newEditingTypist(t, "abcdef")
	typist.pressKey(keyLeft)
	typist.repeatKey(keyLeft)
	typist.repeatKey(keyLeft)
	typist.expectStep()
	typist.expectSelection("held", 3, 3, 3)
	typist.repeatKey(keyLeft)
	typist.events[len(typist.events)-1].IsShiftHeld = true
	typist.expectStep()
	typist.expectSelection("held with Shift", 2, 2, 3)
	typist.pressKey(keyWordBackspace)
	typist.repeatKey(keyWordBackspace)
	typist.expectStep("edit 1 abdef", "edit 1 def")
}

// What is done in one update is done to what was typed before in it.
func TestWhatIsTypedMovedAndSelectedInOneUpdateIsDoneInItsOrder(t *testing.T) {
	typist := newEditingTypist(t, "")
	typist.typeText("one two")
	typist.tapKeysWithShift(keyWordLeft)
	typist.typeText("2")
	typist.tapKeys(keyHome)
	typist.typeText("<")
	typist.tapKeys(keySelectAll, keyRight)
	typist.typeText(">")
	told := typist.step()
	if want := "edit 1 <one 2>"; told[len(told)-1] != want {
		t.Errorf("told of %q, want %q last", told, want)
	}
}

// Such a key may type a character all the same, as a letter with a Mac's Command does.
func TestAKeyThatDoesAnythingInAFieldTypesNothing(t *testing.T) {
	typist := newEditingTypist(t, "ab")
	typist.pressKey(keySelectAll)
	typist.typeText("a")
	typist.pressKey(keyShortcut)
	typist.typeText("c")
	typist.expectStep()
	typist.expectSelection("a shortcut", 2, 0, 2)
	// Another key types, and so does what is typed with no key held, as an input method's is.
	typist.pressKey(keyW)
	typist.typeText("w")
	typist.releaseKey(keyW)
	typist.tapKey(keyShortcut)
	typist.typeText("é")
	typist.expectStep("edit 1 w", "edit 1 wé")
	// It is until any key's release, as that of a key held with Command may go unseen.
	typist.pressKey(keyShortcut)
	typist.releaseKey(keyS)
	typist.typeText("!")
	typist.expectStep("edit 1 wé!")
	typist.tapKey(keyBackspace)
	typist.expectStep("edit 1 wé")
	// The key has no modifier any more, though its release was not seen.
	typist.pressKey(keyW)
	typist.events[len(typist.events)-1].EditingAction = ui.EditingActionShortcut
	typist.repeatKey(keyW)
	typist.typeText("w")
	typist.expectStep("edit 1 wéw")
}

func TestEscapeEndsEditingAsCancelDoes(t *testing.T) {
	typist := newTypist(t, map[gameID]string{}, func(tree *tree, texts map[gameID]string) []element {
		return []element{tree.Overlay(declareField(tree, 1, "a"), tree.Button(2).Top(30)).ID(9).KeepFocusInside()}
	})
	typist.expectStep("in 1")
	typist.press(ui.ButtonLeft, 5, 5)
	typist.expectStep("start 1")
	// The key was held before, so its press was another's.
	typist.repeatKey(keyEscape)
	typist.expectStep()
	typist.releaseKey(keyEscape)
	typist.pressKey(keyEscape)
	typist.pressActionByKey(ui.NavigationDismiss, keyEscape)
	typist.typeText("x")
	typist.expectStep("end 1")
	typist.expectEditing(0)
	typist.expectFocused(1)
	typist.releaseKey(keyEscape)
	typist.pressKey(keyEscape)
	typist.pressActionByKey(ui.NavigationDismiss, keyEscape)
	typist.expectStep("dismiss 9")

	// Navigation is in use, so the focused look shows and the next direction moves focus.
	typist.press(ui.ButtonLeft, 5, 5)
	typist.tapKey(keyEscape)
	typist.tap(ui.NavigationDown)
	typist.expectStep("start 1", "end 1", "out 1", "in 2")
}

// pressActionByKey presses action by key, whose own press came before.
func (p *player) pressActionByKey(action ui.NavigationAction, key int32) {
	p.pressAction(action)
	p.events[len(p.events)-1].Key = key
}

func TestEscapeGivesFocusBackAndDoesNothingElsewhere(t *testing.T) {
	typist := newFieldTypist(t, "a")
	typist.tapKey(keyEscape)
	typist.click(ui.ButtonLeft, 5, 5)
	typist.expectStep("start 1", "click 1", "in 1")
	typist.tapKeys(keyEscape, keyEscape)
	typist.expectStep("end 1", "out 1")
	typist.expectNoFocus()
}

// The game's text is shorter than where the selection is, until it is not.
func TestASelectionKeepsItsPlaceWhileTheTextIsShorter(t *testing.T) {
	typist := newEditingTypist(t, "abcdef")
	typist.tapKeys(keyLeft)
	typist.tapKeysWithShift(keyLeft, keyLeft)
	typist.expectStep()
	typist.expectSelection("selected", 3, 3, 5)
	typist.texts[1] = "abcd"
	typist.layOut()
	typist.step()
	typist.expectSelection("cut", 3, 3, 4)
	typist.texts[1] = "ab"
	typist.layOut()
	typist.step()
	typist.expectSelection("gone", 2, 2, 2)
	typist.texts[1] = "abcdefg"
	typist.layOut()
	typist.step()
	typist.expectSelection("back", 3, 3, 5)

	// What the player selects starts where it shows.
	typist.texts[1] = "ab"
	typist.layOut()
	typist.tapKeysWithShift(keyLeft)
	typist.expectStep()
	typist.texts[1] = "abcdef"
	typist.layOut()
	typist.step()
	typist.expectSelection("selected anew", 1, 1, 2)
}

// The game's text has a character where a byte of the caret's was.
func TestASelectionInsideACharacterStartsWithIt(t *testing.T) {
	typist := newEditingTypist(t, "ab")
	typist.tapKeys(keyHome, keyRight)
	typist.expectStep()
	typist.texts[1] = "é-"
	typist.layOut()
	typist.tapKeysWithShift(keyRight)
	typist.expectStep()
	typist.expectSelection("selected", 2, 0, 2)
}

func TestSelectionAnswersOfAFieldEditedAlone(t *testing.T) {
	typist := newFieldTypist(t, "ab")
	if _, _, isEdited := typist.state.Selection(1); isEdited {
		t.Error("a field not edited has a selection")
	}
	typist.press(ui.ButtonLeft, 5, 5)
	typist.tapKey(keySelectAll)
	typist.expectStep("start 1")
	if _, _, isEdited := typist.state.Selection(3); isEdited {
		t.Error("another field than the one edited has a selection")
	}
	typist.tapKey(keyEnter)
	typist.expectStep("submit 1", "end 1")
	if from, to, isEdited := typist.state.Selection(1); isEdited || from != 0 || to != 0 {
		t.Errorf("a field edited no more has a selection from %d to %d", from, to)
	}
	// Edited again, it is started at the end.
	typist.press(ui.ButtonLeft, 5, 5)
	typist.expectStep("start 1")
	typist.expectSelection("edited again", 2, 2, 2)
}

func TestTheSelectionIsDrawnUnderTheTextOnceForEachLine(t *testing.T) {
	typist := newTypist(t, map[gameID]string{1: "abc\nde"}, func(tree *tree, texts map[gameID]string) []element {
		return []element{
			declareField(tree, 1, texts[1]).Padding(5).Material(material{"material"}).Visual(pictureVisual{}, pictureParams{name: "background"}),
			declareField(tree, 2, "xyz").Top(50).Selection(pictureVisual{}, pictureParams{name: "selection"}),
		}
	})
	typist.press(ui.ButtonLeft, 10, 10)
	typist.tapKeys(keyLeft, keyTextStart, keyRight)
	typist.tapKeysWithShift(keyTextEnd)
	typist.step()
	notes := typist.draw()
	params := fieldParams{text: "abc\nde"}
	want := []any{pictureParams{name: "background"}, defaultSelection{params}, defaultSelection{params}, params, defaultCaret{params}, fieldParams{text: "xyz"}}
	if drawn := findDrawn(notes); !slices.Equal(drawn, want) {
		t.Fatalf("drawn are %+v, want %+v", drawn, want)
	}
	// The break is as wide as any character.
	for index, box := range [...]m.Rect{{X: 15, Y: 5, Width: 20, Height: 20}, {X: 45, Y: 5, Width: 20, Height: 20}} {
		drawn := notes[1+index].element
		if drawn.Box != box || drawn.ContentBox != box || drawn.MeasuredWidth != 20 || drawn.Material.name != "material" ||
			drawn.VisualStates&ui.VisualStateFlagEditing == 0 {
			t.Errorf("stretch %d of the selection is drawn as %+v, want it over %v", index, drawn, box)
		}
	}

	typist.press(ui.ButtonLeft, 5, 55)
	typist.tapKeysWithShift(keyLeft)
	typist.step()
	notes = typist.draw()
	own := fieldParams{text: "xyz"}
	want = []any{pictureParams{name: "background"}, params, pictureParams{name: "selection"}, own, defaultCaret{own}}
	if drawn := findDrawn(notes); !slices.Equal(drawn, want) || notes[2].element.Box != (m.Rect{X: 20, Y: 50, Width: 10, Height: 20}) {
		t.Errorf("drawn are %+v, want %+v", notes, want)
	}
}

// findDrawn answers the params of notes.
func findDrawn(notes []drawingNote) []any {
	var drawn []any
	for _, note := range notes {
		drawn = append(drawn, note.params)
	}
	return drawn
}

func TestTheSelectionIsMovedWithTheTextAndCutToTheField(t *testing.T) {
	typist := makeScrollingTypist(t, 15, false)
	typist.press(ui.ButtonLeft, 10, 10)
	typist.tapKey(keySelectAll)
	typist.step()
	edit, _ := typist.findEdit(1)
	if want := []m.Rect{{Y: 5, Width: 104, Height: 20}}; edit.Scroll != 51 || !slices.Equal(edit.SelectionBoxes, want) {
		t.Errorf("the selection, the text moved by %v, lies at %v, want %v", edit.Scroll, edit.SelectionBoxes, want)
	}

	// A text that starts where its field ends does not show.
	for _, paddingTop := range [...]float32{20, 30} {
		typist = newTypist(t, map[gameID]string{1: "a"}, func(tree *tree, texts map[gameID]string) []element {
			return []element{declareField(tree, 1, texts[1]).MaxHeight(10).PaddingTop(paddingTop)}
		})
		typist.press(ui.ButtonLeft, 5, 5)
		typist.tapKey(keySelectAll)
		typist.step()
		edit, _ = typist.findEdit(1)
		if edit.SelectionTo != 1 || len(edit.SelectionBoxes) != 0 {
			t.Errorf("a selection outside its field lies at %v", edit.SelectionBoxes)
		}
	}
}

// Its sides are rounded alike, so stretches that meet do, and the caret is as high as it.
func TestTheSelectionLiesOnWholePixels(t *testing.T) {
	tree := newTree()
	tree.SetPixelsPerUnit(1.32)
	tree.Add(0, declareField(tree, 1, "abc").Height(20.4))
	tree.LayOut(m.Rect{X: 10, Width: 800, Height: 600}, measurer{})
	placed := placeLaidOutTree(tree, screen, tree.AppendVisualLayers(nil))
	placed.PointsToUnits = m.Translation2x3(10, 0)
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.tapKeys(keyHome, keyRight)
	player.tapKeysWithShift(keyRight)
	player.update(placed)
	player.state.SettleTextFields([]placedTree{placed}, measurer{})

	edit, _ := findInspected(t, tree.Inspect(nil), 1).Edit.Get()
	// It is from 13.2 pixels to 26.4, and from 0.3 to 26.7, in a field of 26.9 made 27 high.
	want := m.Rect{X: 10 + 13/1.32, Width: 13 / 1.32, Height: 27 / 1.32}
	if len(edit.SelectionBoxes) != 1 || !isNear(edit.SelectionBoxes[0], want) || edit.CaretBox.Y != edit.SelectionBoxes[0].Y || edit.CaretBox.Height != edit.SelectionBoxes[0].Height {
		t.Errorf("the selection lies at %v and the caret at %v, want the selection at %v", edit.SelectionBoxes, edit.CaretBox, want)
	}
}

// isNear is whether rect is want but for rounding.
func isNear(rect, want m.Rect) bool {
	const tolerance = 1e-4
	isClose := func(left, right float32) bool { return left-right < tolerance && right-left < tolerance }
	return isClose(rect.X, want.X) && isClose(rect.Y, want.Y) && isClose(rect.Width, want.Width) && isClose(rect.Height, want.Height)
}

func TestTheSelectionGoesByTheParamsOfTheStates(t *testing.T) {
	typist := newTypist(t, map[gameID]string{1: "ab"}, func(tree *tree, texts map[gameID]string) []element {
		return []element{declareField(tree, 1, texts[1]).TextStateParams(ui.VisualStateFlagEditing, fieldParams{text: "other", size: 20})}
	})
	typist.press(ui.ButtonLeft, 5, 5)
	typist.tapKeysWithShift(keyLeft)
	typist.step()
	edit, _ := typist.findEdit(1)
	if want := []m.Rect{{X: 20, Width: 20, Height: 20}}; !slices.Equal(edit.SelectionBoxes, want) {
		t.Errorf("the selection lies at %v, want %v", edit.SelectionBoxes, want)
	}
	if drawn := findDrawn(typist.draw()); drawn[0] != (defaultSelection{fieldParams{text: "ab", size: 20}}) {
		t.Errorf("drawn are %+v", drawn)
	}
}

func TestTheCaretIsSolidAsItIsMoved(t *testing.T) {
	for _, key := range [...]int32{keyLeft, keySelectAll} {
		typist := newEditingTypist(t, "ab")
		typist.timePassed = 600 * time.Millisecond
		typist.expectStep()
		if edit, _ := typist.findEdit(1); edit.IsCaretShown {
			t.Fatal("the caret does not blink")
		}
		typist.timePassed = 10 * time.Millisecond
		typist.tapKey(key)
		typist.expectStep()
		if edit, _ := typist.findEdit(1); !edit.IsCaretShown {
			t.Error("the caret moved does not show")
		}
	}
}

func TestAnInspectionKeepsWhereTheSelectionLay(t *testing.T) {
	typist := newEditingTypist(t, "ab\ncd")
	typist.tapKey(keySelectAll)
	typist.step()
	inspected := findInspected(t, typist.trees[0].Tree.Inspect(nil), 1)
	const want = "edited, the caret before byte 5, at (50, 0) 1×20, bytes 0 to 5 selected at (0, 0) 20×20 and (30, 0) 20×20"
	if text := inspected.String(); !strings.HasSuffix(text, want) {
		t.Errorf("the field is inspected as\n%s\nwant it to end in %s", text, want)
	}
	tree := typist.trees[0].Tree
	tree.Reset()
	tree.Add(0, declareField(tree, 1, "abcdefgh"))
	typist.trees = []placedTree{placeTree(tree)}
	typist.state.SettleTextFields(typist.trees, measurer{})
	if edit, _ := inspected.Edit.Get(); edit.SelectionBoxes[0] != (m.Rect{Width: 20, Height: 20}) {
		t.Errorf("another layout has the inspection's selection lie at %v", edit.SelectionBoxes)
	}
	if edit, _ := typist.findEdit(1); !slices.Equal(edit.SelectionBoxes, []m.Rect{{Width: 50, Height: 20}}) {
		t.Errorf("laid out anew, the selection lies at %v", edit.SelectionBoxes)
	}
}
