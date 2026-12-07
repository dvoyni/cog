package ui_test

import (
	"math"
	"slices"
	"sync"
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
	// bind, unless it is nil, is called with the bindings as the next update reacts, and
	// mapFurther with the keyboard gamepad as every update does, after the keys it maps alike.
	bind       func(keys ui.WriteFocusKeys)
	mapFurther func(keyboard input.WriteKeyboardGamepad)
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
	p := &keyboardPlayer{fieldHarness: &fieldHarness{t: t, Harness: uitest.NewHarness[gameID](t)}, bind: bind}
	plugins = append(plugins, makeReadingPlugin(p.react), makeFocusKeysPlugin(&p.bind), p.makePlugin())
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
			if p.mapFurther != nil {
				p.mapFurther(keyboard)
			}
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

// startEditing has the player click the field.
func (p *keyboardPlayer) startEditing() {
	p.t.Helper()
	p.Click(fieldID)
	p.Step()
	if _, isEditing := p.Editing(p.window); !isEditing {
		p.t.Error("the field clicked is not edited")
	}
}

// modifierKeys are the keyboard's modifier keys.
var modifierKeys = []input.Key{
	input.KeyLeftShift, input.KeyRightShift, input.KeyLeftControl, input.KeyRightControl,
	input.KeyLeftAlt, input.KeyRightAlt, input.KeyLeftSuper, input.KeyRightSuper,
}

// startEditingAndExpectNoModifierKeyToEndIt has the player click the field, tap each modifier
// key and type a capital Q, Shift held, and fails the test unless the field is edited still.
func (p *keyboardPlayer) startEditingAndExpectNoModifierKeyToEndIt() {
	p.t.Helper()
	p.startEditing()
	for _, key := range modifierKeys {
		p.tap(key)
		p.stepAndExpectPressed(key.String(), nil)
	}
	p.tapWith(input.KeyQ, input.KeyLeftShift)
	p.KeyboardMouse().Type(p.window, "Q")
	p.stepAndExpectPressed("a capital typed", []string{"edit"})
	if p.params.Text != "Q" {
		p.t.Errorf("the text is %q, want Q", p.params.Text)
	}
}

// recordingKeyboard is the on-screen keyboard it replaces, the harness's headless one, which
// also writes down each Show and Hide it is called with.
type recordingKeyboard struct {
	// OnScreenKeyboardSocket is the keyboard replaced, set as the kernel spawns.
	platform.OnScreenKeyboardSocket
	// mutex guards calls, "show" or "hide" for each call, in their order.
	mutex sync.Mutex
	calls []string
}

// Show writes the call down and shows the headless keyboard.
func (k *recordingKeyboard) Show(window platform.Window, field platform.Rect) bool {
	k.mutex.Lock()
	k.calls = append(k.calls, "show")
	k.mutex.Unlock()
	return k.OnScreenKeyboardSocket.Show(window, field)
}

// Hide writes the call down and hides the headless keyboard.
func (k *recordingKeyboard) Hide(window platform.Window) {
	k.mutex.Lock()
	k.calls = append(k.calls, "hide")
	k.mutex.Unlock()
	k.OnScreenKeyboardSocket.Hide(window)
}

// takeCalls answers the calls written down since it last answered.
func (k *recordingKeyboard) takeCalls() []string {
	k.mutex.Lock()
	defer k.mutex.Unlock()
	calls := k.calls
	k.calls = nil
	return calls
}

// makeKeyboardPlugin answers a plugin that binds a recording keyboard as platform's on-screen
// keyboard, over the headless one it replaces, and the keyboard.
func makeKeyboardPlugin() (kernel.Plugin, *recordingKeyboard) {
	keyboard := &recordingKeyboard{}
	return testPlugin{name: "on-screen keyboard", init: func(configurator *kernel.Configurator) {
		configurator.BindSocket(func(replaced platform.OnScreenKeyboardSocket, _, _ bool) platform.OnScreenKeyboardSocket {
			keyboard.OnScreenKeyboardSocket = replaced
			return keyboard
		})
	}}, keyboard
}

// expectKeyboardCalls fails the test unless the keyboard was called with want since the last
// check.
func expectKeyboardCalls(t *testing.T, doing string, keyboard *recordingKeyboard, want ...string) {
	t.Helper()
	if calls := keyboard.takeCalls(); !slices.Equal(calls, want) {
		t.Errorf("%s: the on-screen keyboard was called with %q, want %q", doing, calls, want)
	}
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
	// The shoulder button is bound to nothing.
	p.startEditing()
	p.tap(input.KeyTab)
	p.stepAndExpectPressed("tab", nil)
}

// The shoulder buttons move focus, and what edits or prints is mapped to them too.
func TestAKeyPressesOnTheKeyboardGamepadWhatEndsEditingUnlessItPrintsOrEdits(t *testing.T) {
	p := newKeyboardPlayer(t, func(keys ui.WriteFocusKeys) {
		keys.SetKeys(ui.NavigationNext, input.KeyGamepadRightShoulder)
		keys.SetKeys(ui.NavigationPrevious, input.KeyGamepadLeftShoulder)
	})
	p.mapFurther = func(keyboard input.WriteKeyboardGamepad) {
		keyboard.MapButton(input.KeyBackspace, input.KeyGamepadLeftShoulder)
		keyboard.MapButton(input.KeyQ, input.KeyGamepadLeftShoulder)
		keyboard.MapButton(input.KeyLeft, input.KeyGamepadLeftShoulder)
		keyboard.MapButton(input.KeyNumpadEnter, input.KeyGamepadLeftShoulder)
	}
	p.startEditing()
	p.tap(input.KeyQ)
	p.KeyboardMouse().Type(p.window, "q")
	p.stepAndExpectPressed("a letter mapped to previous", []string{"edit"})
	p.tap(input.KeyBackspace)
	p.stepAndExpectPressed("backspace mapped to previous", []string{"edit"})
	p.tap(input.KeyLeft)
	p.stepAndExpectPressed("left mapped to previous", nil)
	if p.params.Text != "" {
		t.Errorf("the text is %q, want what was typed deleted", p.params.Text)
	}
	p.tap(input.KeyTab)
	p.stepAndExpectPressed("tab mapped to next", []string{"end", "out", "in"}, input.KeyGamepadRightShoulder)

	p.startEditing()
	p.tap(input.KeyF1)
	p.stepAndExpectPressed("F1 mapped to previous", []string{"end", "out", "in"}, input.KeyGamepadLeftShoulder)
	p.startEditing()
	p.tap(input.KeyNumpadEnter)
	p.stepAndExpectPressed("enter mapped to previous", []string{"submit", "end", "out", "in"})
}

func TestWhatEndsEditingFollowsTheBindings(t *testing.T) {
	p := newKeyboardPlayer(t, nil)
	p.startEditing()
	p.bind = func(keys ui.WriteFocusKeys) {
		keys.SetKeys(ui.NavigationNext, input.KeyTab, input.KeyGamepadWest)
		keys.SetKeys(ui.NavigationDismiss, input.KeyGamepadLeftShoulder)
		keys.SetKeys(ui.NavigationPress, input.KeyGamepadNorth)
	}
	p.mapFurther = func(keyboard input.WriteKeyboardGamepad) {
		keyboard.MapButton(input.KeyF2, input.KeyGamepadWest)
		keyboard.MapButton(input.KeyF3, input.KeyGamepadNorth)
	}
	p.Step()
	p.tap(input.KeyF3)
	p.stepAndExpectPressed("a key mapped to press", nil)
	// It is cancel no more, though Escape ends editing as a system key does.
	p.tap(input.KeyEscape)
	p.stepAndExpectPressed("escape", []string{"end", "out"})
	p.startEditing()
	p.tap(input.KeyF1)
	p.stepAndExpectPressed("a key mapped to cancel", []string{"end", "out"}, input.KeyGamepadLeftShoulder)
	p.focused = 2
	p.Step()
	p.startEditing()
	p.tap(input.KeyF2)
	p.stepAndExpectPressed("a key mapped to next", []string{"end", "out", "in"}, input.KeyGamepadWest)
}

// The keyboard gamepad's cancel is bound, but for where another gamepad drives the interface.
func TestWhatEndsEditingIsOfTheGamepadThatDrivesTheInterface(t *testing.T) {
	connected := map[input.GamepadType]input.Gamepad{}
	p := newKeyboardPlayer(t, nil, testPlugin{name: "gamepads", init: func(configurator *kernel.Configurator) {
		configurator.Subscribe(func(_ *kernel.Kernel, _ *kernel.Executor, in kernel.JobHandle, event input.GamepadConnectedEvent) (input.GamepadConnectedEvent, kernel.JobHandle) {
			connected[event.Type] = event.Gamepad
			return event, in
		})
	}})
	p.Gamepads().Connect(input.GamepadTypeXbox, "gamepad")
	p.mapFurther = func(keyboard input.WriteKeyboardGamepad) { keyboard.MapButton(input.KeyF2, input.KeyGamepadEast) }
	p.Step()
	p.startEditing()
	p.bind = func(keys ui.WriteFocusKeys) { keys.SetGamepad(connected[input.GamepadTypeXbox]) }
	p.Step()
	p.tap(input.KeyF2)
	p.stepAndExpectPressed("another gamepad's", nil)
	p.bind = func(keys ui.WriteFocusKeys) { keys.SetGamepad(connected[input.GamepadTypeKeyboard]) }
	p.Step()
	p.tap(input.KeyF2)
	p.stepAndExpectPressed("the keyboard gamepad's", []string{"end", "out"}, input.KeyGamepadEast, input.KeyGamepadCancel)
}

// Those that do not end it are bound to other actions, or print or edit.
func TestAKeyBoundStraightEndsEditingUnlessItPrintsOrEdits(t *testing.T) {
	p := newKeyboardPlayer(t, func(keys ui.WriteFocusKeys) {
		keys.SetKeys(ui.NavigationNext, input.KeyA, input.KeyBackspace, input.KeyUp, input.KeyPageUp, input.KeyF2, input.KeyTab)
		keys.SetKeys(ui.NavigationPress, input.KeySpace, input.KeyF3)
		keys.SetKeys(ui.NavigationDismiss, input.KeyQ, input.KeyNumpad1, input.KeyEscape, input.KeyInsert)
		keys.SetKeys(ui.NavigationPageDown, input.KeyPageDown, input.KeyF4)
	})
	p.startEditing()
	for _, key := range []input.Key{
		input.KeyA, input.KeyBackspace, input.KeyUp, input.KeySpace, input.KeyF3, input.KeyF4, input.KeyQ, input.KeyNumpad1, input.KeyPageDown, input.KeyPageUp,
	} {
		p.tap(key)
		p.stepAndExpectPressed(key.String(), nil)
	}
	for _, key := range []input.Key{input.KeyEscape, input.KeyInsert} {
		p.tap(key)
		p.stepAndExpectPressed(key.String(), []string{"end", "out"})
		p.startEditing()
	}
	p.tap(input.KeyF2)
	p.stepAndExpectPressed("F2", []string{"end", "out", "in"})
	p.tap(input.KeyA)
	p.stepAndExpectPressed("A, once editing has ended", []string{"out", "in"})
	p.startEditing()
	p.tap(input.KeyTab)
	p.stepAndExpectPressed("tab", []string{"end", "out", "in"})
}

// A Shift bound to next would end the editing as a capital is typed.
func TestNoModifierKeyBoundStraightEndsEditing(t *testing.T) {
	p := newKeyboardPlayer(t, func(keys ui.WriteFocusKeys) {
		keys.SetKeys(ui.NavigationNext, modifierKeys[:4]...)
		keys.SetKeys(ui.NavigationDismiss, modifierKeys[4:]...)
	})
	p.startEditingAndExpectNoModifierKeyToEndIt()
	p.tap(input.KeyEscape)
	p.stepAndExpectPressed("escape", []string{"end", "out"})
	p.focused = 2
	p.Step()
	p.stepAndExpectPressed("the button focused", []string{"in"})
	p.tap(input.KeyLeftShift)
	p.stepAndExpectPressed("shift, once editing has ended", []string{"out", "in"}, input.KeyGamepadNorth)
}

// The shoulder button moves focus, and every modifier key is mapped to it.
func TestNoModifierKeyPressesOnTheKeyboardGamepadWhatEndsEditing(t *testing.T) {
	p := newKeyboardPlayer(t, func(keys ui.WriteFocusKeys) {
		keys.SetKeys(ui.NavigationNext, input.KeyGamepadRightShoulder)
	})
	p.mapFurther = func(keyboard input.WriteKeyboardGamepad) {
		for _, key := range modifierKeys {
			keyboard.MapButton(key, input.KeyGamepadRightShoulder)
		}
	}
	p.startEditingAndExpectNoModifierKeyToEndIt()
	p.tap(input.KeyTab)
	p.stepAndExpectPressed("tab", []string{"end", "out", "in"}, input.KeyGamepadRightShoulder)
	p.tap(input.KeyLeftShift)
	p.stepAndExpectPressed("shift, once editing has ended", []string{"out", "in"}, input.KeyGamepadRightShoulder)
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

// The field lies at (100, 50), 100 wide, and the window's points are the screen's units.
func TestInputIsToldWhereTheFieldEditedLiesAndWhereItsCaretIs(t *testing.T) {
	p := newKeyboardPlayer(t, nil)
	source := p.KeyboardMouse()
	p.startEditing()
	field, _ := p.Rect(fieldID)
	carets := p.findCarets()
	if len(carets) != 1 {
		t.Fatalf("%d carets are drawn, want 1", len(carets))
	}
	// The next update's input passes it on.
	p.Step()
	area, cursor := source.EditedArea(p.window)
	if !source.IsEdited(p.window) || area != platform.Rect(field) || cursor != int(math.Round(float64(carets[0].Rect.X-field.X))) {
		t.Errorf("the source was told the field edited lies at %v with its cursor at %d (edited: %v), want at %v with it at %v", area, cursor, source.IsEdited(p.window), field, carets[0].Rect.X-field.X)
	}
	p.KeyboardMouse().Type(p.window, "QQQ")
	p.Step()
	p.Step()
	if typedArea, typedCursor := source.EditedArea(p.window); typedArea != area || typedCursor <= cursor {
		t.Errorf("after typing the source was told the field lies at %v with its cursor at %d, want at %v with it past %d", typedArea, typedCursor, area, cursor)
	}
	p.Click(2)
	p.Step()
	p.Step()
	if source.IsEdited(p.window) {
		t.Error("the source is told a field is edited once editing has ended")
	}
}

func TestTheOnScreenKeyboardShowsBesideTheCaretWhileAFieldIsEdited(t *testing.T) {
	plugin, keyboard := makeKeyboardPlugin()
	p := newKeyboardPlayer(t, nil, plugin)
	expectKeyboardCalls(t, "nothing edited", keyboard)
	p.startEditing()
	expectKeyboardCalls(t, "editing started", keyboard, "show")
	carets := p.findCarets()
	field, isShown := p.OnScreenKeyboard().ShownField(p.window)
	if len(carets) != 1 || !isShown || field != platform.Rect(carets[0].Rect) {
		t.Errorf("the keyboard is shown beside %v (shown: %v), want beside the caret drawn, of %+v", field, isShown, carets)
	}
	p.KeyboardMouse().Type(p.window, "Q")
	p.Step()
	p.Step()
	expectKeyboardCalls(t, "typing", keyboard)
	p.Click(2)
	p.Step()
	expectKeyboardCalls(t, "editing ended", keyboard, "hide")
	if _, isShown := p.OnScreenKeyboard().ShownField(p.window); isShown {
		t.Error("the keyboard is shown once editing has ended")
	}
	p.Step()
	expectKeyboardCalls(t, "after it", keyboard)
}

// The second field lies under the first.
func TestTheOnScreenKeyboardStaysShownAsTheEditMovesToAnotherFieldOfTheWindow(t *testing.T) {
	plugin, keyboard := makeKeyboardPlugin()
	h, window := newWindowHarness(t, plugin)
	h.Declare(func(tree tree) {
		tree.Add(0, tree.Vertical(tree.TextField(1, ui.TextParams{}).Width(100), tree.TextField(3, ui.TextParams{}).Width(100)))
	})
	h.Step()
	h.Click(1)
	h.Step()
	expectKeyboardCalls(t, "the first field edited", keyboard, "show")
	h.Click(3)
	h.Step()
	if id, _ := h.Editing(window); id != 3 {
		t.Fatalf("%d is edited, want the second field", id)
	}
	expectKeyboardCalls(t, "the second field edited", keyboard)
	h.KeyboardMouse().PressKey(window, input.KeyEscape)
	h.KeyboardMouse().ReleaseKey(window, input.KeyEscape)
	h.Step()
	expectKeyboardCalls(t, "editing ended", keyboard, "hide")
}
