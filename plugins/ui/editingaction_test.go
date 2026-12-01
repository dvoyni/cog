package ui_test

import (
	"fmt"
	"runtime"
	"slices"
	"strings"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

// wordKey is the modifier that moves by a word on the system the tests run on, and shortcutKey the
// one of its shortcuts.
var (
	wordKey     = input.KeyLeftControl
	shortcutKey = input.KeyLeftControl
)

func init() {
	if runtime.GOOS == "darwin" {
		wordKey = input.KeyLeftAlt
		shortcutKey = input.KeyLeftSuper
	}
}

// tapWith taps key with others held.
func (h *fieldHarness) tapWith(key input.Key, others ...input.Key) {
	for _, other := range others {
		h.KeyboardMouse().PressKey(h.window, other)
	}
	h.tap(key)
	for _, other := range others {
		h.KeyboardMouse().ReleaseKey(h.window, other)
	}
}

// findSelection answers what Interactions has of the field's selection after an update.
func (h *fieldHarness) findSelection() string {
	h.Step()
	return h.selection
}

func TestTheKeyboardMovesTheCaretAndSelects(t *testing.T) {
	const text = "one two, ét"
	wordEnd := 3
	if runtime.GOOS == "windows" {
		wordEnd = 4
	}
	h := newFieldHarness(t, nil, ui.TextParams{Text: text}, nil)
	if got := h.findSelection(); got != "none" {
		t.Errorf("not edited, the selection is %s", got)
	}
	h.Click(fieldID)
	for _, move := range []struct {
		doing string
		do    func()
		want  string
	}{
		{"end", func() { h.tap(input.KeyEnd) }, fmt.Sprint(len(text), "-", len(text))},
		{"home", func() { h.tap(input.KeyHome) }, "0-0"},
		{"right", func() { h.tap(input.KeyRight) }, "1-1"},
		{"a word right", func() { h.tapWith(input.KeyRight, wordKey) }, fmt.Sprint(wordEnd, "-", wordEnd)},
		{"end", func() { h.tap(input.KeyEnd) }, fmt.Sprint(len(text), "-", len(text))},
		{"left twice", func() { h.tap(input.KeyLeft); h.tap(input.KeyLeft) }, "9-9"},
		{"a word left", func() { h.tapWith(input.KeyLeft, wordKey) }, "4-4"},
		{"with Shift", func() { h.tapWith(input.KeyLeft, input.KeyLeftShift) }, "4-3"},
		{"a word with the other Shift", func() { h.tapWith(input.KeyLeft, wordKey, input.KeyRightShift) }, "4-0"},
		{"held", func() {
			h.KeyboardMouse().PressKey(h.window, input.KeyRight)
			h.KeyboardMouse().PressKey(h.window, input.KeyRight)
		}, "5-5"},
		{"all", func() { h.tapWith(input.KeyA, shortcutKey) }, fmt.Sprint("0-", len(text))},
	} {
		move.do()
		if got := h.findSelection(); got != move.want {
			t.Errorf("%s: selected is %s, want %s", move.doing, got, move.want)
		}
	}
	// There is no word beyond the last.
	h.tap(input.KeyEnd)
	h.tapWith(input.KeyRight, wordKey)
	if got, want := h.findSelection(), fmt.Sprint(len(text), "-", len(text)); got != want {
		t.Errorf("a word right from the end, selected is %s, want %s", got, want)
	}
	h.tapWith(input.KeyA, shortcutKey)
	h.Type(fieldID, "x")
	h.stepAndExpect("x", "edit")
	if h.selection != "1-1" {
		t.Errorf("typed over it, selected is %s", h.selection)
	}
}

func TestTheKeyboardDeletesByWord(t *testing.T) {
	h := newFieldHarness(t, nil, ui.TextParams{Text: "one two three"}, nil)
	h.Click(fieldID)
	h.tap(input.KeyEnd)
	h.Step()
	h.tapWith(input.KeyBackspace, wordKey)
	h.stepAndExpect("one two ", "edit")
	h.tap(input.KeyHome)
	h.tapWith(input.KeyDelete, wordKey)
	if runtime.GOOS == "windows" {
		h.stepAndExpect("two ", "edit")
	} else {
		h.stepAndExpect(" two ", "edit")
	}
}

// What a modifier makes a shortcut types nothing, though a system may tell of a character.
func TestAShortcutTypesNothing(t *testing.T) {
	h := newFieldHarness(t, nil, ui.TextParams{Text: "a"}, nil)
	h.Click(fieldID)
	h.Step()
	h.KeyboardMouse().PressKey(h.window, shortcutKey)
	h.KeyboardMouse().PressKey(h.window, input.KeyC)
	h.KeyboardMouse().Type(h.window, "c")
	h.KeyboardMouse().ReleaseKey(h.window, input.KeyC)
	h.KeyboardMouse().ReleaseKey(h.window, shortcutKey)
	h.stepAndExpect("a")
	h.KeyboardMouse().PressKey(h.window, input.KeyC)
	h.KeyboardMouse().Type(h.window, "c")
	h.stepAndExpect("ac", "edit")
}

// The mark makes the paragraph read right to left.
func TestArrowsAreMirroredWhereTheParagraphReadsRightToLeft(t *testing.T) {
	const text = rightToLeftMark + "ab"
	h := newFieldHarness(t, nil, ui.TextParams{Text: text}, nil)
	h.Click(fieldID)
	h.tap(input.KeyRight)
	if got := h.findSelection(); got != "4-4" {
		t.Errorf("right from the end, selected is %s", got)
	}
	h.tap(input.KeyLeft)
	if got := h.findSelection(); got != "5-5" {
		t.Errorf("and left, selected is %s", got)
	}
	h.tap(input.KeyHome)
	if got := h.findSelection(); got != "0-0" {
		t.Errorf("home, selected is %s", got)
	}
	// A line of its own direction under it.
	h.params.Text = text + "\ncd"
	h.tap(input.KeyLeft)
	h.findSelection()
	h.tap(input.KeyLeft)
	if got := h.findSelection(); got != "4-4" {
		t.Errorf("left from the start, selected is %s", got)
	}
	h.tapWith(input.KeyEnd)
	h.tap(input.KeyLeft)
	if got := h.findSelection(); got != "6-6" {
		t.Errorf("left to the next line, selected is %s", got)
	}
	h.tap(input.KeyRight)
	if got := h.findSelection(); got != "7-7" {
		t.Errorf("right on the next line, selected is %s", got)
	}
	h.tap(input.KeyEnd)
	if got := h.findSelection(); got != "8-8" {
		t.Errorf("to the next line's end, selected is %s", got)
	}
	h.tap(input.KeyHome)
	if got := h.findSelection(); got != "6-6" {
		t.Errorf("to the next line's start, selected is %s", got)
	}
}

// findSelections answers the shapes the last frame drew, those of no caret, which is a point wide.
func (h *fieldHarness) findSelections() []canvas.Shape {
	return slices.DeleteFunc(h.findCarets(), func(shape canvas.Shape) bool { return shape.Rect.Width == 1 })
}

func TestTheSelectionIsDrawnUnderTheTextItCovers(t *testing.T) {
	widths := layOutTexts(t, canvas.Text{String: "a"}, canvas.Text{String: "abc"}, canvas.Text{String: "abc\nabc"})
	letter := widths[0].Size().X
	for _, test := range []struct {
		name      string
		params    ui.TextParams
		want      []float32
		wantColor m.Color
	}{
		{"from its start", ui.TextParams{Text: "abc", Color: green}, []float32{100 + letter}, green.Opacity(0.3)},
		{"to its end", ui.TextParams{Text: "abc", Alignment: canvas.TextAlignEnd}, []float32{200 - 2*letter}, m.White.Opacity(0.3)},
		{"two lines", ui.TextParams{Text: "xyz\nabc"}, []float32{100, 100}, m.White.Opacity(0.3)},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := newFieldHarness(t, &ui.Config{SteadyCaret: true}, test.params, nil)
			h.Click(fieldID)
			h.Step()
			if drawn := h.findSelections(); len(drawn) != 0 {
				t.Errorf("with nothing selected drew %+v", drawn)
			}
			if len(test.want) == 1 {
				h.tap(input.KeyHome)
				h.tap(input.KeyRight)
				h.tapWith(input.KeyEnd, input.KeyLeftShift)
			} else {
				h.tapWith(input.KeyA, shortcutKey)
			}
			h.Step()
			drawn := h.findSelections()
			if len(drawn) != len(test.want) {
				t.Fatalf("drew %+v, want a stretch at each of %v", drawn, test.want)
			}
			box, _ := h.Rect(fieldID)
			for line, shape := range drawn {
				rect := shape.Rect
				width := 2 * letter
				if len(drawn) > 1 {
					width = 3 * letter
				}
				if rect.X < test.want[line]-1 || rect.X > test.want[line]+1 || rect.Width < width-1 || rect.Width > width+1 || shape.Tint != test.wantColor {
					t.Errorf("drew %+v, want it at %v, %v wide, of %v", shape, test.want[line], width, test.wantColor)
				}
				top := box.Y + box.Height*float32(line)/float32(len(drawn))
				if rect.Y < top-1 || rect.Y > top+1 {
					t.Errorf("drew line %d at %v, want it at %v", line, rect, top)
				}
			}
		})
	}
}

func TestASelectionOfTheGamesIsDrawnInItsPlace(t *testing.T) {
	h := newFieldHarness(t, nil, ui.TextParams{Text: "abc"}, func(field element) element {
		return field.Selection(ui.Color(ui.ColorParams{Color: blue}))
	})
	h.Click(fieldID)
	h.tapWith(input.KeyHome, input.KeyLeftShift)
	h.Step()
	if drawn := h.findSelections(); len(drawn) != 1 || drawn[0].Tint != blue {
		t.Errorf("drew %+v, want the game's selection", drawn)
	}
	inspections := h.Inspections()
	text := fmt.Sprint(inspections[len(inspections)-1].Trees)
	for _, want := range []string{"Selection(ui.colorVisual, ui.ColorParams)", "bytes 0 to 3 selected at ("} {
		if !strings.Contains(text, want) {
			t.Errorf("the trees are inspected as\n%s\nwant %q in it", text, want)
		}
	}
}

func TestAFieldOfASizeBelowZeroDrawsNoSelection(t *testing.T) {
	h := newFieldHarness(t, nil, ui.TextParams{Text: "abc", Size: -1}, func(field element) element { return field.Height(20) })
	h.Click(fieldID)
	h.tapWith(input.KeyHome, input.KeyLeftShift)
	if got := h.findSelection(); got != "3-0" {
		t.Errorf("selected is %s", got)
	}
	if drawn := h.findSelections(); len(drawn) != 0 {
		t.Errorf("drew %+v", drawn)
	}
}

// newDialogFieldHarness answers a harness of a field in a dialog, which has focus, with what FocusKeys binds and
// the keyboard gamepad presses set.
func newDialogFieldHarness(t *testing.T, bind func(keys ui.WriteFocusKeys), play func(keyboard input.WriteKeyboardGamepad)) *fieldHarness {
	h := &fieldHarness{t: t, Harness: uitest.NewHarness[gameID](t)}
	playing := testPlugin{name: "keyboard gamepad", init: func(configurator *kernel.Configurator) {
		joinReacting(configurator, configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, handle kernel.Write[input.KeyboardGamepad]) kernel.NoResult {
			if play != nil {
				play(input.ElevateKeyboardGamepad(handle))
				play = nil
			}
			return kernel.NoResult{}
		}), kernel.NoArg{})
	}}
	h.Spawn(nil, nil, &ui.Config{AlwaysShowFocus: true}, makeReadingPlugin(h.react), makeFocusKeysPlugin(&bind), playing)
	h.window = h.OpenWindow(windowSize)
	h.Harness.Declare(func(tree tree) {
		tree.Add(0, tree.Overlay(tree.TextField(fieldID, h.params).Width(100)).ID(9).KeepFocusInside())
	})
	h.Step()
	h.Step()
	return h
}

// countDismissals answers how many times the dialog was dismissed.
func (h *fieldHarness) countDismissals() int {
	count := 0
	for _, told := range h.Interactions() {
		for _, interaction := range told {
			if interaction.Kind == ui.InteractionDismiss {
				count++
			}
		}
	}
	return count
}

// With a keyboard gamepad, whose cancel Escape presses too, the first ends editing and nothing
// more, and the next reaches the dialog.
func TestEscapeEndsEditing(t *testing.T) {
	for name, test := range map[string]struct {
		bind func(keys ui.WriteFocusKeys)
		play func(keyboard input.WriteKeyboardGamepad)
		// wantDismissals is how many times Escape dismisses with nothing edited.
		wantDismissals int
	}{
		"with no keyboard gamepad": {},
		"bound to dismissing": {
			bind:           func(keys ui.WriteFocusKeys) { keys.SetKeys(ui.NavigationDismiss, input.KeyEscape) },
			wantDismissals: 1,
		},
		"with a keyboard gamepad": {
			play:           func(keyboard input.WriteKeyboardGamepad) { keyboard.MapButton(input.KeyEscape, input.KeyGamepadEast) },
			wantDismissals: 1,
		},
	} {
		t.Run(name, func(t *testing.T) {
			h := newDialogFieldHarness(t, test.bind, test.play)
			h.Type(fieldID, "a")
			h.tap(input.KeyEscape)
			h.stepAndExpect("a", "start", "click", "edit", "end")
			if count := h.countDismissals(); count != 0 {
				t.Errorf("the Escape that ended editing dismissed %d times", count)
			}
			h.tap(input.KeyEscape)
			h.Step()
			if count := h.countDismissals(); count != test.wantDismissals {
				t.Errorf("the next Escape dismissed %d times, want %d", count, test.wantDismissals)
			}
		})
	}
}

// Escape, used up, is held as they press: a mouse button through the keyboard gamepad, and a
// gamepad's own.
func TestAnotherButtonThanEscapesDismissesWhileThatIsHeld(t *testing.T) {
	h := newDialogFieldHarness(t,
		func(keys ui.WriteFocusKeys) {
			keys.SetKeys(ui.NavigationDismiss, input.KeyGamepadCancel, input.KeyGamepadWest)
		},
		func(keyboard input.WriteKeyboardGamepad) {
			keyboard.MapButton(input.KeyEscape, input.KeyGamepadEast)
			keyboard.MapButton(input.KeyMouseRight, input.KeyGamepadWest)
		})
	slot := h.Gamepads().Connect(input.GamepadTypeXbox, "gamepad")
	h.Type(fieldID, "a")
	h.KeyboardMouse().PressKey(h.window, input.KeyEscape)
	h.Step()
	if count := h.countDismissals(); count != 0 {
		t.Errorf("the Escape that ended editing dismissed %d times", count)
	}
	h.KeyboardMouse().PressKey(h.window, input.KeyEscape)
	h.KeyboardMouse().PressKey(h.window, input.KeyMouseRight)
	h.Step()
	if count := h.countDismissals(); count != 1 {
		t.Errorf("dismissed %d times with the mouse button too, want 1", count)
	}
	h.KeyboardMouse().PressKey(h.window, input.KeyEscape)
	h.Gamepads().PressButton(slot, input.KeyGamepadEast)
	h.Step()
	if count := h.countDismissals(); count != 2 {
		t.Errorf("dismissed %d times with the gamepad's too, want 2", count)
	}
}

// Input learns of the editing only for its next run, so the button is pressed for the game.
func TestAKeyPressedInTheUpdateEditingStartsInPressesNoActionThroughTheKeyboardGamepad(t *testing.T) {
	h := newDialogFieldHarness(t, nil, func(keyboard input.WriteKeyboardGamepad) {
		keyboard.MapButton(input.KeySpace, input.KeyGamepadSouth)
	})
	h.Click(fieldID)
	h.tap(input.KeySpace)
	h.stepAndExpect("", "start", "click")
	if !h.isEditing {
		t.Error("the field is edited no more")
	}
}
