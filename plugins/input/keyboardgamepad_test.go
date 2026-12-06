package input_test

import (
	"maps"
	"slices"
	"strings"
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// mapKeys runs edit on the keyboard gamepad's map under its write lock, and
// pumps.
func (h *harness) mapKeys(edit func(keyboardGamepad input.WriteKeyboardGamepad)) {
	h.t.Helper()
	h.pumpAfterKeyboardGamepad(func(keyboardGamepad input.WriteKeyboardGamepad, _ input.WriteEditedTextFields) { edit(keyboardGamepad) })
}

// connectKeyboard maps keys with edit, checks that this connects the keyboard
// gamepad, and answers it.
func (h *harness) connectKeyboard(edit func(keyboardGamepad input.WriteKeyboardGamepad)) input.Gamepad {
	h.t.Helper()
	h.mapKeys(edit)
	var gamepad input.Gamepad
	for connected := range h.state.Gamepads() {
		if h.state.GamepadType(connected) == input.GamepadTypeKeyboard {
			gamepad = connected
		}
	}
	h.expectPublished("mapping the keys", input.GamepadConnectedEvent{Gamepad: gamepad, Type: input.GamepadTypeKeyboard})
	return gamepad
}

// setEdited sets whether a text field is being edited in window, and pumps.
func (h *harness) setEdited(window platform.Window, edited bool) {
	h.t.Helper()
	h.editTextFields(func(editedTextFields input.WriteEditedTextFields) { editedTextFields.SetEdited(window, edited) })
}

// editTextFields has the game edit the text fields edited, and pumps.
func (h *harness) editTextFields(edit func(editedTextFields input.WriteEditedTextFields)) {
	h.t.Helper()
	h.pumpAfterKeyboardGamepad(func(_ input.WriteKeyboardGamepad, editedTextFields input.WriteEditedTextFields) {
		edit(editedTextFields)
	})
}

// changeKeys reports window's keys pressed, or released, and pumps.
func (h *harness) changeKeys(window platform.Window, pressed bool, keys ...input.Key) {
	h.t.Helper()
	for _, key := range keys {
		h.fake.report(keyChange(window, key, pressed, 0))
	}
	h.pump()
}

func TestOKAndCancelAreHeldWithTheButtonThatMeansThem(t *testing.T) {
	for gamepadType, want := range map[input.GamepadType][2]input.Key{
		input.GamepadTypeUnknown:     {input.KeyGamepadSouth, input.KeyGamepadEast},
		input.GamepadTypeXbox:        {input.KeyGamepadSouth, input.KeyGamepadEast},
		input.GamepadTypePlayStation: {input.KeyGamepadSouth, input.KeyGamepadEast},
		input.GamepadTypeSwitch:      {input.KeyGamepadEast, input.KeyGamepadSouth},
		input.GamepadTypeSteamDeck:   {input.KeyGamepadSouth, input.KeyGamepadEast},
	} {
		for index, meant := range []input.Key{input.KeyGamepadOK, input.KeyGamepadCancel} {
			h := spawn(t, newFake())
			window := h.openFocused()
			gamepad := h.connect(0, gamepadType, "")

			h.fake.gamepads.report(makeButtonChange(0, want[index], true))
			h.pump()
			h.expectPublished("the press",
				input.KeyEvent{Window: window, Gamepad: gamepad, Key: want[index], Pressed: true},
				input.KeyEvent{Window: window, Gamepad: gamepad, Key: meant, Pressed: true},
			)
			h.expectButton(gamepad, meant, true, true, false)
			h.expectHeld(map[input.Key]bool{meant: true, want[index]: true})
			h.expectEdges("the press", map[input.Key][2]bool{meant: {true, false}})

			h.fake.gamepads.report(makeButtonChange(0, want[index], false), makeButtonChange(0, input.KeyGamepadWest, true))
			h.pump()
			h.expectPublished("the release",
				input.KeyEvent{Window: window, Gamepad: gamepad, Key: want[index]},
				input.KeyEvent{Window: window, Gamepad: gamepad, Key: meant},
				input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadWest, Pressed: true},
			)
			h.expectButton(gamepad, meant, false, false, true)
		}
	}
}

func TestOKIsReleasedWithTheButtonThatMeansItOnceAndForAll(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	gamepad := h.connect(0, input.GamepadTypeXbox, "")
	h.fake.gamepads.report(makeButtonChange(0, input.KeyGamepadSouth, true), makeButtonChange(0, input.KeyGamepadWest, true))
	h.pump()
	h.takePublished()

	h.fake.gamepads.report(makeDisconnection(0))
	h.pump()
	h.expectPublished("the disconnection",
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadSouth, MadeUp: true},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadOK, MadeUp: true},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadWest, MadeUp: true},
		input.GamepadDisconnectedEvent{Gamepad: gamepad},
	)
}

func TestTheKeyboardGamepadIsConnectedWhileItsMapHoldsAnything(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	device := h.connect(0, input.GamepadTypeXbox, "Xbox Controller")
	h.expectGamepads(device)

	first := h.connectKeyboard(func(keyboardGamepad input.WriteKeyboardGamepad) {
		keyboardGamepad.MapStick(input.KeyW, input.LeftStickUp)
	})
	h.expectGamepads(device, first)
	if got := h.state.GamepadName(first); got != "Keyboard" {
		t.Errorf("the keyboard gamepad is named %q", got)
	}

	h.changeKeys(window, true, input.KeyW)
	h.takePublished()
	h.fake.gamepads.report(makeDisconnection(0), makeButtonChange(0, input.KeyGamepadSouth, true))
	h.pump()
	h.expectPublished("the device disconnecting", input.GamepadDisconnectedEvent{Gamepad: device})
	h.expectGamepads(first)
	h.expectAxis(first, input.GamepadAxisLeftY, -1)
	h.fake.gamepads.report(makeConnection(0, input.GamepadTypeXbox))
	h.pump()
	h.takePublished()

	h.mapKeys(func(keyboardGamepad input.WriteKeyboardGamepad) {
		keyboardGamepad.MapButton(input.KeySpace, input.KeyGamepadSouth)
		keyboardGamepad.Unmap(input.KeyW)
	})
	h.expectPublished("another map")
	h.expectAxis(first, input.GamepadAxisLeftY, 0)
	h.changeKeys(window, true, input.KeySpace)
	h.takePublished()

	h.mapKeys(func(keyboardGamepad input.WriteKeyboardGamepad) { keyboardGamepad.Clear() })
	h.expectPublished("the map cleared",
		input.KeyEvent{Window: window, Gamepad: first, Key: input.KeyGamepadSouth, MadeUp: true},
		input.KeyEvent{Window: window, Gamepad: first, Key: input.KeyGamepadOK, MadeUp: true},
		input.GamepadDisconnectedEvent{Gamepad: first},
	)
	if h.state.IsGamepadConnected(first) {
		t.Error("the keyboard gamepad is still connected")
	}
	h.changeKeys(window, false, input.KeySpace, input.KeyW)
	h.takePublished()

	second := h.connectKeyboard(func(keyboardGamepad input.WriteKeyboardGamepad) {
		keyboardGamepad.MapButton(input.KeySpace, input.KeyGamepadSouth)
	})
	if second == first {
		t.Error("the keyboard gamepad connected again has the same handle")
	}
}

func TestAMappedKeyPressesItsButtonInTheSameRunAfterItsOwnEvent(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	gamepad := h.connectKeyboard(func(keyboardGamepad input.WriteKeyboardGamepad) {
		keyboardGamepad.MapButton(input.KeySpace, input.KeyGamepadSouth)
		keyboardGamepad.MapButton(input.KeyMouseRight, input.KeyGamepadEast)
	})

	mousePress := keyChange(window, input.KeyMouseRight, true, input.ModifierShift)
	mousePress.Position = platform.Point{X: 4, Y: 5}
	h.fake.report(
		keyChange(window, input.KeySpace, true, input.ModifierShift),
		keyChange(window, input.KeySpace, true, input.ModifierShift),
		keyChange(window, input.KeyA, true, input.ModifierShift),
		mousePress,
	)
	h.pump()
	h.expectPublished("the presses",
		input.KeyEvent{Window: window, Key: input.KeySpace, Pressed: true, Modifiers: input.ModifierShift},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadSouth, Pressed: true},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadOK, Pressed: true},
		input.KeyEvent{Window: window, Key: input.KeySpace, Pressed: true, Repeat: true, Modifiers: input.ModifierShift},
		input.KeyEvent{Window: window, Key: input.KeyA, Pressed: true, Modifiers: input.ModifierShift},
		input.KeyEvent{Window: window, Key: input.KeyMouseRight, Pressed: true, Modifiers: input.ModifierShift, Position: platform.Point{X: 4, Y: 5}},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadEast, Pressed: true},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadCancel, Pressed: true},
	)
	h.expectButton(gamepad, input.KeyGamepadSouth, true, true, false)
	h.expectButton(input.Gamepad{}, input.KeyGamepadOK, true, true, false)
	h.expectHeld(map[input.Key]bool{input.KeySpace: true, input.KeyGamepadSouth: true})

	h.changeKeys(window, false, input.KeySpace)
	h.expectPublished("the release",
		input.KeyEvent{Window: window, Key: input.KeySpace},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadSouth},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadOK},
	)
	h.expectButton(gamepad, input.KeyGamepadSouth, false, false, true)
}

func TestLosingTheFocusReleasesAKeyAndThenItsButton(t *testing.T) {
	h := spawn(t, newFake())
	second := h.open()
	window := h.openFocused()
	gamepad := h.connectKeyboard(func(keyboardGamepad input.WriteKeyboardGamepad) {
		keyboardGamepad.MapButton(input.KeySpace, input.KeyGamepadWest)
		keyboardGamepad.MapStick(input.KeyW, input.LeftStickUp)
	})

	for _, test := range []struct {
		name  string
		event []any
		lose  func()
	}{
		{"the focus moving", []any{platform.FocusEvent{Window: window}, platform.FocusEvent{Window: second, Focused: true}}, func() {
			h.fake.reportFocus(window, false)
			h.fake.reportFocus(second, true)
		}},
		{"no window having the focus", []any{platform.FocusEvent{Window: window}}, func() { h.fake.reportFocus(window, false) }},
		{"the window going away", []any{platform.WindowClosedEvent{Window: window}}, func() {
			h.edit = func(manager *platform.WindowManager, _ *input.HiddenPointers) { manager.Close(window) }
		}},
	} {
		h.changeKeys(window, true, input.KeySpace, input.KeyW)
		h.expectAxis(gamepad, input.GamepadAxisLeftY, -1)
		h.takePublished()
		test.lose()
		h.pump()
		h.edit = nil
		h.expectPublished(test.name, append(test.event,
			input.KeyEvent{Window: window, Key: input.KeyW, MadeUp: true},
			input.KeyEvent{Window: window, Key: input.KeySpace, MadeUp: true},
			input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadWest, MadeUp: true},
		)...)
		h.expectHeld(map[input.Key]bool{input.KeyGamepadWest: false})
		h.expectAxis(gamepad, input.GamepadAxisLeftY, 0)
		if h.manager.IsFocused(second) {
			h.fake.reportFocus(second, false)
		}
		h.fake.reportFocus(window, true)
		h.pump()
		h.takePublished()
	}
}

func TestAKeyPressedInTheRunTheFocusIsLostStillPressesItsButton(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	gamepad := h.connectKeyboard(func(keyboardGamepad input.WriteKeyboardGamepad) {
		keyboardGamepad.MapButton(input.KeySpace, input.KeyGamepadWest)
	})

	h.fake.report(keyChange(window, input.KeySpace, true, 0))
	h.fake.reportFocus(window, false)
	h.pump()

	h.expectPublished("the press and the loss",
		platform.FocusEvent{Window: window},
		input.KeyEvent{Window: window, Key: input.KeySpace, Pressed: true},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadWest, Pressed: true},
		input.KeyEvent{Window: window, Key: input.KeySpace, MadeUp: true},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadWest, MadeUp: true},
	)
	h.expectButton(gamepad, input.KeyGamepadWest, false, true, true)
}

func TestAMappedMouseButtonPressesWhicheverWindowItIsOver(t *testing.T) {
	h := spawn(t, newFake())
	other := h.open()
	window := h.openFocused()
	gamepad := h.connectKeyboard(func(keyboardGamepad input.WriteKeyboardGamepad) {
		keyboardGamepad.MapButton(input.KeyMouseRight, input.KeyGamepadRightTrigger)
	})

	h.changeKeys(other, true, input.KeyMouseRight)
	h.expectPublished("a press over the window without the focus",
		input.KeyEvent{Window: other, Key: input.KeyMouseRight, Pressed: true},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadRightTrigger, Pressed: true},
	)
	h.changeKeys(other, false, input.KeyMouseRight)

	h.fake.reportFocus(window, false)
	h.pump()
	h.takePublished()
	h.changeKeys(other, true, input.KeyMouseRight)
	h.pump()
	h.expectPublished("a press with no window focused",
		input.KeyEvent{Window: other, Key: input.KeyMouseRight, Pressed: true},
		input.KeyEvent{Gamepad: gamepad, Key: input.KeyGamepadRightTrigger, Pressed: true},
	)
	h.expectButton(gamepad, input.KeyGamepadRightTrigger, true, false, false)
	h.expectAxis(gamepad, input.GamepadAxisRightTrigger, 1)
	h.expectAxis(input.Gamepad{}, input.GamepadAxisRightTrigger, 1)
}

func TestKeysMappedToStickDirectionsMoveTheAxes(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	gamepad := h.connectKeyboard(func(keyboardGamepad input.WriteKeyboardGamepad) {
		for key, direction := range map[input.Key]input.StickDirection{
			input.KeyW: input.LeftStickUp, input.KeyS: input.LeftStickDown, input.KeyA: input.LeftStickLeft, input.KeyD: input.LeftStickRight,
			input.KeyUp: input.RightStickUp, input.KeyDown: input.RightStickDown, input.KeyLeft: input.RightStickLeft, input.KeyRight: input.RightStickRight,
			input.KeyNumpad8: input.LeftStickUp,
		} {
			keyboardGamepad.MapStick(key, direction)
		}
	})

	for _, test := range []struct {
		name string
		keys []input.Key
		want [4]float32
	}{
		{"left up", []input.Key{input.KeyW}, [4]float32{0, -1, 0, 0}},
		{"left down", []input.Key{input.KeyS}, [4]float32{0, 1, 0, 0}},
		{"left left", []input.Key{input.KeyA}, [4]float32{-1, 0, 0, 0}},
		{"left right", []input.Key{input.KeyD}, [4]float32{1, 0, 0, 0}},
		{"right up", []input.Key{input.KeyUp}, [4]float32{0, 0, 0, -1}},
		{"right down", []input.Key{input.KeyDown}, [4]float32{0, 0, 0, 1}},
		{"right left", []input.Key{input.KeyLeft}, [4]float32{0, 0, -1, 0}},
		{"right right", []input.Key{input.KeyRight}, [4]float32{0, 0, 1, 0}},
		{"a diagonal of each stick", []input.Key{input.KeyW, input.KeyD, input.KeyDown, input.KeyLeft}, [4]float32{1, -1, -1, 1}},
		{"opposite keys", []input.Key{input.KeyA, input.KeyD}, [4]float32{0, 0, 0, 0}},
		{"opposite keys and one across", []input.Key{input.KeyA, input.KeyD, input.KeyS}, [4]float32{0, 1, 0, 0}},
		{"two keys one way", []input.Key{input.KeyW, input.KeyNumpad8}, [4]float32{0, -1, 0, 0}},
		{"two keys one way and one the other", []input.Key{input.KeyW, input.KeyNumpad8, input.KeyS}, [4]float32{0, 0, 0, 0}},
	} {
		t.Run(test.name, func(t *testing.T) {
			h.changeKeys(window, true, test.keys...)
			for index, axis := range []input.GamepadAxis{input.GamepadAxisLeftX, input.GamepadAxisLeftY, input.GamepadAxisRightX, input.GamepadAxisRightY} {
				h.expectAxis(gamepad, axis, test.want[index])
			}
			h.changeKeys(window, false, test.keys...)
			for axis := input.GamepadAxisLeftX; axis <= input.GamepadAxisRightTrigger; axis++ {
				h.expectAxis(gamepad, axis, 0)
			}
		})
	}

	h.changeKeys(window, true, input.KeyA, input.KeyD)
	h.changeKeys(window, false, input.KeyA)
	h.expectAxis(gamepad, input.GamepadAxisLeftX, 1)
	h.takePublished()
	h.changeKeys(window, true, input.KeyW)
	h.expectPublished("pushing a stick", input.KeyEvent{Window: window, Key: input.KeyW, Pressed: true})
}

func TestAMappedTriggerMovesItsAxis(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	gamepad := h.connectKeyboard(func(keyboardGamepad input.WriteKeyboardGamepad) {
		keyboardGamepad.MapButton(input.KeyQ, input.KeyGamepadLeftTrigger)
		keyboardGamepad.MapButton(input.KeyE, input.KeyGamepadRightTrigger)
	})

	h.changeKeys(window, true, input.KeyQ)
	h.expectAxis(gamepad, input.GamepadAxisLeftTrigger, 1)
	h.expectAxis(gamepad, input.GamepadAxisRightTrigger, 0)
	h.expectButton(gamepad, input.KeyGamepadLeftTrigger, true, true, false)

	h.fake.report(keyChange(window, input.KeyQ, false, 0))
	h.changeKeys(window, true, input.KeyE)
	h.expectAxis(gamepad, input.GamepadAxisLeftTrigger, 0)
	h.expectAxis(gamepad, input.GamepadAxisRightTrigger, 1)
	h.expectButton(gamepad, input.KeyGamepadLeftTrigger, false, false, true)
}

func TestTwoKeysOnOneButtonHoldItUntilTheLastIsReleased(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	gamepad := h.connectKeyboard(func(keyboardGamepad input.WriteKeyboardGamepad) {
		keyboardGamepad.MapButton(input.KeySpace, input.KeyGamepadRightTrigger)
		keyboardGamepad.MapButton(input.KeyEnter, input.KeyGamepadRightTrigger)
	})

	h.changeKeys(window, true, input.KeySpace, input.KeyEnter)
	h.expectPublished("pressing both",
		input.KeyEvent{Window: window, Key: input.KeySpace, Pressed: true},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadRightTrigger, Pressed: true},
		input.KeyEvent{Window: window, Key: input.KeyEnter, Pressed: true},
	)
	h.changeKeys(window, false, input.KeySpace)
	h.expectPublished("releasing the first", input.KeyEvent{Window: window, Key: input.KeySpace})
	h.expectAxis(gamepad, input.GamepadAxisRightTrigger, 1)
	h.changeKeys(window, false, input.KeyEnter)
	h.expectPublished("releasing the last",
		input.KeyEvent{Window: window, Key: input.KeyEnter},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadRightTrigger},
	)
	h.expectAxis(gamepad, input.GamepadAxisRightTrigger, 0)
}

func TestAChangedMapReleasesWhatIsNoLongerMapped(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	gamepad := h.connectKeyboard(func(keyboardGamepad input.WriteKeyboardGamepad) {
		keyboardGamepad.MapButton(input.KeySpace, input.KeyGamepadWest)
		keyboardGamepad.MapButton(input.KeyEnter, input.KeyGamepadNorth)
		keyboardGamepad.MapButton(input.KeyF, input.KeyGamepadNorth)
		keyboardGamepad.MapButton(input.KeyG, input.KeyGamepadBack)
		keyboardGamepad.MapStick(input.KeyW, input.LeftStickUp)
	})
	h.changeKeys(window, true, input.KeySpace, input.KeyEnter, input.KeyF, input.KeyG, input.KeyW, input.KeyH)
	h.takePublished()

	replace := func(keyboardGamepad input.WriteKeyboardGamepad) {
		keyboardGamepad.Clear()
		keyboardGamepad.MapButton(input.KeySpace, input.KeyGamepadStart)
		keyboardGamepad.MapButton(input.KeyEnter, input.KeyGamepadNorth)
		keyboardGamepad.MapButton(input.KeyG, input.KeyGamepadBack)
		keyboardGamepad.MapButton(input.KeyH, input.KeyGamepadGuide)
		keyboardGamepad.MapButton(input.KeyW, input.KeyGamepadLeftTrigger)
	}
	h.mapKeys(replace)
	h.expectPublished("another map", input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadWest, MadeUp: true})
	h.expectAxis(gamepad, input.GamepadAxisLeftY, 0)
	h.expectAxis(gamepad, input.GamepadAxisLeftTrigger, 0)
	h.expectHeld(map[input.Key]bool{input.KeyGamepadNorth: true, input.KeyGamepadBack: true, input.KeyGamepadStart: false, input.KeyGamepadGuide: false, input.KeySpace: true})

	h.mapKeys(replace)
	h.changeKeys(window, true, input.KeySpace)
	h.expectPublished("the same map, and a key held as it was mapped repeating", input.KeyEvent{Window: window, Key: input.KeySpace, Pressed: true, Repeat: true})

	h.changeKeys(window, false, input.KeySpace)
	h.changeKeys(window, true, input.KeySpace)
	h.expectPublished("the key pressed again",
		input.KeyEvent{Window: window, Key: input.KeySpace},
		input.KeyEvent{Window: window, Key: input.KeySpace, Pressed: true},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadStart, Pressed: true},
	)
}

func TestAButtonThatAnotherKeyHoldsIsReleasedByThatKey(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	gamepad := h.connectKeyboard(func(keyboardGamepad input.WriteKeyboardGamepad) {
		keyboardGamepad.MapButton(input.KeySpace, input.KeyGamepadSouth)
		keyboardGamepad.MapButton(input.KeyEnter, input.KeyGamepadSouth)
	})
	h.changeKeys(window, true, input.KeySpace, input.KeyEnter)
	h.takePublished()

	h.mapKeys(func(keyboardGamepad input.WriteKeyboardGamepad) { keyboardGamepad.Unmap(input.KeySpace) })
	h.expectPublished("one of the keys unmapped")
	h.changeKeys(window, false, input.KeyEnter)
	h.expectPublished("the other released",
		input.KeyEvent{Window: window, Key: input.KeyEnter},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadSouth},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadOK},
	)
}

func TestAMapChangedAsTheFocusIsLostReleasesInTheWindowThatHadIt(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	gamepad := h.connectKeyboard(func(keyboardGamepad input.WriteKeyboardGamepad) {
		keyboardGamepad.MapButton(input.KeySpace, input.KeyGamepadWest)
	})
	h.changeKeys(window, true, input.KeySpace)
	h.takePublished()

	h.fake.reportFocus(window, false)
	h.mapKeys(func(keyboardGamepad input.WriteKeyboardGamepad) { keyboardGamepad.Clear() })
	h.expectPublished("the map cleared as the focus is lost",
		platform.FocusEvent{Window: window},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadWest, MadeUp: true},
		input.GamepadDisconnectedEvent{Gamepad: gamepad},
		input.KeyEvent{Window: window, Key: input.KeySpace, MadeUp: true},
	)
}

func TestTypingHoldsTheKeyboardGamepadOff(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	gamepad := h.connectKeyboard(func(keyboardGamepad input.WriteKeyboardGamepad) {
		for key := input.KeyUnknown; key <= input.KeyMouse5; key++ {
			keyboardGamepad.MapButton(key, input.KeyGamepadGuide)
		}
		keyboardGamepad.MapStick(input.KeyW, input.LeftStickUp)
		keyboardGamepad.MapButton(input.KeySpace, input.KeyGamepadWest)
	})
	h.changeKeys(window, true, input.KeySpace, input.KeyW)
	h.takePublished()

	h.setEdited(window, true)
	h.expectPublished("the edit starting", input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadWest, MadeUp: true})
	h.expectAxis(gamepad, input.GamepadAxisLeftY, 0)
	h.expectHeld(map[input.Key]bool{input.KeySpace: true, input.KeyW: true})
	h.changeKeys(window, false, input.KeySpace, input.KeyW)
	h.takePublished()

	for key := input.KeyUnknown; key <= input.KeyMouse5; key++ {
		h.changeKeys(window, true, key)
		published := h.takePublished()
		pressed := len(published) > 1
		if want := key.IsMouseButton(); pressed != want {
			t.Errorf("%v pressed while typing presses the gamepad %v, want %v", key, pressed, want)
		}
		if published[0] != any(input.KeyEvent{Window: window, Key: key, Pressed: true}) {
			t.Errorf("%v pressed while typing published %v, want its own event first", key, published)
		}
		h.changeKeys(window, false, key)
		h.takePublished()
	}

	h.setEdited(window, false)
	h.changeKeys(window, true, input.KeySpace)
	h.expectHeld(map[input.Key]bool{input.KeyGamepadWest: true})
}

// Every key is mapped to the guide button.
func TestKeysThatNeitherPrintNorEditPressThePressableButtonsWhileTyping(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	h.connectKeyboard(func(keyboardGamepad input.WriteKeyboardGamepad) {
		for key := input.KeyUnknown; key <= input.KeyMouse5; key++ {
			keyboardGamepad.MapButton(key, input.KeyGamepadGuide)
		}
	})
	h.editTextFields(func(editedTextFields input.WriteEditedTextFields) {
		editedTextFields.SetEdited(window, true)
		editedTextFields.SetPressableButtons(window, input.KeyGamepadGuide, input.KeyGamepadCancel)
		editedTextFields.SetEditingKeys(window, input.KeyBackspace, input.KeyLeft)
	})
	for key := input.KeyUnknown; key <= input.KeyMouse5; key++ {
		h.changeKeys(window, true, key)
		pressed := len(h.takePublished()) > 1
		if want := !key.PrintsCharacter() && key != input.KeyBackspace && key != input.KeyLeft; pressed != want {
			t.Errorf("%v pressed while typing presses the gamepad %v, want %v", key, pressed, want)
		}
		h.changeKeys(window, false, key)
		h.takePublished()
	}
	h.editTextFields(func(editedTextFields input.WriteEditedTextFields) {
		editedTextFields.SetEditingKeys(window, input.KeyLeft)
	})
	h.changeKeys(window, true, input.KeyBackspace)
	h.expectHeld(map[input.Key]bool{input.KeyGamepadGuide: true})
}

func TestOnlyThePressableButtonsArePressedWhileTyping(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	h.connectKeyboard(func(keyboardGamepad input.WriteKeyboardGamepad) {
		keyboardGamepad.MapButton(input.KeyF1, input.KeyGamepadSouth)
		keyboardGamepad.MapButton(input.KeyF2, input.KeyGamepadEast)
		keyboardGamepad.MapButton(input.KeyF3, input.KeyGamepadWest)
		keyboardGamepad.MapStick(input.KeyF4, input.LeftStickUp)
	})
	keys := []input.Key{input.KeyF1, input.KeyF2, input.KeyF3, input.KeyF4}
	expectPressed := func(doing string, want ...input.Key) {
		t.Helper()
		h.changeKeys(window, true, keys...)
		for _, button := range []input.Key{
			input.KeyGamepadSouth, input.KeyGamepadOK, input.KeyGamepadEast, input.KeyGamepadCancel, input.KeyGamepadWest,
		} {
			if got, want := h.state.IsGamepadHeld(input.Gamepad{}, button), slices.Contains(want, button); got != want {
				t.Errorf("%s: %v is held: %v, want %v", doing, button, got, want)
			}
		}
		if y := h.state.GamepadAxis(input.Gamepad{}, input.GamepadAxisLeftY); y != 0 {
			t.Errorf("%s: the stick is at %v", doing, y)
		}
		h.changeKeys(window, false, keys...)
		h.takePublished()
	}
	setPressable := func(buttons ...input.Key) {
		h.editTextFields(func(editedTextFields input.WriteEditedTextFields) {
			editedTextFields.SetEdited(window, true)
			editedTextFields.SetPressableButtons(window, buttons...)
		})
	}
	setPressable()
	expectPressed("none")
	setPressable(input.KeyGamepadWest)
	expectPressed("west", input.KeyGamepadWest)
	// Cancel is the button that means it on a keyboard gamepad, and that button is cancel.
	setPressable(input.KeyGamepadCancel)
	expectPressed("cancel", input.KeyGamepadEast, input.KeyGamepadCancel)
	setPressable(input.KeyGamepadEast)
	expectPressed("east", input.KeyGamepadEast, input.KeyGamepadCancel)
	setPressable(input.KeyGamepadOK, input.KeyGamepadWest)
	expectPressed("OK and west", input.KeyGamepadSouth, input.KeyGamepadOK, input.KeyGamepadWest)
	// What is said of a field is forgotten with it.
	h.setEdited(window, false)
	h.setEdited(window, true)
	expectPressed("another field")
}

func TestWhatIsHeldIsReleasedAsItIsPressableNoMore(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	gamepad := h.connectKeyboard(func(keyboardGamepad input.WriteKeyboardGamepad) {
		keyboardGamepad.MapButton(input.KeyF1, input.KeyGamepadWest)
	})
	h.changeKeys(window, true, input.KeyF1)
	h.takePublished()
	h.editTextFields(func(editedTextFields input.WriteEditedTextFields) {
		editedTextFields.SetEdited(window, true)
		editedTextFields.SetPressableButtons(window, input.KeyGamepadWest)
	})
	h.expectPublished("the edit starting")
	h.editTextFields(func(editedTextFields input.WriteEditedTextFields) { editedTextFields.SetPressableButtons(window) })
	h.expectPublished("no button pressable", input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadWest, MadeUp: true})
}

func TestAKeyThatWentDownWhileTypingPressesNothingUntilItIsReleased(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	gamepad := h.connectKeyboard(func(keyboardGamepad input.WriteKeyboardGamepad) {
		keyboardGamepad.MapButton(input.KeyEnter, input.KeyGamepadWest)
		keyboardGamepad.MapButton(input.KeySpace, input.KeyGamepadNorth)
	})
	h.changeKeys(window, true, input.KeySpace)
	h.setEdited(window, true)
	h.changeKeys(window, true, input.KeyEnter)
	h.takePublished()

	h.setEdited(window, false)
	h.expectPublished("the edit ending")
	h.changeKeys(window, true, input.KeyEnter)
	h.expectPublished("Enter repeating", input.KeyEvent{Window: window, Key: input.KeyEnter, Pressed: true, Repeat: true})
	h.expectHeld(map[input.Key]bool{input.KeyGamepadWest: false, input.KeyGamepadNorth: false})

	h.changeKeys(window, false, input.KeyEnter)
	h.changeKeys(window, true, input.KeyEnter)
	h.expectPublished("Enter pressed again",
		input.KeyEvent{Window: window, Key: input.KeyEnter},
		input.KeyEvent{Window: window, Key: input.KeyEnter, Pressed: true},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadWest, Pressed: true},
	)
}

func TestTypingInAnotherWindowHoldsNothingOff(t *testing.T) {
	h := spawn(t, newFake())
	other := h.open()
	window := h.openFocused()
	gamepad := h.connectKeyboard(func(keyboardGamepad input.WriteKeyboardGamepad) {
		keyboardGamepad.MapButton(input.KeySpace, input.KeyGamepadWest)
	})
	h.changeKeys(window, true, input.KeySpace)
	h.takePublished()
	h.setEdited(other, true)
	h.expectPublished("an edit in the other window")
	h.expectHeld(map[input.Key]bool{input.KeyGamepadWest: true})

	h.fake.report(keyChange(window, input.KeySpace, false, 0), keyChange(window, input.KeySpace, true, 0))
	h.fake.reportFocus(window, false)
	h.fake.reportFocus(other, true)
	h.fake.report(keyChange(other, input.KeySpace, true, 0))
	h.pump()
	h.expectPublished("the focus moving to the window edited",
		platform.FocusEvent{Window: window},
		platform.FocusEvent{Window: other, Focused: true},
		input.KeyEvent{Window: other, Gamepad: gamepad, Key: input.KeyGamepadWest, MadeUp: true},
		input.KeyEvent{Window: window, Key: input.KeySpace},
		input.KeyEvent{Window: window, Key: input.KeySpace, Pressed: true},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadWest, Pressed: true},
		input.KeyEvent{Window: window, Key: input.KeySpace, MadeUp: true},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadWest, MadeUp: true},
		input.KeyEvent{Window: other, Key: input.KeySpace, Pressed: true},
	)

	h.close(other)
	h.pumpAfterKeyboardGamepad(func(_ input.WriteKeyboardGamepad, editedTextFields input.WriteEditedTextFields) {
		if editedTextFields.IsEdited(other) {
			t.Error("a window that closed is still edited")
		}
	})
}

func TestReplacingTheMapLeavesTheEditedTextFields(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	h.setEdited(window, true)
	h.connectKeyboard(func(keyboardGamepad input.WriteKeyboardGamepad) {
		keyboardGamepad.MapButton(input.KeySpace, input.KeyGamepadWest)
	})
	h.mapKeys(func(keyboardGamepad input.WriteKeyboardGamepad) {
		keyboardGamepad.Clear()
		keyboardGamepad.MapButton(input.KeyEnter, input.KeyGamepadWest)
	})
	h.changeKeys(window, true, input.KeyEnter)
	h.expectPublished("a key pressed while typing", input.KeyEvent{Window: window, Key: input.KeyEnter, Pressed: true})
}

func TestTheMapIsReadBack(t *testing.T) {
	h := spawn(t, newFake())
	h.mapKeys(func(keyboardGamepad input.WriteKeyboardGamepad) {
		keyboardGamepad.MapButton(input.KeySpace, input.KeyGamepadSouth)
		keyboardGamepad.MapButton(input.KeyEnter, input.KeyGamepadSouth)
		keyboardGamepad.MapButton(input.KeyW, input.KeyGamepadNorth)
		keyboardGamepad.MapStick(input.KeyW, input.LeftStickUp)
		keyboardGamepad.MapStick(input.KeyD, input.LeftStickRight)
		keyboardGamepad.MapButton(input.KeyD, input.KeyGamepadDpadRight)
		keyboardGamepad.MapStick(input.KeyA, input.LeftStickLeft)
		keyboardGamepad.Unmap(input.KeyA)
	})
	h.mapKeys(func(keyboardGamepad input.WriteKeyboardGamepad) {
		if got, want := maps.Collect(keyboardGamepad.Buttons()), (map[input.Key]input.Key{
			input.KeySpace: input.KeyGamepadSouth,
			input.KeyEnter: input.KeyGamepadSouth,
			input.KeyD:     input.KeyGamepadDpadRight,
		}); !maps.Equal(got, want) {
			t.Errorf("the buttons are %v, want %v", got, want)
		}
		if got, want := maps.Collect(keyboardGamepad.StickDirections()), (map[input.Key]input.StickDirection{input.KeyW: input.LeftStickUp}); !maps.Equal(got, want) {
			t.Errorf("the stick directions are %v, want %v", got, want)
		}
	})
}

func TestMappingOrEditingWhatCannotBePanics(t *testing.T) {
	var window platform.Window
	for _, test := range []struct {
		name string
		edit func(keyboardGamepad input.WriteKeyboardGamepad, editedTextFields input.WriteEditedTextFields)
		want string
	}{
		{"to OK", func(g input.WriteKeyboardGamepad, _ input.WriteEditedTextFields) {
			g.MapButton(input.KeyEnter, input.KeyGamepadOK)
		}, "KeyGamepadOK, which follows the button that means it"},
		{"to cancel", func(g input.WriteKeyboardGamepad, _ input.WriteEditedTextFields) {
			g.MapButton(input.KeyEnter, input.KeyGamepadCancel)
		}, "KeyGamepadCancel, which follows the button that means it"},
		{"to a keyboard key", func(g input.WriteKeyboardGamepad, _ input.WriteEditedTextFields) {
			g.MapButton(input.KeyEnter, input.KeySpace)
		}, "KeySpace, which is no gamepad button"},
		{"to no direction", func(g input.WriteKeyboardGamepad, _ input.WriteEditedTextFields) { g.MapStick(input.KeyEnter, 0) }, "direction 0, which is none"},
		{"to a direction past the last", func(g input.WriteKeyboardGamepad, _ input.WriteEditedTextFields) { g.MapStick(input.KeyEnter, 9) }, "direction 9, which is none"},
		{"a gamepad button", func(g input.WriteKeyboardGamepad, _ input.WriteEditedTextFields) {
			g.MapButton(input.KeyGamepadSouth, input.KeyGamepadEast)
		}, "mapping KeyGamepadSouth, which is no key of the keyboard or mouse"},
		{"no key", func(g input.WriteKeyboardGamepad, _ input.WriteEditedTextFields) { g.Unmap(60000) }, "mapping Key(60000), which is no key"},
		{"editing in no window", func(_ input.WriteKeyboardGamepad, f input.WriteEditedTextFields) {
			f.SetEdited(platform.Window{}, true)
		}, "the zero Window"},
		{"pressable in a window not edited", func(_ input.WriteKeyboardGamepad, f input.WriteEditedTextFields) {
			f.SetPressableButtons(platform.Window{}, input.KeyGamepadEast)
		}, "a window where no text field is edited"},
		{"editing in a window not edited", func(_ input.WriteKeyboardGamepad, f input.WriteEditedTextFields) {
			f.SetEditingKeys(platform.Window{}, input.KeyBackspace)
		}, "a window where no text field is edited"},
		{"the area in a window not edited", func(_ input.WriteKeyboardGamepad, f input.WriteEditedTextFields) {
			f.SetArea(window, platform.Rect{Width: 100, Height: 20}, 0)
		}, "where the text field edited lies in a window where no text field is edited"},
		{"a keyboard key pressable", func(_ input.WriteKeyboardGamepad, f input.WriteEditedTextFields) {
			f.SetEdited(window, true)
			f.SetPressableButtons(window, input.KeyTab)
		}, "KeyTab pressable while typing, which is no gamepad button"},
		{"a mouse button editing", func(_ input.WriteKeyboardGamepad, f input.WriteEditedTextFields) {
			f.SetEdited(window, true)
			f.SetEditingKeys(window, input.KeyMouseLeft)
		}, "KeyMouseLeft editing text, which is no key of the keyboard"},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := spawn(t, newFake())
			window = h.openFocused()
			h.pumpAfterKeyboardGamepad(test.edit)
			if logged := h.takeLogged(); len(logged) != 1 || !strings.Contains(logged[0].Error(), test.want) {
				t.Fatalf("it logged %v, want its panic saying %q", logged, test.want)
			}
			h.expectGamepads()
		})
	}
}

func TestASteadyKeyboardGamepadAllocatesNothing(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	gamepad := h.connectKeyboard(func(keyboardGamepad input.WriteKeyboardGamepad) {
		keyboardGamepad.MapStick(input.KeyW, input.LeftStickUp)
		keyboardGamepad.MapButton(input.KeySpace, input.KeyGamepadSouth)
	})
	h.setEdited(window, true)
	h.setEdited(window, false)
	h.changeKeys(window, true, input.KeyW, input.KeySpace)
	h.takePublished()
	edited := false
	pressable := []input.Key{input.KeyGamepadEast}
	editing := []input.Key{input.KeyBackspace}
	h.editKeyboardGamepad = func(keyboardGamepad input.WriteKeyboardGamepad, editedTextFields input.WriteEditedTextFields) {
		keyboardGamepad.MapButton(input.KeySpace, input.KeyGamepadSouth)
		editedTextFields.SetEdited(window, edited)
		if edited {
			editedTextFields.SetPressableButtons(window, pressable...)
			editedTextFields.SetEditingKeys(window, editing...)
			editedTextFields.SetArea(window, platform.Rect{X: 10, Y: 20, Width: 100, Height: 20}, 30)
		}
	}
	held := 0
	run := func() {
		h.pump()
		if h.state.IsGamepadHeld(gamepad, input.KeyGamepadOK) && h.state.GamepadAxis(gamepad, input.GamepadAxisLeftY) == -1 {
			held++
		}
	}
	run()
	held = 0
	if got := testing.AllocsPerRun(100, run); got != 0 {
		t.Errorf("a run of held keys allocates %v times, want none", got)
	}
	if held != 101 {
		t.Errorf("the keys held their button and stick in %d runs, want 101", held)
	}
	edited = true
	run()
	held = 0
	if got := testing.AllocsPerRun(100, run); got != 0 {
		t.Errorf("a run while typing allocates %v times, want none", got)
	}
	if held != 0 {
		t.Errorf("the keys held their button and stick in %d runs while typing", held)
	}
}
