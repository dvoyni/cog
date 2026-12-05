package ui_test

import (
	"fmt"
	"regexp"
	"slices"
	"strings"
	"testing"
	"time"
	"unicode"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// The stand-in keyboard's keys.
const (
	keyEnter int32 = iota + 1
	keyBackspace
	keyDelete
	keyW
	keyS
	keyEscape
	keyLeft
	keyRight
	keyWordLeft
	keyWordRight
	keyLineLeft
	keyLineRight
	keyHome
	keyEnd
	keyTextStart
	keyTextEnd
	keySelectAll
	keyWordBackspace
	keyWordDelete
	keyLineBackspace
	keyShortcut
	keyUp
	keyDown
	keyPageUp
	keyPageDown
)

// editingActions is what the stand-in keyboard's keys do in a field.
var editingActions = map[int32]ui.EditingAction{
	keyEnter:     ui.EditingActionEnter,
	keyBackspace: ui.EditingActionDeleteBackward,
	keyDelete:    ui.EditingActionDeleteForward,

	keyEscape:        ui.EditingActionCancel,
	keyLeft:          ui.EditingActionMoveLeft,
	keyRight:         ui.EditingActionMoveRight,
	keyWordLeft:      ui.EditingActionMoveWordLeft,
	keyWordRight:     ui.EditingActionMoveWordRight,
	keyLineLeft:      ui.EditingActionMoveLineLeft,
	keyLineRight:     ui.EditingActionMoveLineRight,
	keyHome:          ui.EditingActionMoveToLineStart,
	keyEnd:           ui.EditingActionMoveToLineEnd,
	keyTextStart:     ui.EditingActionMoveToTextStart,
	keyTextEnd:       ui.EditingActionMoveToTextEnd,
	keySelectAll:     ui.EditingActionSelectAll,
	keyWordBackspace: ui.EditingActionDeleteWordBackward,
	keyWordDelete:    ui.EditingActionDeleteWordForward,
	keyLineBackspace: ui.EditingActionDeleteToLineStart,
	keyShortcut:      ui.EditingActionShortcut,
	keyUp:            ui.EditingActionMoveUp,
	keyDown:          ui.EditingActionMoveDown,
	keyPageUp:        ui.EditingActionMovePageUp,
	keyPageDown:      ui.EditingActionMovePageDown,
}

// editingKinds are the kinds of interactions a typist lists, by what they are called.
var editingKinds = map[ui.InteractionKind]string{
	ui.InteractionEditStart: "start",
	ui.InteractionEdit:      "edit",
	ui.InteractionSubmit:    "submit",
	ui.InteractionEditEnd:   "end",
	ui.InteractionFocusIn:   "in",
	ui.InteractionFocusOut:  "out",
	ui.InteractionDismiss:   "dismiss",
	ui.InteractionClick:     "click",
}

func (p *player) pressKey(key int32) { p.addKeyPress(key, false) }

func (p *player) repeatKey(key int32) { p.addKeyPress(key, true) }

func (p *player) addKeyPress(key int32, isRepeat bool) {
	p.events = append(p.events, ui.InputEvent[windowID]{
		Kind: ui.InputEventKeyPress, Window: p.window, Key: key, EditingAction: editingActions[key], IsRepeat: isRepeat,
	})
}

// tapKeysWithShift presses keys, one after another, and releases them, Shift being held.
func (p *player) tapKeysWithShift(keys ...int32) {
	for _, key := range keys {
		p.pressKey(key)
		p.events[len(p.events)-1].IsShiftHeld = true
		p.releaseKey(key)
	}
}

// tapKeys presses keys, one after another, and releases them.
func (p *player) tapKeys(keys ...int32) {
	for _, key := range keys {
		p.tapKey(key)
	}
}

func (p *player) releaseKey(key int32) {
	p.events = append(p.events, ui.InputEvent[windowID]{Kind: ui.InputEventKeyRelease, Window: p.window, Key: key})
}

// tapKey presses key and releases it, in one update.
func (p *player) tapKey(key int32) {
	p.pressKey(key)
	p.releaseKey(key)
}

// pressAndGoToTextEnd presses the left button at (x, y), on a field, and puts the caret at the end of
// its text.
func (p *player) pressAndGoToTextEnd(x, y float32) {
	p.press(ui.ButtonLeft, x, y)
	p.tapKey(keyTextEnd)
}

func (p *player) typeText(text string) {
	for _, character := range text {
		p.events = append(p.events, ui.InputEvent[windowID]{Kind: ui.InputEventText, Window: p.window, Character: character})
	}
}

// expectEditing fails the test unless the field with want is edited in the player's window, or
// none is, for zero.
func (p *player) expectEditing(want gameID) {
	p.t.Helper()
	got, isEditing := p.state.Editing(p.window)
	if got != want || isEditing != (want != 0) {
		p.t.Errorf("%d is edited (one is: %v), want %d", got, isEditing, want)
	}
}

// typist is a player of a screen whose game answers every change of a field's text in the
// update it is told of, each of which is laid out and settled as a caller does it.
type typist struct {
	*player
	texts   map[gameID]string
	declare func(tree *tree, texts map[gameID]string) []element
	trees   []placedTree
	// positions are used again by each layout.
	positions scrollPositions
	// covered is what of the window something over the trees covers, as each layout has it.
	covered m.Rect
}

// newTypist answers a typist of the screen declare declares, laid out.
func newTypist(t *testing.T, texts map[gameID]string, declare func(tree *tree, texts map[gameID]string) []element) *typist {
	typist := &typist{player: newPlayer(t), texts: texts, declare: declare}
	typist.step()
	return typist
}

// newFieldTypist answers a typist of a field with ID 1 of text at (0, 0), 100 units by 20, a
// button with ID 2 at (0, 30) and another field with ID 3, empty, at (0, 60).
func newFieldTypist(t *testing.T, text string) *typist {
	return newTypist(t, map[gameID]string{1: text}, func(tree *tree, texts map[gameID]string) []element {
		return []element{
			declareField(tree, 1, texts[1]),
			tree.Button(2).Width(100).Height(20).Top(30),
			declareField(tree, 3, texts[3]).Top(60),
		}
	})
}

// step runs an update, and answers what was told of editing, focus, clicks and dismissals.
func (typist *typist) step(requests ...focusRequest) []string {
	var told []string
	for _, interaction := range typist.update(typist.trees...) {
		if name, ok := editingKinds[interaction.Kind]; ok {
			text := fmt.Sprintf("%s %d", name, interaction.ID)
			if interaction.Kind == ui.InteractionEdit {
				text += " " + interaction.Text
				typist.texts[interaction.ID] = interaction.Text
			}
			told = append(told, text)
		}
	}
	typist.layOut(requests...)
	return told
}

// layOut declares the screen, lays it out and settles it.
func (typist *typist) layOut(requests ...focusRequest) {
	tree := newTree()
	tree.Add(0, typist.declare(tree, typist.texts)...)
	typist.state.ReadScrollPositions(&typist.positions)
	tree.SetScrollPositions(&typist.positions)
	typist.trees = []placedTree{placeTree(tree)}
	placedTrees(typist.trees).SettleScrollPositions(&typist.positions)
	typist.state.KeepEditedFieldClear(typist.trees, typist.window, typist.covered)
	typist.state.SettleVisualStates(typist.trees, nil)
	typist.settleFocus(requests, typist.trees...)
	typist.state.SettleTextFields(typist.trees, measurer{})
	typist.state.KeepScrollPositions(&typist.positions)
}

// expectStep runs an update and fails the test unless it told of want.
func (typist *typist) expectStep(want ...string) {
	typist.t.Helper()
	if told := typist.step(); !slices.Equal(told, want) {
		typist.t.Errorf("told of %q, want %q", told, want)
	}
}

// findEdit answers how the field with id shows that it is edited, as the last layout settled it.
func (typist *typist) findEdit(id gameID) (ui.InspectedEdit, bool) {
	return findInspected(typist.t, typist.trees[0].Tree.Inspect(nil), id).Edit.Get()
}

// expectCaret fails the test unless the field with ID 1 shows its caret before the byte at
// offset, left units from the screen's left.
func (typist *typist) expectCaret(offset int, left float32) {
	typist.t.Helper()
	edit, ok := typist.findEdit(1)
	if !ok || edit.CaretOffset != offset || edit.CaretBox.X != left || !edit.IsCaretShown {
		typist.t.Errorf("the field shows %+v (edited: %v), want its caret at byte %d, %v from the left", edit, ok, offset, left)
	}
}

func TestAPressOnAFieldStartsEditingItAndWhatIsTypedIsToldOfInTheSameUpdate(t *testing.T) {
	typist := newFieldTypist(t, "ab")
	typist.expectEditing(0)
	typist.typeText("x")
	typist.expectStep()

	typist.pressAndGoToTextEnd(5, 5)
	typist.typeText("c")
	typist.expectStep("start 1", "edit 1 abc")
	typist.expectEditing(1)
	typist.expectNoFocus()
	typist.expectCaret(3, 30)
	typist.typeText("é")
	typist.expectStep("edit 1 abcé")
	typist.expectCaret(5, 40)
}

// The other field and the button are edited by none.
func TestTheTreeAnswersTheCaretOfTheFieldEditedAlone(t *testing.T) {
	typist := newFieldTypist(t, "ab")
	if caret, ok := typist.trees[0].Tree.CaretRect(1); ok {
		t.Errorf("the field not edited has a caret at %v", caret)
	}
	typist.pressAndGoToTextEnd(5, 5)
	typist.expectStep("start 1")
	edit, _ := typist.findEdit(1)
	if caret, ok := typist.trees[0].Tree.CaretRect(1); !ok || caret != edit.CaretBox {
		t.Errorf("the edited field's caret is at %v (found: %v), want %v", caret, ok, edit.CaretBox)
	}
	for _, id := range []gameID{2, 3} {
		if caret, ok := typist.trees[0].Tree.CaretRect(id); ok {
			t.Errorf("%d has a caret at %v", id, caret)
		}
	}
}

// Only the first change of an update starts from the text declared.
func TestWhatIsTypedInOneUpdateIsKeptInItsOrder(t *testing.T) {
	typist := newFieldTypist(t, "")
	typist.press(ui.ButtonLeft, 5, 5)
	typist.typeText("hel")
	typist.tapKey(keyBackspace)
	typist.typeText("y")
	typist.expectStep("start 1", "edit 1 h", "edit 1 he", "edit 1 hel", "edit 1 he", "edit 1 hey")
}

func TestAnInteractionOfEditingIsOfTheFieldAndNoButton(t *testing.T) {
	typist := newFieldTypist(t, "a")
	typist.press(ui.ButtonLeft, 5, 7)
	typist.typeText("b")
	typist.tapKey(keyEnter)

	rect := m.Rect{Width: 100, Height: 20}
	makeEditing := func(kind ui.InteractionKind, text string) interaction {
		return interaction{ID: 1, Kind: kind, Button: ui.ButtonNone, Position: m.Vec2{X: 5, Y: 7}, Rect: rect, Text: text}
	}
	typist.expect(typist.update(typist.trees...),
		interaction{ID: 1, Kind: ui.InteractionDown, Position: m.Vec2{X: 5, Y: 7}, Rect: rect},
		makeEditing(ui.InteractionEditStart, ""),
		makeEditing(ui.InteractionEdit, "ab"),
		makeEditing(ui.InteractionSubmit, ""),
		makeEditing(ui.InteractionEditEnd, ""),
	)
}

// The text's end takes what is typed, and a character is removed as the player sees one.
func TestBackspaceAndDeleteRemoveACharacter(t *testing.T) {
	typist := newFieldTypist(t, "ae"+accent)
	typist.pressAndGoToTextEnd(5, 5)
	typist.tapKey(keyDelete)
	typist.expectStep("start 1")
	typist.tapKey(keyBackspace)
	typist.expectStep("edit 1 a")
	typist.expectCaret(1, 10)
	typist.pressKey(keyBackspace)
	typist.repeatKey(keyBackspace)
	typist.expectStep("edit 1 ")
	typist.expectCaret(0, 0)
}

// The game has moved the caret's place from the text's end by making the text longer.
func TestDeleteRemovesTheCharacterBehindTheCaret(t *testing.T) {
	typist := newFieldTypist(t, "a")
	typist.press(ui.ButtonLeft, 5, 5)
	typist.expectStep("start 1")
	typist.texts[1] = "abc"
	typist.layOut()
	typist.tapKey(keyDelete)
	typist.typeText("x")
	typist.expectStep("edit 1 ac", "edit 1 axc")
	typist.expectCaret(2, 20)
}

func TestControlCharactersAndLineBreaksAreNotTyped(t *testing.T) {
	typist := newFieldTypist(t, "")
	typist.press(ui.ButtonLeft, 5, 5)
	typist.typeText("\r\n\t\b\x7f\u0085  ")
	typist.expectStep("start 1")
	typist.events = append(typist.events, ui.InputEvent[windowID]{Kind: ui.InputEventText, Window: mainWindow, Character: 0xD800})
	typist.expectStep()
	// A joiner is none of them.
	typist.typeText("‍")
	typist.expectStep("edit 1 ‍")
}

// A game answers an edit an update late, so that its text is shorter than where the caret is.
func TestTheCaretsPlaceIsKeptUntilTheTextReachesIt(t *testing.T) {
	typist := newFieldTypist(t, "ab")
	typist.pressAndGoToTextEnd(5, 5)
	typist.typeText("c")
	typist.expectStep("start 1", "edit 1 abc")
	typist.texts[1] = "a"
	typist.layOut()
	typist.expectCaret(1, 10)
	typist.texts[1] = "abcd"
	typist.layOut()
	typist.expectCaret(3, 30)
	typist.texts[1] = "a"
	typist.layOut()
	// What changes nothing moves nothing.
	typist.tapKey(keyDelete)
	typist.expectStep()
	typist.texts[1] = "abcd"
	typist.layOut()
	typist.expectCaret(3, 30)

	typist.texts[1] = "a"
	typist.layOut()
	typist.typeText("x")
	typist.expectStep("edit 1 ax")
	typist.expectCaret(2, 20)
}

// The game's text has a rune where the caret's byte is.
func TestACaretInsideACharacterEditsBeforeIt(t *testing.T) {
	typist := newFieldTypist(t, "a")
	typist.press(ui.ButtonLeft, 5, 5)
	typist.expectStep("start 1")
	typist.texts[1] = "é"
	typist.layOut()
	typist.typeText("x")
	typist.expectStep("edit 1 xé")
}

func TestEnterSubmitsAndEndsEditingAndTypesNothingMore(t *testing.T) {
	typist := newFieldTypist(t, "a")
	typist.click(ui.ButtonLeft, 5, 5)
	typist.expectStep("start 1", "click 1", "in 1")
	typist.typeText("b")
	typist.pressKey(keyEnter)
	typist.typeText("\r")
	typist.expectStep("edit 1 ab", "submit 1", "end 1", "out 1")
	typist.expectEditing(0)
	typist.repeatKey(keyEnter)
	typist.releaseKey(keyEnter)
	typist.typeText("c")
	typist.expectStep()
}

func TestAPressElsewhereEndsEditing(t *testing.T) {
	presses := map[string]struct {
		button ui.PointerButton
		y      float32
		want   []string
	}{
		"on a button":            {ui.ButtonLeft, 35, []string{"end 1"}},
		"by the right button":    {ui.ButtonRight, 35, []string{"end 1"}},
		"on nothing":             {ui.ButtonLeft, 500, []string{"end 1"}},
		"on another field":       {ui.ButtonLeft, 65, []string{"end 1", "start 3"}},
		"on the field":           {ui.ButtonLeft, 5, nil},
		"on the field by others": {ui.ButtonMiddle, 5, nil},
	}
	for name, press := range presses {
		t.Run(name, func(t *testing.T) {
			typist := newFieldTypist(t, "a")
			typist.press(ui.ButtonLeft, 5, 5)
			typist.release(ui.ButtonLeft, 500, 500)
			typist.expectStep("start 1")
			typist.press(press.button, 5, press.y)
			typist.expectStep(press.want...)
		})
	}
}

// It ends the editing of another field all the same.
func TestAPressThatStopsACoastEditsNoField(t *testing.T) {
	player := newWheelPlayer(t, func(tree *tree) {
		tree.Add(0,
			tree.Vertical(declareField(tree, 1, "a"), declareBox(tree, 2, 20, 2000)).ID(listID).ScrollY().DragScroll().Width(100).Height(100),
			declareField(tree, 3, "").Left(200),
		)
	})
	player.press(ui.ButtonLeft, 205, 5)
	player.release(ui.ButtonLeft, 500, 500)
	player.update(0)
	player.expectEditing(3)
	player.drag(5, 85, m.Vec2{Y: -10})
	player.expectEditing(0)
	player.release(ui.ButtonLeft, 5, 75)
	player.update(0)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(0)
	player.expectEditing(0)
	player.release(ui.ButtonLeft, 5, 5)
	player.update(0)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(0)
	player.expectEditing(1)
}

func TestAPressInAnotherWindowLeavesAFieldEdited(t *testing.T) {
	typist := newFieldTypist(t, "a")
	typist.press(ui.ButtonLeft, 5, 5)
	typist.expectStep("start 1")
	typist.window = otherWindow
	typist.enter()
	typist.press(ui.ButtonLeft, 5, 5)
	typist.typeText("b")
	typist.expectStep()
	typist.window = mainWindow
	typist.expectEditing(1)
}

func TestOnlyTheLeftButtonStartsEditing(t *testing.T) {
	typist := newFieldTypist(t, "a")
	typist.click(ui.ButtonRight, 5, 5)
	typist.expectStep("click 1", "in 1")
	typist.expectEditing(0)
}

func TestADisabledFieldIsNotEdited(t *testing.T) {
	typist := newTypist(t, map[gameID]string{}, func(tree *tree, texts map[gameID]string) []element {
		return []element{declareField(tree, 1, "a").State(ui.VisualStateFlagDisabled, 0)}
	})
	typist.state.SetAlwaysShowFocus(true)
	typist.click(ui.ButtonLeft, 5, 5)
	typist.expectStep()
	typist.step(typist.requestFocus(1)...)
	typist.tap(ui.NavigationPress)
	typist.expectStep("in 1")
}

func TestEditingEndsWithItsFieldDisabledOrGone(t *testing.T) {
	changes := map[string]func(field element) element{
		"disabled": func(field element) element { return field.State(ui.VisualStateFlagDisabled, 0) },
		"gone":     func(element) element { return element{} },
	}
	for name, change := range changes {
		t.Run(name, func(t *testing.T) {
			isChanged := false
			typist := newTypist(t, map[gameID]string{}, func(tree *tree, texts map[gameID]string) []element {
				field := declareField(tree, 1, "a")
				if isChanged {
					field = change(field)
				}
				return []element{field, tree.Button(2).Width(10).Height(10).Top(30)}
			})
			typist.click(ui.ButtonLeft, 5, 5)
			typist.expectStep("start 1", "click 1", "in 1")
			isChanged = true
			typist.typeText("b")
			typist.expectStep("edit 1 ab")
			if _, isEdited := typist.trees[0].Tree.Rect(1); isEdited {
				if _, isShown := typist.findEdit(1); isShown {
					t.Error("a field that is disabled shows that it is edited")
				}
			}
			typist.typeText("c")
			// Focus goes back to nothing, as it was.
			typist.expectStep("end 1", "out 1")
			typist.expectNoFocus()
		})
	}
}

func TestEditingEndsAsItsWindowCloses(t *testing.T) {
	typist := newFieldTypist(t, "a")
	typist.press(ui.ButtonLeft, 5, 5)
	typist.expectStep("start 1")
	typist.closeWindow()
	typist.expectStep("end 1")
	typist.expectEditing(0)
}

// newFocusedTypist answers a typist of newFieldTypist's screen, the field with ID 1 having
// focus, whose look shows.
func newFocusedTypist(t *testing.T) *typist {
	typist := newFieldTypist(t, "a")
	typist.state.SetAlwaysShowFocus(true)
	typist.step(typist.requestFocus(1)...)
	typist.step()
	typist.expectFocused(1)
	return typist
}

func TestOKEditsTheFocusedFieldAtItsReleaseAndEndsIt(t *testing.T) {
	typist := newFocusedTypist(t)
	typist.pressAction(ui.NavigationPress)
	typist.typeText("x")
	typist.expectStep()
	typist.expectEditing(0)
	typist.releaseAction(ui.NavigationPress)
	typist.expectStep("click 1", "start 1")
	typist.typeText("b")
	typist.expectStep("edit 1 ab")

	// The press that ends it is used up.
	typist.pressAction(ui.NavigationPress)
	typist.expectStep("submit 1", "end 1")
	typist.releaseAction(ui.NavigationPress)
	typist.expectStep()
	typist.expectEditing(0)
	typist.expectFocused(1)
	typist.tap(ui.NavigationPress)
	typist.expectStep("click 1", "start 1")
}

// What is being edited is seen by its caret, so no press is needed to show where focus is.
func TestNavigationActsAtOnceOnAFieldBeingEditedWhileTheFocusedLookIsHidden(t *testing.T) {
	typist := newFieldTypist(t, "a")
	typist.click(ui.ButtonLeft, 5, 5)
	typist.step()
	typist.pressAction(ui.NavigationPress)
	typist.expectStep("submit 1", "end 1", "out 1")

	typist.click(ui.ButtonLeft, 5, 5)
	typist.step()
	typist.tap(ui.NavigationNext)
	typist.expectStep("end 1", "out 1", "in 2")
}

func TestOKPressesWhatHasFocusWhileAnotherFieldIsEdited(t *testing.T) {
	typist := newFocusedTypist(t)
	typist.press(ui.ButtonLeft, 5, 65)
	typist.release(ui.ButtonLeft, 500, 500)
	typist.expectStep("start 3")
	typist.expectFocused(1)
	typist.tap(ui.NavigationPress)
	typist.expectStep("click 1", "end 3", "start 1")
}

func TestTheFirstCancelEndsEditingAndTheNextDismisses(t *testing.T) {
	typist := newTypist(t, map[gameID]string{}, func(tree *tree, texts map[gameID]string) []element {
		return []element{tree.Overlay(declareField(tree, 1, "a")).ID(9).KeepFocusInside()}
	})
	typist.expectStep("in 1")
	typist.press(ui.ButtonLeft, 5, 5)
	typist.expectStep("start 1")
	typist.tap(ui.NavigationDismiss)
	typist.expectStep("end 1")
	typist.expectFocused(1)
	typist.tap(ui.NavigationDismiss)
	typist.expectStep("dismiss 9")
}

func TestCancelEndsEditingWithNothingFocused(t *testing.T) {
	typist := newFieldTypist(t, "a")
	typist.press(ui.ButtonLeft, 5, 5)
	typist.expectStep("start 1")
	typist.expectNoFocus()
	typist.pressRepeat(ui.NavigationDismiss)
	typist.expectStep()
	typist.tap(ui.NavigationDismiss)
	typist.expectStep("end 1")
}

// pressRepeat presses action by a key's repeat.
func (p *player) pressRepeat(action ui.NavigationAction) {
	p.events = append(p.events, ui.InputEvent[windowID]{
		Kind: ui.InputEventNavigationPress, Window: p.window, Action: action, RepeatsItself: true, IsRepeat: true,
	})
}

// The player has used what navigates.
func TestCancelThatEndsEditingShowsTheFocusedLook(t *testing.T) {
	typist := newFieldTypist(t, "a")
	typist.step(typist.requestFocus(2)...)
	typist.click(ui.ButtonLeft, 5, 5)
	typist.step()
	typist.tap(ui.NavigationDismiss)
	typist.expectStep("end 1", "out 1", "in 2")
	typist.tap(ui.NavigationDown)
	typist.expectStep("out 2", "in 3")
}

// An ID's zero value is an ID as any other, which nothing having focus is told from.
func TestFocusClearedEndsEditingAFieldWhoseIDIsZero(t *testing.T) {
	typist := newTypist(t, map[gameID]string{}, func(tree *tree, texts map[gameID]string) []element {
		return []element{declareField(tree, 0, "a"), tree.Button(2).Width(10).Height(10).Top(30)}
	})
	typist.step(typist.requestFocus(2)...)
	typist.press(ui.ButtonLeft, 5, 5)
	typist.expectStep("in 2", "start 0")
	typist.step(typist.requestNoFocus()...)
	typist.expectStep("end 0", "out 2")

	typist.click(ui.ButtonLeft, 5, 5)
	typist.tapKey(keyEnter)
	typist.expectStep("start 0", "click 0", "in 0", "submit 0", "end 0", "out 0")
}

func TestFocusMovingEndsEditing(t *testing.T) {
	typist := newFocusedTypist(t)
	typist.tap(ui.NavigationPress)
	typist.expectStep("click 1", "start 1")
	typist.tap(ui.NavigationDown)
	typist.expectStep("end 1", "out 1", "in 2")

	typist.step(typist.requestFocus(1)...)
	typist.tap(ui.NavigationPress)
	typist.expectStep("out 2", "in 1", "click 1", "start 1")
	typist.step(typist.requestFocus(2)...)
	typist.expectStep("end 1", "out 1", "in 2")
}

func TestFocusGoesBackWhereAClickOnAFieldTookItFromOnceEditingEnds(t *testing.T) {
	ends := map[string]func(typist *typist){
		"enter":  func(typist *typist) { typist.tapKey(keyEnter) },
		"OK":     func(typist *typist) { typist.tap(ui.NavigationPress) },
		"cancel": func(typist *typist) { typist.tap(ui.NavigationDismiss) },
		"press":  func(typist *typist) { typist.press(ui.ButtonLeft, 5, 500) },
	}
	for name, end := range ends {
		t.Run(name, func(t *testing.T) {
			typist := newFieldTypist(t, "a")
			typist.click(ui.ButtonLeft, 5, 5)
			typist.expectStep("start 1", "click 1", "in 1")
			typist.expectFocused(1)
			end(typist)
			typist.step()
			typist.expectNoFocus()

			typist.step(typist.requestFocus(2)...)
			typist.step()
			typist.click(ui.ButtonLeft, 5, 5)
			typist.expectStep("start 1", "click 1", "out 2", "in 1")
			end(typist)
			typist.step()
			typist.expectFocused(2)
		})
	}
}

// Another click on the field does not make it what had focus before.
func TestFocusGoesBackThoughTheFieldIsClickedAgain(t *testing.T) {
	typist := newFieldTypist(t, "a")
	typist.click(ui.ButtonLeft, 5, 5)
	typist.step()
	typist.click(ui.ButtonLeft, 5, 5)
	typist.expectStep("click 1")
	typist.tapKey(keyEnter)
	typist.expectStep("submit 1", "end 1", "out 1")
	typist.expectNoFocus()
}

func TestFocusGoesBackFromOneFieldClickedAfterAnother(t *testing.T) {
	typist := newFieldTypist(t, "a")
	typist.step(typist.requestFocus(2)...)
	typist.step()
	typist.click(ui.ButtonLeft, 5, 5)
	typist.expectStep("start 1", "click 1", "out 2", "in 1")
	typist.click(ui.ButtonLeft, 5, 65)
	typist.expectStep("end 1", "out 1", "in 2", "start 3", "click 3", "out 2", "in 3")
	typist.tapKey(keyEnter)
	typist.expectStep("submit 3", "end 3", "out 3", "in 2")
}

func TestAFieldNavigationReachedKeepsFocus(t *testing.T) {
	typist := newFieldTypist(t, "a")
	typist.state.SetAlwaysShowFocus(true)
	typist.step(typist.requestFocus(2)...)
	typist.tap(ui.NavigationUp)
	typist.expectStep("in 2", "out 2", "in 1")
	typist.tap(ui.NavigationPress)
	typist.expectStep("click 1", "start 1")
	typist.click(ui.ButtonLeft, 5, 5)
	typist.tapKey(keyEnter)
	typist.expectStep("click 1", "submit 1", "end 1")
	typist.expectFocused(1)
}

// Focus was moved off the field a click gave it, and back onto it.
func TestFocusThatHasMovedSinceDoesNotGoBack(t *testing.T) {
	typist := newFieldTypist(t, "a")
	typist.state.SetAlwaysShowFocus(true)
	typist.click(ui.ButtonRight, 5, 5)
	typist.expectStep("click 1", "in 1")
	typist.tap(ui.NavigationDown)
	typist.tap(ui.NavigationUp)
	typist.expectStep("out 1", "in 2", "out 2", "in 1")
	typist.tap(ui.NavigationPress)
	typist.tapKey(keyEnter)
	typist.expectStep("click 1", "start 1", "submit 1", "end 1")
	typist.expectFocused(1)
}

func TestFocusStaysOnAFieldWhereWhatHadItIsGone(t *testing.T) {
	isGone := false
	typist := newTypist(t, map[gameID]string{}, func(tree *tree, texts map[gameID]string) []element {
		elements := []element{declareField(tree, 1, "a")}
		if !isGone {
			elements = append(elements, tree.Button(2).Width(10).Height(10).Top(30))
		}
		return elements
	})
	typist.step(typist.requestFocus(2)...)
	typist.click(ui.ButtonLeft, 5, 5)
	typist.expectStep("in 2", "start 1", "click 1", "out 2", "in 1")
	isGone = true
	typist.step()
	typist.tapKey(keyEnter)
	typist.expectStep("submit 1", "end 1")
	typist.expectFocused(1)
}

func TestAClickOnAFieldOutsideWhatKeepsFocusInsideTakesNone(t *testing.T) {
	typist := newTypist(t, map[gameID]string{}, func(tree *tree, texts map[gameID]string) []element {
		return []element{
			declareField(tree, 1, "a"),
			tree.Overlay(tree.Button(2).Width(10).Height(10)).ID(9).KeepFocusInside().Top(30),
		}
	})
	typist.expectStep("in 2")
	typist.click(ui.ButtonLeft, 5, 5)
	typist.expectStep("start 1", "click 1")
	typist.expectFocused(2)
	typist.tap(ui.NavigationDismiss)
	typist.expectStep("end 1")
}

// What was edited last is another field than the one a click gave focus.
func TestFocusDoesNotGoBackAsAnotherFieldIsEditedNoMore(t *testing.T) {
	typist := newFieldTypist(t, "a")
	typist.click(ui.ButtonRight, 5, 5)
	typist.press(ui.ButtonLeft, 5, 65)
	typist.release(ui.ButtonLeft, 500, 500)
	typist.expectStep("click 1", "in 1", "start 3")
	typist.tapKey(keyEnter)
	typist.expectStep("submit 3", "end 3")
	typist.expectFocused(1)
}

// A click gave the field focus and nothing had it before, but it is not being edited, or no
// click did.
func TestFocusPassesToTheNearestFromAFieldThatIsGoneUnlessAClickGaveItToBeEdited(t *testing.T) {
	gives := map[string]func(typist *typist){
		"by a click that edits nothing": func(typist *typist) { typist.click(ui.ButtonRight, 5, 5) },
		"by OK": func(typist *typist) {
			typist.state.SetAlwaysShowFocus(true)
			typist.step(typist.requestFocus(1)...)
			typist.tap(ui.NavigationPress)
		},
	}
	for name, give := range gives {
		t.Run(name, func(t *testing.T) {
			isGone := false
			typist := newTypist(t, map[gameID]string{}, func(tree *tree, texts map[gameID]string) []element {
				if isGone {
					return []element{tree.Button(2).Width(10).Height(10).Top(30)}
				}
				return []element{declareField(tree, 1, "a"), tree.Button(2).Width(10).Height(10).Top(30)}
			})
			give(typist)
			typist.step()
			typist.expectFocused(1)
			isGone = true
			typist.layOut()
			typist.expectFocused(2)
		})
	}
}

// The key is held from before the press that starts editing, as one whose press has a game
// start it is.
func TestAKeyHeldAsEditingStartsTypesNothingUntilItIsReleased(t *testing.T) {
	typist := newFieldTypist(t, "")
	typist.pressKey(keyW)
	typist.typeText("w")
	typist.pressKey(keyBackspace)
	typist.press(ui.ButtonLeft, 5, 5)
	typist.expectStep("start 1")
	typist.repeatKey(keyW)
	typist.typeText("w")
	typist.expectStep()
	// Another key types all the same, and what is typed with no key.
	typist.pressKey(keyS)
	typist.typeText("s")
	typist.releaseKey(keyS)
	typist.typeText("é")
	typist.expectStep("edit 1 s", "edit 1 sé")
	typist.repeatKey(keyBackspace)
	typist.expectStep()
	typist.releaseKey(keyW)
	typist.pressKey(keyW)
	typist.typeText("w")
	typist.repeatKey(keyW)
	typist.typeText("w")
	typist.expectStep("edit 1 séw", "edit 1 séww")
	// Pressed anew, its release went unseen.
	typist.pressKey(keyBackspace)
	typist.expectStep("edit 1 séw")
}

// Its release is seen, and what is typed with no key pressed is not its own.
func TestAKeyReleasedBeforeEditingStartsIsNotUsedUp(t *testing.T) {
	typist := newFieldTypist(t, "")
	typist.tapKey(keyW)
	typist.press(ui.ButtonLeft, 5, 5)
	typist.typeText("x")
	typist.expectStep("start 1", "edit 1 x")
}

// A system tells of a key held as its window gets the keys back by its repeats alone.
func TestAKeyReleasedAndThenRepeatedIsNotUsedUp(t *testing.T) {
	typist := newFieldTypist(t, "")
	typist.pressKey(keyW)
	typist.press(ui.ButtonLeft, 5, 5)
	typist.step()
	typist.releaseKey(keyW)
	typist.step()
	typist.repeatKey(keyW)
	typist.typeText("w")
	typist.expectStep("edit 1 w")
}

// A key first seen by its repeat is held too.
func TestARepeatedKeyHeldAsEditingStartsTypesNothing(t *testing.T) {
	typist := newFieldTypist(t, "")
	typist.repeatKey(keyW)
	typist.press(ui.ButtonLeft, 5, 5)
	typist.typeText("w")
	typist.expectStep("start 1")
}

// A key of the keyboard bound to OK is told of as both.
func TestEnterThatSubmitsPressesNoActionUntilItIsReleased(t *testing.T) {
	typist := newFocusedTypist(t)
	pressBoundEnter := func(isRepeat bool) { typist.pressBoundKey(keyEnter, false, ui.NavigationPress, isRepeat) }
	releaseBoundEnter := func() { typist.releaseBoundKey(keyEnter, ui.NavigationPress) }
	pressBoundEnter(false)
	pressBoundEnter(true)
	releaseBoundEnter()
	typist.expectStep("click 1", "start 1")
	pressBoundEnter(false)
	typist.expectStep("submit 1", "end 1")
	pressBoundEnter(true)
	releaseBoundEnter()
	typist.expectStep()
	typist.expectFocused(1)
	pressBoundEnter(false)
	releaseBoundEnter()
	typist.expectStep("click 1", "start 1")
}

// pressBoundKey presses key, one that prints or edits or not, and action, which it is bound to.
func (p *player) pressBoundKey(key int32, printsOrEdits bool, action ui.NavigationAction, isRepeat bool) {
	p.addKeyPress(key, isRepeat)
	p.events[len(p.events)-1].PrintsOrEdits = printsOrEdits
	p.events = append(p.events, ui.InputEvent[windowID]{
		Kind: ui.InputEventNavigationPress, Window: p.window, Key: key, Action: action, RepeatsItself: true, IsRepeat: isRepeat,
	})
}

func (p *player) releaseBoundKey(key int32, action ui.NavigationAction) {
	p.releaseKey(key)
	p.releaseAction(action)
}

func TestAKeyThatPrintsPressesNoActionWhileAFieldIsEdited(t *testing.T) {
	for action := ui.NavigationUp; action <= ui.NavigationPageDown; action++ {
		t.Run(fmt.Sprint(action), func(t *testing.T) {
			typist := newFocusedTypist(t)
			typist.tap(ui.NavigationPress)
			typist.expectStep("click 1", "start 1")
			typist.pressBoundKey(keyW, true, action, false)
			typist.typeText("w")
			typist.pressBoundKey(keyW, true, action, true)
			typist.typeText("w")
			typist.expectStep("edit 1 aw", "edit 1 aww")
			typist.releaseBoundKey(keyW, action)
			typist.expectStep()
			typist.expectEditing(1)
			typist.expectFocused(1)
		})
	}
}

// The ones it presses move focus, or cancel.
func TestAKeyThatDoesNotPrintPressesWhatEndsEditingAlone(t *testing.T) {
	told := map[ui.NavigationAction][]string{
		ui.NavigationNext:     {"end 1", "out 1", "in 2"},
		ui.NavigationPrevious: {"end 1", "out 1", "in 3"},
		ui.NavigationDismiss:  {"end 1"},
	}
	for action := ui.NavigationUp; action <= ui.NavigationPageDown; action++ {
		t.Run(fmt.Sprint(action), func(t *testing.T) {
			typist := newFocusedTypist(t)
			typist.tap(ui.NavigationPress)
			typist.step()
			typist.pressBoundKey(keyS, false, action, false)
			typist.releaseBoundKey(keyS, action)
			typist.expectStep(told[action]...)
		})
	}
}

// It is bound to moving focus and to OK.
func TestAKeyThatEndsEditingPressesNothingElseUntilItIsReleased(t *testing.T) {
	typist := newFocusedTypist(t)
	typist.tap(ui.NavigationPress)
	typist.step()
	typist.pressBoundKey(keyS, false, ui.NavigationNext, false)
	typist.pressActionByKey(ui.NavigationPress, keyS)
	typist.expectStep("end 1", "out 1", "in 2")
	typist.releaseBoundKey(keyS, ui.NavigationNext)
	typist.releaseAction(ui.NavigationPress)
	typist.pressActionByKey(ui.NavigationPress, keyS)
	typist.releaseAction(ui.NavigationPress)
	typist.expectStep("click 2")
}

func TestAKeyThatDoesNotPrintMovesFocusOnAsItIsHeld(t *testing.T) {
	typist := newFocusedTypist(t)
	typist.tap(ui.NavigationPress)
	typist.step()
	typist.pressBoundKey(keyS, false, ui.NavigationNext, false)
	typist.expectStep("end 1", "out 1", "in 2")
	// It goes on as it is held.
	typist.pressBoundKey(keyS, false, ui.NavigationNext, true)
	typist.expectStep("out 2", "in 3")
}

// The player cancels with W held.
func TestAKeyThatPrintsPressesNoActionUntilItIsReleased(t *testing.T) {
	typist := newFocusedTypist(t)
	typist.tap(ui.NavigationPress)
	typist.step()
	typist.pressBoundKey(keyW, true, ui.NavigationNext, false)
	typist.tap(ui.NavigationDismiss)
	typist.expectStep("end 1")
	typist.pressBoundKey(keyW, true, ui.NavigationNext, true)
	// Another key does, and so does what is no key's.
	typist.pressBoundKey(keyS, true, ui.NavigationNext, false)
	typist.tap(ui.NavigationNext)
	typist.expectStep("out 1", "in 2", "out 2", "in 3")
	typist.releaseBoundKey(keyW, ui.NavigationNext)
	typist.pressBoundKey(keyW, true, ui.NavigationPrevious, false)
	typist.pressBoundKey(keyW, true, ui.NavigationPrevious, true)
	typist.expectStep("out 3", "in 2", "out 2", "in 1")
}

func TestAKeyThatPrintsPressesItsActionInAWindowWhereNoFieldIsEdited(t *testing.T) {
	typist := newFocusedTypist(t)
	other := placeInOtherWindow(placeTreeOf(func(tree *tree) []element { return []element{declareField(tree, 1, "")} }))
	trees := append(typist.trees, other)
	typist.window = otherWindow
	typist.enter()
	typist.press(ui.ButtonLeft, 5, 5)
	typist.window = mainWindow
	typist.update(trees...)
	typist.expectFocused(1)
	typist.pressBoundKey(keyW, true, ui.NavigationNext, false)
	typist.update(trees...)
	typist.expectFocused(2)
	typist.window = otherWindow
	typist.expectEditing(1)
}

func TestTheWindowsInWhichAFieldIsEditedAreAnswered(t *testing.T) {
	typist := newFieldTypist(t, "a")
	expect := func(want ...windowID) {
		t.Helper()
		if got := typist.state.AppendEditedWindows([]windowID{7}); !slices.Equal(got, append([]windowID{7}, want...)) {
			t.Errorf("fields are edited in %v, want %v behind 7", got, want)
		}
	}
	expect()
	typist.press(ui.ButtonLeft, 5, 5)
	typist.step()
	expect(mainWindow)
	other := placeInOtherWindow(placeTreeOf(func(tree *tree) []element { return []element{declareField(tree, 1, "")} }))
	typist.window = otherWindow
	typist.enter()
	typist.press(ui.ButtonLeft, 5, 5)
	typist.update(append(typist.trees, other)...)
	expect(mainWindow, otherWindow)
	// The main window's trees are gone.
	typist.update(other)
	expect(otherWindow)
}

func TestAFieldIsAsHighAsItsTextAndAsWideAsItIsSet(t *testing.T) {
	tree := newTree()
	tree.Add(0,
		tree.TextField(1, fieldVisual{}, fieldParams{text: "a long text"}).Padding(3),
		tree.Vertical(tree.TextField(2, fieldVisual{}, fieldParams{}).Padding(3)).Height(10).Width(50).Top(50).ChildrenAlignmentX(ui.AlignStretch),
		tree.TextField(3, fieldVisual{}, fieldParams{}).Visual(nineSliceVisual{}, nineSliceParams{size: m.Vec2{X: 30, Y: 40}}).Top(100),
		tree.TextField(4, fieldVisual{}, fieldParams{}).Visual(pictureVisual{}, pictureParams{width: 30, height: 40}).IgnoreVisualSize().Top(150),
	)
	tree.LayOut(screen, measurer{})
	expectRect(t, tree, 1, m.Rect{Width: 6, Height: lineHeight + 6})
	// It is not shrunk below its line.
	expectRect(t, tree, 2, m.Rect{Y: 50, Width: 50, Height: lineHeight + 6})
	expectRect(t, tree, 3, m.Rect{Y: 100, Width: 30, Height: 40})
	expectRect(t, tree, 4, m.Rect{Y: 150, Height: lineHeight})
}

func TestAFieldsTextIsAskedItsHeightOnceALayout(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.TextField(1, fieldVisual{}, fieldParams{name: "field"}))
	measuring := measurer{callCounts: map[sizeCall]int{}}
	tree.LayOut(screen, measuring)
	if count := measuring.callCounts[sizeCall{"field", "DefaultSize"}]; count != 1 {
		t.Errorf("the text was asked its size %d times, want once", count)
	}
}

func TestAFieldSitsOnItsTextsBaseline(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareGlyphs(tree, 1, 40, 30),
		tree.TextField(2, fieldVisual{}, fieldParams{}).Visual(glyphVisual{}, glyphParams{height: 20, ascent: 3}),
	).ChildrenAlignmentY(ui.AlignBaseline))
	tree.LayOut(screen, measurer{})
	expectRect(t, tree, 2, m.Rect{X: 10, Y: 30 - ascent, Height: lineHeight})
}

// draw answers what the screen's visuals draw, in the order they do.
func (typist *typist) draw() []drawingNote { return draw(typist.trees[0].Tree) }

func TestAFieldDrawsItsVisualItsTextAndItsCaretAndThenWhatIsInside(t *testing.T) {
	typist := newTypist(t, map[gameID]string{1: "ab"}, func(tree *tree, texts map[gameID]string) []element {
		return []element{
			declareField(tree, 1, texts[1]).Padding(5).Material(material{"material"}).TextMaterial(material{"text material"}).
				Visual(pictureVisual{}, pictureParams{name: "background"}).
				Children(declarePicture(tree, 2, 1, 1).IgnoreHitTest()),
		}
	})
	typist.pressAndGoToTextEnd(10, 10)
	typist.step()

	notes := typist.draw()
	var kinds []string
	for _, note := range notes {
		kinds = append(kinds, strings.TrimPrefix(fmt.Sprintf("%T", note.params), "ui_test."))
	}
	if want := []string{"pictureParams", "fieldParams", "defaultCaret", "pictureParams"}; !slices.Equal(kinds, want) {
		t.Fatalf("drawn are %q, want %q", kinds, want)
	}
	box := m.Rect{Width: 100, Height: 30}
	contentBox := m.Rect{X: 5, Y: 5, Width: 90, Height: 20}
	caretBox := m.Rect{X: 25, Y: 5, Width: 1, Height: 20}
	for index, want := range [...]struct{ box, contentBox m.Rect }{{box, contentBox}, {box, contentBox}, {caretBox, caretBox}} {
		drawn := notes[index].element
		if drawn.Box != want.box || drawn.ContentBox != want.contentBox || drawn.ContentClip.Present() {
			t.Errorf("%s is drawn at %v and %v, cut to %v, want %v and %v, not cut", kinds[index], drawn.Box, drawn.ContentBox, drawn.ContentClip, want.box, want.contentBox)
		}
		if drawn.Material.name != "material" || drawn.TextMaterial.name != "text material" || drawn.VisualStates != ui.VisualStateFlagHovered|ui.VisualStateFlagPressed|ui.VisualStateFlagEditing {
			t.Errorf("%s is drawn with %v and %v in %b", kinds[index], drawn.Material, drawn.TextMaterial, drawn.VisualStates)
		}
	}
	if notes[2].element.MeasuredWidth != 1 {
		t.Errorf("the caret is told a width of %v", notes[2].element.MeasuredWidth)
	}
}

// A field shows on the layer it is on with no visual of its own.
func TestAFieldWithNoVisualIsDrawnAndPressed(t *testing.T) {
	tree := newTree()
	tree.Add(5, declareField(tree, 1, "a"))
	placed := placeTree(tree)
	if !slices.Equal(placed.Layers, []int32{5}) {
		t.Errorf("the field's layers are %v", placed.Layers)
	}
	if notes := draw(tree); len(notes) != 1 {
		t.Errorf("drawn are %+v", notes)
	}
	placed.Layers = nil
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	if told := player.update(placed); len(told) != 0 {
		t.Errorf("a field on a layer it is not drawn on was told of: %v", told)
	}
}

func TestAFieldsTextLooksAsItsStatesSayAndStaysItsOwn(t *testing.T) {
	typist := newTypist(t, map[gameID]string{1: "ab"}, func(tree *tree, texts map[gameID]string) []element {
		return []element{
			declareField(tree, 1, texts[1]).
				TextStateParams(ui.VisualStateFlagHovered, fieldParams{name: "hovered", text: "other"}).
				TextStateParams(ui.VisualStateFlagEditing, fieldParams{name: "edited", text: "other", size: 20}).
				Visual(pictureVisual{}, pictureParams{name: "plain"}).
				StateParams(ui.VisualStateFlagEditing, pictureParams{name: "edited"}),
		}
	})
	expectDrawn := func(wants ...any) {
		t.Helper()
		var drawn []any
		for _, note := range typist.draw() {
			drawn = append(drawn, note.params)
		}
		if !slices.Equal(drawn, wants) {
			t.Errorf("drawn are %+v, want %+v", drawn, wants)
		}
	}
	typist.moveTo(500, 500)
	typist.step()
	expectDrawn(pictureParams{name: "plain"}, fieldParams{text: "ab"})
	typist.moveTo(5, 5)
	typist.step()
	expectDrawn(pictureParams{name: "plain"}, fieldParams{name: "hovered", text: "ab"})
	typist.pressAndGoToTextEnd(5, 5)
	typist.step()
	edited := fieldParams{name: "edited", text: "ab", size: 20}
	expectDrawn(pictureParams{name: "edited"}, edited, defaultCaret{edited})
	// The caret stands where the text is drawn.
	typist.expectCaret(2, 40)
}

func TestACaretOfItsOwnIsDrawnAsWideAsItIsSet(t *testing.T) {
	typist := newTypist(t, map[gameID]string{1: "ab"}, func(tree *tree, texts map[gameID]string) []element {
		return []element{
			declareField(tree, 1, texts[1]).Padding(5).Caret(pictureVisual{}, pictureParams{name: "caret"}).CaretWidth(3),
			declareField(tree, 2, "").Top(50).Caret(pictureVisual{}, pictureParams{name: "caret"}).CaretWidth(-1),
		}
	})
	if notes := typist.draw(); len(notes) != 2 {
		t.Errorf("drawn of fields not edited are %+v", notes)
	}
	typist.pressAndGoToTextEnd(10, 10)
	typist.step()
	notes := typist.draw()
	if want := (m.Rect{X: 25, Y: 5, Width: 3, Height: 20}); len(notes) != 3 || notes[1].params != (pictureParams{name: "caret"}) || notes[1].element.Box != want {
		t.Errorf("drawn are %+v, want the caret second, at %v", notes, want)
	}
	typist.pressAndGoToTextEnd(5, 55)
	typist.step()
	inspected := findInspected(t, typist.trees[0].Tree.Inspect(nil), 2)
	// Zero is a point, and so is a width below it.
	if edit, _ := inspected.Edit.Get(); edit.CaretBox.Width != 1 || inspected.Declaration.CaretWidth != m.Some[float32](0) {
		t.Errorf("a caret of a width below zero lies at %v, declared %v wide", edit.CaretBox, inspected.Declaration.CaretWidth)
	}
}

// The caret's place is told in the units of a screen, of which a point of the window is some.
func TestADefaultCaretIsAPointWideOnWholePixels(t *testing.T) {
	tree := newTree()
	tree.SetPixelsPerUnit(1.5)
	tree.Add(0, declareField(tree, 1, "a"), declareField(tree, 2, "0123456789").Top(50))
	tree.LayOut(m.Rect{X: 10, Width: 800, Height: 600}, measurer{})
	placed := placeLaidOutTree(tree, screen, tree.AppendVisualLayers(nil))
	placed.PointsToUnits = m.Translation2x3(10, 0).Mul(m.Scaling2x3(1.5, 1.5))
	player := newPlayer(t)
	player.pressAndGoToTextEnd(5, 5)
	player.update(placed)
	player.state.SettleTextFields([]placedTree{placed}, measurer{})

	edit, _ := findInspected(t, tree.Inspect(nil), 1).Edit.Get()
	// The point is 2.25 pixels.
	if want := (m.Rect{X: 20, Width: 2, Height: 20}); edit.CaretBox != want {
		t.Errorf("the caret lies at %v, want %v", edit.CaretBox, want)
	}

	player.pressAndGoToTextEnd(5, 35)
	player.update(placed)
	player.state.SettleTextFields([]placedTree{placed}, measurer{})
	edit, _ = findInspected(t, tree.Inspect(nil), 2).Edit.Get()
	if want := (m.Rect{X: 108, Y: 50, Width: 2, Height: 20}); edit.CaretBox != want {
		t.Errorf("the caret at the field's end lies at %v, want %v", edit.CaretBox, want)
	}
}

// makeScrollingTypist answers a typist of a field of count characters, at the content box's
// right where isAtEnd, 100 units of it inside its padding of 5.
func makeScrollingTypist(t *testing.T, count int, isAtEnd bool) *typist {
	return newTypist(t, map[gameID]string{1: strings.Repeat("x", count)}, func(tree *tree, texts map[gameID]string) []element {
		return []element{tree.TextField(1, fieldVisual{}, fieldParams{text: texts[1], isAtEnd: isAtEnd}).Width(110).Padding(5)}
	})
}

// expectText fails the test unless the field's text is drawn with its content box at left,
// cut to the whole field.
func (typist *typist) expectText(left float32) {
	typist.t.Helper()
	text := typist.draw()[0].element
	if text.ContentBox != (m.Rect{X: left, Y: 5, Width: 100, Height: 20}) || text.ContentClip != m.Some(m.Rect{Width: 110, Height: 30}) {
		typist.t.Errorf("the text is drawn in %v, cut to %v, want it %v from the left", text.ContentBox, text.ContentClip, left)
	}
}

func TestALineScrollsToKeepTheCaretInView(t *testing.T) {
	typist := makeScrollingTypist(t, 15, false)
	// It shows its start, as a label does, until it is edited.
	typist.expectText(5)
	typist.pressAndGoToTextEnd(10, 10)
	typist.step()
	// The caret has room behind the text's 150 units.
	typist.expectText(5 - 51)
	typist.expectCaret(15, 104)
	typist.typeText("y")
	typist.step()
	typist.expectText(5 - 61)
	typist.expectCaret(16, 104)
	// It is moved no further than the text's end.
	typist.tapKey(keyBackspace)
	typist.tapKey(keyBackspace)
	typist.step()
	typist.expectText(5 - 41)
	typist.expectCaret(14, 104)
	// It is moved no further than it must be from where it was.
	typist.texts[1] = strings.Repeat("x", 30)
	typist.step()
	typist.tapKey(keyBackspace)
	typist.step()
	typist.expectText(5 - 41)
	typist.expectCaret(13, 94)

	typist.tapKey(keyEnter)
	typist.step()
	typist.expectText(5)
}

// The game replaces the text in front of the caret, which is kept at its place.
func TestALineScrollsBackToTheCaret(t *testing.T) {
	typist := makeScrollingTypist(t, 1, false)
	typist.texts[1] = strings.Repeat("x", 15)
	typist.layOut()
	typist.pressAndGoToTextEnd(10, 10)
	typist.step()
	typist.texts[1] = strings.Repeat("x", 2)
	typist.step()
	typist.expectCaret(2, 25)
	typist.tapKey(keyBackspace)
	typist.step()
	typist.texts[1] = strings.Repeat("x", 30)
	typist.step()
	typist.expectCaret(1, 15)
	typist.expectText(5)
}

func TestALineAlignedAtItsEndScrollsFromIt(t *testing.T) {
	typist := makeScrollingTypist(t, 15, true)
	typist.expectText(5)
	typist.pressAndGoToTextEnd(10, 10)
	typist.step()
	// The caret stands behind the end, which is moved to leave it room.
	typist.expectText(5 - 1)
	typist.expectCaret(15, 104)
	typist.texts[1] = strings.Repeat("x", 40)
	typist.step()
	typist.expectText(5 + 400 - 100 - 150)
	typist.expectCaret(15, 5)
	typist.texts[1] = strings.Repeat("x", 35)
	typist.step()
	typist.expectText(5 + 150)
	typist.expectCaret(15, 55)
}

// The game shows the same text whatever is typed.
func TestALineKeepsItsRoomForACaretBehindItsEnd(t *testing.T) {
	typist := newTypist(t, map[gameID]string{}, func(tree *tree, texts map[gameID]string) []element {
		return []element{tree.TextField(1, fieldVisual{}, fieldParams{text: strings.Repeat("x", 15)}).Width(110).Padding(5)}
	})
	typist.pressAndGoToTextEnd(10, 10)
	typist.step()
	typist.tapKey(keyBackspace)
	typist.step()
	typist.expectText(5 - 51)
	typist.expectCaret(14, 94)
}

func TestACaretThatDoesNotFitLiesAtTheFieldsStartAndOneOutsideItDoesNotShow(t *testing.T) {
	typist := newTypist(t, map[gameID]string{}, func(tree *tree, texts map[gameID]string) []element {
		return []element{
			declareField(tree, 1, "").Width(12).Padding(5).CaretWidth(4),
			declareField(tree, 2, "").MaxHeight(10).PaddingTop(30).Top(50),
		}
	})
	typist.press(ui.ButtonLeft, 6, 10)
	typist.step()
	if edit, _ := typist.findEdit(1); edit.CaretBox != (m.Rect{X: 5, Y: 5, Width: 4, Height: 20}) {
		t.Errorf("the caret that does not fit lies at %v", edit.CaretBox)
	}
	typist.press(ui.ButtonLeft, 5, 55)
	typist.step()
	if edit, isEdited := typist.findEdit(2); !isEdited || edit.IsCaretShown {
		t.Errorf("the caret outside its field shows: %+v", edit)
	}
}

func TestTextThatFitsIsNotMovedOrCut(t *testing.T) {
	for _, isAtEnd := range [...]bool{false, true} {
		typist := makeScrollingTypist(t, 10, isAtEnd)
		typist.pressAndGoToTextEnd(10, 10)
		typist.step()
		text := typist.draw()[0].element
		if text.ContentBox.X != 5 || text.ContentClip.Present() {
			t.Errorf("at the end %v: the text is drawn in %v, cut to %v", isAtEnd, text.ContentBox, text.ContentClip)
		}
		// It shows inside the field, though no room is left behind the text.
		typist.expectCaret(10, 104)
	}
}

func TestAFieldLowerThanItsTextCutsItsTextAndItsCaret(t *testing.T) {
	typist := newTypist(t, map[gameID]string{}, func(tree *tree, texts map[gameID]string) []element {
		return []element{declareField(tree, 1, "a").MaxHeight(10), declareField(tree, 2, "a").Width(0).MaxHeight(10).Top(50)}
	})
	typist.press(ui.ButtonLeft, 5, 5)
	typist.step()
	notes := typist.draw()
	if clip := notes[0].element.ContentClip; clip != m.Some(m.Rect{Width: 100, Height: 10}) {
		t.Errorf("the text is cut to %v", clip)
	}
	if caret := notes[1].element.Box; caret != (m.Rect{X: 10, Width: 1, Height: 10}) {
		t.Errorf("the caret lies at %v", caret)
	}
	if len(notes) != 2 {
		t.Errorf("a field of no area draws %+v", notes[2:])
	}
}

// The text fits with its own params and not with those of its state.
func TestTextThatDoesNotFitInItsStateIsCut(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareField(tree, 1, "012345").State(ui.VisualStateFlagHovered, 0).
		TextStateParams(ui.VisualStateFlagHovered, fieldParams{size: 20}))
	tree.LayOut(screen, measurer{})
	if notes := draw(tree); notes[0].element.ContentClip != m.Some(m.Rect{Width: 100, Height: 20}) {
		t.Errorf("the text is cut to %v", notes[0].element.ContentClip)
	}
}

func TestTheCaretBlinks(t *testing.T) {
	isShown := func(typist *typist) bool {
		edit, ok := typist.findEdit(1)
		if !ok {
			t.Fatal("the field is not edited")
		}
		if isDrawn := len(typist.draw()) == 3; isDrawn != edit.IsCaretShown {
			t.Errorf("the caret shows %v and is drawn %v", edit.IsCaretShown, isDrawn)
		}
		return edit.IsCaretShown
	}
	expectShown := func(typist *typist, timePassed time.Duration, want bool) {
		t.Helper()
		typist.timePassed = timePassed
		typist.step()
		if got := isShown(typist); got != want {
			t.Errorf("after %v more the caret shows: %v, want %v", timePassed, got, want)
		}
	}
	typist := newFieldTypist(t, "a")
	typist.timePassed = time.Hour
	typist.press(ui.ButtonLeft, 5, 5)
	typist.step()
	expectShown(typist, 529*time.Millisecond, true)
	expectShown(typist, time.Millisecond, false)
	expectShown(typist, 529*time.Millisecond, false)
	expectShown(typist, time.Millisecond, true)
	expectShown(typist, 530*time.Millisecond, false)
	// It is solid while the player types, and from then on.
	typist.typeText("b")
	expectShown(typist, 10*time.Millisecond, true)
	expectShown(typist, 529*time.Millisecond, true)
	expectShown(typist, time.Millisecond, false)
	typist.tapKey(keyDelete)
	expectShown(typist, 0, true)

	typist.state.SetCaretBlinkTime(time.Second)
	expectShown(typist, 999*time.Millisecond, true)
	expectShown(typist, time.Millisecond, false)
	typist.state.SetSteadyCaret(true)
	expectShown(typist, 0, true)
	typist.state.SetSteadyCaret(false)
	typist.state.SetCaretBlinkTime(0)
	expectShown(typist, 0, false)
}

func TestACaretBlinkTimeBelowZeroPanics(t *testing.T) {
	var state ui.Interface[gameID, windowID, measurer, drawer, material]
	expectPanic(t, "ui: a caret cannot blink every -1ns", func() { state.SetCaretBlinkTime(-1) })
}

func TestThePointerOverAFieldShowsTheTextShape(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element {
		return []element{declareField(tree, 1, ""), declareField(tree, 2, "").Top(30).Cursor(ui.CursorShapePointer)}
	})
	player := newPlayer(t)
	for y, want := range map[float32]ui.CursorShape{5: ui.CursorShapeText, 35: ui.CursorShapePointer} {
		player.moveTo(5, y)
		player.update(trees)
		shapes := player.state.SettleVisualStates([]placedTree{trees}, nil)
		if len(shapes) != 1 || shapes[0].Shape != want {
			t.Errorf("at %v the shapes are %v, want %v", y, shapes, want)
		}
	}
}

// A window that shows nothing for now takes no pointer.
func TestAFieldOfAMinimizedWindowGoesOnBeingEdited(t *testing.T) {
	typist := newFieldTypist(t, "a")
	typist.press(ui.ButtonLeft, 5, 5)
	typist.expectStep("start 1")
	typist.trees[0].TakesPointer = false
	typist.trees[0].PointsToUnits = m.Mat2x3{}
	typist.state.SettleTextFields(typist.trees, measurer{})
	typist.expectCaret(1, 10)
	typist.typeText("b")
	typist.expectStep("edit 1 ab")
}

func TestEditingEndsWithAFieldNoLongerDrawnOrOfATreeThatTakesNoFocus(t *testing.T) {
	for name, change := range map[string]func(placed *placedTree){
		"no focus":  func(placed *placedTree) { placed.TakesFocus = false },
		"not drawn": func(placed *placedTree) { placed.Layers = nil },
	} {
		t.Run(name, func(t *testing.T) {
			typist := newFieldTypist(t, "a")
			typist.press(ui.ButtonLeft, 5, 5)
			typist.expectStep("start 1")
			change(&typist.trees[0])
			typist.expectStep("end 1")
		})
	}
}

func TestAFieldThatCanHaveNoFocusIsNotEdited(t *testing.T) {
	trees := placeTreeOf(func(tree *tree) []element { return []element{declareField(tree, 1, "")} })
	trees.TakesFocus = false
	player := newPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(trees)
	player.expectEditing(0)
}

// A button that has the field's ID and comes before it is what the ID names.
func TestAFieldWhoseIDIsAnEarlierButtonsIsNotEdited(t *testing.T) {
	typist := newTypist(t, map[gameID]string{}, func(tree *tree, texts map[gameID]string) []element {
		return []element{tree.Button(1).Width(10).Height(10).Top(30), declareField(tree, 1, "a")}
	})
	typist.press(ui.ButtonLeft, 5, 5)
	typist.typeText("b")
	typist.expectStep()
}

// A key its caller does not number is held by no one.
func TestAKeyOfNoNumberIsNotUsedUp(t *testing.T) {
	typist := newFocusedTypist(t)
	typist.tap(ui.NavigationPress)
	typist.step()
	typist.events = append(typist.events, ui.InputEvent[windowID]{Kind: ui.InputEventKeyPress, Window: mainWindow, EditingAction: ui.EditingActionEnter})
	typist.expectStep("submit 1", "end 1")
	typist.tap(ui.NavigationPress)
	typist.expectStep("click 1", "start 1")
}

// Two fields share the ID: they are edited as one, whose caret the first shows.
func TestTheFirstFieldWithAnIDShowsItsCaret(t *testing.T) {
	typist := newTypist(t, map[gameID]string{1: "a"}, func(tree *tree, texts map[gameID]string) []element {
		return []element{declareField(tree, 1, texts[1]), declareField(tree, 1, texts[1]).Top(30)}
	})
	typist.press(ui.ButtonLeft, 5, 35)
	typist.typeText("b")
	typist.expectStep("start 1", "edit 1 ab")
	notes := typist.draw()
	if _, isCaret := notes[1].params.(defaultCaret); len(notes) != 3 || !isCaret || notes[2].element.VisualStates&ui.VisualStateFlagEditing == 0 {
		t.Errorf("drawn are %+v, want the first field's caret second, and both looking edited", notes)
	}
}

// LayOut called again finds the field not edited until it is settled so again.
func TestALayoutForgetsHowAFieldWasEdited(t *testing.T) {
	typist := newFieldTypist(t, "a")
	typist.press(ui.ButtonLeft, 5, 5)
	typist.step()
	typist.trees[0].Tree.LayOut(screen, measurer{})
	if _, isEdited := typist.findEdit(1); isEdited {
		t.Error("the field laid out anew is edited")
	}
}

func TestWhatATextFieldCannotTakePanics(t *testing.T) {
	tree := newTree()
	expectPanic(t, "ui: TextField was given no visual", func() {
		tree.TextField[fieldParams](1, nil, fieldParams{})
	})
	field := declareField(tree, 1, "")
	expectPanic(t, "ui: Caret was given no visual", func() { field.Caret[pictureParams](nil, pictureParams{}) })
	expectPanic(t, "with no state", func() { field.TextStateParams(0, fieldParams{}) })
	expectPanic(t, "are of type ui_test.pictureParams", func() { field.TextStateParams(ui.VisualStateFlagHovered, pictureParams{}) })
	expectPanic(t, "shows no visual", func() { field.StateParams(ui.VisualStateFlagHovered, fieldParams{}) })
	for _, mask := range []rune{0, '\n', '\u2028', -1, 0xD800} {
		expectPanic(t, "ui: a text field's characters cannot show as ", func() { field.Mask(mask) })
	}
	expectPanic(t, "ui: a text field cannot be limited to -1 characters", func() { field.MaxLength(-1) })
	expectPanic(t, "ui: AllowRunes was given no function", func() { field.AllowRunes(nil) })
	other := tree.NewElement()
	expectPanic(t, "ui: Multiline was called on an element that is no text field", func() { other.Multiline() })
	expectPanic(t, "ui: SubmitOnEnter was called on an element that is no text field", func() { other.SubmitOnEnter() })
	expectPanic(t, "ui: Mask was called on an element that is no text field", func() { other.Mask('*') })
	expectPanic(t, "ui: MaxLength was called on an element that is no text field", func() { other.MaxLength(1) })
	expectPanic(t, "ui: AllowRunes was called on an element that is no text field", func() { other.AllowRunes(unicode.IsDigit) })
	expectPanic(t, "ui: Caret was called on an element that is no text field", func() { other.Caret(pictureVisual{}, pictureParams{}) })
	expectPanic(t, "ui: TextStateParams was called on an element that is no text field", func() {
		other.TextStateParams(ui.VisualStateFlagHovered, fieldParams{})
	})
}

func TestAFieldIsInspectedWithWhatItWasDeclaredAsAndHowItIsEdited(t *testing.T) {
	typist := newTypist(t, map[gameID]string{}, func(tree *tree, texts map[gameID]string) []element {
		return []element{
			declareField(tree, 1, strings.Repeat("x", 15)).
				TextStateParams(ui.VisualStateFlagHovered, fieldParams{}).
				Mask('•').MaxLength(20).AllowRunes(unicode.IsLetter).
				Caret(pictureVisual{}, pictureParams{}).CaretWidth(2).Selection(pictureVisual{}, pictureParams{}),
			declareField(tree, 2, "").Top(50),
		}
	})
	inspect := func(id gameID) string {
		return findInspected(t, typist.trees[0].Tree.Inspect(nil), id).String()
	}
	const declared = "TextField(ui_test.fieldVisual, ui_test.fieldParams) TextStateParams(hovered) " +
		"Mask('•') MaxLength(20) AllowRunes() " +
		"Caret(ui_test.pictureVisual, ui_test.pictureParams) CaretWidth(2) Selection(ui_test.pictureVisual, ui_test.pictureParams) Width(100) Cursor(CursorShapeText) Focusable()\n"
	if text := inspect(1); !strings.Contains(text, declared) || !strings.Contains(text, "text 150×20; 15 characters masked; content ") || strings.Contains(text, "edited") {
		t.Errorf("the field is inspected as\n%s", text)
	}
	if text := inspect(2); regexp.MustCompile("Caret|TextStateParams|Mask|masked|MaxLength|AllowRunes").MatchString(text) {
		t.Errorf("the plain field is inspected as\n%s", text)
	}
	typist.pressAndGoToTextEnd(5, 5)
	typist.step()
	if text, want := inspect(1), "\n    · edited, the caret before byte 15, at (98, 0) 2×20, the text moved by 52"; !strings.HasSuffix(text, want) {
		t.Errorf("the field edited is inspected as\n%s\nwant it to end in %s", text, want)
	}
	typist.timePassed = 600 * time.Millisecond
	typist.step()
	if text := inspect(1); !strings.Contains(text, "2×20 and not shown, the text") {
		t.Errorf("the field whose caret blinks is inspected as\n%s", text)
	}
}
