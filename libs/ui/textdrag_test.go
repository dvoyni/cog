package ui_test

import (
	"strings"
	"testing"
	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// pressWithShift presses the left button at (x, y), Shift being held.
func (p *player) pressWithShift(x, y float32) {
	p.press(ui.ButtonLeft, x, y)
	p.events[len(p.events)-1].IsShiftHeld = true
}

// clickTimes clicks the left button at (x, y) count times, but for the last release.
func (p *player) clickTimes(count int, x, y float32) {
	for range count - 1 {
		p.click(ui.ButtonLeft, x, y)
	}
	p.press(ui.ButtonLeft, x, y)
}

// A character of the stand-in font is 10 units wide, and the place nearest the press is it.
func TestAPressPlacesTheCaret(t *testing.T) {
	const text = "abe" + accent + "def"
	place := func(of string) int { return strings.Index(text, of) }
	for name, test := range map[string]struct {
		x    float32
		want int
	}{
		"at the start":              {0, 0},
		"in a letter's near half":   {14, 1},
		"in its far half":           {16, 2},
		"in one with an accent":     {24, 2},
		"behind that":               {26, place("d")},
		"between two":               {40, place("e" + "f")},
		"behind the text":           {90, len(text)},
		"in the last one's far end": {58, len(text)},
	} {
		typist := newFieldTypist(t, text)
		typist.press(ui.ButtonLeft, test.x, 5)
		typist.expectStep("start 1")
		typist.expectSelection(name, test.want, test.want, test.want)

		// And in the field that is edited.
		typist.release(ui.ButtonLeft, test.x, 5)
		typist.tapKey(keySelectAll)
		typist.expectStep("click 1", "in 1")
		typist.timePassed = time.Second
		typist.press(ui.ButtonLeft, test.x, 5)
		typist.expectStep()
		typist.expectSelection(name+", edited", test.want, test.want, test.want)
	}
}

func TestOnlyTheLeftButtonPlacesTheCaret(t *testing.T) {
	typist := newEditingTypist(t, "abcdef")
	typist.release(ui.ButtonLeft, 5, 5)
	typist.press(ui.ButtonRight, 21, 5)
	typist.moveTo(41, 5)
	typist.step()
	typist.expectSelection("pressed by the right button", 6, 6, 6)

	typist = newFieldTypist(t, "abcdef")
	typist.click(ui.ButtonLeft, 11, 5)
	typist.press(ui.ButtonRight, 21, 5)
	typist.moveTo(41, 5)
	typist.step()
	typist.expectSelection("dragged by the right button", 1, 1, 1)
}

func TestThePlaceOfAPressIsFoundInTheTextAsItLies(t *testing.T) {
	// The 30 letters are 300 units long, in a field of 100 at (10, 0).
	const text = "abcdefghijklmnopqrstuvwxyzabcd"
	newPaddedTypist := func(isAtEnd bool) *typist {
		return newTypist(t, map[gameID]string{1: text}, func(tree *tree, texts map[gameID]string) []element {
			params := fieldParams{text: texts[1], isAtEnd: isAtEnd}
			return []element{tree.TextField(1, fieldVisual{}, params).Width(110).Padding(0, 5).Left(5)}
		})
	}
	typist := newPaddedTypist(false)
	typist.press(ui.ButtonLeft, 31, 5)
	typist.step()
	typist.expectSelection("not scrolled", 2, 2, 2)
	typist.release(ui.ButtonLeft, 31, 5)
	typist.tapKey(keyTextEnd)
	typist.step()
	// The line is now moved by 201 units, which leave its caret room.
	typist.press(ui.ButtonLeft, 50, 5)
	typist.step()
	typist.expectSelection("scrolled", 24, 24, 24)
	typist.release(ui.ButtonLeft, 50, 5)
	typist.step()

	typist = newPaddedTypist(true)
	typist.press(ui.ButtonLeft, 31, 5)
	typist.step()
	typist.expectSelection("at its end", 22, 22, 22)
}

func TestThePlaceOfAPressIsFoundHoweverTheScreenIsSeen(t *testing.T) {
	for _, unitsToPoints := range []m.Mat2x3{
		m.Scaling2x3(2, 4), m.Rotation2x3(1).Mul(m.Scaling2x3(2, 4)), m.Scaling2x3(-2, 4),
	} {
		tree := newTree()
		tree.Add(0, declareField(tree, 1, "abcdef"))
		shown := m.Rect{X: 100, Y: 50, Width: 200, Height: 200}
		tree.LayOut(shown, measurer{})
		placed := placeLaidOutTree(tree, m.Rect{X: -2000, Y: -2000, Width: 4000, Height: 4000}, tree.AppendVisualLayers(nil))
		placed.PointsToUnits, _ = unitsToPoints.Inverse()
		player := newPlayer(t)
		point := unitsToPoints.TransformPoint(m.Vec2{X: 121, Y: 55})
		player.press(ui.ButtonLeft, point.X, point.Y)
		player.update(placed)
		if from, to, _ := player.state.Selection(1); from != 2 || to != 2 {
			t.Errorf("pressed, selected is from %d to %d, want the caret at 2", from, to)
		}
		point = unitsToPoints.TransformPoint(m.Vec2{X: 141, Y: 55})
		player.moveTo(point.X, point.Y)
		player.update(placed)
		if from, to, _ := player.state.Selection(1); from != 2 || to != 4 {
			t.Errorf("dragged, selected is from %d to %d, want from 2 to 4", from, to)
		}
	}
}

func TestAPressIsPlacedByTheParamsOfTheStates(t *testing.T) {
	typist := newTypist(t, map[gameID]string{1: "abcdef"}, func(tree *tree, texts map[gameID]string) []element {
		return []element{declareField(tree, 1, texts[1]).TextStateParams(ui.VisualStateFlagEditing, fieldParams{size: 20})}
	})
	typist.click(ui.ButtonLeft, 41, 5)
	typist.step()
	typist.expectSelection("not edited yet", 4, 4, 4)
	typist.timePassed = time.Second
	typist.press(ui.ButtonLeft, 41, 5)
	typist.step()
	typist.expectSelection("edited", 2, 2, 2)

	typist.texts[1] = "ab cd ef"
	typist.step()
	typist.clickTimes(2, 61, 5)
	typist.step()
	typist.expectSelection("a word, edited", 5, 3, 5)
}

func TestADragSelectsFromWhereItWasPressed(t *testing.T) {
	typist := newFieldTypist(t, "abcdef")
	typist.press(ui.ButtonLeft, 21, 5)
	typist.expectStep("start 1")
	for _, move := range []struct {
		doing           string
		x, y            float32
		caret, from, to int
	}{
		{"to the right", 41, 5, 4, 2, 4},
		{"further, below the field", 51, 300, 5, 2, 5},
		{"back over the press", 1, 5, 0, 0, 2},
		{"to the press", 21, 5, 2, 2, 2},
		{"past the text's end", 80, 5, 6, 2, 6},
	} {
		typist.moveTo(move.x, move.y)
		typist.expectStep()
		typist.expectSelection(move.doing, move.caret, move.from, move.to)
	}
	// The release is a click, which counts as one though it dragged.
	typist.release(ui.ButtonLeft, 31, 5)
	typist.expectStep("click 1", "in 1")
	typist.expectSelection("released", 3, 2, 3)
	typist.moveTo(61, 5)
	typist.expectStep()
	typist.expectSelection("moved, released", 3, 2, 3)
	typist.typeText("x")
	typist.expectStep("edit 1 abxdef")
}

func TestADragOfOneUpdateSelects(t *testing.T) {
	typist := newFieldTypist(t, "abcdef")
	typist.press(ui.ButtonLeft, 21, 5)
	typist.release(ui.ButtonLeft, 41, 5)
	typist.moveTo(1, 5)
	typist.expectStep("start 1", "click 1", "in 1")
	typist.expectSelection("dragged", 4, 2, 4)

	// Outside its window too.
	typist.timePassed = time.Second
	typist.press(ui.ButtonLeft, 21, 5)
	typist.leave()
	typist.release(ui.ButtonLeft, -10, 5)
	typist.expectStep()
	typist.expectSelection("released outside", 0, 0, 2)

	// A release names whichever window the system says it is in.
	typist.enter()
	typist.press(ui.ButtonLeft, 21, 5)
	typist.moveTo(41, 5)
	typist.window = otherWindow
	typist.release(ui.ButtonLeft, 1, 5)
	typist.window = mainWindow
	typist.step()
	typist.expectSelection("released in another window", 4, 2, 4)
}

// The line moves as it is pressed, but the pointer does not.
func TestAPressThatScrollsTheLineSelectsNothing(t *testing.T) {
	typist := makeScrollingTypist(t, 30, false)
	typist.timePassed = time.Second / 60
	// It is in the padding, where the 11th character starts.
	typist.press(ui.ButtonLeft, 109, 10)
	for range 60 {
		typist.step()
		typist.expectSelection("pressed", 10, 10, 10)
	}
	typist.release(ui.ButtonLeft, 109, 10)
	typist.step()
	typist.expectSelection("released", 10, 10, 10)
}

func TestShiftAndAPressExtendsWhatIsSelected(t *testing.T) {
	typist := newFieldTypist(t, "abcdef")
	typist.pressWithShift(41, 5)
	typist.expectStep("start 1")
	typist.expectSelection("not edited yet, it only places the caret", 4, 4, 4)
	typist.release(ui.ButtonLeft, 41, 5)
	typist.step()
	typist.timePassed = time.Second
	extend := func(doing string, x float32, caret, from, to int) {
		t.Helper()
		typist.pressWithShift(x, 5)
		typist.step()
		typist.expectSelection(doing, caret, from, to)
	}
	extend("to the left", 21, 2, 2, 4)
	extend("less far", 31, 3, 3, 4)
	extend("over where it started", 51, 5, 4, 5)
	extend("to where it started", 41, 4, 4, 4)
	extend("to the left again", 21, 2, 2, 4)
	// A drag goes on from there.
	typist.moveTo(61, 5)
	typist.step()
	typist.expectSelection("dragged", 6, 4, 6)
	typist.release(ui.ButtonLeft, 61, 5)
	typist.step()
	typist.press(ui.ButtonLeft, 11, 5)
	typist.step()
	typist.expectSelection("pressed without it", 1, 1, 1)

	// What was selected backwards is extended from its end.
	typist.tapKey(keyTextEnd)
	typist.tapKeysWithShift(keyLeft, keyLeft)
	typist.step()
	typist.release(ui.ButtonLeft, 11, 5)
	extend("what keys selected", 31, 3, 3, 6)

	// The text has become shorter, and what is extended starts where it shows.
	typist.texts[1] = "abcd"
	typist.step()
	extend("text that is shorter", 21, 2, 2, 4)
	typist.texts[1] = "abcdef"
	typist.step()
	typist.expectSelection("text that was shorter", 2, 2, 4)
}

// A game that changes the text while it is selected in leaves the drag on.
func TestADragOfTextTheGameChangesStartsWhereItShows(t *testing.T) {
	typist := newFieldTypist(t, "abcdef")
	typist.press(ui.ButtonLeft, 51, 5)
	typist.step()
	typist.texts[1] = "abc"
	typist.step()
	typist.moveTo(11, 5)
	typist.step()
	typist.expectSelection("text that is shorter", 1, 1, 3)
	typist.release(ui.ButtonLeft, 11, 5)
	typist.texts[1] = "abcdef"
	typist.step()
	typist.expectSelection("text that was shorter", 1, 1, 3)
}

// Where the press is in no word it is the one before it that is selected.
func TestTwoClicksSelectAWordAndThreeALine(t *testing.T) {
	const text = " ab, cd"
	for name, test := range map[string]struct {
		count    int
		x        float32
		from, to int
	}{
		"two on a word":               {2, 22, 1, 3},
		"two on its last half":        {2, 29, 1, 3},
		"two on its first letter":     {2, 11, 1, 3},
		"two behind it":               {2, 31, 1, 3},
		"two between":                 {2, 42, 1, 3},
		"two on another":              {2, 61, 5, 7},
		"two behind the text":         {2, 90, 5, 7},
		"two where no word is before": {2, 5, 0, 3},
		"three":                       {3, 22, 0, len(text)},
		"four":                        {4, 22, 0, len(text)},
	} {
		typist := newFieldTypist(t, text)
		typist.clickTimes(test.count, test.x, 5)
		typist.step()
		typist.expectSelection(name, test.to, test.from, test.to)
	}

	typist := newFieldTypist(t, "")
	for count := 2; count <= 3; count++ {
		typist.clickTimes(count, 5, 5)
		typist.step()
		typist.expectSelection("no text", 0, 0, 0)
		typist.release(ui.ButtonLeft, 5, 5)
		typist.timePassed = time.Second
	}

	typist = newFieldTypist(t, "ab\ncd")
	typist.clickTimes(3, 36, 5)
	typist.step()
	typist.expectSelection("three on a line", 5, 3, 5)
}

func TestADragGoesOnByWhatItsPressSelected(t *testing.T) {
	const text = "ab cd ef gh"
	typist := newFieldTypist(t, text)
	typist.clickTimes(2, 41, 5)
	typist.step()
	typist.expectSelection("pressed", 5, 3, 5)
	for _, move := range []struct {
		doing           string
		x               float32
		caret, from, to int
	}{
		{"within the word", 31, 5, 3, 5},
		{"onto the next", 61, 8, 3, 8},
		{"between", 81, 8, 3, 8},
		{"onto the one before", 11, 0, 0, 5},
		{"back", 41, 5, 3, 5},
	} {
		typist.moveTo(move.x, 5)
		typist.step()
		typist.expectSelection(move.doing, move.caret, move.from, move.to)
	}
	typist.release(ui.ButtonLeft, 41, 5)
	typist.step()

	// Shift and two clicks extend to the word.
	typist.timePassed = time.Second
	typist.press(ui.ButtonLeft, 11, 5)
	typist.release(ui.ButtonLeft, 11, 5)
	typist.step()
	typist.pressWithShift(61, 5)
	typist.release(ui.ButtonLeft, 61, 5)
	typist.pressWithShift(61, 5)
	typist.step()
	typist.expectSelection("extended by two clicks", 8, 1, 8)
	typist.release(ui.ButtonLeft, 61, 5)
	typist.pressWithShift(11, 5)
	typist.release(ui.ButtonLeft, 11, 5)
	typist.pressWithShift(11, 5)
	typist.step()
	typist.expectSelection("extended by two clicks on the word it starts in", 2, 0, 2)
	typist.release(ui.ButtonLeft, 61, 5)
	typist.step()

	typist = newFieldTypist(t, "ab\ncd\nef")
	typist.clickTimes(3, 41, 5)
	typist.moveTo(1, 5)
	typist.step()
	typist.expectSelection("three clicks and a drag to another line", 0, 0, 5)
}

// Past a side it selects on by the time that passes, at any rate of updates.
func TestADragPastTheFieldsSideScrollsItsLineOn(t *testing.T) {
	for _, rate := range [...]int{20, 60, 240} {
		typist := makeScrollingTypist(t, 100, false)
		typist.timePassed = time.Second / time.Duration(rate)
		typist.press(ui.ButtonLeft, 6, 10)
		typist.moveTo(155, 10)
		typist.step()
		edit, _ := typist.findEdit(1)
		if edit.CaretOffset < 10 || edit.CaretOffset > 12 {
			t.Errorf("at %d updates a second, the caret is at %d as the drag gets past the side", rate, edit.CaretOffset)
		}
		for range rate {
			typist.step()
		}
		// 50 units past, it goes 250 a second, as a fifth of one is what 50 take.
		edit, _ = typist.findEdit(1)
		if edit.CaretOffset < 34 || edit.CaretOffset > 37 || edit.SelectionFrom != 0 {
			t.Errorf("at %d updates a second, the caret is at %d a second later, selected from %d", rate, edit.CaretOffset, edit.SelectionFrom)
		}
		for range 5 * rate {
			typist.step()
		}
		typist.expectSelection("to the end", 100, 0, 100)
		// Past the other side it starts at that, however long it was past this one: at the 90th.
		typist.moveTo(-45, 10)
		for range rate {
			typist.step()
		}
		edit, _ = typist.findEdit(1)
		if edit.CaretOffset < 63 || edit.CaretOffset > 66 {
			t.Errorf("at %d updates a second, the caret is at %d a second past the other side", rate, edit.CaretOffset)
		}
		for range 5 * rate {
			typist.step()
		}
		typist.expectSelection("to the start", 0, 0, 0)
		// Inside it stands where the pointer is.
		typist.moveTo(26, 10)
		for range rate {
			typist.step()
		}
		typist.expectSelection("inside", 2, 0, 2)
	}
}

func TestADragReachesTheFurtherPastTheSideTheFurtherThePointerIs(t *testing.T) {
	findCaret := func(x float32) int {
		typist := makeScrollingTypist(t, 200, false)
		typist.timePassed = time.Second / 60
		typist.press(ui.ButtonLeft, 6, 10)
		typist.moveTo(x, 10)
		for range 60 {
			typist.step()
		}
		edit, _ := typist.findEdit(1)
		return edit.CaretOffset
	}
	near := findCaret(115)
	far := findCaret(205)
	if near < 14 || near > 16 || far < 59 || far > 61 {
		t.Errorf("the caret is at %d with the pointer near the side, and at %d far from it", near, far)
	}
}

// A lost hold ends the drag and nothing else.
func TestADragOfTextEndsWithItsHold(t *testing.T) {
	for name, lose := range map[string]func(typist *typist){
		"released, made up": func(typist *typist) { typist.loseButton(ui.ButtonLeft) },
		"locked":            func(typist *typist) { typist.lockedWindows = []windowID{mainWindow} },
	} {
		typist := newFieldTypist(t, "abcdef")
		typist.press(ui.ButtonLeft, 21, 5)
		typist.moveTo(41, 5)
		typist.step()
		lose(typist)
		typist.step()
		typist.lockedWindows = nil
		typist.moveTo(61, 5)
		typist.expectStep()
		typist.expectSelection(name, 4, 2, 4)
	}
}

func TestAKeyThatDoesAnythingInTheFieldEndsTheDrag(t *testing.T) {
	for name, test := range map[string]struct {
		do              func(typist *typist)
		caret, from, to int
	}{
		"moved":   {func(typist *typist) { typist.tapKey(keyTextEnd) }, 6, 6, 6},
		"typed":   {func(typist *typist) { typist.typeText("x") }, 3, 3, 3},
		"deleted": {func(typist *typist) { typist.tapKey(keyBackspace) }, 2, 2, 2},
	} {
		typist := newFieldTypist(t, "abcdef")
		typist.press(ui.ButtonLeft, 21, 5)
		typist.moveTo(41, 5)
		typist.step()
		test.do(typist)
		typist.moveTo(11, 5)
		typist.step()
		typist.expectSelection(name, test.caret, test.from, test.to)
	}
}

// Editing ends and starts anew while the button is held.
func TestADragOfTextEndsWithTheEditing(t *testing.T) {
	typist := newFieldTypist(t, "abcdef")
	typist.click(ui.ButtonLeft, 21, 5)
	typist.step()
	typist.timePassed = time.Second
	typist.press(ui.ButtonLeft, 21, 5)
	typist.tapKey(keyEnter)
	typist.step(focusRequest{Window: mainWindow, ID: m.Some(gameID(1))})
	typist.expectEditing(0)
	typist.moveTo(41, 5)
	typist.step()
	typist.pressAction(ui.NavigationPress)
	typist.releaseAction(ui.NavigationPress)
	typist.step()
	typist.pressAction(ui.NavigationPress)
	typist.releaseAction(ui.NavigationPress)
	typist.step()
	typist.expectEditing(1)
	typist.moveTo(11, 5)
	typist.step()
	typist.expectSelection("edited anew", 6, 6, 6)
}

func TestTheCaretIsSolidAsItIsPlacedAndDragged(t *testing.T) {
	typist := newFieldTypist(t, "abcdef")
	typist.state.SetCaretBlinkTime(time.Second)
	typist.press(ui.ButtonLeft, 21, 5)
	typist.step()
	typist.timePassed = 1500 * time.Millisecond
	typist.step()
	if edit, _ := typist.findEdit(1); edit.IsCaretShown {
		t.Error("the caret shows half a second after it went out")
	}
	typist.moveTo(41, 5)
	typist.step()
	typist.expectCaret(4, 40)
	// Moved within the same place it goes out.
	typist.moveTo(42, 5)
	typist.step()
	if edit, _ := typist.findEdit(1); edit.IsCaretShown {
		t.Error("the caret shows though it was not moved")
	}
	typist.release(ui.ButtonLeft, 42, 5)
	typist.press(ui.ButtonLeft, 42, 5)
	typist.step()
	typist.expectCaret(4, 40)
}

// A field keeps the button, as what is draggable does, and tells of no drag.
func TestAFieldsDragMovesNoContentItIsIn(t *testing.T) {
	isDisabled := false
	player := newWheelPlayer(t, func(tree *tree) {
		field := declareField(tree, 1, "abcdef")
		if isDisabled {
			field = field.State(ui.VisualStateFlagDisabled, 0)
		}
		list := tree.Vertical(field, tree.NewElement().Width(100).Height(500)).ID(listID)
		tree.Add(0, list.ScrollX().ScrollY().DragScroll().Width(50).Height(100))
	})
	player.press(ui.ButtonLeft, 21, 10)
	player.moveTo(41, -50)
	for _, told := range player.update(0) {
		if told.Kind == ui.InteractionCancel || told.Kind == ui.InteractionDragStart {
			t.Errorf("told of %+v", told)
		}
	}
	player.expectAt(map[gameID]m.Vec2{listID: {}})
	if from, to, _ := player.state.Selection(1); from != 2 || to != 4 {
		t.Errorf("selected is from %d to %d, want from 2 to 4", from, to)
	}
	player.release(ui.ButtonLeft, 41, -50)
	player.update(0)

	// A disabled one leaves its drag to what it is in.
	isDisabled = true
	player.update(0)
	player.press(ui.ButtonLeft, 21, 10)
	player.moveTo(21, -30)
	player.update(0)
	player.expectAt(map[gameID]m.Vec2{listID: {Y: 40}})
}

func TestADragOfTextGoesOnThoughTheFieldsWindowShowsNothing(t *testing.T) {
	typist := newFieldTypist(t, "abcdef")
	typist.press(ui.ButtonLeft, 21, 5)
	typist.moveTo(41, 5)
	typist.step()
	minimized := typist.trees[0]
	minimized.TakesPointer = false
	typist.moveTo(1, 5)
	typist.update(minimized)
	if from, to, _ := typist.state.Selection(1); from != 2 || to != 4 {
		t.Errorf("minimized, selected is from %d to %d", from, to)
	}
	typist.step()
	typist.expectSelection("shown again", 0, 0, 2)
}
