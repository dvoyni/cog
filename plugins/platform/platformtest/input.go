package platformtest

import (
	"errors"
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// inputTests are the suite's tests of input's keyboard and mouse socket.
var inputTests = []suiteTest{
	{"ThePointerIsFollowedAcrossTwoWindows", testThePointerIsFollowedAcrossTwoWindows},
	{"AButtonIsPressedAndReleasedWhereThePointerIsWithTheModifiersInForce", testAButtonIsPressedAndReleasedWhereThePointerIsWithTheModifiersInForce},
	{"EachButtonIsTheMousesKeyOfItsPlace", testEachButtonIsTheMousesKeyOfItsPlace},
	{"EachKeyIsReportedByItsPlace", testEachKeyIsReportedByItsPlace},
	{"AKeyPressedAgainWhileHeldIsARepeat", testAKeyPressedAgainWhileHeldIsARepeat},
	{"EachModifierIsReportedWithTheKeys", testEachModifierIsReportedWithTheKeys},
	{"EveryLetterKeyIsLabelledByTheLayoutAndEnterAndTheMouseAreNot", testEveryLetterKeyIsLabelledByTheLayoutAndEnterAndTheMouseAreNot},
	{"LabelsFollowTheLayoutBeforeAndAfterASwitch", testLabelsFollowTheLayoutBeforeAndAfterASwitch},
	{"AWheelScrollsInLinesWhereThePointerIsWithTheModifiersInForce", testAWheelScrollsInLinesWhereThePointerIsWithTheModifiersInForce},
	{"InputIsNotKeptUntilProcessInputFirstRuns", testInputIsNotKeptUntilProcessInputFirstRuns},
	{"AKeyThatGoesDownInThePumpThatLosesTheFocusIsReleased", testAKeyThatGoesDownInThePumpThatLosesTheFocusIsReleased},
	{"ALockedCursorsMoveKeepsThePointerInPlaceAndGivesItsDelta", testALockedCursorsMoveKeepsThePointerInPlaceAndGivesItsDelta},
	{"AKeyHeldAsTheFocusedWindowGoesAwayIsPressedAfreshAfterIt", testAKeyHeldAsTheFocusedWindowGoesAwayIsPressedAfreshAfterIt},
	{"AKeyHeldAtAFocusLossIsPressedAfreshAfterIt", testAKeyHeldAtAFocusLossIsPressedAfreshAfterIt},
	{"TypedTextIsReportedACharacterAtATimeInOrderWithTheKeys", testTypedTextIsReportedACharacterAtATimeInOrderWithTheKeys},
	{"TextInputIsOnOnlyInAWindowWhileATextFieldIsEditedThere", testTextInputIsOnOnlyInAWindowWhileATextFieldIsEditedThere},
	{"AWindowClosedWhileATextFieldIsEditedClosesAsAnyOther", testAWindowClosedWhileATextFieldIsEditedClosesAsAnyOther},
	{"CommittedTextIsPublishedCharacterByCharacter", testCommittedTextIsPublishedCharacterByCharacter},
	{"TheInputMethodsAreaIsTheEditedFieldsUntilEditingStops", testTheInputMethodsAreaIsTheEditedFieldsUntilEditingStops},
}

// key makes key going down in window, or up, as the driver's Key does,
// through call.
func (h *harness) key(window platform.Window, key input.Key, modifiers input.Modifiers, pressed, repeat bool) {
	h.t.Helper()
	h.call(func() error { return h.driver.Key(window, key, modifiers, pressed, repeat) })
}

// cross makes the pointer entering window, or leaving it, through call.
func (h *harness) cross(window platform.Window, entered bool) {
	h.t.Helper()
	h.call(func() error { return h.driver.Cross(window, entered) })
}

// motion makes the mouse's move in window, through call.
func (h *harness) motion(window platform.Window, position, delta platform.Point) {
	h.t.Helper()
	h.call(func() error { return h.driver.Motion(window, position, delta) })
}

// button makes a mouse button going down in window, or up, through call.
func (h *harness) button(window platform.Window, button input.Key, pressed bool, position platform.Point) {
	h.t.Helper()
	h.call(func() error { return h.driver.Button(window, button, pressed, position) })
}

// focus makes window's gain of the focus, or its loss, through call.
func (h *harness) focus(window platform.Window, focused bool) {
	h.t.Helper()
	h.call(func() error { return h.driver.Focus(window, focused) })
}

// wheel makes the mouse's wheel turning by lines in window, through call.
func (h *harness) wheel(window platform.Window, lines, position platform.Point) {
	h.t.Helper()
	h.call(func() error { return h.driver.Wheel(window, lines, position) })
}

// switchLayout makes the user's switch of the layout to German, or back,
// through call.
func (h *harness) switchLayout(window platform.Window, german bool) {
	h.t.Helper()
	h.call(func() error { return h.driver.SwitchLayout(window, german) })
}

// text makes text committed in window, through call.
func (h *harness) text(window platform.Window, text string) {
	h.t.Helper()
	h.call(func() error { return h.driver.Text(window, text) })
}

// textInput answers whether the system's text input is on in window, the
// area it holds there and its cursor's offset, as the driver reads them.
func (h *harness) textInput(window platform.Window) (on bool, area platform.Rect, cursor int) {
	h.t.Helper()
	h.call(func() (err error) {
		on, area, cursor, err = h.driver.TextInput(window)
		return err
	})
	return on, area, cursor
}

func testThePointerIsFollowedAcrossTwoWindows(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	first, second := h.openWindow(testWindow), h.openWindow(testWindow)

	// Where the pointer enters is the system's own pointer's, which may be
	// anywhere, so the positions are checked after a move.
	h.cross(first, true)
	h.motion(first, platform.Point{X: 30, Y: 40}, platform.Point{})
	h.cross(first, false)
	h.cross(second, true)
	h.motion(second, platform.Point{X: 5, Y: 6}, platform.Point{})
	h.pump(nil)
	published := h.takeInput()
	if len(published) != 5 || published[0] != (input.PointerEnterEvent{Window: first}) || published[2] != (input.PointerLeaveEvent{Window: first}) || published[3] != (input.PointerEnterEvent{Window: second}) {
		t.Fatalf("the pointer's crossing published %v, want the first window entered, moved in and left, then the second entered and moved in", published)
	}
	for index, window := range map[int]platform.Window{1: first, 4: second} {
		if move, isMove := published[index].(input.PointerMoveEvent); !isMove || move.Window != window {
			t.Errorf("the pointer's crossing published %v at %d, want a move in %v", published[index], index, window)
		}
	}

	h.motion(second, platform.Point{X: 7, Y: 8}, platform.Point{X: 2, Y: 2})
	h.pump(nil)
	want := []any{input.PointerMoveEvent{Window: second, Position: platform.Point{X: 7, Y: 8}, Delta: platform.Point{X: 2, Y: 2}}}
	if published := h.takeInput(); !slices.Equal(published, want) {
		t.Errorf("a move published %v, want %v", published, want)
	}
	h.readInputState(func(state *input.State) {
		if state.IsPointerInside(first) || state.PointerPosition(first) != (platform.Point{X: 30, Y: 40}) {
			t.Errorf("the first window's pointer is inside %v at %v, want outside at its last move", state.IsPointerInside(first), state.PointerPosition(first))
		}
		if !state.IsPointerInside(second) || state.PointerPosition(second) != (platform.Point{X: 7, Y: 8}) {
			t.Errorf("the second window's pointer is inside %v at %v, want inside at its last move", state.IsPointerInside(second), state.PointerPosition(second))
		}
	})
}

func testAButtonIsPressedAndReleasedWhereThePointerIsWithTheModifiersInForce(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(testWindow)
	shift := input.KeyEvent{Window: window, Key: input.KeyLeftShift, Pressed: true, Modifiers: input.ModifierShift, Label: h.label(input.KeyLeftShift)}

	h.key(window, input.KeyLeftShift, input.ModifierShift, true, false)
	h.button(window, input.KeyMouseRight, true, platform.Point{X: 10, Y: 20})
	h.button(window, input.KeyMouseRight, false, platform.Point{X: 30, Y: 40})
	h.pump(nil)

	want := []any{
		shift,
		input.KeyEvent{Window: window, Key: input.KeyMouseRight, Pressed: true, Modifiers: input.ModifierShift, Position: platform.Point{X: 10, Y: 20}},
		input.KeyEvent{Window: window, Key: input.KeyMouseRight, Modifiers: input.ModifierShift, Position: platform.Point{X: 30, Y: 40}},
	}
	if published := withoutPointerPlacing(h.takeInput()); !slices.Equal(published, want) {
		t.Errorf("Shift and a click published %v, want %v", published, want)
	}
	h.pump(nil)
	if published := h.takeInput(); len(published) != 0 {
		t.Errorf("a later pump published %v, want nothing", published)
	}
}

func testEachButtonIsTheMousesKeyOfItsPlace(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(testWindow)

	for button := input.KeyMouseLeft; button <= input.KeyMouse5; button++ {
		h.button(window, button, true, platform.Point{})
		h.pump(nil)
		want := []any{input.KeyEvent{Window: window, Key: button, Pressed: true}}
		if published := withoutPointerPlacing(h.takeInput()); !slices.Equal(published, want) {
			t.Errorf("the button of %v published %v, want %v", button, published, want)
		}
	}
}

// withoutPointerPlacing answers events without the enters and moves that
// place the pointer for the button or scroll after them, which the tests of
// buttons and wheels leave out: where a system's buttons and wheels carry no
// position, as Wayland's, the driver brings the pointer where they turn by
// an enter or a move first, as the system would have. An enter or move
// placing it for nothing, or elsewhere, stays, so the tests still catch it.
func withoutPointerPlacing(events []any) []any {
	kept := make([]any, 0, len(events))
	for index, event := range events {
		if !placesPointer(event, events[index+1:]) {
			kept = append(kept, event)
		}
	}
	return kept
}

// placesPointer answers whether event is an enter or a move that places the
// pointer for the first button or scroll among next, other enters and moves
// aside: one in the same window, at the move's position.
func placesPointer(event any, next []any) bool {
	var window platform.Window
	var position *platform.Point
	switch placing := event.(type) {
	case input.PointerEnterEvent:
		window = placing.Window
	case input.PointerMoveEvent:
		window = placing.Window
		position = &placing.Position
	default:
		return false
	}
	for _, later := range next {
		switch turned := later.(type) {
		case input.PointerEnterEvent, input.PointerMoveEvent:
			continue
		case input.KeyEvent:
			return turned.Window == window && turned.Key >= input.KeyMouseLeft && turned.Key <= input.KeyMouse5 && (position == nil || *position == turned.Position)
		case input.ScrollEvent:
			return turned.Window == window && (position == nil || *position == turned.Position)
		}
		return false
	}
	return false
}

// testEachKeyIsReportedByItsPlace presses and releases every key of the
// keyboard, all made before one pump, each reported as the key of its
// place. A key the driver answers unsupported for, one the system has no
// code for, is left out, and the test skips when it answers so for all.
func testEachKeyIsReportedByItsPlace(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(testWindow)
	var made, unsupportedKeys []input.Key
	var err error
	RunOnMainThread(func() {
		for key := input.KeyA; key < input.KeyMouseLeft && err == nil; key++ {
			err = driver.Key(window, key, 0, true, false)
			if err == nil {
				err = driver.Key(window, key, 0, false, false)
			}
			var unsupportedErr *unsupported
			switch {
			case errors.As(err, &unsupportedErr):
				unsupportedKeys, err = append(unsupportedKeys, key), nil
			case err == nil:
				made = append(made, key)
			}
		}
	})
	h.check(err)
	if len(made) == 0 {
		t.Skip("the driver can make none of the keyboard's keys")
	}
	if len(unsupportedKeys) > 0 {
		t.Logf("the driver cannot make %v, left out", unsupportedKeys)
	}

	h.pump(nil)

	published := h.takeInput()
	if len(published) != 2*len(made) {
		t.Fatalf("%d keys pressed and released published %d events, want %d", len(made), len(published), 2*len(made))
	}
	h.readInputState(func(state *input.State) {
		for index, event := range published {
			key := made[index/2]
			// What a modifier key's own press carries is the system's:
			// EachModifierIsReportedWithTheKeys checks the modifiers.
			got, _ := event.(input.KeyEvent)
			got.Modifiers = 0
			if want := (input.KeyEvent{Window: window, Key: key, Pressed: index%2 == 0, Label: state.Label(key)}); got != want {
				t.Errorf("%v published %v, want %v", key, event, want)
			}
		}
	})
}

func testAKeyPressedAgainWhileHeldIsARepeat(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(testWindow)
	modifiers := input.ModifierShift | input.ModifierCapsLock
	pressed := input.KeyEvent{Window: window, Key: input.KeyW, Pressed: true, Modifiers: modifiers, Label: h.label(input.KeyW)}
	repeated := pressed
	repeated.Repeat = true
	released := pressed
	released.Pressed = false

	h.key(window, input.KeyW, modifiers, true, false)
	h.key(window, input.KeyW, modifiers, true, true)
	h.pump(nil)

	if published, want := h.takeInput(), []any{pressed, repeated}; !slices.Equal(published, want) {
		t.Errorf("a press and a repeat published %v, want %v", published, want)
	}
	h.readInputState(func(state *input.State) {
		if !state.IsHeld(input.KeyW) || !state.JustPressed(input.KeyW) {
			t.Errorf("KeyW is held %v and just pressed %v, want both", state.IsHeld(input.KeyW), state.JustPressed(input.KeyW))
		}
	})

	h.key(window, input.KeyW, modifiers, true, true)
	h.key(window, input.KeyW, modifiers, false, false)
	h.key(window, input.KeyW, modifiers, true, false)
	h.pump(nil)

	if published, want := h.takeInput(), []any{repeated, released, pressed}; !slices.Equal(published, want) {
		t.Errorf("a repeat, a release and a press published %v, want %v", published, want)
	}
}

// testEachModifierIsReportedWithTheKeys presses and releases a key with
// each modifier in force alone, each reported with the key. A modifier the
// driver answers unsupported for, one the system has not, as macOS has no
// Num Lock, is left out, and the test skips when it answers so for all.
func testEachModifierIsReportedWithTheKeys(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(testWindow)

	var made int
	for _, modifier := range []input.Modifiers{input.ModifierShift, input.ModifierControl, input.ModifierAlt, input.ModifierSuper, input.ModifierCapsLock, input.ModifierNumLock} {
		var err error
		RunOnMainThread(func() {
			if err = driver.Key(window, input.KeyA, modifier, true, false); err == nil {
				err = driver.Key(window, input.KeyA, modifier, false, false)
			}
		})
		var unsupportedErr *unsupported
		if errors.As(err, &unsupportedErr) {
			t.Logf("the driver cannot make %v in force, left out: %v", modifier, err)
			continue
		}
		h.check(err)
		made++
		h.pump(nil)
		published := h.takeInput()
		if len(published) != 2 || published[0].(input.KeyEvent).Modifiers != modifier || published[1].(input.KeyEvent).Modifiers != modifier {
			t.Errorf("a key with %v in force published %v, want it pressed and released with %v", modifier, published, modifier)
		}
	}
	if made == 0 {
		t.Skip("the driver can make none of the modifiers in force")
	}
}

func testEveryLetterKeyIsLabelledByTheLayoutAndEnterAndTheMouseAreNot(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	h.openWindow(testWindow)

	h.readInputState(func(state *input.State) {
		for key := input.KeyA; key <= input.KeyZ; key++ {
			if state.Label(key) == 0 {
				t.Errorf("%v has no label, want the character the layout prints on it", key)
			}
		}
		for _, key := range []input.Key{input.KeyEnter, input.KeyF1, input.KeyLeftShift, input.KeyNumpad1, input.KeyMouseLeft} {
			if label := state.Label(key); label != 0 {
				t.Errorf("%v is labelled %q, want none", key, label)
			}
		}
	})
}

// testLabelsFollowTheLayoutBeforeAndAfterASwitch switches the system's layout
// to German, which swaps Y and Z, and back: their labels swap at the switch
// and are as before after the switch back, and the switch is published in
// order with the keys, after the Q pressed before it and before its release
// after. German prints q on Q's place, as the layout before does. It skips
// where the layout before prints no y and z on them.
func testLabelsFollowTheLayoutBeforeAndAfterASwitch(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(testWindow)
	y, z, q := h.label(input.KeyY), h.label(input.KeyZ), h.label(input.KeyQ)
	if y != 'y' || z != 'z' {
		t.Skipf("Y and Z are labelled %q and %q, want a layout printing y and z on them to switch from", y, z)
	}
	h.key(window, input.KeyQ, 0, true, false)
	h.pump(nil)
	if published, want := h.takeInput(), []any{input.KeyEvent{Window: window, Key: input.KeyQ, Pressed: true, Label: q}}; !slices.Equal(published, want) {
		t.Fatalf("the press before the switch published %v, want %v", published, want)
	}

	h.switchLayout(window, true)
	switchedBack := false
	t.Cleanup(func() {
		if !switchedBack {
			RunOnMainThread(func() { driver.SwitchLayout(window, false) })
		}
	})
	h.pumpUntilLayoutChanged()
	if y, z := h.label(input.KeyY), h.label(input.KeyZ); y != 'z' || z != 'y' {
		t.Errorf("after the switch Y and Z are labelled %q and %q, want 'z' and 'y'", y, z)
	}
	h.key(window, input.KeyQ, 0, false, false)
	h.pump(nil)
	if published, want := h.takeInput(), []any{input.KeyEvent{Window: window, Key: input.KeyQ, Label: q}}; !slices.Equal(published, want) {
		t.Errorf("the release after the switch published %v, want %v", published, want)
	}

	switchedBack = true
	h.switchLayout(window, false)
	h.pumpUntilLayoutChanged()
	if y, z := h.label(input.KeyY), h.label(input.KeyZ); y != 'y' || z != 'z' {
		t.Errorf("after the switch back Y and Z are labelled %q and %q, want 'y' and 'z'", y, z)
	}
}

// pumpUntilLayoutChanged pumps until input publishes a layout change, for 5s
// at most, failing the test on any other event of input's and when none
// came.
func (h *harness) pumpUntilLayoutChanged() {
	h.t.Helper()
	for deadline := time.Now().Add(5 * time.Second); time.Now().Before(deadline); time.Sleep(10 * time.Millisecond) {
		h.pump(nil)
		published := h.takeInput()
		for _, event := range published {
			if event != (input.LayoutChangedEvent{}) {
				h.t.Errorf("the switch published %v, want the layout changed alone", event)
			}
		}
		if len(published) > 0 {
			return
		}
	}
	h.t.Fatal("no layout change was published in 5s")
}

func testAWheelScrollsInLinesWhereThePointerIsWithTheModifiersInForce(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(testWindow)
	modifiers := input.ModifierShift | input.ModifierCapsLock
	h.key(window, input.KeyLeftShift, modifiers, true, false)
	h.pump(nil)
	h.takeInput()

	h.wheel(window, platform.Point{Y: 1}, platform.Point{X: 10, Y: 20})
	h.wheel(window, platform.Point{X: 2.5, Y: -0.2}, platform.Point{})
	h.pump(nil)

	want := []any{
		input.ScrollEvent{Window: window, Delta: platform.Point{Y: 1}, Lines: true, Position: platform.Point{X: 10, Y: 20}, Modifiers: modifiers},
		input.ScrollEvent{Window: window, Delta: platform.Point{X: 2.5, Y: -0.2}, Lines: true, Modifiers: modifiers},
	}
	if published := withoutPointerPlacing(h.takeInput()); !slices.Equal(published, want) {
		t.Errorf("the scrolls published %v, want %v", published, want)
	}
}

func testInputIsNotKeptUntilProcessInputFirstRuns(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	h.inputSkipped = true
	window := h.openWindow(testWindow)
	for _, key := range []input.Key{input.KeyA, input.KeyD, input.KeyW} {
		h.key(window, key, 0, true, false)
		h.pump(nil)
	}

	h.inputSkipped = false
	h.pump(nil)

	for _, event := range h.takeInput() {
		if event, isKey := event.(input.KeyEvent); isKey {
			t.Errorf("the first run published %v, which was made pumps before it", event)
		}
	}
	h.readInputState(func(state *input.State) {
		if state.IsHeld(input.KeyA) || state.IsHeld(input.KeyD) {
			t.Error("the first run holds a key pressed pumps before it")
		}
	})
}

func testAKeyThatGoesDownInThePumpThatLosesTheFocusIsReleased(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(testWindow)
	pressed := input.KeyEvent{Window: window, Key: input.KeyW, Pressed: true, Label: h.label(input.KeyW)}
	released := pressed
	released.Pressed = false
	released.MadeUp = true

	h.key(window, input.KeyW, 0, true, false)
	h.focus(window, false)
	h.pump(nil)

	if published, want := h.takeInput(), []any{pressed, released}; !slices.Equal(published, want) {
		t.Errorf("a press and a focus loss in one pump published %v, want %v", published, want)
	}
	h.readInputState(func(state *input.State) {
		if state.IsHeld(input.KeyW) {
			t.Error("KeyW is held after the focus loss")
		}
	})
}

// testALockedCursorsMoveKeepsThePointerInPlaceAndGivesItsDelta moves the
// mouse in a window whose cursor is locked: the pointer stays where it was,
// and the move carries the mouse's motion. Where it was is read before the
// move, as the system may move the real pointer, which a window's enter is
// placed at, as the window shows and the lock comes in force. It skips where
// the system gives the window no focus, as Windows to a test process in the
// background and a Wayland compositor to these windows, or refuses the lock.
func testALockedCursorsMoveKeepsThePointerInPlaceAndGivesItsDelta(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(shownWindow)
	h.cross(window, true)
	h.motion(window, platform.Point{X: 50, Y: 60}, platform.Point{})
	h.pump(nil)
	h.pump(func(manager *platform.WindowManager) { manager.SetCursorMode(window, platform.CursorModeLocked) })
	locked := func(manager *platform.WindowManager) bool {
		return manager.EffectiveCursorMode(window) == platform.CursorModeLocked
	}
	if !h.pumpUntil(locked) {
		t.Skip("the shown window never took the focus, or the system refused the lock")
	}
	h.takeInput()
	var position platform.Point
	h.readInputState(func(state *input.State) { position = state.PointerPosition(window) })

	h.motion(window, platform.Point{X: 160, Y: 120}, platform.Point{X: 3, Y: -4})
	h.pump(nil)

	stillLocked := false
	h.pump(func(manager *platform.WindowManager) { stillLocked = locked(manager) })
	if !stillLocked {
		t.Skip("another window took the focus, and the lock with it, while the move was pumped")
	}
	moves := slices.DeleteFunc(h.takeInput(), func(event any) bool {
		_, isMove := event.(input.PointerMoveEvent)
		return !isMove
	})
	want := []any{input.PointerMoveEvent{Window: window, Position: position, Delta: platform.Point{X: 3, Y: -4}}}
	if !slices.Equal(moves, want) {
		t.Errorf("the locked move published %v, want %v", moves, want)
	}
}

// testAKeyHeldAsTheFocusedWindowGoesAwayIsPressedAfreshAfterIt closes the
// focused window while a key is held there: input releases it, made up, and
// its next press in another window is a press, not a repeat. On the desktop
// a window goes away only at the application's close, the user's close being
// a request.
func testAKeyHeldAsTheFocusedWindowGoesAwayIsPressedAfreshAfterIt(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window, next := h.openWindow(testWindow), h.openWindow(testWindow)
	h.focus(window, true)
	h.key(window, input.KeyW, 0, true, false)
	h.pump(nil)
	h.takeInput()
	label := h.label(input.KeyW)

	h.pump(func(manager *platform.WindowManager) { manager.Close(window) })

	if published := h.takePublished(); !slices.Equal(published, []any{platform.WindowClosedEvent{Window: window}}) {
		t.Errorf("the close published %v, want the window closed", published)
	}
	want := []any{input.KeyEvent{Window: window, Key: input.KeyW, MadeUp: true, Label: label}}
	if published := h.takeInput(); !slices.Equal(published, want) {
		t.Errorf("the window going away published %v, want %v", published, want)
	}

	h.key(next, input.KeyW, 0, true, false)
	h.pump(nil)
	want = []any{input.KeyEvent{Window: next, Key: input.KeyW, Pressed: true, Label: label}}
	if published := h.takeInput(); !slices.Equal(published, want) {
		t.Errorf("the press after it published %v, want %v", published, want)
	}
}

func testAKeyHeldAtAFocusLossIsPressedAfreshAfterIt(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(testWindow)
	h.key(window, input.KeyW, 0, true, false)
	h.pump(nil)
	h.focus(window, false)
	h.pump(nil)
	h.takeInput()

	h.key(window, input.KeyW, 0, true, false)
	h.pump(nil)

	want := []any{input.KeyEvent{Window: window, Key: input.KeyW, Pressed: true, Label: h.label(input.KeyW)}}
	if published := h.takeInput(); !slices.Equal(published, want) {
		t.Errorf("the press after the focus loss published %v, want %v", published, want)
	}
}

// An input method's composition and candidates, and the dead keys and
// Compose a layout types through, are the system's, which no test drives
// unattended: that typing through them commits text into a field, and that
// the candidates show beside it, wants a person at the keyboard. The tests
// below check what the system shows: whether its text input is on in each
// window, the area it holds for the input method, and that the text
// committed reaches input character by character.

// testTypedTextIsReportedACharacterAtATimeInOrderWithTheKeys interleaves the
// keys and the text committed while a text field is edited, a character at
// a time, as a layout types it. The key pressed is F2, which types nothing
// on any system: a letter's own character would join the text made where
// the driver's key reaches the system's keymap, as on Wayland and X11.
func testTypedTextIsReportedACharacterAtATimeInOrderWithTheKeys(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(testWindow)
	h.editTextFields(func(fields input.WriteEditedTextFields) { fields.SetEdited(window, true) })
	h.takeInput()
	label := h.label(input.KeyF2)

	h.key(window, input.KeyF2, 0, true, false)
	h.text(window, "é")
	h.key(window, input.KeyF2, 0, false, false)
	h.text(window, "a😀")
	h.pump(nil)

	want := []any{
		input.KeyEvent{Window: window, Key: input.KeyF2, Pressed: true, Label: label},
		input.TextEvent{Window: window, Char: 'é'},
		input.KeyEvent{Window: window, Key: input.KeyF2, Label: label},
		input.TextEvent{Window: window, Char: 'a'},
		input.TextEvent{Window: window, Char: '😀'},
	}
	if published := h.takeInput(); !slices.Equal(published, want) {
		t.Errorf("the typing published %v, want %v", published, want)
	}
}

func testTextInputIsOnOnlyInAWindowWhileATextFieldIsEditedThere(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	edited, other := h.openWindow(testWindow), h.openWindow(testWindow)
	isOn := func(window platform.Window) bool {
		t.Helper()
		on, _, _ := h.textInput(window)
		return on
	}
	if isOn(edited) || isOn(other) {
		t.Fatal("the system's text input is on in a window opened, before any text field is edited")
	}

	h.editTextFields(func(fields input.WriteEditedTextFields) { fields.SetEdited(edited, true) })
	if editedOn, otherOn := isOn(edited), isOn(other); !editedOn || otherOn {
		t.Errorf("while a field is edited in the first window the system's text input is on %v there and %v in the other, want on there alone", editedOn, otherOn)
	}

	h.editTextFields(func(fields input.WriteEditedTextFields) { fields.SetEdited(edited, false) })
	if isOn(edited) {
		t.Error("the system's text input is on after editing stopped")
	}
}

func testAWindowClosedWhileATextFieldIsEditedClosesAsAnyOther(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(testWindow)
	h.editTextFields(func(fields input.WriteEditedTextFields) { fields.SetEdited(window, true) })

	h.pump(func(manager *platform.WindowManager) { manager.Close(window) })
	h.pump(nil)
	if published := h.takePublished(); !slices.Equal(published, []any{platform.WindowClosedEvent{Window: window}}) {
		t.Errorf("closing a window edited published %v, want it closed", published)
	}
}

func testCommittedTextIsPublishedCharacterByCharacter(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(testWindow)
	h.editTextFields(func(fields input.WriteEditedTextFields) { fields.SetEdited(window, true) })
	h.takeInput()

	// A layout types "é" through a dead key, and an input method commits
	// "日本" at once.
	h.text(window, "a")
	h.text(window, "é")
	h.text(window, "日本")
	h.pump(nil)

	want := []any{
		input.TextEvent{Window: window, Char: 'a'},
		input.TextEvent{Window: window, Char: 'é'},
		input.TextEvent{Window: window, Char: '日'},
		input.TextEvent{Window: window, Char: '本'},
	}
	if published := h.takeInput(); !slices.Equal(published, want) {
		t.Errorf("the text committed published %v, want %v", published, want)
	}
}

func testTheInputMethodsAreaIsTheEditedFieldsUntilEditingStops(t *testing.T, driver Driver) {
	h := newHarness(t, driver)
	h.spawn(nil)
	window := h.openWindow(testWindow)
	field := platform.Rect{X: 40, Y: 60, Width: 120, Height: 24}
	const cursor = 30

	h.editTextFields(func(fields input.WriteEditedTextFields) {
		fields.SetEdited(window, true)
		fields.SetArea(window, field, cursor)
	})
	_, area, areaCursor := h.textInput(window)
	if !coversWithinAPoint(area, field) || areaCursor < cursor-1 || areaCursor > cursor+1 {
		t.Errorf("the input method's area is %+v with its cursor at %d, want %+v at %d, to a point", area, areaCursor, field, cursor)
	}

	moved := platform.Rect{X: 10, Y: 100, Width: 200, Height: 30}
	h.editTextFields(func(fields input.WriteEditedTextFields) { fields.SetArea(window, moved, 0) })
	if _, area, areaCursor := h.textInput(window); !coversWithinAPoint(area, moved) || areaCursor > 1 {
		t.Errorf("after the field moved the input method's area is %+v with its cursor at %d, want %+v at 0, to a point", area, areaCursor, moved)
	}

	h.editTextFields(func(fields input.WriteEditedTextFields) { fields.SetEdited(window, false) })
	if _, area, areaCursor := h.textInput(window); area != (platform.Rect{}) || areaCursor != 0 {
		t.Errorf("after editing stopped the input method's area is %+v with its cursor at %d, want none", area, areaCursor)
	}
}

// coversWithinAPoint answers whether area covers field, each of its edges
// within a point of field's: a system may hold the area in whole units of
// its own, one of them a point of window space or less at a scale of 1 or
// more.
func coversWithinAPoint(area, field platform.Rect) bool {
	within := func(outer, inner float32) bool { return outer-inner >= 0 && outer-inner <= 1 }
	return within(field.X, area.X) && within(field.Y, area.Y) &&
		within(area.X+area.Width, field.X+field.Width) && within(area.Y+area.Height, field.Y+field.Height)
}
