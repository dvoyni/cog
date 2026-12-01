package ui_test

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

// keyboardPlayer is a player whose keyboard plays as a gamepad, in front of a button of ID 2 and
// a fieldHarness's field.
type keyboardPlayer struct {
	*fieldHarness
	// pressed are the gamepad buttons pressed in the last update, and stick where the left stick
	// is.
	pressed []input.Key
	stick   m.Vec2
	// windows are those opened, and editedWindows those of them in which a field is edited, as
	// input was told by the update before the last.
	windows       []platform.Window
	editedWindows []platform.Window
	// edit, unless it is nil, is called with input's resource of the fields edited as the next
	// update reacts.
	edit func(editedTextFields input.WriteEditedTextFields)
	// focused, unless it is zero, is asked to be focused as the next update declares, and
	// isFieldGone has the field declared no more.
	focused     gameID
	isFieldGone bool
}

// newKeyboardPlayer answers a player with the main window open and laid out, whose bindings bind
// wrote, unless it is nil.
func newKeyboardPlayer(t *testing.T, bind func(keys ui.WriteFocusKeys), plugins ...kernel.Plugin) *keyboardPlayer {
	t.Helper()
	p := &keyboardPlayer{fieldHarness: &fieldHarness{t: t, Harness: uitest.NewHarness[gameID](t)}}
	plugins = append(plugins, makeReadingPlugin(p.react), makeFocusKeysPlugin(&bind), p.makePlugin())
	p.Spawn(nil, nil, &ui.Config{AlwaysShowFocus: true}, plugins...)
	p.window = p.OpenWindow(windowSize)
	p.windows = append(p.windows, p.window)
	p.Harness.Declare(func(tree tree) {
		tree.Add(0, tree.Button(2).Width(20).Height(20))
		if !p.isFieldGone {
			tree.Add(0, tree.TextField(fieldID, p.params).Left(100).Top(50).Width(100))
		}
		if p.focused != 0 {
			tree.Focus(p.focused)
			p.focused = 0
		}
	})
	// The keys are mapped in the second.
	p.Step()
	p.Step()
	return p
}

// makePlugin answers a plugin that maps keys to the keyboard gamepad, calls edit, and keeps what
// is pressed on the gamepad and where fields are edited.
func (p *keyboardPlayer) makePlugin() kernel.Plugin {
	return testPlugin{name: "keyboard player", init: func(configurator *kernel.Configurator) {
		joinReacting(configurator, configurator.RegisterTask2(func(_ *kernel.Kernel, _ kernel.NoArg, keyboardGamepad kernel.Write[input.KeyboardGamepad], stateHandle kernel.Read[*input.State]) kernel.NoResult {
			keyboard := input.ElevateKeyboardGamepad(keyboardGamepad)
			keyboard.MapButton(input.KeyEnter, input.KeyGamepadSouth)
			keyboard.MapButton(input.KeyEscape, input.KeyGamepadEast)
			keyboard.MapButton(input.KeyTab, input.KeyGamepadRightShoulder)
			keyboard.MapButton(input.KeySpace, input.KeyGamepadWest)
			keyboard.MapButton(input.KeyLeftShift, input.KeyGamepadNorth)
			keyboard.MapButton(input.KeyF1, input.KeyGamepadLeftShoulder)
			keyboard.MapButton(input.KeyLeft, input.KeyGamepadDpadLeft)
			keyboard.MapButton(input.KeyMouseRight, input.KeyGamepadLeftTrigger)
			keyboard.MapStick(input.KeyW, input.LeftStickUp)
			state := stateHandle.Get()
			p.pressed = nil
			for key := input.KeyGamepadSouth; key.IsGamepadButton(); key++ {
				if state.GamepadJustPressed(input.Gamepad{}, key) {
					p.pressed = append(p.pressed, key)
				}
			}
			p.stick.X = state.GamepadAxis(input.Gamepad{}, input.GamepadAxisLeftX)
			p.stick.Y = state.GamepadAxis(input.Gamepad{}, input.GamepadAxisLeftY)
			return kernel.NoResult{}
		}), kernel.NoArg{})
		joinReacting(configurator, configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, editedTextFields kernel.Write[input.EditedTextFields]) kernel.NoResult {
			p.editedWindows = nil
			for _, window := range p.windows {
				if editedTextFields.Get().IsEdited(window) {
					p.editedWindows = append(p.editedWindows, window)
				}
			}
			if p.edit != nil {
				p.edit(input.ElevateEditedTextFields(editedTextFields))
				p.edit = nil
			}
			return kernel.NoResult{}
		}), kernel.NoArg{})
	}}
}

// stepAndExpectPressed steps, and fails the test unless told was told of, and pressed were pressed
// on the keyboard gamepad.
func (p *keyboardPlayer) stepAndExpectPressed(doing string, told []string, pressed ...input.Key) {
	p.t.Helper()
	p.told = nil
	p.Step()
	if !slices.Equal(p.pressed, pressed) || !slices.Equal(p.told, told) {
		p.t.Errorf("%s: %v were pressed on the keyboard gamepad and %q told of, want %v and %q", doing, p.pressed, p.told, pressed, told)
	}
}

// expectEditedWindows steps, and fails the test unless the update before told input of fields
// edited in want alone.
func (p *keyboardPlayer) expectEditedWindows(doing string, want ...platform.Window) {
	p.t.Helper()
	p.Step()
	if !slices.Equal(p.editedWindows, want) {
		p.t.Errorf("%s: input was told of fields edited in %v, want %v", doing, p.editedWindows, want)
	}
}

// startEditing has the player click the field, where nothing has focus.
func (p *keyboardPlayer) startEditing() {
	p.t.Helper()
	p.Click(fieldID)
	p.stepAndExpectPressed("the field clicked", []string{"start", "click", "in"})
}

func TestTypingHoldsTheKeyboardGamepadOff(t *testing.T) {
	p := newKeyboardPlayer(t, nil)
	p.startEditing()
	for _, key := range []input.Key{input.KeySpace, input.KeyLeftShift, input.KeyF1, input.KeyLeft, input.KeyW} {
		p.KeyboardMouse().PressKey(p.window, key)
		p.stepAndExpectPressed(key.String(), nil)
		if p.stick != (m.Vec2{}) {
			t.Errorf("%v: the stick is at %v", key, p.stick)
		}
		p.KeyboardMouse().ReleaseKey(p.window, key)
	}
	p.tap(input.KeyMouseRight)
	p.stepAndExpectPressed("a mouse button on the field", []string{"click"}, input.KeyGamepadLeftTrigger)
	p.Click(2)
	p.stepAndExpectPressed("the button clicked", []string{"end", "out", "click"})

	p.tap(input.KeySpace)
	p.KeyboardMouse().PressKey(p.window, input.KeyW)
	p.stepAndExpectPressed("space, once editing has ended", nil, input.KeyGamepadWest)
	if p.stick.Y == 0 {
		t.Error("W pushes the stick nowhere")
	}
	p.KeyboardMouse().ReleaseKey(p.window, input.KeyW)

	p.startEditing()
	p.tap(input.KeyEscape)
	p.stepAndExpectPressed("escape", []string{"end", "out"}, input.KeyGamepadEast, input.KeyGamepadCancel)
	p.startEditing()
	p.tap(input.KeyTab)
	p.stepAndExpectPressed("tab", nil, input.KeyGamepadRightShoulder)
}

// Enter is OK too, and focus is on the field once it is submitted.
func TestTheEnterThatSubmitsAFieldPressesNothingOnTheKeyboardGamepad(t *testing.T) {
	p := newKeyboardPlayer(t, nil)
	p.focused = fieldID
	p.Step()
	p.KeyboardMouse().PressKey(p.window, input.KeyEnter)
	p.stepAndExpectPressed("enter on the field", []string{"in"}, input.KeyGamepadSouth, input.KeyGamepadOK)
	p.KeyboardMouse().ReleaseKey(p.window, input.KeyEnter)
	p.stepAndExpectPressed("enter released", []string{"click", "start"})

	p.KeyboardMouse().PressKey(p.window, input.KeyEnter)
	p.stepAndExpectPressed("enter in the field", []string{"submit", "end"})
	// Held, it repeats.
	p.KeyboardMouse().PressKey(p.window, input.KeyEnter)
	p.stepAndExpectPressed("enter held", nil)
	p.stepAndExpectPressed("enter held on", nil)
	p.KeyboardMouse().ReleaseKey(p.window, input.KeyEnter)
	p.stepAndExpectPressed("enter released from what it submitted", nil)

	p.tap(input.KeyEnter)
	p.stepAndExpectPressed("enter on the field again", []string{"click", "start"}, input.KeyGamepadSouth, input.KeyGamepadOK)
	// Pressed and released in one update, too.
	p.tap(input.KeyEnter)
	p.stepAndExpectPressed("enter in the field again", []string{"submit", "end"})
	p.stepAndExpectPressed("after it", nil)
}

// The player holds OK through a key, and clicks the field.
func TestWhatIsHeldOnTheKeyboardGamepadIsReleasedAsEditingStartsAndClicksNothing(t *testing.T) {
	p := newKeyboardPlayer(t, nil)
	p.focused = 2
	p.Step()
	p.KeyboardMouse().PressKey(p.window, input.KeyEnter)
	p.KeyboardMouse().PressKey(p.window, input.KeyF1)
	p.KeyboardMouse().PressKey(p.window, input.KeyW)
	p.stepAndExpectPressed("enter on the button", []string{"in"}, input.KeyGamepadSouth, input.KeyGamepadLeftShoulder, input.KeyGamepadOK)
	p.Click(fieldID)
	p.stepAndExpectPressed("the field clicked", []string{"start", "click", "out", "in"})
	if p.stick.Y == 0 {
		t.Error("W pushed the stick nowhere")
	}
	p.stepAndExpectPressed("the update after", nil)
	if p.stick != (m.Vec2{}) {
		t.Errorf("the stick is at %v, with W held", p.stick)
	}
	var kinds []ui.InteractionKind
	for _, told := range slices.Concat(p.Interactions()...) {
		if told.ID == 2 && told.Button == ui.ButtonLeft {
			kinds = append(kinds, told.Kind)
		}
	}
	if want := []ui.InteractionKind{ui.InteractionDown, ui.InteractionCancel}; !slices.Equal(kinds, want) {
		t.Errorf("the button was told of %v, want %v", kinds, want)
	}
	if _, isEditing := p.Editing(p.window); !isEditing {
		t.Error("the field is not edited")
	}
}

func TestInputIsToldInWhichWindowsAFieldIsEdited(t *testing.T) {
	p := newKeyboardPlayer(t, nil)
	p.expectEditedWindows("nothing edited")
	p.startEditing()
	p.expectEditedWindows("edited", p.window)
	// Another window's is whose it is, and this one's the interface's.
	second := p.OpenWindow(windowSize)
	p.windows = append(p.windows, second)
	p.edit = func(editedTextFields input.WriteEditedTextFields) {
		editedTextFields.SetEdited(second, true)
		editedTextFields.SetEdited(p.window, false)
	}
	p.Step()
	p.expectEditedWindows("one edited in the second window by the game", p.window, second)
	p.edit = func(editedTextFields input.WriteEditedTextFields) { editedTextFields.SetEdited(second, false) }
	p.Step()
	p.expectEditedWindows("no more", p.window)

	// It is edited still with the focus in another window, where keys press.
	p.SetFocused(p.window, false)
	p.SetFocused(second, true)
	p.expectEditedWindows("the focus in the second window", p.window)
	p.KeyboardMouse().PressKey(second, input.KeySpace)
	p.KeyboardMouse().ReleaseKey(second, input.KeySpace)
	p.stepAndExpectPressed("space in the second window", nil, input.KeyGamepadWest)
	p.SetFocused(second, false)
	p.SetFocused(p.window, true)
	p.tap(input.KeySpace)
	p.stepAndExpectPressed("space in the field's", nil)

	p.isFieldGone = true
	p.Step()
	p.Step()
	p.expectEditedWindows("the field gone")
}

// Its window goes on for input, as another that the game says it edits a field in.
func TestInputIsToldNothingMoreOfAWindowThatClosed(t *testing.T) {
	var window platform.Window
	isClosing := false
	p := newKeyboardPlayer(t, nil, makeClosingPlugin(&window, &isClosing))
	window = p.window
	// The kernel ends with its last window.
	p.windows = append(p.windows, p.OpenWindow(windowSize))
	p.startEditing()
	p.expectEditedWindows("edited", p.window)
	isClosing = true
	p.Step()
	isClosing = false
	p.Step()
	p.expectEditedWindows("the window closed")
}

// Backspace and Space edit and type, and Shift and F1 neither.
func TestAKeyBoundStraightToAnActionIsIgnoredWhileEditingUnlessItIsEscapeOrTab(t *testing.T) {
	p := newKeyboardPlayer(t, func(keys ui.WriteFocusKeys) {
		keys.SetKeys(ui.NavigationNext, input.KeyA, input.KeyBackspace, input.KeyLeftShift, input.KeyF1, input.KeyTab)
		keys.SetKeys(ui.NavigationPress, input.KeySpace)
		keys.SetKeys(ui.NavigationDismiss, input.KeyQ, input.KeyEscape)
	})
	p.startEditing()
	for _, key := range []input.Key{input.KeyA, input.KeyBackspace, input.KeyLeftShift, input.KeyF1, input.KeySpace, input.KeyQ} {
		p.tap(key)
		p.stepAndExpectPressed(key.String(), nil)
	}
	p.tap(input.KeyEscape)
	p.stepAndExpectPressed("escape", []string{"end", "out"}, input.KeyGamepadEast, input.KeyGamepadCancel)
	p.focused = 2
	p.Step()
	p.tap(input.KeyA)
	p.stepAndExpectPressed("A, once editing has ended", []string{"in", "out", "in"})

	p.Click(fieldID)
	p.stepAndExpectPressed("the field clicked", []string{"start", "click"})
	p.tap(input.KeyTab)
	p.stepAndExpectPressed("tab", []string{"end", "out", "in"}, input.KeyGamepadRightShoulder)
}
