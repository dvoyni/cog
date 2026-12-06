//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl3_test

import (
	"slices"
	"sync"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/sdl3"
	"github.com/dvoyni/cog/plugins/sdl3/internal/sdl"
)

// readInputState runs read over input's State under its read lock, ticking
// the main thread until it has run.
func (h *harness) readInputState(read func(state *input.State)) {
	h.t.Helper()
	h.readState = read
	publishAndWait(h, readStateEvent{})
}

// label answers input's State's label of key.
func (h *harness) label(key input.Key) rune {
	h.t.Helper()
	var label rune
	h.readInputState(func(state *input.State) { label = state.Label(key) })
	return label
}

// takeInput answers input's events recorded since its last call.
func (h *harness) takeInput() []any {
	return h.take(&h.inputPublished)
}

// pushed runs push on the main thread, failing the test unless each event it
// pushed was taken, then pumps.
func (h *harness) pushed(push func() bool) {
	h.t.Helper()
	var taken bool
	onMainThread(func() { taken = push() })
	if !taken {
		h.t.Fatal("SDL took no event pushed, or its window is not open")
	}
	h.pump(nil)
}

func TestThePointerIsFollowedAcrossTwoWindows(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	first, second := h.openWindow(testWindow), h.openWindow(testWindow)

	// SDL's mouse state, which places the pointer as it enters, is the real
	// pointer's, so the positions are checked after a move.
	h.pushed(func() bool {
		return sdl3.PushMouseCrossing(h.plugin, first, true) &&
			sdl3.PushMouseMotion(h.plugin, first, 0, platform.Point{X: 30, Y: 40}, platform.Point{}) &&
			sdl3.PushMouseCrossing(h.plugin, first, false) &&
			sdl3.PushMouseCrossing(h.plugin, second, true) &&
			sdl3.PushMouseMotion(h.plugin, second, 0, platform.Point{X: 5, Y: 6}, platform.Point{})
	})
	published := h.takeInput()
	if len(published) != 5 || published[0] != (input.PointerEnterEvent{Window: first}) || published[2] != (input.PointerLeaveEvent{Window: first}) || published[3] != (input.PointerEnterEvent{Window: second}) {
		t.Fatalf("the pointer's crossing published %v, want the first window entered, moved in and left, then the second entered and moved in", published)
	}
	for index, window := range map[int]platform.Window{1: first, 4: second} {
		if move, isMove := published[index].(input.PointerMoveEvent); !isMove || move.Window != window {
			t.Errorf("the pointer's crossing published %v at %d, want a move in %v", published[index], index, window)
		}
	}

	h.pushed(func() bool {
		return sdl3.PushMouseMotion(h.plugin, second, 0, platform.Point{X: 7, Y: 8}, platform.Point{X: 2, Y: 2})
	})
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

func TestAButtonIsPressedAndReleasedWhereThePointerIsWithTheLastKeysModifiers(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(testWindow)
	shift := input.KeyEvent{Window: window, Key: input.KeyLeftShift, Pressed: true, Modifiers: input.ModifierShift, Label: h.label(input.KeyLeftShift)}

	h.pushed(func() bool {
		return sdl3.PushKey(h.plugin, window, sdl.ScancodeLShift, sdl.KmodShift, true, false) &&
			sdl3.PushMouseButton(h.plugin, window, 0, sdl.ButtonRight, true, platform.Point{X: 10, Y: 20}) &&
			sdl3.PushMouseButton(h.plugin, window, 0, sdl.ButtonRight, false, platform.Point{X: 30, Y: 40}) &&
			sdl3.PushMouseButton(h.plugin, window, 0, 0, true, platform.Point{}) &&
			sdl3.PushMouseButton(h.plugin, window, 0, sdl.ButtonX2+1, true, platform.Point{})
	})

	want := []any{
		shift,
		input.KeyEvent{Window: window, Key: input.KeyMouseRight, Pressed: true, Modifiers: input.ModifierShift, Position: platform.Point{X: 10, Y: 20}},
		input.KeyEvent{Window: window, Key: input.KeyMouseRight, Modifiers: input.ModifierShift, Position: platform.Point{X: 30, Y: 40}},
	}
	if published := h.takeInput(); !slices.Equal(published, want) {
		t.Errorf("Shift and a click published %v, want %v", published, want)
	}
	h.pump(nil)
	if published := h.takeInput(); len(published) != 0 {
		t.Errorf("a later pump published %v, want nothing", published)
	}
}

func TestEachButtonIsTheMousesKeyOfItsPlace(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(testWindow)
	buttons := map[uint8]input.Key{sdl.ButtonLeft: input.KeyMouseLeft, sdl.ButtonMiddle: input.KeyMouseMiddle, sdl.ButtonRight: input.KeyMouseRight, sdl.ButtonX1: input.KeyMouse4, sdl.ButtonX2: input.KeyMouse5}

	for button, key := range buttons {
		h.pushed(func() bool { return sdl3.PushMouseButton(h.plugin, window, 0, button, true, platform.Point{}) })
		want := []any{input.KeyEvent{Window: window, Key: key, Pressed: true}}
		if published := h.takeInput(); !slices.Equal(published, want) {
			t.Errorf("SDL's button %d published %v, want %v", button, published, want)
		}
	}
}

// TestTouchAndAPenDriveTheMouse checks that the mouse SDL makes up from touch
// and from a pen is reported as the mouse, which the design leaves with no
// pointer kind of its own.
func TestTouchAndAPenDriveTheMouse(t *testing.T) {
	for name, which := range map[string]sdl.MouseID{"touch": sdl.TouchMouseID, "pen": sdl.PenMouseID} {
		t.Run(name, func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawn(nil)
			window := h.openWindow(testWindow)
			h.pushed(func() bool {
				return sdl3.PushMouseMotion(h.plugin, window, 0, platform.Point{X: 1, Y: 2}, platform.Point{})
			})
			h.takeInput()

			h.pushed(func() bool {
				return sdl3.PushMouseMotion(h.plugin, window, which, platform.Point{X: 10, Y: 20}, platform.Point{X: 9, Y: 18}) &&
					sdl3.PushMouseButton(h.plugin, window, which, sdl.ButtonLeft, true, platform.Point{X: 10, Y: 20}) &&
					sdl3.PushMouseButton(h.plugin, window, which, sdl.ButtonLeft, false, platform.Point{X: 10, Y: 20})
			})

			want := []any{
				input.PointerMoveEvent{Window: window, Position: platform.Point{X: 10, Y: 20}, Delta: platform.Point{X: 9, Y: 18}},
				input.KeyEvent{Window: window, Key: input.KeyMouseLeft, Pressed: true, Position: platform.Point{X: 10, Y: 20}},
				input.KeyEvent{Window: window, Key: input.KeyMouseLeft, Position: platform.Point{X: 10, Y: 20}},
			}
			if published := h.takeInput(); !slices.Equal(published, want) {
				t.Errorf("the %s's touch published %v, want %v", name, published, want)
			}
			h.readInputState(func(state *input.State) {
				if state.PointerKind(window) != input.PointerKindMouse {
					t.Errorf("the %s drove the pointer as %v, want the mouse", name, state.PointerKind(window))
				}
			})
		})
	}
}

// keyPlaces are scancodes by USB's numbering, as the system reports them, and
// the key at each one's place on a US keyboard.
var keyPlaces = map[sdl.Scancode]input.Key{
	4: input.KeyA, 26: input.KeyW, 39: input.Key0, 40: input.KeyEnter, 49: input.KeyBackslash, 50: input.KeyBackslash,
	58: input.KeyF1, 83: input.KeyNumLock, 98: input.KeyNumpad0, 100: input.KeyIntlBackslash, 101: input.KeyContextMenu,
	115: input.KeyF24, 137: input.KeyIntlYen, 224: input.KeyLeftControl, 230: input.KeyRightAlt, 231: input.KeyRightSuper,
	282: input.KeyBrowserBack, 0: input.KeyUnknown, 135: input.KeyUnknown, 511: input.KeyUnknown,
}

func TestEachKeyIsReportedByItsPlace(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(testWindow)

	h.pushed(func() bool {
		for scancode := range sdl.ScancodeCount {
			if !sdl3.PushKey(h.plugin, window, scancode, sdl.KmodNone, true, false) || !sdl3.PushKey(h.plugin, window, scancode, sdl.KmodNone, false, false) {
				return false
			}
		}
		return true
	})

	published := h.takeInput()
	if len(published) != 2*int(sdl.ScancodeCount) {
		t.Fatalf("%d keys pressed and released published %d events, want %d", sdl.ScancodeCount, len(published), 2*sdl.ScancodeCount)
	}
	reported := map[input.Key]bool{}
	h.readInputState(func(state *input.State) {
		for index, event := range published {
			key, _ := event.(input.KeyEvent)
			want := input.KeyEvent{Window: window, Key: key.Key, Pressed: index%2 == 0, Label: state.Label(key.Key)}
			if wantKey, placed := keyPlaces[sdl.Scancode(index/2)]; placed {
				want.Key, want.Label = wantKey, state.Label(wantKey)
			}
			if event != want {
				t.Errorf("scancode %d published %v, want %v", index/2, event, want)
			}
			reported[key.Key] = true
		}
	})
	for key := input.KeyA; key < input.KeyMouseLeft; key++ {
		if !reported[key] {
			t.Errorf("no scancode reported %v", key)
		}
	}
}

func TestAKeyPressedAgainWhileHeldIsARepeat(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(testWindow)
	mod := sdl.KmodShift | sdl.KmodCaps
	pressed := input.KeyEvent{Window: window, Key: input.KeyW, Pressed: true, Modifiers: input.ModifierShift | input.ModifierCapsLock, Label: h.label(input.KeyW)}
	repeated := pressed
	repeated.Repeat = true
	released := pressed
	released.Pressed = false

	h.pushed(func() bool {
		return sdl3.PushKey(h.plugin, window, sdl.ScancodeW, mod, true, false) && sdl3.PushKey(h.plugin, window, sdl.ScancodeW, mod, true, true)
	})

	if published, want := h.takeInput(), []any{pressed, repeated}; !slices.Equal(published, want) {
		t.Errorf("a press and a repeat published %v, want %v", published, want)
	}
	h.readInputState(func(state *input.State) {
		if !state.IsHeld(input.KeyW) || !state.JustPressed(input.KeyW) {
			t.Errorf("KeyW is held %v and just pressed %v, want both", state.IsHeld(input.KeyW), state.JustPressed(input.KeyW))
		}
	})

	h.pushed(func() bool {
		return sdl3.PushKey(h.plugin, window, sdl.ScancodeW, mod, true, true) &&
			sdl3.PushKey(h.plugin, window, sdl.ScancodeW, mod, false, false) &&
			sdl3.PushKey(h.plugin, window, sdl.ScancodeW, mod, true, false)
	})

	if published, want := h.takeInput(), []any{repeated, released, pressed}; !slices.Equal(published, want) {
		t.Errorf("a repeat, a release and a press published %v, want %v", published, want)
	}
}

func TestEachModifierIsReportedWithTheKeys(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(testWindow)
	modifiers := map[sdl.Keymod]input.Modifiers{
		sdl.KmodShift: input.ModifierShift, sdl.KmodCtrl: input.ModifierControl, sdl.KmodAlt: input.ModifierAlt,
		sdl.KmodGUI: input.ModifierSuper, sdl.KmodCaps: input.ModifierCapsLock, sdl.KmodNum: input.ModifierNumLock,
	}

	for mod, modifier := range modifiers {
		// One side of each pair is in force alone, as when one key is held.
		side := mod & (mod >> 1)
		if side == 0 {
			side = mod
		}
		h.pushed(func() bool {
			return sdl3.PushKey(h.plugin, window, sdl.ScancodeA, side, true, false) && sdl3.PushKey(h.plugin, window, sdl.ScancodeA, side, false, false)
		})
		published := h.takeInput()
		if len(published) != 2 || published[0].(input.KeyEvent).Modifiers != modifier || published[1].(input.KeyEvent).Modifiers != modifier {
			t.Errorf("a key with SDL's modifiers %#x published %v, want it pressed and released with %v", side, published, modifier)
		}
	}
}

func TestEveryLetterKeyIsLabelledByTheLayoutAndEnterAndTheMouseAreNot(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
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

func TestALayoutChangeIsPublishedInOrderWithTheKeys(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(testWindow)
	label := h.label(input.KeyQ)

	h.pushed(func() bool {
		return sdl3.PushKey(h.plugin, window, sdl.ScancodeQ, sdl.KmodNone, true, false) &&
			sdl3.PushKeymapChanged() &&
			sdl3.PushKey(h.plugin, window, sdl.ScancodeQ, sdl.KmodNone, false, false)
	})

	want := []any{
		input.KeyEvent{Window: window, Key: input.KeyQ, Pressed: true, Label: label},
		input.LayoutChangedEvent{},
		input.KeyEvent{Window: window, Key: input.KeyQ, Label: label},
	}
	if published := h.takeInput(); !slices.Equal(published, want) {
		t.Errorf("a press, a layout change and a release published %v, want %v", published, want)
	}
}

// TestLabelsFollowTheLayoutBeforeAndAfterASwitch switches the system's layout
// to German, which swaps Y and Z, and back, where the system lets a test do
// it alone: their labels swap at the switch and are as before after the
// switch back.
func TestLabelsFollowTheLayoutBeforeAndAfterASwitch(t *testing.T) {
	if !onASwitchableLayout(t) {
		return
	}
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(testWindow)
	var native platform.NativeHandle
	h.pump(func(manager *platform.WindowManager) { native = manager.Native(window) })
	y, z := h.label(input.KeyY), h.label(input.KeyZ)
	if y != 'y' || z != 'z' {
		t.Skipf("Y and Z are labelled %q and %q, want a layout printing y and z on them to switch from", y, z)
	}

	restore := sync.OnceFunc(switchToGermanLayout(t, native))
	defer restore()
	h.pumpUntilLayoutChanged()
	if y, z := h.label(input.KeyY), h.label(input.KeyZ); y != 'z' || z != 'y' {
		t.Errorf("after the switch Y and Z are labelled %q and %q, want 'z' and 'y'", y, z)
	}

	restore()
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
	deadline := time.Now().Add(5 * time.Second)
	for time.Now().Before(deadline) {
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
		time.Sleep(10 * time.Millisecond)
	}
	h.t.Fatal("no layout change was published in 5s")
}

func TestAWheelScrollsInLinesDownForTowardTheUserWhereThePointerIsWithTheLastKeysModifiers(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(testWindow)
	h.pushed(func() bool {
		return sdl3.PushKey(h.plugin, window, sdl.ScancodeLShift, sdl.KmodShift|sdl.KmodCaps, true, false)
	})
	h.takeInput()

	h.pushed(func() bool {
		return sdl3.PushMouseWheel(h.plugin, window, 0, -1, platform.Point{X: 10, Y: 20.5}) &&
			sdl3.PushMouseWheel(h.plugin, window, 2.5, 0.25, platform.Point{})
	})

	want := []any{
		input.ScrollEvent{Window: window, Delta: platform.Point{Y: 1}, Lines: true, Position: platform.Point{X: 10, Y: 20.5}, Modifiers: input.ModifierShift | input.ModifierCapsLock},
		input.ScrollEvent{Window: window, Delta: platform.Point{X: 2.5, Y: -0.25}, Lines: true, Modifiers: input.ModifierShift | input.ModifierCapsLock},
	}
	if published := h.takeInput(); !slices.Equal(published, want) {
		t.Errorf("the scrolls published %v, want %v", published, want)
	}
}

func TestInputIsNotKeptUntilProcessInputFirstRuns(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	h.inputSkipped = true
	window := h.openWindow(testWindow)
	for _, scancode := range []sdl.Scancode{sdl.ScancodeA, sdl.ScancodeD, sdl.ScancodeW} {
		h.pushed(func() bool { return sdl3.PushKey(h.plugin, window, scancode, sdl.KmodNone, true, false) })
	}

	h.inputSkipped = false
	h.pump(nil)

	for _, event := range h.takeInput() {
		if event, isKey := event.(input.KeyEvent); isKey {
			t.Errorf("the first run published %v, which was polled pumps before it", event)
		}
	}
	h.readInputState(func(state *input.State) {
		if state.IsHeld(input.KeyA) || state.IsHeld(input.KeyD) {
			t.Error("the first run holds a key pressed pumps before it")
		}
	})
}

func TestAKeyThatGoesDownInThePumpThatLosesTheFocusIsReleased(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(testWindow)
	pressed := input.KeyEvent{Window: window, Key: input.KeyW, Pressed: true, Label: h.label(input.KeyW)}
	released := pressed
	released.Pressed = false
	released.MadeUp = true

	h.pushed(func() bool {
		return sdl3.PushKey(h.plugin, window, sdl.ScancodeW, sdl.KmodNone, true, false) && sdl3.ReportFocus(h.plugin, window, false)
	})

	if published, want := h.takeInput(), []any{pressed, released}; !slices.Equal(published, want) {
		t.Errorf("a press and a focus loss in one pump published %v, want %v", published, want)
	}
	h.readInputState(func(state *input.State) {
		if state.IsHeld(input.KeyW) {
			t.Error("KeyW is held after the focus loss")
		}
	})
}

// TestALockedCursorsMoveKeepsThePointerInPlaceAndGivesItsDelta moves the
// mouse in a window whose cursor is locked: the pointer stays where it was,
// and the move carries the mouse's motion. Where it was is read before the
// move, as the system may move the real pointer, which SDL places a window's
// enter at, as the window shows and the lock comes in force. It skips where
// the system gives the window no focus, as Windows to a test process in the
// background and a Wayland compositor to these windows, or refuses the lock.
func TestALockedCursorsMoveKeepsThePointerInPlaceAndGivesItsDelta(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(shownWindow)
	h.pushed(func() bool {
		return sdl3.PushMouseCrossing(h.plugin, window, true) &&
			sdl3.PushMouseMotion(h.plugin, window, 0, platform.Point{X: 50, Y: 60}, platform.Point{})
	})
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

	h.pushed(func() bool {
		return sdl3.PushMouseMotion(h.plugin, window, 0, platform.Point{X: 160, Y: 120}, platform.Point{X: 3, Y: -4})
	})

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

// TestAKeyHeldAsTheFocusedWindowGoesAwayIsPressedAfreshAfterIt closes the
// focused window while a key is held there: input releases it, made up, and
// its next press in another window is a press, not a repeat. On the desktop
// a window goes away only at the application's close, SDL closing none by
// itself.
func TestAKeyHeldAsTheFocusedWindowGoesAwayIsPressedAfreshAfterIt(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window, next := h.openWindow(testWindow), h.openWindow(testWindow)
	h.pushed(func() bool {
		return sdl3.ReportFocus(h.plugin, window, true) && sdl3.PushKey(h.plugin, window, sdl.ScancodeW, sdl.KmodNone, true, false)
	})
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

	h.pushed(func() bool { return sdl3.PushKey(h.plugin, next, sdl.ScancodeW, sdl.KmodNone, true, false) })
	want = []any{input.KeyEvent{Window: next, Key: input.KeyW, Pressed: true, Label: label}}
	if published := h.takeInput(); !slices.Equal(published, want) {
		t.Errorf("the press after it published %v, want %v", published, want)
	}
}

func TestAKeyHeldAtAFocusLossIsPressedAfreshAfterIt(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(testWindow)
	h.pushed(func() bool { return sdl3.PushKey(h.plugin, window, sdl.ScancodeW, sdl.KmodNone, true, false) })
	h.pushed(func() bool { return sdl3.ReportFocus(h.plugin, window, false) })
	h.takeInput()

	h.pushed(func() bool { return sdl3.PushKey(h.plugin, window, sdl.ScancodeW, sdl.KmodNone, true, false) })

	want := []any{input.KeyEvent{Window: window, Key: input.KeyW, Pressed: true, Label: h.label(input.KeyW)}}
	if published := h.takeInput(); !slices.Equal(published, want) {
		t.Errorf("the press after the focus loss published %v, want %v", published, want)
	}
}

// TestTypedTextIsReportedACharacterAtATimeInOrderWithTheKeys interleaves the
// keys and the text SDL polls while a text field is edited, a character at a
// time, as SDL sends them.
func TestTypedTextIsReportedACharacterAtATimeInOrderWithTheKeys(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil)
	window := h.openWindow(testWindow)
	h.editTextFields(func(fields input.WriteEditedTextFields) { fields.SetEdited(window, true) })
	h.takeInput()
	label := h.label(input.KeyE)

	h.pushed(func() bool {
		return sdl3.PushKey(h.plugin, window, sdl.ScancodeE, sdl.KmodNone, true, false) &&
			sdl3.PushText(h.plugin, window, "é") &&
			sdl3.PushKey(h.plugin, window, sdl.ScancodeE, sdl.KmodNone, false, false) &&
			sdl3.PushText(h.plugin, window, "a😀")
	})

	want := []any{
		input.KeyEvent{Window: window, Key: input.KeyE, Pressed: true, Label: label},
		input.TextEvent{Window: window, Char: 'é'},
		input.KeyEvent{Window: window, Key: input.KeyE, Label: label},
		input.TextEvent{Window: window, Char: 'a'},
		input.TextEvent{Window: window, Char: '😀'},
	}
	if published := h.takeInput(); !slices.Equal(published, want) {
		t.Errorf("the typing published %v, want %v", published, want)
	}
}
