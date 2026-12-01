package ui_test

import (
	"fmt"
	"reflect"
	"slices"
	"strings"
	"testing"
	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

// fieldID is the ID of the tests' text field.
const fieldID gameID = 50

// fieldHarness is a harness of a game with one text field, whose text it holds, answering each
// change as it reacts.
type fieldHarness struct {
	*uitest.Harness[gameID]
	t      *testing.T
	window platform.Window
	// params are what the field is declared with, and set sets it up.
	params ui.TextParams
	set    func(field element) element
	// request asks something of the field's tree in the next update alone.
	request func(tree tree)
	// told are what was told of editing and focus, as far as drainTold has not answered it.
	told []string
	// editedID is what Interactions answered last of the main window's edited field.
	editedID  gameID
	isEditing bool
	// selection is what it did of the field's selection, the caret's place last, "none" where the
	// field was not edited.
	selection string
}

// newFieldHarness answers a harness of a field of params at (100, 50), 100 units wide, set up by
// set, and a button of ID 2 at (0, 0), once it is laid out.
func newFieldHarness(t *testing.T, uiConfig *ui.Config, params ui.TextParams, set func(field element) element) *fieldHarness {
	t.Helper()
	h := &fieldHarness{t: t, Harness: uitest.NewHarness[gameID](t), params: params, set: set}
	h.Spawn(nil, nil, uiConfig, makeReadingPlugin(h.react))
	h.window = h.OpenWindow(windowSize)
	h.Harness.Declare(func(tree tree) {
		field := tree.TextField(fieldID, h.params).Left(100).Top(50).Width(100)
		if h.set != nil {
			field = h.set(field)
		}
		tree.Add(0, field, tree.Button(2).Width(20).Height(20))
		if h.request != nil {
			h.request(tree)
			h.request = nil
		}
	})
	h.Step()
	return h
}

// react answers what the player did to the field.
func (h *fieldHarness) react(interactions interactions) {
	names := map[ui.InteractionKind]string{
		ui.InteractionEditStart: "start", ui.InteractionEdit: "edit", ui.InteractionSubmit: "submit", ui.InteractionEditEnd: "end",
		ui.InteractionFocusIn: "in", ui.InteractionFocusOut: "out", ui.InteractionClick: "click",
	}
	for _, told := range interactions.All() {
		if told.Kind == ui.InteractionEdit {
			h.params.Text = told.Text
		}
		if name, ok := names[told.Kind]; ok {
			h.told = append(h.told, name)
		}
	}
	h.editedID, h.isEditing = interactions.Editing(platform.Window{})
	h.selection = "none"
	if from, to, isEdited := interactions.Selection(fieldID); isEdited {
		h.selection = fmt.Sprintf("%d-%d", from, to)
	}
}

// stepAndExpect steps, and fails the test unless want was told of, and the field's text is text
// then.
func (h *fieldHarness) stepAndExpect(text string, want ...string) {
	h.t.Helper()
	h.told = nil
	h.Step()
	if !slices.Equal(h.told, want) || h.params.Text != text {
		h.t.Errorf("told of %q, the text is %q, want %q and %q", h.told, h.params.Text, want, text)
	}
}

// tap presses key and releases it, for the next update.
func (h *fieldHarness) tap(key input.Key) {
	h.KeyboardMouse().PressKey(h.window, key)
	h.KeyboardMouse().ReleaseKey(h.window, key)
}

// findCarets answers the shapes the last frame drew, those of carets.
func (h *fieldHarness) findCarets() []canvas.Shape {
	var carets []canvas.Shape
	for _, camera := range lastFrame(h.t, h.Harness).Cameras {
		for _, shape := range shapesOf(camera) {
			if shape.Kind == canvas.Fill && shape.Rect.Width > 0 {
				carets = append(carets, shape)
			}
		}
	}
	return carets
}

func TestAFieldLooksAsALabelOfItsParamsDoes(t *testing.T) {
	for _, alignment := range []canvas.TextAlign{canvas.TextAlignStart, canvas.TextAlignCenter, canvas.TextAlignEnd} {
		params := ui.TextParams{
			Text: "Potion", Size: 20, Language: "ja", Color: green, Alignment: alignment, LineHeight: 1.5, Tracking: 0.1,
			Filter: canvas.FilterNearest, Profile: canvas.Outline(2, blue),
		}
		h := newHarness(t)
		h.Declare(func(tree tree) {
			place := func(element element, top float32) element {
				return element.Left(100).Top(top).Width(200).TextMaterial(canvas.TextMaterial)
			}
			tree.Add(0, place(tree.TextField(1, params), 0), place(tree.Label(params), 100))
		})
		h.Step()
		texts := expectTexts(t, h, 2)
		texts[1].Transform = texts[1].Transform.Mul(m.Translation2x3(0, -100))
		if !reflect.DeepEqual(texts[0], texts[1]) {
			t.Errorf("the field's text is drawn as %+v, want a label's, %+v", texts[0], texts[1])
		}
	}
}

func TestAFieldReadsNoMarkupNoSpansAndNoWordWrapping(t *testing.T) {
	const text = `\c:#f00{red} and a text much longer than the field is`
	h := newFieldHarness(t, nil, ui.TextParams{Text: text, Markup: true, Spans: []canvas.Span{{Text: "span"}}, WordWrapping: true}, nil)
	line := layOutTexts(t, canvas.Text{String: text})[0].Size()

	drawn := expectTexts(t, h.Harness, 1)[0]
	if drawn.String != text || drawn.Markup || len(drawn.Spans) > 0 || drawn.WrapWidth != 0 {
		t.Errorf("the text is drawn as %+v", drawn)
	}
	// It is cut to the field, whose height it gives.
	rect := m.Rect{X: 100, Y: 50, Width: 100, Height: roundUpAt(1, line.Y)}
	expectRect(t, h.Harness, fieldID, rect)
	if drawn.Clip != rect {
		t.Errorf("the text is cut to %v, want %v", drawn.Clip, rect)
	}
	// Nor are they read as it is edited.
	h.Click(fieldID)
	h.tap(input.KeyEnd)
	h.KeyboardMouse().Type(h.window, "!")
	h.tap(input.KeyBackspace)
	h.tap(input.KeyBackspace)
	h.stepAndExpect(text[:len(text)-1], "start", "click", "in", "edit", "edit", "edit")
}

func TestAFieldOfNoTextIsALineHighAndNoWidth(t *testing.T) {
	h := newHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(0,
			tree.TextField(1, ui.TextParams{}),
			tree.TextField(2, ui.TextParams{Text: "two\nlines"}).Left(50),
			tree.TextField(3, ui.TextParams{Text: "none", Size: -1}).Left(100),
		)
	})
	h.Step()
	line := layOutTexts(t, canvas.Text{String: ""})[0].Size().Y
	expectRect(t, h, 1, m.Rect{Height: roundUpAt(1, line)})
	expectRect(t, h, 2, m.Rect{X: 50, Height: roundUpAt(1, 2*line)})
	expectRect(t, h, 3, m.Rect{X: 100})
}

func TestAFieldSitsOnItsTextsBaseline(t *testing.T) {
	h := newHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(0, tree.Horizontal(
			tree.Label(ui.TextParams{Text: "Name", Size: 40}).ID(1),
			tree.TextField(2, ui.TextParams{Text: "Ann", Size: 10}).Width(50),
			tree.Label(ui.TextParams{Text: "Ann", Size: 10}).ID(3),
		).ChildrenAlignmentY(ui.AlignBaseline))
	})
	h.Step()
	field, _ := h.Rect(2)
	label, _ := h.Rect(3)
	if field.Y == 0 || field.Y != label.Y || field.Height != label.Height {
		t.Errorf("the field lies at %v, and a label of its params at %v", field, label)
	}
}

func TestAFieldsTextAndBackgroundTakeParamsForItsStates(t *testing.T) {
	h := newFieldHarness(t, &ui.Config{SteadyCaret: true}, ui.TextParams{Text: "Potion", Color: red}, func(field element) element {
		return field.Width(200).Padding(4).
			TextStateParams(ui.VisualStateFlagEditing, ui.TextParams{Text: "unread", Size: 30, Color: green}).
			Visual(ui.Color(ui.ColorParams{Color: red})).
			StateParams(ui.VisualStateFlagEditing, ui.ColorParams{Color: blue})
	})
	box, _ := h.Rect(fieldID)
	h.Click(fieldID)
	h.Step()

	if rect, _ := h.Rect(fieldID); rect != box {
		t.Errorf("edited, the field lies at %v, and before at %v", rect, box)
	}
	text := expectTexts(t, h.Harness, 1)[0]
	if text.String != "Potion" || text.Size != 30 || text.Tint != green {
		t.Errorf("edited, the text is drawn as %+v", text)
	}
	// The background is under the caret, which takes the text's colour, over the whole box.
	shapes := h.findCarets()
	if len(shapes) != 2 || shapes[0].Rect != box || shapes[0].Tint != blue || shapes[1].Tint != green {
		t.Errorf("drew %+v, want the background at %v and the caret", shapes, box)
	}
	layout := layOutTexts(t, canvas.Text{String: "Potion", Size: 30})[0]
	if want := box.X + 4 + layout.Size().X; len(shapes) == 2 && (shapes[1].Rect.X < want-1 || shapes[1].Rect.X > want+1) {
		t.Errorf("the caret is at %v, want it behind the text, at %v", shapes[1].Rect, want)
	}
}

// The text's start is where its paragraph's direction has it.
func TestTheCaretStandsBehindTheTextAsItIsAligned(t *testing.T) {
	const start, end = canvas.TextAlignStart, canvas.TextAlignEnd
	width := layOutTexts(t, canvas.Text{String: "ab"})[0].Size().X
	for _, test := range []struct {
		name      string
		text      string
		alignment canvas.TextAlign
		want      float32
	}{
		{"nothing, from its start", "", start, 100},
		{"nothing, to its end", "", end, 199},
		{"nothing, centred", "", canvas.TextAlignCenter, 150},
		{"from its start", "ab", start, 100 + width},
		{"to its end", "ab", end, 199},
		{"centred", "ab", canvas.TextAlignCenter, 150 + width/2},
		{"right to left, from its start", rightToLeftMark + "ab", start, 200 - width},
		{"right to left, to its end", rightToLeftMark + "ab", end, 100},
		{"two lines", "abab\nab", start, 100 + width},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := newFieldHarness(t, nil, ui.TextParams{Text: test.text, Alignment: test.alignment}, nil)
			h.Click(fieldID)
			h.tap(input.KeyEnd)
			h.Step()
			carets := h.findCarets()
			if len(carets) != 1 {
				t.Fatalf("drew %+v, want the caret alone", carets)
			}
			rect := carets[0].Rect
			if rect.X < test.want-1 || rect.X > test.want+1 || rect.Width != 1 {
				t.Errorf("the caret is at %v, want it at %v", rect, test.want)
			}
			box, _ := h.Rect(fieldID)
			lineCount := float32(strings.Count(test.text, "\n") + 1)
			lineHeight := box.Height / lineCount
			if rect.Height < lineHeight-1 || rect.Height > lineHeight+1 || rect.Max().Y < box.Max().Y-1 {
				t.Errorf("the caret is at %v, want it as high as the last line of %v", rect, box)
			}
		})
	}
}

func TestACaretOfTheGamesIsDrawnInItsWidth(t *testing.T) {
	h := newFieldHarness(t, nil, ui.TextParams{}, func(field element) element {
		return field.Caret(ui.Text(ui.TextParams{Text: "|"})).CaretWidth(3)
	})
	h.Click(fieldID)
	h.Step()
	if carets := h.findCarets(); len(carets) != 0 {
		t.Errorf("ui drew a caret of its own: %+v", carets)
	}
	if texts := expectTexts(t, h.Harness, 1); texts[0].String != "|" {
		t.Errorf("drew %+v", texts)
	}
}

func TestACaretsVisualIsToldItsBox(t *testing.T) {
	h := newFieldHarness(t, nil, ui.TextParams{}, func(field element) element {
		return field.Caret(ui.Color(ui.ColorParams{Color: red})).CaretWidth(3)
	})
	h.Click(fieldID)
	h.Step()
	if carets := h.findCarets(); len(carets) != 1 || carets[0].Tint != red || carets[0].Rect.X != 100 || carets[0].Rect.Width != 3 {
		t.Errorf("drew %+v", carets)
	}
}

func TestACharacterIsOneAsThePlayerSeesIt(t *testing.T) {
	for name, character := range map[string]string{
		"a letter":             "b",
		"two bytes":            "é",
		"a letter and accents": "e\u0301\u0302",
	} {
		t.Run(name, func(t *testing.T) {
			h := newFieldHarness(t, nil, ui.TextParams{Text: "a" + character}, nil)
			h.Click(fieldID)
			h.Step()
			h.tap(input.KeyBackspace)
			h.stepAndExpect("a", "edit")
		})
	}
}

func TestWhatIsTypedIsEditedAndShownInTheSameUpdate(t *testing.T) {
	h := newFieldHarness(t, nil, ui.TextParams{Text: "An"}, nil)
	h.Type(fieldID, "né")
	h.stepAndExpect("Anné", "start", "click", "in", "edit", "edit")
	if texts := expectTexts(t, h.Harness, 1); texts[0].String != "Anné" {
		t.Errorf("drew %+v", texts)
	}
	if h.editedID != fieldID || !h.isEditing {
		t.Errorf("as it reacted the game read that %d is edited (one is: %v)", h.editedID, h.isEditing)
	}
	// The field is not pressed again.
	h.Type(fieldID, "!")
	h.tap(input.KeyBackspace)
	h.Type(fieldID, "?")
	h.stepAndExpect("Anné?", "edit", "edit", "edit")

	h.tap(input.KeyNumpadEnter)
	h.stepAndExpect("Anné?", "submit", "end", "out")
	if h.isEditing {
		t.Errorf("as it reacted to the end the game read that %d is edited", h.editedID)
	}
	if _, isEditing := h.Editing(h.window); isEditing {
		t.Error("a field is edited after it was submitted")
	}
}

func TestDeleteAndEnterOfTheKeyboardEdit(t *testing.T) {
	h := newFieldHarness(t, nil, ui.TextParams{}, nil)
	h.Click(fieldID)
	h.Step()
	h.params.Text = "ab"
	h.Step()
	h.tap(input.KeyDelete)
	h.stepAndExpect("b", "edit")
	// A key held repeats as the system has it.
	h.params.Text = "bcd"
	h.Step()
	h.KeyboardMouse().PressKey(h.window, input.KeyDelete)
	h.KeyboardMouse().PressKey(h.window, input.KeyDelete)
	h.stepAndExpect("d", "edit", "edit")
	h.tap(input.KeyEnter)
	h.stepAndExpect("d", "submit", "end", "out")
}

// A key of the keyboard bound to OK submits, and starts nothing again as it is released.
func TestAGamepadsOKAndAKeyBoundToItEditAndSubmitAField(t *testing.T) {
	bind := func(keys ui.WriteFocusKeys) { keys.SetKeys(ui.NavigationPress, input.KeyGamepadOK, input.KeyEnter) }
	h := &fieldHarness{t: t, Harness: uitest.NewHarness[gameID](t)}
	h.Spawn(nil, nil, &ui.Config{AlwaysShowFocus: true}, makeReadingPlugin(h.react), makeFocusKeysPlugin(&bind))
	h.window = h.OpenWindow(windowSize)
	slot := h.Gamepads().Connect(input.GamepadTypeXbox, "gamepad")
	isFocusing := true
	h.Harness.Declare(func(tree tree) {
		tree.Add(0, tree.TextField(fieldID, h.params).Width(100))
		if isFocusing {
			tree.Focus(fieldID)
		}
	})
	h.Step()
	isFocusing = false
	h.Step()
	for name, press := range map[string]struct{ press, release func() }{
		"OK": {
			func() { h.Gamepads().PressButton(slot, input.KeyGamepadSouth) },
			func() { h.Gamepads().ReleaseButton(slot, input.KeyGamepadSouth) },
		},
		"Enter": {
			func() { h.KeyboardMouse().PressKey(h.window, input.KeyEnter) },
			func() { h.KeyboardMouse().ReleaseKey(h.window, input.KeyEnter) },
		},
	} {
		t.Run(name, func(t *testing.T) {
			h.t = t
			h.params.Text = ""
			press.press()
			h.stepAndExpect("")
			press.release()
			h.stepAndExpect("", "click", "start")
			h.Type(fieldID, "a")
			press.press()
			h.stepAndExpect("a", "edit", "submit", "end")
			press.release()
			h.stepAndExpect("a")
		})
	}
	// Cancel ends it too.
	h.Gamepads().PressButton(slot, input.KeyGamepadSouth)
	h.Gamepads().ReleaseButton(slot, input.KeyGamepadSouth)
	h.Gamepads().PressButton(slot, input.KeyGamepadEast)
	h.stepAndExpect("a", "click", "start", "end")
}

// The player walks by W as the field is pressed.
func TestAKeyHeldAsEditingStartsTypesNothingUntilItIsReleased(t *testing.T) {
	h := newFieldHarness(t, nil, ui.TextParams{}, nil)
	h.KeyboardMouse().PressKey(h.window, input.KeyW)
	h.Type(fieldID, "w")
	h.stepAndExpect("", "start", "click", "in")
	h.KeyboardMouse().PressKey(h.window, input.KeyW)
	h.Type(fieldID, "w")
	h.stepAndExpect("")
	h.KeyboardMouse().ReleaseKey(h.window, input.KeyW)
	h.KeyboardMouse().PressKey(h.window, input.KeyW)
	h.Type(fieldID, "w")
	h.stepAndExpect("w", "edit")
}

// A system tells of a key still held as the window gets the focus back by its repeats.
func TestAFieldGoesOnBeingEditedAsItsWindowLosesTheFocusWhichLetsGoOfTheKeysHeld(t *testing.T) {
	h := newFieldHarness(t, nil, ui.TextParams{}, nil)
	h.KeyboardMouse().PressKey(h.window, input.KeyW)
	h.Type(fieldID, "w")
	h.stepAndExpect("", "start", "click", "in")
	h.SetFocused(h.window, false)
	h.stepAndExpect("")
	h.SetFocused(h.window, true)
	h.KeyboardMouse().PressKey(h.window, input.KeyW)
	h.Type(fieldID, "w")
	h.stepAndExpect("w", "edit")
}

func TestThePointerOverAFieldShowsTheTextShapeAndAClickOnItsBackgroundIsOnIt(t *testing.T) {
	h := newFieldHarness(t, nil, ui.TextParams{}, func(field element) element {
		return field.Padding(20).Visual(ui.Color(ui.ColorParams{}))
	})
	h.KeyboardMouse().MovePointer(h.window, platform.Point{X: 102, Y: 52})
	expectCursorShape(t, h.Harness, h.window, "over the field", platform.CursorShapeText)
	h.tap(input.KeyMouseLeft)
	h.stepAndExpect("", "start", "click", "in")
	h.KeyboardMouse().MovePointer(h.window, platform.Point{X: 90, Y: 52})
	expectCursorShape(t, h.Harness, h.window, "beside it", platform.CursorShapeDefault)
}

// The harness's updates are 60 a second.
func TestTheCaretBlinksByConfig(t *testing.T) {
	for _, test := range []struct {
		name      string
		config    *ui.Config
		blinkStep int
	}{
		{"by default", nil, 32},
		{"as set", &ui.Config{CaretBlinkTime: 100 * time.Millisecond}, 6},
		{"steady", &ui.Config{SteadyCaret: true}, 1000},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := newFieldHarness(t, test.config, ui.TextParams{}, nil)
			h.Click(fieldID)
			h.Step()
			for step := 1; step < 50; step++ {
				h.Step()
				// The update its time is up in may be one either way.
				if isEdge := step%test.blinkStep == 0 || (step+1)%test.blinkStep == 0; isEdge && step > 1 {
					continue
				}
				if isShown := len(h.findCarets()) == 1; isShown != (step/test.blinkStep%2 == 0) {
					t.Fatalf("%d updates after the press the caret shows: %v", step, isShown)
				}
			}
		})
	}
}

func TestAConfigOfTextFieldsThatCannotBePanics(t *testing.T) {
	expectConfigPanics(t, map[string]ui.Config{
		"a blink below zero":  {CaretBlinkTime: -1},
		"a scroll below zero": {TextDragScrollTime: -1},
	})
}

// What is not drawn is edited all the same.
func TestAFieldOfASizeBelowZeroDrawsNothingAndIsEdited(t *testing.T) {
	h := newFieldHarness(t, nil, ui.TextParams{Text: "ab", Size: -1}, func(field element) element { return field.Height(20) })
	h.Click(fieldID)
	h.Step()
	h.tap(input.KeyBackspace)
	h.Type(fieldID, "c")
	h.stepAndExpect("ac", "edit", "edit")
	expectTexts(t, h.Harness, 0)
	for _, caret := range h.findCarets() {
		if caret.Rect.Height != 0 {
			t.Errorf("drew a caret at %v", caret.Rect)
		}
	}
}

// The harness's inspection says how a field is edited, as the plugin's frame has it.
func TestAFieldEditedIsInspected(t *testing.T) {
	h := newFieldHarness(t, nil, ui.TextParams{Text: "ab"}, nil)
	h.Click(fieldID)
	h.Step()
	inspections := h.Inspections()
	text := fmt.Sprint(inspections[len(inspections)-1].Trees)
	for _, want := range []string{"TextField(ui.textFieldVisual, ui.TextParams)", "edited, the caret before byte 2, at ("} {
		if !strings.Contains(text, want) {
			t.Errorf("the trees are inspected as\n%s\nwant %q in it", text, want)
		}
	}
}
