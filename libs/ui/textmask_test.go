package ui_test

import (
	"strings"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// newMaskedTypist answers a typist editing a field masked by mask, with ID 1, of text at (0, 0), 100
// units by 20, with the caret at the end.
func newMaskedTypist(t *testing.T, text string, mask rune) *typist {
	return newSetUpTypist(t, text, func(field element) element { return field.Mask(mask) })
}

// expectDrawnText fails the test unless the field draws want, where it is edited with a caret.
func (typist *typist) expectDrawnText(want string) {
	typist.t.Helper()
	found := ""
	for _, note := range typist.draw() {
		if params, ok := note.params.(fieldParams); ok {
			found = params.text
		}
	}
	if found != want {
		typist.t.Errorf("the field draws %q, want %q", found, want)
	}
}

// What the game is told of and declares is the text itself, and so is every place in it.
func TestAMaskedFieldShowsEachCharacterAsOneRune(t *testing.T) {
	typist := newMaskedTypist(t, "pé"+"e"+accent+" x", '•')
	typist.expectDrawnText("•••••")
	typist.expectCaret(8, 50)
	typist.typeText("z")
	typist.expectStep("edit 1 pé" + "e" + accent + " xz")
	typist.expectDrawnText("••••••")
	typist.expectCaret(9, 60)
	typist.tapKeys(keyHome, keyRight, keyRight, keyRight)
	typist.expectStep()
	typist.expectCaret(6, 30)
	typist.tapKeys(keyBackspace)
	typist.expectStep("edit 1 pé xz")
	typist.expectDrawnText("•••••")
	typist.expectCaret(3, 20)
}

func TestAMaskedFieldWithNoTextShowsNone(t *testing.T) {
	typist := newMaskedTypist(t, "", '•')
	typist.expectDrawnText("")
	typist.expectCaret(0, 0)
	typist.tapKeys(keyWordLeft, keyWordRight, keyBackspace, keyHome, keyEnd, keyDelete)
	typist.expectStep()
	typist.typeText("a")
	typist.expectStep("edit 1 a")
	typist.expectDrawnText("•")
}

// The text of a break would tell where it is, as its words would.
func TestAMaskedFieldHidesItsWordsAndItsBreaks(t *testing.T) {
	for mask, jumpsToWordStart := range map[rune]bool{'•': true, '*': false} {
		name := string(mask)
		typist := newMaskedTypist(t, "é ab\ncd", mask)
		typist.state.SetWordJumpToStart(jumpsToWordStart)
		typist.expectDrawnText(strings.Repeat(string(mask), 7))
		typist.tapKeys(keyWordLeft)
		typist.expectStep()
		typist.expectSelection("a word left "+name, 0, 0, 0)
		typist.tapKeys(keyWordRight)
		typist.expectStep()
		typist.expectSelection("a word right "+name, 8, 8, 8)
		typist.tapKeys(keyHome)
		typist.expectStep()
		typist.expectSelection("home "+name, 0, 0, 0)
		typist.tapKeys(keyEnd)
		typist.expectStep()
		typist.expectSelection("end "+name, 8, 8, 8)
	}
}

// The words and the line are those of what the update's input has made of the text.
func TestAMaskedFieldGoesByTheTextOfTheUpdatesInput(t *testing.T) {
	typist := newMaskedTypist(t, "a b", '•')
	typist.typeText(" éc")
	typist.tapKeys(keyWordLeft)
	typist.typeText("<")
	typist.tapKeys(keyEnd)
	typist.typeText(">")
	typist.expectStep("edit 1 a b ", "edit 1 a b é", "edit 1 a b éc", "edit 1 <a b éc", "edit 1 <a b éc>")
	typist.expectDrawnText("••••••••")
}

func TestTheSelectionOfAMaskedFieldIsOfWhatItShows(t *testing.T) {
	for _, mask := range []rune{'•', '*'} {
		typist := newMaskedTypist(t, "é ab", mask)
		typist.tapKeysWithShift(keyLeft, keyLeft, keyLeft)
		typist.expectStep()
		typist.expectSelection("selected", 2, 2, 5)
		edit, _ := typist.findEdit(1)
		if want := (m.Rect{X: 10, Width: 30, Height: 20}); len(edit.SelectionBoxes) != 1 || edit.SelectionBoxes[0] != want {
			t.Errorf("masked by %q the selection lies at %+v, want %+v", mask, edit.SelectionBoxes, want)
		}
	}
}

// A press places the caret in what is shown, whose one word two clicks take.
func TestThePointerSelectsInAMaskedField(t *testing.T) {
	for _, mask := range []rune{'•', '*'} {
		typist := newMaskedTypist(t, "é ab", mask)
		typist.press(ui.ButtonLeft, 22, 5)
		typist.expectStep()
		typist.expectSelection("pressed", 3, 3, 3)
		typist.moveTo(8, 5)
		typist.expectStep()
		typist.expectSelection("dragged", 2, 2, 3)
		typist.release(ui.ButtonLeft, 8, 5)
		typist.clickTimes(2, 22, 5)
		typist.expectStep("click 1", "in 1", "click 1")
		typist.expectSelection("pressed twice", 5, 0, 5)
	}
}

// The visual is asked where a masked text's characters start, and never to step through them,
// which it would do as through a text that shows: canvas's lays it out, and logs what no font draws.
func TestAMaskedFieldStepsThroughItsCharactersByWhereTheyStart(t *testing.T) {
	typist := newMaskedTypist(t, "pé"+"e"+accent, '•')
	counts := map[sizeCall]int{}
	typist.measuring = measurer{callCounts: counts}
	typist.tapKeys(keyLeft, keyLeft, keyRight, keyBackspace)
	typist.expectStep("edit 1 pe" + accent)
	if edit, ok := typist.findEdit(1); !ok || edit.CaretOffset != 1 {
		t.Errorf("the field shows %+v (edited: %v), want its caret behind p", edit, ok)
	}
	if steps := counts[sizeCall{"", "FindNextCharacter"}] + counts[sizeCall{"", "FindPreviousCharacter"}]; steps != 0 {
		t.Errorf("the visual was asked to step through the characters %d times, want never", steps)
	}
}

// The game's text has a character where a byte of the caret's was.
func TestTheCaretOfAMaskedFieldInsideACharacterStandsBeforeIt(t *testing.T) {
	typist := newMaskedTypist(t, "ab", '•')
	typist.tapKeys(keyLeft)
	typist.expectStep()
	typist.texts[1] = "é-"
	typist.layOut()
	typist.expectCaret(1, 0)
}

func TestAMaskedFieldIsAsWideAsWhatItShowsInItsStates(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareField(tree, 1, "e"+accent+"e"+accent+"é").Mask('x').
		State(stateFlagSelected, 0).TextStateParams(stateFlagSelected, fieldParams{size: 12}))
	tree.LayOut(screen, measurer{})
	if size := findInspected(t, tree.Inspect(nil), 1).Sizes.TextSize; size.X != 30 {
		t.Errorf("the text is %v wide, want 30", size.X)
	}
	notes := draw(tree)
	if params := notes[0].params; params != any(fieldParams{text: "xxx", size: 12}) {
		t.Errorf("drawn is %+v, want the text masked, 12 high", params)
	}
}

// A tree keeps how a text shows while each layout comes across it, for the next that declares it.
func TestAMaskedTextThatStaysAsItIsIsNotGoneThroughAgain(t *testing.T) {
	tree := newTree()
	counts := map[sizeCall]int{}
	declare := func(texts ...string) {
		tree.Reset()
		for index, text := range texts {
			tree.Add(0, tree.TextField(gameID(index), fieldVisual{}, fieldParams{name: "field", text: text}).Mask('•'))
		}
		tree.LayOut(screen, measurer{callCounts: counts})
	}
	expectCount := func(doing string, want int) {
		t.Helper()
		if got := counts[sizeCall{"field", "AppendCharacterStarts"}]; got != want {
			t.Errorf("%s: the characters were gone through %d times, want %d", doing, got, want)
		}
	}
	declare("a", "b", "b")
	expectCount("declared", 2)
	declare("b", "a")
	expectCount("declared anew", 2)
	declare("b")
	declare("b", "a")
	expectCount("declared after a layout without it", 3)
	tree.Reset()
	element := tree.TextField(1, fieldVisual{}, fieldParams{name: "field", text: "c"}).Mask('•')
	if size := tree.Measure(element, m.Vec2{X: 100, Y: 100}, measurer{callCounts: counts}); size.Y != 20 {
		t.Errorf("the field measures %v, want its text's height", size)
	}
	tree.Add(0, element)
	tree.LayOut(screen, measurer{callCounts: counts})
	expectCount("measured and laid out", 4)
	for range 3 {
		tree.Reset()
		measured := tree.TextField(1, fieldVisual{}, fieldParams{name: "field", text: "d"}).Mask('•')
		tree.Measure(measured, m.Vec2{X: 100, Y: 100}, measurer{callCounts: counts})
		tree.LayOut(screen, measurer{callCounts: counts})
	}
	expectCount("measured alone", 5)
}

func TestAMaskSetAgainIsTheLast(t *testing.T) {
	tree := newTree()
	field := declareField(tree, 1, "ab").Mask('x')
	tree.Measure(field, m.Vec2{X: 100, Y: 100}, measurer{})
	tree.Add(0, field.Mask('•'))
	tree.LayOut(screen, measurer{})
	if params := draw(tree)[0].params; params != any(fieldParams{text: "••"}) {
		t.Errorf("drawn is %+v, want the last mask", params)
	}
}
