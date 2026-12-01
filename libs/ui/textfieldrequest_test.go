package ui_test

import (
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// ask has the game ask something of the tree as it declares it anew, which is then settled.
func (typist *typist) ask(request func(tree *tree)) {
	declare := typist.declare
	typist.declare = func(tree *tree, texts map[gameID]string) []element {
		request(tree)
		return declare(tree, texts)
	}
	typist.layOut()
	typist.declare = declare
}

// Asked again, it changes nothing.
func TestTheGameStartsEditingAField(t *testing.T) {
	typist := newFieldTypist(t, "ab")
	typist.ask(func(tree *tree) { tree.StartEditing(1) })
	typist.expectEditing(0)
	typist.typeText("c")
	typist.expectStep("start 1", "edit 1 abc")
	typist.expectEditing(1)
	typist.expectNoFocus()
	typist.expectCaret(3, 30)
	typist.tapKeys(keyLeft)
	typist.expectStep()
	typist.ask(func(tree *tree) { tree.StartEditing(1) })
	typist.expectStep()
	typist.expectCaret(2, 20)
	// The next update is asked nothing more.
	typist.tapKeys(keyEnter)
	typist.expectStep("submit 1", "end 1")
	typist.expectStep()
	typist.expectEditing(0)
}

// One field of a window is edited at most.
func TestTheGameStartsEditingAnotherField(t *testing.T) {
	typist := newEditingTypist(t, "ab")
	typist.ask(func(tree *tree) { tree.StartEditing(3) })
	typist.expectStep("end 1", "start 3")
	typist.expectEditing(3)
}

func TestTheGameStartsEditingNoFieldThatCannotBe(t *testing.T) {
	typist := newTypist(t, map[gameID]string{}, func(tree *tree, texts map[gameID]string) []element {
		return []element{declareField(tree, 1, "a").State(ui.VisualStateFlagDisabled, 0), tree.Button(2)}
	})
	typist.ask(func(tree *tree) {
		for id := range gameID(4) {
			tree.StartEditing(id)
			tree.InsertText(id, "x")
			tree.DeleteBackward(id)
			tree.SetSelection(id, 0, 1)
		}
	})
	typist.expectStep()
	typist.expectEditing(0)
}

// A key held then types nothing until it is released, as with any start.
func TestAKeyHeldAsTheGameStartsEditingTypesNothing(t *testing.T) {
	typist := newFieldTypist(t, "")
	typist.pressKey(keyW)
	typist.expectStep()
	typist.ask(func(tree *tree) { tree.StartEditing(1) })
	typist.repeatKey(keyW)
	typist.typeText("w")
	typist.releaseKey(keyW)
	typist.pressKey(keyS)
	typist.typeText("s")
	typist.expectStep("start 1", "edit 1 s")
}

// Focus the game moves in the same update has moved before.
func TestTheGameStartsEditingAFieldItFocuses(t *testing.T) {
	typist := newFieldTypist(t, "")
	typist.ask(func(tree *tree) { tree.StartEditing(1) })
	typist.settleFocus(typist.requestFocus(1), typist.trees...)
	typist.expectStep("in 1", "start 1")
	typist.expectEditing(1)
}

func TestTheGameStopsEditing(t *testing.T) {
	typist := newEditingTypist(t, "ab")
	typist.ask(func(tree *tree) { tree.StopEditing() })
	typist.expectEditing(1)
	typist.typeText("c")
	typist.expectStep("end 1")
	typist.expectEditing(0)
	typist.ask(func(tree *tree) { tree.StopEditing() })
	typist.expectStep()
}

func TestFocusGoesBackAsTheGameStopsEditing(t *testing.T) {
	typist := newFieldTypist(t, "")
	typist.layOut(typist.requestFocus(2)...)
	typist.click(ui.ButtonLeft, 5, 5)
	typist.expectStep("in 2", "start 1", "click 1", "out 2", "in 1")
	typist.ask(func(tree *tree) { tree.StopEditing() })
	typist.expectStep("end 1", "out 1", "in 2")
}

// The editing stopped is that of the window the tree is seen in, and a field is looked for there
// first.
func TestAFieldIsFoundInTheWindowItIsAskedOfIn(t *testing.T) {
	player := newPlayer(t)
	place := func(window windowID, id gameID) placedTree {
		placed := placeTreeOf(func(tree *tree) []element { return []element{declareField(tree, id, "a")} })
		placed.Window = window
		return placed
	}
	expectEdited := func(want ...windowID) {
		t.Helper()
		if windows := player.state.AppendEditedWindows(nil); !slices.Equal(windows, want) {
			t.Errorf("edited in %v, want %v", windows, want)
		}
	}
	first := place(mainWindow, 1)
	second := place(otherWindow, 1)
	second.Tree.StartEditing(1)
	player.update(first, second)
	expectEdited(otherWindow)

	second.Tree.StopEditing()
	player.update(first, second)
	expectEdited()

	// One of another window alone is found there.
	second = place(otherWindow, 2)
	first.Tree.StartEditing(2)
	player.update(first, second)
	expectEdited(otherWindow)
	first.Tree.StopEditing()
	player.update(first, second)
	expectEdited(otherWindow)

	// A selection shows in its window alone.
	second = place(otherWindow, 1)
	first.Tree.StartEditing(1)
	second.Tree.StartEditing(1)
	player.update(first, second)
	expectEdited(mainWindow, otherWindow)
	second.Tree.SetSelection(1, 0, 0)
	trees := []placedTree{first, second}
	player.state.SettleTextFields(trees, measurer{})
	for index, want := range []int{1, 0} {
		if edit, _ := findInspected(t, trees[index].Tree.Inspect(nil), 1).Edit.Get(); edit.CaretOffset != want {
			t.Errorf("window %d shows its caret at %d, want %d", index, edit.CaretOffset, want)
		}
	}
}

// What a tree asks of a field may come before it is declared in another, and what is asked of a
// tree that takes no focus comes to nothing.
func TestAFieldOfAnotherTreeIsAskedOfAndOneThatTakesNoFocusIsNot(t *testing.T) {
	player := newPlayer(t)
	asking := placeTreeOf(func(tree *tree) []element { return nil })
	asking.TakesFocus = false
	withField := placeTreeOf(func(tree *tree) []element { return []element{declareField(tree, 1, "a")} })
	asking.Tree.StartEditing(1)
	player.update(asking, withField)
	player.expectEditing(1)

	withField.TakesFocus = false
	asking.Tree.StartEditing(1)
	player.update(asking, withField)
	player.expectEditing(0)
}

// The player sees it in the update it is asked in, with the caret at either end.
func TestTheGameSelectsInAField(t *testing.T) {
	typist := newEditingTypist(t, "abcdef")
	typist.ask(func(tree *tree) { tree.SetSelection(1, 1, 3) })
	if edit, _ := typist.findEdit(1); edit.CaretOffset != 3 || edit.SelectionFrom != 1 || edit.SelectionTo != 3 {
		t.Errorf("shown is %+v, want selected from 1 to 3", edit)
	}
	typist.expectStep()
	typist.expectSelection("selected", 3, 1, 3)
	typist.ask(func(tree *tree) {
		tree.SetSelection(1, 0, 0)
		tree.SetSelection(1, 5, 2)
		tree.SetSelection(3, 0, 0)
		tree.InsertText(1, "")
	})
	// Another field's shows in that alone, and text not yet inserted moves nothing.
	if edit, _ := typist.findEdit(1); edit.CaretOffset != 2 || edit.SelectionFrom != 2 || edit.SelectionTo != 5 {
		t.Errorf("shown is %+v, want selected from 2 to 5", edit)
	}
	typist.tapKeysWithShift(keyLeft)
	typist.expectStep()
	typist.expectSelection("selected back", 1, 1, 5)
	typist.ask(func(tree *tree) { tree.SetSelection(1, 4, 4) })
	typist.typeText("x")
	typist.expectStep("edit 1 abcdxef")
}

// The selection answered is one to be handed back, the caret at its own end.
func TestASelectionHandedBackIsAsItWas(t *testing.T) {
	typist := newEditingTypist(t, "abcdef")
	for _, key := range []int32{keyLeft, keyRight} {
		typist.ask(func(tree *tree) { tree.SetSelection(1, 3, 3) })
		typist.tapKeysWithShift(key, key)
		typist.expectStep()
		from, to, _ := typist.state.Selection(1)
		if want := map[int32]int{keyLeft: 1, keyRight: 5}[key]; from != 3 || to != want {
			t.Errorf("selected is from %d to %d, want from 3 to %d", from, to, want)
		}
		typist.ask(func(tree *tree) { tree.SetSelection(1, 0, 6) })
		typist.expectStep()
		typist.ask(func(tree *tree) { tree.SetSelection(1, from, to) })
		typist.expectStep()
		typist.expectSelection("handed back", to, min(from, to), max(from, to))
	}
}

// The left button, still held, selects no further.
func TestWhatTheGameAsksEndsADrag(t *testing.T) {
	for name, test := range map[string]struct {
		request  func(tree *tree)
		told     []string
		caret    int
		otherEnd int
	}{
		"selected": {func(tree *tree) { tree.SetSelection(1, 1, 2) }, nil, 2, 1},
		"inserted": {func(tree *tree) { tree.InsertText(1, "xyzw") }, []string{"edit 1 xyzwf"}, 4, 4},
		"started again": {func(tree *tree) {
			tree.StopEditing()
			tree.StartEditing(1)
		}, []string{"end 1", "start 1"}, 6, 6},
	} {
		typist := newFieldTypist(t, "abcdef")
		typist.press(ui.ButtonLeft, 0, 5)
		typist.moveTo(50, 5)
		typist.expectStep("start 1")
		typist.expectSelection(name+" before", 5, 0, 5)
		typist.ask(test.request)
		typist.moveTo(30, 5)
		typist.expectStep(test.told...)
		typist.expectSelection(name, test.caret, min(test.caret, test.otherEnd), max(test.caret, test.otherEnd))
	}
}

// A game that changes the text says in the same update where the caret goes in it.
func TestASelectionIsOfTheTextDeclaredWithIt(t *testing.T) {
	typist := newEditingTypist(t, "ab")
	typist.texts[1] = "abcdé"
	typist.ask(func(tree *tree) { tree.SetSelection(1, 4, 100) })
	typist.expectStep()
	typist.expectSelection("selected past the end", 6, 4, 6)
	// Its place is kept until the text reaches it.
	typist.texts[1] = "abcdéfg"
	typist.layOut()
	typist.expectStep()
	typist.expectSelection("reached", 8, 4, 8)
	typist.ask(func(tree *tree) { tree.SetSelection(1, 5, 5) })
	typist.typeText("x")
	typist.expectStep("edit 1 abcdxéfg")
}

func TestASelectionBelowZeroPanics(t *testing.T) {
	tree := newTree()
	expectPanic(t, "ui: SetSelection was given -1 and 2", func() { tree.SetSelection(1, -1, 2) })
	expectPanic(t, "ui: SetSelection was given 0 and -2", func() { tree.SetSelection(1, 0, -2) })
}

func TestTheGameInsertsAndDeletesInAFieldEdited(t *testing.T) {
	typist := newEditingTypist(t, "ab")
	typist.tapKeys(keyLeft)
	typist.expectStep()
	typist.ask(func(tree *tree) {
		tree.InsertText(1, "xy")
		tree.DeleteBackward(1)
		tree.InsertText(1, "z")
	})
	typist.typeText("w")
	typist.expectStep("edit 1 axyb", "edit 1 axb", "edit 1 axzb", "edit 1 axzwb")
	typist.expectCaret(4, 40)
	typist.ask(func(tree *tree) {
		tree.SetSelection(1, 1, 4)
		tree.DeleteBackward(1)
	})
	typist.expectStep("edit 1 ab")
	typist.expectCaret(1, 10)
}

// The end goes with the text, as the caret was never put anywhere.
func TestTheGameInsertsAndDeletesAtTheEndOfAFieldNeverEdited(t *testing.T) {
	typist := newFieldTypist(t, "ab")
	typist.ask(func(tree *tree) {
		tree.InsertText(1, "c")
		tree.InsertText(1, "d")
		tree.DeleteBackward(1)
	})
	typist.expectStep("edit 1 abc", "edit 1 abcd", "edit 1 abc")
	typist.expectEditing(0)
	typist.texts[1] = "name"
	typist.ask(func(tree *tree) { tree.InsertText(1, "s") })
	typist.expectStep("edit 1 names")
	typist.texts[1] = "name"
	typist.ask(func(tree *tree) { tree.DeleteBackward(1) })
	typist.expectStep("edit 1 nam")
}

func TestAChangeTheGameAsksForIsToldOfTheField(t *testing.T) {
	typist := newFieldTypist(t, "a")
	typist.ask(func(tree *tree) { tree.InsertText(3, "x") })
	typist.moveTo(5, 7)
	told := typist.update(typist.trees...)
	index := slices.IndexFunc(told, func(told interaction) bool { return told.Kind == ui.InteractionEdit })
	want := interaction{ID: 3, Kind: ui.InteractionEdit, Button: ui.ButtonNone, Rect: m.Rect{Y: 60, Width: 100, Height: 20}, Text: "x"}
	if index < 0 || told[index] != want {
		t.Errorf("told of %+v, want %+v", told, want)
	}
}

// A field edited no more has its caret where the player left it, or the game put it.
func TestTheGameInsertsWhereTheCaretOfAFieldEditedEarlierIs(t *testing.T) {
	typist := newEditingTypist(t, "abc")
	typist.tapKeys(keyLeft, keyEnter)
	typist.expectStep("submit 1", "end 1")
	typist.expectStep()
	typist.ask(func(tree *tree) { tree.InsertText(1, "xy") })
	typist.expectStep("edit 1 abxyc")
	typist.ask(func(tree *tree) { tree.DeleteBackward(1) })
	typist.expectStep("edit 1 abxc")
	typist.ask(func(tree *tree) { tree.SetSelection(1, 0, 2) })
	typist.expectStep()
	typist.ask(func(tree *tree) { tree.InsertText(1, "z") })
	typist.expectStep("edit 1 zxc")
	// Its place is kept while the text is shorter.
	typist.texts[1] = ""
	typist.ask(func(tree *tree) { tree.DeleteBackward(1) })
	typist.expectStep()
	typist.texts[1] = "pq"
	typist.ask(func(tree *tree) { tree.InsertText(1, "r") })
	typist.expectStep("edit 1 prq")
	// Edited again, it starts at the end.
	typist.ask(func(tree *tree) { tree.StartEditing(1) })
	typist.expectStep("start 1")
	typist.expectCaret(3, 30)
}

func TestASelectionOfAFieldNeverEditedIsKeptUntilItIsEdited(t *testing.T) {
	typist := newFieldTypist(t, "abc")
	typist.ask(func(tree *tree) { tree.SetSelection(1, 1, 2) })
	typist.expectStep()
	if _, _, isEdited := typist.state.Selection(1); isEdited {
		t.Error("a field not edited has a selection")
	}
	typist.expectStep()
	typist.ask(func(tree *tree) { tree.InsertText(1, "x") })
	typist.expectStep("edit 1 axc")
	typist.ask(func(tree *tree) { tree.InsertText(1, "y") })
	typist.expectStep("edit 1 axyc")
	typist.ask(func(tree *tree) {
		tree.SetSelection(1, 0, 0)
		tree.StartEditing(1)
	})
	typist.expectStep("start 1")
	typist.expectCaret(4, 40)
	typist.ask(func(tree *tree) {
		tree.StopEditing()
		tree.StartEditing(1)
		tree.SetSelection(1, 0, 1)
	})
	typist.expectStep("end 1", "start 1")
	typist.expectSelection("selected", 1, 0, 1)
}

// A field no longer declared has its caret let go of, so that a list of them is not kept.
func TestTheCaretOfAFieldNoLongerDeclaredIsLetGoOf(t *testing.T) {
	isGone := false
	typist := newTypist(t, map[gameID]string{1: "abc"}, func(tree *tree, texts map[gameID]string) []element {
		if isGone {
			return nil
		}
		return []element{declareField(tree, 1, texts[1])}
	})
	typist.ask(func(tree *tree) { tree.SetSelection(1, 0, 0) })
	typist.expectStep()
	isGone = true
	typist.layOut()
	typist.expectStep()
	isGone = false
	typist.layOut()
	typist.ask(func(tree *tree) { tree.InsertText(1, "d") })
	typist.expectStep("edit 1 abcd")

	// Nor is it of one that is gone as it is edited.
	typist.press(ui.ButtonLeft, 5, 5)
	typist.tapKeys(keyHome)
	typist.expectStep("start 1")
	isGone = true
	typist.layOut()
	typist.expectStep("end 1")
	isGone = false
	typist.layOut()
	typist.ask(func(tree *tree) { tree.InsertText(1, "e") })
	typist.expectStep("edit 1 abcde")
}

// A field disabled keeps its caret, and takes nothing meanwhile.
func TestAFieldDisabledKeepsItsCaret(t *testing.T) {
	states := ui.VisualStateFlags(0)
	typist := newTypist(t, map[gameID]string{1: "abc"}, func(tree *tree, texts map[gameID]string) []element {
		return []element{declareField(tree, 1, texts[1]).State(states, 0)}
	})
	typist.press(ui.ButtonLeft, 5, 5)
	typist.tapKeys(keyHome)
	typist.expectStep("start 1")
	states = ui.VisualStateFlagDisabled
	typist.ask(func(tree *tree) {
		tree.InsertText(1, "x")
		tree.DeleteBackward(1)
	})
	typist.expectStep("end 1")
	states = 0
	typist.ask(func(tree *tree) { tree.InsertText(1, "y") })
	typist.expectStep("edit 1 yabc")
}

// Each change of an update is made to the one before, the editing begun or ended between or not.
func TestChangesOfAnUpdateAreMadeToTheOneBeforeAcrossEditings(t *testing.T) {
	typist := newFieldTypist(t, "a")
	typist.ask(func(tree *tree) { tree.InsertText(1, "b") })
	typist.press(ui.ButtonLeft, 95, 5)
	typist.typeText("c")
	typist.tapKeys(keyEnter)
	typist.release(ui.ButtonLeft, 50, 35)
	typist.press(ui.ButtonLeft, 95, 5)
	typist.typeText("d")
	typist.expectStep("edit 1 ab", "start 1", "edit 1 abc", "submit 1", "end 1", "start 1", "edit 1 abcd")
	// An update later it starts from what is declared.
	typist.texts[1] = "x"
	typist.layOut()
	typist.tapKeys(keyEnter)
	typist.expectStep("submit 1", "end 1")
	typist.texts[1] = "xy"
	typist.ask(func(tree *tree) { tree.InsertText(1, "z") })
	typist.expectStep("edit 1 xyz")
}

func TestTheCaretIsSolidAsTheGameMovesItOrInserts(t *testing.T) {
	for name, request := range map[string]func(tree *tree){
		"selects": func(tree *tree) { tree.SetSelection(1, 1, 1) },
		"inserts": func(tree *tree) { tree.InsertText(1, "x") },
	} {
		typist := newEditingTypist(t, "ab")
		typist.timePassed = 600 * time.Millisecond
		typist.expectStep()
		if edit, _ := typist.findEdit(1); edit.IsCaretShown {
			t.Errorf("%s: the caret shows before", name)
		}
		typist.timePassed = 0
		typist.ask(request)
		typist.step()
		if edit, _ := typist.findEdit(1); !edit.IsCaretShown {
			t.Errorf("%s: the caret does not show", name)
		}
	}
}

// Trees are given again where those declared since could not be laid out.
func TestWhatIsAskedOfATextFieldIsDoneOnce(t *testing.T) {
	typist := newEditingTypist(t, "a")
	typist.ask(func(tree *tree) { tree.InsertText(1, "b") })
	for _, want := range []int{1, 0} {
		if told := typist.update(typist.trees...); len(told) != want {
			t.Errorf("told of %+v, want %d changes", told, want)
		}
	}
}

// Each of two windows' fields with an ID has the caret its own editing left.
func TestTheCaretsOfFieldsOfOneIDAreTheirWindows(t *testing.T) {
	player := newPlayer(t)
	var trees []placedTree
	place := func() {
		trees = nil
		for _, window := range []windowID{mainWindow, otherWindow} {
			placed := placeTreeOf(func(tree *tree) []element { return []element{declareField(tree, 1, "abc")} })
			placed.Window = window
			trees = append(trees, placed)
		}
	}
	place()
	for index := range trees {
		trees[index].Tree.SetSelection(1, index, index)
	}
	player.update(trees...)
	place()
	for index := range trees {
		trees[index].Tree.InsertText(1, "x")
	}
	told := player.update(trees...)
	if len(told) != 2 || told[0].Text != "xabc" || told[1].Text != "axbc" {
		t.Errorf("told of %+v, want the x where each caret is", told)
	}
}

// What was asked of a tree is gone with its declaration.
func TestWhatIsAskedOfATextFieldIsLetGoOfByAReset(t *testing.T) {
	player := newPlayer(t)
	tree := newTree()
	tree.StartEditing(1)
	tree.Reset()
	tree.Add(0, declareField(tree, 1, ""))
	player.update(placeTree(tree))
	player.expectEditing(0)
}
