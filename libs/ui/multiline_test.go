package ui_test

import (
	"fmt"
	"maps"
	"slices"
	"strings"
	"testing"
	"time"
	"unicode"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// declareMultiline declares a multi-line field with id that shows text, ten characters to a line.
func declareMultiline(tree *tree, id gameID, text string) element {
	return declareField(tree, id, text).Multiline()
}

// newMultilineTypist answers a typist editing a multi-line field with ID 1 of text at (0, 0), 100
// units wide and up to height high, which declare, unless nil, sets more of, with the caret at the
// end of text.
func newMultilineTypist(t *testing.T, text string, height float32, declare func(tree *tree, field element)) *typist {
	typist := newTypist(t, map[gameID]string{1: text}, func(tree *tree, texts map[gameID]string) []element {
		field := declareMultiline(tree, 1, texts[1]).MaxHeight(height)
		if declare != nil {
			declare(tree, field)
		}
		return []element{field}
	})
	typist.press(ui.ButtonLeft, 5, 5)
	typist.release(ui.ButtonLeft, 5, 5)
	typist.tapKey(keyTextEnd)
	typist.expectStep("start 1", "click 1", "in 1")
	return typist
}

// makeLines answers a text of count lines, each its number.
func makeLines(count int) string {
	var lines []string
	for number := range count {
		lines = append(lines, string(rune('0'+number)))
	}
	return strings.Join(lines, "\n")
}

// expectScroll fails the test unless the field with ID 1 is at position and can get to furthest.
func (typist *typist) expectScroll(position, furthest float32) {
	typist.t.Helper()
	expectPosition(typist.t, typist.trees[0].Tree, 1, m.Vec2{Y: position}, m.Vec2{Y: furthest})
}

// expectCaretBox fails the test unless the field with ID 1 shows its caret before the byte at
// offset, at (left, top).
func (typist *typist) expectCaretBox(doing string, offset int, left, top float32) {
	typist.t.Helper()
	edit, ok := typist.findEdit(1)
	want := m.Rect{X: left, Y: top, Width: 1, Height: lineHeight}
	if !ok || edit.CaretOffset != offset || edit.CaretBox != want || !edit.IsCaretShown {
		typist.t.Errorf("%s: the field shows %+v (edited: %v), want its caret at byte %d, at %v", doing, edit, ok, offset, want)
	}
}

func TestAMultilineFieldIsAsHighAsItsLinesUpToItsMaximumAndThenScrolls(t *testing.T) {
	const wrapped = "aaaa bbbb cccc dddd eeee"
	for name, test := range map[string]struct {
		declare      func(field element)
		text         string
		wantHeight   float32
		wantFurthest float32
		wantTextSize m.Vec2
	}{
		"empty":            {text: "", wantHeight: 20, wantTextSize: m.Vec2{Y: 20}},
		"a line":           {text: "aaaa", wantHeight: 20, wantTextSize: m.Vec2{Y: 20}},
		"wrapped":          {text: wrapped, wantHeight: 60, wantTextSize: m.Vec2{Y: 60}},
		"broken":           {text: "a\n\nb\n", wantHeight: 80, wantTextSize: m.Vec2{Y: 80}},
		"in a word":        {text: "aaaaaaaaaabb", wantHeight: 40, wantTextSize: m.Vec2{Y: 40}},
		"up to a maximum":  {text: wrapped, declare: func(field element) { field.MaxHeight(50) }, wantHeight: 50, wantFurthest: 10, wantTextSize: m.Vec2{Y: 60}},
		"of a minimum":     {text: wrapped, declare: func(field element) { field.MinHeight(90) }, wantHeight: 90, wantTextSize: m.Vec2{Y: 60}},
		"of a set height":  {text: wrapped, declare: func(field element) { field.Height(30) }, wantHeight: 30, wantFurthest: 30, wantTextSize: m.Vec2{Y: 60}},
		"with padding":     {text: wrapped, declare: func(field element) { field.Padding(5, 25) }, wantHeight: 110, wantTextSize: m.Vec2{Y: 100}},
		"its visual apart": {text: wrapped, declare: func(field element) { field.Visual(pictureVisual{}, pictureParams{height: 70}) }, wantHeight: 70, wantTextSize: m.Vec2{Y: 60}},
		"a visual ignored": {text: wrapped, declare: func(field element) {
			field.Visual(pictureVisual{}, pictureParams{height: 70}).IgnoreVisualSize()
		}, wantHeight: 60, wantTextSize: m.Vec2{Y: 60}},
	} {
		tree := newTree()
		field := declareMultiline(tree, 1, test.text)
		if test.declare != nil {
			test.declare(field)
		}
		tree.Add(0, field)
		update(newInstantState(), tree)

		rect, _ := tree.Rect(1)
		_, furthest, isScrolled := tree.ScrollPosition(1)
		if rect.Width != 100 || rect.Height != test.wantHeight || furthest != (m.Vec2{Y: test.wantFurthest}) || !isScrolled {
			t.Errorf("%s: the field is %v, scrolled up to %v (a scroll area: %v), want %v high, scrolled up to %v",
				name, rect, furthest, isScrolled, test.wantHeight, test.wantFurthest)
		}
		if size := findInspected(t, tree.Inspect(nil), 1).Sizes.TextSize; size != test.wantTextSize {
			t.Errorf("%s: the text asked for %v, want %v", name, size, test.wantTextSize)
		}
	}
}

// The columns of a wrapping vertical are broken by heights with nothing wrapped.
func TestAMultilineFieldBreaksColumnsByItsHeightWithNothingWrapped(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		declareMultiline(tree, 1, "aaaa bbbb cccc"),
		declareBox(tree, 2, 30, 20),
	).Wrap().Height(40))
	update(newInstantState(), tree)
	expectRect(t, tree, 1, m.Rect{Width: 100, Height: 20})
	expectRect(t, tree, 2, m.Rect{Y: 20, Width: 30, Height: 20})
}

func TestAMultilineFieldGivesUpRoomAndAFieldOfALineDoesNot(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(declareMultiline(tree, 1, makeLines(5)), declareField(tree, 2, "a")).Height(50))
	update(newInstantState(), tree)
	expectRect(t, tree, 1, m.Rect{Width: 100, Height: 30})
	expectRect(t, tree, 2, m.Rect{Y: 30, Width: 100, Height: 20})
}

func TestAMultilineFieldAsksItsTextItsHeightOnceALayout(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.TextField(1, fieldVisual{}, fieldParams{name: "field", text: "aaaa bbbb cccc"}).Multiline().Width(100))
	counts := map[sizeCall]int{}
	tree.LayOut(screen, measurer{callCounts: counts})
	if want := (map[sizeCall]int{{"field", "HeightForWidth"}: 1}); !maps.Equal(counts, want) {
		t.Errorf("the text was asked %v", counts)
	}
}

func TestAMultilineFieldSitsOnItsFirstLinesBaseline(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareMultiline(tree, 1, "a\nb").Padding(5).MinHeight(100),
		declareField(tree, 2, "c"),
	).ChildrenAlignmentY(ui.AlignBaseline))
	tree.LayOut(screen, measurer{})
	expectRect(t, tree, 2, m.Rect{X: 100, Y: 5, Width: 100, Height: 20})
}

func TestATextWrapsInAMultilineFieldWhateverParamsItsStatesHave(t *testing.T) {
	typist := newMultilineTypist(t, "aaaa bbbb cccc", 1000, func(_ *tree, field element) {
		field.TextStateParams(ui.VisualStateFlagEditing, fieldParams{size: 20})
	})
	for _, note := range typist.draw() {
		if params, ok := note.params.(fieldParams); ok && (!params.isMultiline || params.text != "aaaa bbbb cccc") {
			t.Errorf("the text was drawn with %+v", params)
		}
		// In its state it has three lines, in the room of two.
		_, isText := note.params.(fieldParams)
		if element := note.element; isText && (element.ContentClip != m.Some(m.Rect{Width: 100, Height: 40}) || element.ContentBox.Height != 60) {
			t.Errorf("the text was drawn in %v, cut to %+v", element.ContentBox, element.ContentClip)
		}
	}
	if edit, _ := typist.findEdit(1); edit.CaretBox.Y != 40 || edit.IsCaretShown {
		t.Errorf("the caret is at %v (shown: %v), want it under the field", edit.CaretBox, edit.IsCaretShown)
	}
}

func TestTextThatFitsInAMultilineFieldIsNotCut(t *testing.T) {
	typist := newMultilineTypist(t, "aaaa bbbb cccc", 1000, nil)
	for _, note := range typist.draw() {
		if note.element.ContentClip.Present() {
			t.Errorf("%+v was cut to %+v", note.params, note.element.ContentClip)
		}
	}
}

func TestACaretIsKeptInViewAsItIsTypedAtAndMoved(t *testing.T) {
	typist := newMultilineTypist(t, makeLines(5), 50, nil)
	typist.expectScroll(50, 50)
	typist.expectCaretBox("at the end", 9, 10, 30)

	typist.tapKey(keyEnter)
	typist.expectStep("edit 1 " + makeLines(5) + "\n")
	typist.expectScroll(70, 70)
	typist.expectCaretBox("with a line more", 10, 0, 30)

	// The line shown is moved no further than it need be.
	typist.tapKeys(keyUp)
	typist.expectStep()
	typist.expectScroll(70, 70)
	typist.expectCaretBox("a line up", 8, 0, 10)
	typist.tapKeys(keyUp)
	typist.expectStep()
	typist.expectScroll(60, 70)
	typist.tapKeys(keyTextStart)
	typist.expectStep()
	typist.expectScroll(0, 70)
	typist.expectCaretBox("at the start", 0, 0, 0)
	typist.tapKeys(keyTextEnd, keyBackspace)
	typist.expectStep("edit 1 " + makeLines(5))
	typist.expectScroll(50, 50)
}

func TestWhatLiesInAMultilineFieldMovesWithItsTextInTheUpdateOfAMove(t *testing.T) {
	typist := newMultilineTypist(t, makeLines(5), 50, func(tree *tree, field element) {
		field.Children(declareBox(tree, 2, 10, 10).IgnoreHitTest())
		field.ScrollbarY(tree.NewElement().Width(5), tree.NewElement())
	})
	expectRect(t, typist.trees[0].Tree, 2, m.Rect{Y: -50, Width: 10, Height: 10})
	typist.tapKey(keyTextStart)
	typist.expectStep()
	expectRect(t, typist.trees[0].Tree, 2, m.Rect{Width: 10, Height: 10})
	for _, part := range typist.trees[0].Tree.Inspect(nil).Elements {
		if part.Part == ui.PartScrollbarYThumb && part.Box != (m.Rect{X: 95, Width: 5, Height: 25}) {
			t.Errorf("the thumb lies at %v", part.Box)
		}
	}
	for _, note := range typist.draw() {
		if _, ok := note.params.(fieldParams); ok && note.element.ContentBox != (m.Rect{Width: 100, Height: 100}) {
			t.Errorf("the text was drawn in %v", note.element.ContentBox)
		}
	}
}

func TestTheWheelMovesAMultilineFieldFromItsCaretUntilThePlayerMovesThat(t *testing.T) {
	typist := newMultilineTypist(t, makeLines(5), 50, nil)
	typist.wheel(5, 5, m.Vec2{Y: -10})
	typist.expectStep()
	typist.timePassed = time.Second
	typist.expectStep()
	typist.expectScroll(0, 50)
	if edit, _ := typist.findEdit(1); edit.IsCaretShown {
		t.Errorf("the caret out of the field is shown at %v", edit.CaretBox)
	}
	typist.expectStep()
	typist.expectScroll(0, 50)

	// A glide that is on ends with it.
	typist.wheel(5, 5, m.Vec2{Y: 0.1})
	typist.expectStep()
	typist.tapKey(keyLeft)
	typist.timePassed = time.Millisecond
	typist.expectStep()
	typist.expectScroll(50, 50)
	typist.timePassed = time.Second
	typist.expectStep()
	typist.expectScroll(50, 50)
	typist.wheel(5, 5, m.Vec2{Y: -10})
	typist.expectStep()
	typist.expectStep()
	typist.typeText("x")
	typist.expectStep("edit 1 0\n1\n2\n3\nx4")
	typist.expectScroll(50, 50)
	typist.wheel(5, 5, m.Vec2{Y: -10})
	typist.expectStep()
	typist.expectStep()
	// It removes nothing before the caret.
	typist.tapKey(keyDelete)
	typist.expectStep("edit 1 0\n1\n2\n3\nx")
	typist.expectScroll(50, 50)
	typist.wheel(5, 5, m.Vec2{Y: -10})
	typist.expectStep()
	typist.expectStep()
	typist.expectScroll(0, 50)
	typist.tapKey(keyEnd)
	typist.expectStep()
	typist.expectScroll(50, 50)
}

func TestACaretIsShownOnceTheTextReachesIt(t *testing.T) {
	typist := newMultilineTypist(t, makeLines(5), 50, nil)
	text := makeLines(5)
	typist.tapKey(keyEnter)
	typist.expectStep("edit 1 " + text + "\n")
	// The game answers an update late.
	typist.tapKey(keyEnter)
	told := typist.update(typist.trees...)
	typist.layOut()
	if !slices.ContainsFunc(told, func(told interaction) bool { return told.Text == text+"\n\n" }) {
		t.Fatalf("told of %+v", told)
	}
	typist.expectScroll(70, 70)
	typist.texts[1] = text + "\n\n"
	typist.expectStep()
	typist.expectScroll(90, 90)
}

func TestACaretNoLongerMovesAFieldThatIsNotEdited(t *testing.T) {
	typist := newMultilineTypist(t, makeLines(5), 50, nil)
	typist.tapKeys(keyTextStart, keyEscape)
	typist.expectStep("end 1", "out 1")
	typist.expectScroll(50, 50)
}

func TestACaretIsShownAsEditingStarts(t *testing.T) {
	typist := newTypist(t, map[gameID]string{1: makeLines(5)}, func(tree *tree, texts map[gameID]string) []element {
		return []element{declareMultiline(tree, 1, texts[1]).MaxHeight(50)}
	})
	typist.step(typist.requestFocus(1)...)
	typist.step()
	typist.expectScroll(0, 50)
	typist.tap(ui.NavigationPress)
	typist.step()
	typist.tap(ui.NavigationPress)
	typist.expectStep("click 1", "start 1")
	typist.expectScroll(50, 50)
}

func TestMovesByLineKeepTheirPlaceAcross(t *testing.T) {
	//                  0         10     17  21      29
	const text = "long line 1\nshort\nab\nlonger line2"
	place := func(of string) int { return strings.Index(text, of) }
	typist := newMultilineTypist(t, text, 1000, func(_ *tree, field element) { field.Width(200) })
	typist.putCaret(place("line 1"))
	for _, move := range []struct {
		doing string
		key   int32
		want  int
	}{
		{"to its place", keyDown, place("short") + 5},
		{"to the end of a short line", keyDown, place("ab") + 2},
		{"to its place on a long one", keyDown, place("longer") + 5},
		{"nowhere", keyDown, place("longer") + 5},
		{"back", keyUp, place("ab") + 2},
		{"back again", keyUp, place("short") + 5},
		{"to the first", keyUp, place("line 1")},
		{"nowhere", keyUp, place("line 1")},
		{"on again", keyDown, place("short") + 5},
		// A move of another kind starts anew from where it goes.
		{"left", keyLeft, place("short") + 4},
		{"right", keyRight, place("short") + 5},
		{"to a short line", keyDown, place("ab") + 2},
		{"left there", keyLeft, place("ab") + 1},
		{"right there", keyRight, place("ab") + 2},
		{"to the place of a short line", keyDown, place("longer") + 2},
	} {
		typist.tapKey(move.key)
		typist.expectStep()
		typist.expectSelection(move.doing, move.want, move.want, move.want)
	}
	typist.tapKey(keyUp)
	typist.typeText("c")
	typist.tapKey(keyUp)
	typist.expectStep("edit 1 " + strings.Replace(text, "ab", "abc", 1))
	typist.expectSelection("from where was typed", place("short")+3, place("short")+3, place("short")+3)
}

func TestMovesByLineSelectWithShift(t *testing.T) {
	typist := newMultilineTypist(t, "abcd\nefgh\nijkl", 1000, nil)
	typist.putCaret(7)
	typist.tapKeysWithShift(keyUp)
	typist.expectStep()
	typist.expectSelection("up", 2, 2, 7)
	typist.tapKeysWithShift(keyDown, keyDown)
	typist.expectStep()
	typist.expectSelection("down", 12, 7, 12)
	typist.tapKey(keyUp)
	typist.expectStep()
	typist.expectSelection("without Shift", 7, 7, 7)
}

func TestMovesByLinePastTheFirstAndTheLastGoNowhereOrToTheTextsEnds(t *testing.T) {
	for _, movesToTextEnd := range [...]bool{false, true} {
		typist := newMultilineTypist(t, "abcd\nefgh", 1000, nil)
		typist.state.SetLineMoveToTextEnd(movesToTextEnd)
		wantUp, wantDown := 2, 7
		if movesToTextEnd {
			wantUp, wantDown = 0, 9
		}
		typist.putCaret(2)
		typist.tapKey(keyUp)
		typist.expectStep()
		typist.expectSelection("up", wantUp, wantUp, wantUp)
		typist.putCaret(2)
		typist.tapKeysWithShift(keyDown, keyDown)
		typist.expectStep()
		typist.expectSelection("down", wantDown, 2, wantDown)
	}
}

// Between lines of ten that wrap with no space a place past one's end is the next one's.
func TestMovesByLineGoThroughLinesThatWrapWithNoSpace(t *testing.T) {
	typist := newMultilineTypist(t, strings.Repeat("x", 35), 1000, nil)
	typist.tapKeys(keyTextStart, keyDown, keyEnd)
	typist.expectStep()
	// It shows where the next line starts, as a press past the line's end would.
	typist.expectCaretBox("at a line's end", 20, 0, 40)
	typist.putCaret(9)
	for _, move := range []struct {
		key  int32
		want int
	}{
		{keyDown, 19}, {keyDown, 29}, {keyDown, 35}, {keyDown, 35}, {keyUp, 29}, {keyUp, 19}, {keyUp, 9}, {keyUp, 9},
	} {
		typist.tapKey(move.key)
		typist.expectStep()
		typist.expectSelection("moved by a line", move.want, move.want, move.want)
	}
}

// Its end is no place of a line that wraps with no space.
func TestAMoveByLineGoesNoFurtherThanTheLastCharacterOfALineThatWrapsWithNoSpace(t *testing.T) {
	typist := newMultilineTypist(t, "aaaaaaaaaa\n"+strings.Repeat("x", 25), 1000, nil)
	typist.tapKeys(keyTextStart, keyEnd)
	typist.expectStep()
	typist.expectSelection("at the end of a full line", 10, 10, 10)
	for _, move := range []struct {
		key  int32
		want int
	}{
		{keyDown, 20}, {keyDown, 30}, {keyDown, 36}, {keyUp, 30}, {keyUp, 20}, {keyUp, 10},
	} {
		typist.tapKey(move.key)
		typist.expectStep()
		typist.expectSelection("moved by a line", move.want, move.want, move.want)
	}
}

// Of its seven lines the field shows three whole.
func TestMovesByPageGoByTheLinesThatShowWhole(t *testing.T) {
	const text = "abcd\nef\nghij\nklmn\nopqr\nst\nuvwx"
	place := func(of string) int { return strings.Index(text, of) }
	for _, movesToTextEnd := range [...]bool{false, true} {
		typist := newMultilineTypist(t, text, 70, nil)
		typist.state.SetLineMoveToTextEnd(movesToTextEnd)
		typist.putCaret(3)
		for _, move := range []struct {
			doing      string
			key        int32
			want       int
			wantScroll float32
		}{
			{"down", keyPageDown, place("klmn") + 3, 10},
			{"down to the last", keyPageDown, place("uvwx") + 3, 70},
			{"nowhere", keyPageDown, place("uvwx") + 3, 70},
			{"a line up, to a short one", keyUp, place("st") + 2, 70},
			{"up to its place on a long one", keyPageUp, place("ghij") + 3, 40},
			{"up to the first", keyPageUp, 3, 0},
			{"nowhere", keyPageUp, 3, 0},
			{"a line down, to a short one", keyDown, place("ef") + 2, 0},
			{"down to its place on a long one", keyPageDown, place("opqr") + 3, 30},
			// A move of another kind starts anew from where it goes.
			{"left", keyLeft, place("opqr") + 2, 30},
			{"up from there", keyPageUp, place("ef") + 2, 20},
			{"up to the first again", keyPageUp, 2, 0},
		} {
			typist.tapKey(move.key)
			typist.expectStep()
			typist.expectSelection(move.doing, move.want, move.want, move.want)
			typist.expectScroll(move.wantScroll, 70)
		}
	}
}

func TestAMoveByPageIsByALineWhereNoneShowsWhole(t *testing.T) {
	typist := newMultilineTypist(t, makeLines(5), 15, nil)
	typist.tapKey(keyPageUp)
	typist.expectStep()
	typist.expectSelection("up", 7, 7, 7)
}

// In the padding lines show as they go by, and are not counted.
func TestAMoveByPageIsByTheLinesOfTheContentBox(t *testing.T) {
	typist := newMultilineTypist(t, makeLines(7), 80, func(_ *tree, field element) { field.Padding(20, 0) })
	typist.tapKey(keyPageUp)
	typist.expectStep()
	typist.expectSelection("up", 9, 9, 9)
}

func TestMovesByPageSelectWithShiftAndRepeat(t *testing.T) {
	typist := newMultilineTypist(t, makeLines(7), 60, nil)
	typist.tapKeysWithShift(keyPageUp, keyPageUp)
	typist.expectStep()
	typist.expectSelection("up with Shift", 1, 1, 13)
	typist.expectScroll(0, 80)
	typist.tapKeysWithShift(keyPageDown)
	typist.expectStep()
	typist.expectSelection("down with Shift", 7, 7, 13)
	typist.pressKey(keyPageUp)
	typist.expectStep()
	typist.expectSelection("up without Shift", 1, 1, 1)
	typist.tapKey(keyTextEnd)
	typist.pressKey(keyPageUp)
	typist.repeatKey(keyPageUp)
	typist.expectStep()
	typist.expectSelection("up, held", 1, 1, 1)
}

func TestAMoveByPageThatGoesNowhereBringsTheCaretIntoView(t *testing.T) {
	typist := newMultilineTypist(t, makeLines(5), 60, nil)
	typist.wheel(5, 5, m.Vec2{Y: -10})
	typist.expectStep()
	typist.timePassed = time.Second
	typist.expectStep()
	typist.expectScroll(0, 40)
	typist.tapKey(keyPageDown)
	typist.expectStep()
	typist.expectScroll(40, 40)
	typist.expectSelection("down", 9, 9, 9)
}

func TestAMoveByPageThatGoesNowhereSelectsNothingAnyMoreWithoutShift(t *testing.T) {
	typist := newMultilineTypist(t, "abcd", 1000, nil)
	typist.tapKeysWithShift(keyLeft, keyLeft, keyPageDown)
	typist.expectStep()
	typist.expectSelection("with Shift", 2, 2, 4)
	typist.tapKey(keyPageUp)
	typist.expectStep()
	typist.expectSelection("without Shift", 2, 2, 2)
}

// Three lines fit at any scale, whatever arithmetic leaves of their height.
func TestAMoveByPageCountsALineThatFitsExactly(t *testing.T) {
	for hundredths := 100; hundredths <= 300; hundredths++ {
		pixelsPerUnit := float32(hundredths) / 100
		typist := newMultilineTypist(t, makeLines(7), 1000, func(tree *tree, field element) {
			tree.SetPixelsPerUnit(pixelsPerUnit)
			tree.SetFloatingPointPosition(true)
			field.Height(3 * lineHeight)
		})
		typist.tapKey(keyPageUp)
		typist.expectStep()
		typist.expectSelection(fmt.Sprint("up at ", pixelsPerUnit, " pixels to a unit"), 7, 7, 7)
	}
}

// Nothing breaks a line of one word but its length.
func TestMovesByPageGoThroughLinesThatWrapWithNoSpace(t *testing.T) {
	typist := newMultilineTypist(t, strings.Repeat("x", 55), 40, nil)
	typist.putCaret(9)
	for _, move := range []struct {
		key  int32
		want int
	}{
		{keyPageDown, 29}, {keyPageDown, 49}, {keyPageDown, 55}, {keyPageUp, 39}, {keyPageUp, 19}, {keyPageUp, 9},
	} {
		typist.tapKey(move.key)
		typist.expectStep()
		typist.expectSelection("moved by a page", move.want, move.want, move.want)
	}
}

// What is selected stays so, and so does a drag that selects.
func TestAMoveByPageDoesNothingInAFieldOfALine(t *testing.T) {
	for _, movesToTextEnd := range [...]bool{false, true} {
		typist := newFieldTypist(t, "abcd")
		typist.state.SetLineMoveToTextEnd(movesToTextEnd)
		typist.press(ui.ButtonLeft, 41, 5)
		typist.moveTo(21, 5)
		typist.expectStep("start 1")
		typist.expectSelection("dragged", 2, 2, 4)
		typist.tapKeys(keyPageUp, keyPageDown)
		typist.tapKeysWithShift(keyPageUp, keyPageDown)
		typist.expectStep()
		typist.expectSelection("pages", 2, 2, 4)
		typist.pressKey(keyPageUp)
		typist.typeText("x")
		typist.moveTo(11, 5)
		typist.expectStep()
		typist.expectSelection("dragged on", 1, 1, 4)
	}
}

func TestHomeAndEndGoByTheLinesAsTheyWrap(t *testing.T) {
	typist := newMultilineTypist(t, "aaaa bbbb cccc dddd", 1000, nil)
	typist.expectCaretBox("at the end", 19, 90, 20)
	typist.tapKey(keyHome)
	typist.expectStep()
	typist.expectCaretBox("at the last line's start", 10, 0, 20)
	typist.tapKeys(keyUp, keyEnd)
	typist.expectStep()
	typist.expectCaretBox("at the first line's end", 9, 90, 0)
	typist.tapKey(keyEnd)
	typist.expectStep()
	typist.expectCaretBox("at the first line's end still", 9, 90, 0)
	typist.tapKey(keyLineBackspace)
	typist.expectStep("edit 1  cccc dddd")
}

func TestASelectionIsDrawnOnEachLineAndMovesWithThem(t *testing.T) {
	typist := newMultilineTypist(t, "aaaa bbbb cccc dddd eeee", 50, nil)
	typist.tapKey(keySelectAll)
	typist.expectStep()
	expectBoxes := func(doing string, want ...m.Rect) {
		t.Helper()
		if edit, _ := typist.findEdit(1); !slices.Equal(edit.SelectionBoxes, want) {
			t.Errorf("%s: the selection lies at %v, want %v", doing, edit.SelectionBoxes, want)
		}
	}
	expectBoxes("at the end",
		m.Rect{Width: 90, Height: 10}, m.Rect{Y: 10, Width: 90, Height: 20}, m.Rect{Y: 30, Width: 40, Height: 20})
	typist.wheel(5, 5, m.Vec2{Y: -10})
	typist.expectStep()
	typist.timePassed = time.Second
	typist.expectStep()
	expectBoxes("at the start",
		m.Rect{Width: 90, Height: 20}, m.Rect{Y: 20, Width: 90, Height: 20}, m.Rect{Y: 40, Width: 40, Height: 10})
}

func TestEnterBreaksTheLineOfAMultilineFieldUnlessItSubmits(t *testing.T) {
	enter := func(isShiftHeld, isRepeat bool) func(typist *typist) {
		return func(typist *typist) {
			typist.addKeyPress(keyEnter, isRepeat)
			typist.events[len(typist.events)-1].IsShiftHeld = isShiftHeld
			typist.typeText("\r")
		}
	}
	ok := func(typist *typist) { typist.tap(ui.NavigationPress) }
	submitOnEnter := func(_ *tree, field element) { field.SubmitOnEnter() }
	breaks := []string{"edit 1 ab\nc"}
	submits := []string{"submit 1", "end 1", "out 1"}
	for name, test := range map[string]struct {
		declare     func(tree *tree, field element)
		press       func(typist *typist)
		want        []string
		wantEditing gameID
	}{
		"Enter":                           {press: enter(false, false), want: breaks, wantEditing: 1},
		"Enter held":                      {press: enter(false, true), want: breaks, wantEditing: 1},
		"Shift+Enter":                     {press: enter(true, false), want: breaks, wantEditing: 1},
		"OK":                              {press: ok, want: []string{"end 1", "out 1"}},
		"Enter where it submits":          {declare: submitOnEnter, press: enter(false, false), want: submits},
		"Shift+Enter where Enter submits": {declare: submitOnEnter, press: enter(true, false), want: breaks, wantEditing: 1},
		"Enter held where it submits":     {declare: submitOnEnter, press: enter(false, true), wantEditing: 1},
		"OK where Enter submits":          {declare: submitOnEnter, press: ok, want: submits},
	} {
		t.Run(name, func(t *testing.T) {
			typist := newMultilineTypist(t, "abc", 1000, test.declare)
			typist.putCaret(2)
			test.press(typist)
			typist.expectStep(test.want...)
			typist.expectEditing(test.wantEditing)
			typist.releaseKey(keyEnter)
			typist.expectStep()
		})
	}
}

func TestAFieldOfALineSubmitsWithShiftToo(t *testing.T) {
	typist := newTypist(t, map[gameID]string{}, func(tree *tree, texts map[gameID]string) []element {
		return []element{declareField(tree, 1, texts[1]).SubmitOnEnter()}
	})
	typist.press(ui.ButtonLeft, 5, 5)
	typist.expectStep("start 1")
	typist.tapKeysWithShift(keyEnter)
	typist.expectStep("submit 1", "end 1")
}

func TestABreakTakesThePlaceOfWhatIsSelected(t *testing.T) {
	typist := newMultilineTypist(t, "abcd", 1000, nil)
	typist.tapKeysWithShift(keyLeft, keyLeft)
	typist.tapKey(keyEnter)
	typist.typeText("e")
	typist.expectStep("edit 1 ab\n", "edit 1 ab\ne")
	typist.expectCaretBox("typed behind a break", 4, 10, 20)
}

func TestTheDirectionsScrollAFocusedMultilineFieldBeforeTheyMoveFocus(t *testing.T) {
	typist := newTypist(t, map[gameID]string{1: makeLines(5)}, func(tree *tree, texts map[gameID]string) []element {
		return []element{tree.Vertical(declareMultiline(tree, 1, texts[1]).MaxHeight(50), tree.Button(2).Width(100).Height(20))}
	})
	typist.state.SetInstantScroll(true)
	typist.step(typist.requestFocus(1)...)
	typist.step()
	typist.tap(ui.NavigationDown)
	typist.step()
	typist.expectStep()
	typist.tap(ui.NavigationDown)
	typist.expectStep()
	typist.expectScroll(50, 50)
	typist.tap(ui.NavigationDown)
	typist.expectStep("out 1", "in 2")
}

func TestAScrollbarScrollsAMultilineFieldAndEditsNothing(t *testing.T) {
	typist := newTypist(t, map[gameID]string{1: makeLines(5)}, func(tree *tree, texts map[gameID]string) []element {
		return []element{declareMultiline(tree, 1, texts[1]).MaxHeight(50).ScrollbarY(tree.NewElement().Width(10), tree.NewElement())}
	})
	typist.press(ui.ButtonLeft, 95, 49)
	typist.step()
	typist.expectEditing(0)
	typist.expectScroll(50, 50)
	typist.release(ui.ButtonLeft, 95, 49)
	typist.step()

	typist.press(ui.ButtonLeft, 5, 5)
	typist.release(ui.ButtonLeft, 5, 5)
	typist.tapKey(keyTextEnd)
	typist.expectStep("start 1", "click 1", "in 1")
	typist.press(ui.ButtonLeft, 95, 40)
	typist.moveTo(95, 0)
	typist.step()
	typist.expectEditing(1)
	typist.expectScroll(0, 50)
}

func TestALineWiderThanAMultilineFieldIsNotMovedAcross(t *testing.T) {
	// A space that hangs past the field's side leaves the caret inside it.
	typist := newMultilineTypist(t, "aaaaaaaaaa  ", 1000, nil)
	typist.expectCaretBox("behind spaces", 12, 99, 0)
	if edit, _ := typist.findEdit(1); edit.Scroll != 0 {
		t.Errorf("the text was moved by %v", edit.Scroll)
	}
}

func TestAMultilineFieldWithNoScrollPositionsStaysAtItsStart(t *testing.T) {
	player := newPlayer(t)
	tree := newTree()
	tree.Add(0, declareMultiline(tree, 1, makeLines(5)).MaxHeight(50))
	placed := placeTree(tree)
	player.press(ui.ButtonLeft, 5, 5)
	player.tapKey(keyTextEnd)
	player.update(placed)
	player.state.SettleTextFields([]placedTree{placed}, measurer{})
	edit, isEdited := findInspected(t, tree.Inspect(nil), 1).Edit.Get()
	if !isEdited || edit.IsCaretShown {
		t.Errorf("the field shows %+v (edited: %v), want its caret out of it", edit, isEdited)
	}
}

func TestAMultilineFieldIsInspectedAsOne(t *testing.T) {
	typist := newMultilineTypist(t, makeLines(3), 50, func(_ *tree, field element) { field.SubmitOnEnter() })
	text := findInspected(t, typist.trees[0].Tree.Inspect(nil), 1).String()
	for _, want := range []string{" Multiline() SubmitOnEnter() ", " ScrollY()", "text 0×60; ", "scrolled by (0, 10) of 100×60"} {
		if !strings.Contains(text, want) {
			t.Errorf("the field is inspected as\n%s\nwant %q in it", text, want)
		}
	}
	tree := newTree()
	if text := inspectAlone(t, tree, declareField(tree, 1, "")).String(); strings.Contains(text, "Multiline") || strings.Contains(text, "SubmitOnEnter") {
		t.Errorf("a field of a line is inspected as\n%s", text)
	}
}

func TestAPressPlacesTheCaretOnTheLineItIsOn(t *testing.T) {
	typist := newMultilineTypist(t, "aaaa bbbb cccc\ndddddddddddddddd", 50, nil)
	typist.expectScroll(30, 30)
	typist.press(ui.ButtonLeft, 21, 15)
	typist.expectStep()
	typist.expectSelection("pressed on the third line", 17, 17, 17)
	typist.expectScroll(30, 30)
	typist.release(ui.ButtonLeft, 21, 15)
	typist.expectStep("click 1")
	// The second line shows in part, and then whole.
	typist.press(ui.ButtonLeft, 99, 2)
	typist.expectStep()
	typist.expectSelection("pressed past the end of the second", 14, 14, 14)
	typist.expectScroll(20, 30)
}

func TestClicksSelectAWordAndALineOfAMultilineField(t *testing.T) {
	typist := newMultilineTypist(t, "aaaa bbbb cccc dddddddddddddddd", 1000, nil)
	typist.clickTimes(2, 61, 5)
	typist.step()
	typist.expectSelection("two clicks", 9, 5, 9)
	typist.timePassed = time.Minute
	typist.clickTimes(3, 61, 5)
	typist.step()
	typist.expectSelection("three clicks", 9, 0, 9)
	typist.clickTimes(3, 61, 45)
	typist.step()
	typist.expectSelection("three clicks on a line that wraps with no space", 25, 15, 25)
}

func TestADragSelectsFromLineToLineOfAScrolledField(t *testing.T) {
	typist := newMultilineTypist(t, makeLines(5), 60, nil)
	typist.expectScroll(40, 40)
	typist.press(ui.ButtonLeft, 11, 50)
	typist.expectStep()
	typist.expectSelection("pressed", 9, 9, 9)
	typist.moveTo(1, 30)
	typist.expectStep()
	typist.expectSelection("dragged a line up", 6, 6, 9)
	typist.moveTo(300, 10)
	typist.expectStep()
	typist.expectSelection("dragged two lines up, past the side", 5, 5, 9)
	typist.expectScroll(40, 40)
}

// Past the top or the bottom it selects on by the time that passes, at any rate of updates.
func TestADragPastTheTopOrTheBottomOfAMultilineFieldScrollsIt(t *testing.T) {
	text := strings.Repeat("\n", 19)
	for _, scrollTime := range [...]time.Duration{0, 400 * time.Millisecond} {
		for _, rate := range [...]int{10, 40} {
			typist := newMultilineTypist(t, text, 60, nil)
			typist.state.SetTextDragScrollTime(scrollTime)
			linesASecond := 10
			if scrollTime != 0 {
				linesASecond = 5
			}
			typist.timePassed = time.Minute
			typist.tapKey(keyTextStart)
			typist.expectStep()
			typist.timePassed = time.Second / time.Duration(rate)
			typist.press(ui.ButtonLeft, 5, 5)
			typist.moveTo(5, 100)
			typist.step()
			for range rate {
				typist.step()
			}
			// 40 units, two lines, past the bottom, it starts at the fourth line.
			edit, _ := typist.findEdit(1)
			if want := 3 + linesASecond; edit.CaretOffset < want-1 || edit.CaretOffset > want+1 || edit.SelectionFrom != 0 {
				t.Errorf("at %d updates a second, the caret is on line %d a second later, selected from %d", rate, edit.CaretOffset, edit.SelectionFrom)
			}
			if !edit.IsCaretShown || edit.CaretBox.Y != 40 {
				t.Errorf("at %d updates a second, the caret is at %v, want it at the bottom", rate, edit.CaretBox)
			}
			for range 4 * rate {
				typist.step()
			}
			typist.expectSelection("to the end", len(text), 0, len(text))
			typist.moveTo(5, -40)
			for range 5 * rate {
				typist.step()
			}
			typist.expectSelection("to the start", 0, 0, 0)
			typist.expectScroll(0, 340)
			// Inside it stands where the pointer is.
			typist.moveTo(5, 50)
			for range rate {
				typist.step()
			}
			typist.expectSelection("inside", 2, 0, 2)
		}
	}
	expectPanic(t, "ui: a drag cannot scroll", func() { newInstantState().SetTextDragScrollTime(-1) })
}

// Its text is not moved across, so past a side the drag stands at the line's end, however long.
func TestADragPastTheSideOfAMultilineFieldStaysOnItsLine(t *testing.T) {
	typist := newMultilineTypist(t, "aaaa bbbb cccc", 1000, nil)
	typist.timePassed = time.Second
	typist.press(ui.ButtonLeft, 11, 5)
	typist.moveTo(500, 5)
	for range 3 {
		typist.expectStep()
		typist.expectSelection("past the side", 9, 1, 9)
	}
}

func TestABreakIsLimitedAsWhatIsTypedIs(t *testing.T) {
	typist := newMultilineTypist(t, "ab", 1000, func(_ *tree, field element) { field.MaxLength(3) })
	typist.tapKeys(keyEnter, keyEnter)
	typist.typeText("c")
	typist.expectStep("edit 1 ab\n")
	typist.expectCaretBox("full", 3, 0, 20)
	typist.tapKeysWithShift(keyLeft)
	typist.tapKey(keyEnter)
	typist.expectStep("edit 1 ab\n")

	typist = newMultilineTypist(t, "ab", 1000, func(_ *tree, field element) { field.AllowRunes(unicode.IsLetter) })
	typist.tapKey(keyEnter)
	typist.typeText("c")
	typist.expectStep("edit 1 abc")
	typist.expectEditing(1)
}

func TestTheGameInsertsBreaksInAMultilineFieldAlone(t *testing.T) {
	declare := func(tree *tree, texts map[gameID]string) []element {
		return []element{
			declareMultiline(tree, 1, texts[1]),
			declareField(tree, 2, texts[2]).Top(100),
			declareMultiline(tree, 3, texts[3]).MaxLength(3).Top(200),
		}
	}
	typist := newTypist(t, map[gameID]string{1: "a", 2: "a", 3: "a"}, declare)
	typist.ask(func(tree *tree) {
		for id := range gameID(4) {
			tree.InsertText(id, "\nb\r\n\u2028c")
		}
	})
	typist.expectStep("edit 1 a\nb\nc", "edit 2 abc", "edit 3 a\nb")
	typist.ask(func(tree *tree) { tree.DeleteBackward(1) })
	typist.expectStep("edit 1 a\nb\n")
	typist.ask(func(tree *tree) { tree.DeleteBackward(1) })
	typist.expectStep("edit 1 a\nb")
}

func TestWhatTheGameDoesAtTheCaretBringsItIntoView(t *testing.T) {
	text := makeLines(5)
	typist := newMultilineTypist(t, text, 50, nil)
	// It shows in the update it is asked in, though the caret is put there by the next one's input.
	typist.ask(func(tree *tree) { tree.SetSelection(1, 9, 0) })
	typist.expectScroll(0, 50)
	typist.expectStep()
	typist.expectSelection("selected backwards", 0, 0, 9)
	typist.expectScroll(0, 50)
	scrollToEnd := func() {
		typist.wheel(5, 5, m.Vec2{Y: 10})
		typist.expectStep()
		typist.timePassed = time.Second
		typist.expectStep()
		typist.timePassed = 0
		typist.expectScroll(50, 50)
	}
	scrollToEnd()
	// The same selection once more.
	typist.ask(func(tree *tree) { tree.SetSelection(1, 9, 0) })
	typist.expectStep()
	typist.expectScroll(0, 50)
	typist.ask(func(tree *tree) { tree.SetSelection(1, 0, 0) })
	typist.expectStep()
	scrollToEnd()
	typist.ask(func(tree *tree) { tree.InsertText(1, "x") })
	typist.expectStep("edit 1 x" + text)
	typist.expectScroll(0, 50)
	scrollToEnd()
	typist.ask(func(tree *tree) { tree.DeleteBackward(1) })
	typist.expectStep("edit 1 " + text)
	typist.expectScroll(0, 50)
	typist.tapKey(keyEscape)
	typist.expectStep("end 1", "out 1")
	scrollToEnd()
	// The caret of a field not edited shows nowhere.
	typist.ask(func(tree *tree) { tree.InsertText(1, "y") })
	typist.expectStep("edit 1 y" + text)
	typist.expectScroll(50, 50)
	typist.ask(func(tree *tree) {
		tree.StartEditing(1)
		tree.SetSelection(1, 0, 0)
	})
	typist.expectStep("start 1")
	typist.expectScroll(0, 50)
}

// Its breaks are runes as any, so it wraps as one long word, ten to a line.
func TestAMaskedMultilineFieldWrapsWhatItShows(t *testing.T) {
	text := "pé\n" + strings.Repeat("x", 12) + "\nab"
	typist := newMultilineTypist(t, text, 1000, func(_ *tree, field element) { field.Mask('•') })
	rect, _ := typist.trees[0].Tree.Rect(1)
	if rect.Height != 40 {
		t.Errorf("the field is %v high", rect.Height)
	}
	typist.expectDrawnText(strings.Repeat("•", 18))
	typist.expectCaretBox("at the end", len(text), 80, 20)
	typist.tapKey(keyUp)
	typist.expectStep()
	typist.expectCaretBox("a line up", 9, 80, 0)
	typist.tapKey(keyHome)
	typist.expectStep()
	typist.expectCaretBox("at the first line's start", 0, 0, 0)
	typist.tapKeysWithShift(keyDown)
	typist.expectStep()
	typist.expectSelection("a line down with Shift", 11, 0, 11)
	if edit, _ := typist.findEdit(1); !slices.Equal(edit.SelectionBoxes, []m.Rect{{Width: 100, Height: 20}}) {
		t.Errorf("the selection lies at %v", edit.SelectionBoxes)
	}
	typist.timePassed = time.Minute
	typist.press(ui.ButtonLeft, 21, 25)
	typist.expectStep()
	typist.expectSelection("pressed on the second line", 13, 13, 13)
	typist.tapKey(keyEnter)
	typist.typeText("é")
	typist.expectStep("edit 1 "+text[:13]+"\n"+text[13:], "edit 1 "+text[:13]+"\né"+text[13:])
	typist.expectDrawnText(strings.Repeat("•", 20))
	typist.expectCaretBox("typed behind a break", 16, 40, 20)
	// A move goes by the text as the update has it.
	typist.typeText("z")
	typist.typeText("z")
	typist.tapKey(keyUp)
	if told := typist.step(); len(told) != 2 {
		t.Errorf("told of %q", told)
	}
	typist.expectSelection("typed and moved up at once", 7, 7, 7)
}
