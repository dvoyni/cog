package input

import (
	"fmt"
	"iter"
	"slices"

	"github.com/dvoyni/cog/plugins/platform"
)

// state is State, the resource.
type state struct {
	// keyboardMouse holds the keyboard's and mouse's keys.
	keyboardMouse keyLevels
	// agentKeys holds the keys of keyboardMouse held that the agent pressed,
	// which only its own release ends.
	agentKeys keySet
	// gamepads holds every gamepad connected, and those that disconnected
	// during the last run, in the order they connected.
	gamepads []gamepadState
	// gamepadsAtRest is whether the last run had windows and none with the
	// focus, so no gamepad button is held and the axes read at rest, but the
	// keyboard gamepad's, which follow its keys, and the agent's, which stay
	// as the agent left them.
	gamepadsAtRest bool
	// pointers holds the pointer of every window platform's window state knew
	// at the last run, in the order they were opened.
	pointers []windowPointer
	// labels holds each Key's label in the current layout.
	labels [keyCount]rune
}

// IsHeld answers whether key is held down, a gamepad button on any gamepad.
func (s *state) IsHeld(key Key) bool {
	if key.IsGamepadButton() {
		return s.IsGamepadHeld(Gamepad{}, key)
	}
	return s.keyboardMouse.held.has(key)
}

// JustPressed answers whether key went down during the last ProcessInput run, a
// gamepad button on any gamepad, whether or not another held it; a repeat is no
// press. A key pressed and released in that one run answers true here and in
// JustReleased, and is not held. It is correct only in the update that ran
// ProcessInput: see State.
func (s *state) JustPressed(key Key) bool {
	if key.IsGamepadButton() {
		return s.GamepadJustPressed(Gamepad{}, key)
	}
	return s.keyboardMouse.pressed.has(key)
}

// JustReleased answers whether key went up during the last ProcessInput run, a
// release on focus loss included, a gamepad button on any gamepad, whether or
// not another still holds it. It is correct only in the update that ran
// ProcessInput: see State.
func (s *state) JustReleased(key Key) bool {
	if key.IsGamepadButton() {
		return s.GamepadJustReleased(Gamepad{}, key)
	}
	return s.keyboardMouse.released.has(key)
}

// Label answers the character the current layout prints on key, unshifted,
// or 0: for a key that prints none, a mouse or gamepad button, or with no
// KeyboardMouseSocket bound. What a bindings screen shows for KeyQ is 'a' on
// a French layout. The table is filled on the first ProcessInput run and
// rebuilt when the layout changes, as LayoutChangedEvent tells.
func (s *state) Label(key Key) rune {
	if !key.isValid() {
		return 0
	}
	return s.labels[key]
}

// PointerPosition answers where the pointer last was in window, in its
// window space: inside it, or outside while it captured a drag. A window the
// pointer never entered nor moved in answers the zero Point.
func (s *state) PointerPosition(window platform.Window) platform.Point {
	return s.pointer(window).position
}

// IsPointerInside answers whether the pointer is over window, which one that
// HiddenPointers hides never is, nor a finger mouse's with its finger up.
func (s *state) IsPointerInside(window platform.Window) bool {
	pointer := s.pointer(window)
	return pointer.isInside()
}

// PointerKind answers what drove the pointer in window last: touch for a
// finger mouse, and a mouse for a window nothing drove yet.
func (s *state) PointerKind(window platform.Window) PointerKind {
	return s.pointer(window).kind
}

// Gamepads answers every gamepad connected, in the order they connected. It is
// iterated under the lock the State is read under.
func (s *state) Gamepads() iter.Seq[Gamepad] {
	return func(yield func(Gamepad) bool) {
		for index := range s.gamepads {
			if s.gamepads[index].connected && !yield(s.gamepads[index].gamepad) {
				return
			}
		}
	}
}

// IsGamepadConnected answers whether gamepad is connected, or, for the zero
// Gamepad, whether any is.
func (s *state) IsGamepadConnected(gamepad Gamepad) bool {
	return s.containsGamepad(gamepad, func(candidate *gamepadState) bool { return candidate.connected })
}

// GamepadName answers what gamepad calls itself, such as "Xbox Controller", or
// empty for one not connected and for the zero Gamepad.
func (s *state) GamepadName(gamepad Gamepad) string {
	if found := s.findGamepad(gamepad); found != nil {
		return found.name
	}
	return ""
}

// GamepadType answers what is printed on gamepad's buttons, or
// GamepadTypeUnknown for one not connected and for the zero Gamepad.
func (s *state) GamepadType(gamepad Gamepad) GamepadType {
	if found := s.findGamepad(gamepad); found != nil {
		return found.gamepadType
	}
	return GamepadTypeUnknown
}

// IsGamepadHeld answers whether gamepad, or, for the zero Gamepad, any, holds
// key, a gamepad button, down. None is held while there are windows and none has
// the focus, and one still down when the focus returns stays released until it
// is pressed again. The keyboard gamepad's are held as its keys are, which a loss
// of the focus releases, and the agent's until the agent releases them.
func (s *state) IsGamepadHeld(gamepad Gamepad, key Key) bool {
	return s.containsGamepad(gamepad, func(candidate *gamepadState) bool { return candidate.buttons.held.has(key) })
}

// GamepadJustPressed answers whether key, a gamepad button, went down on
// gamepad, or, for the zero Gamepad, on any, during the last ProcessInput run. A
// gamepad that disconnected in that run still answers. It is correct only in the
// update that ran ProcessInput: see State.
func (s *state) GamepadJustPressed(gamepad Gamepad, key Key) bool {
	return s.containsGamepad(gamepad, func(candidate *gamepadState) bool { return candidate.buttons.pressed.has(key) })
}

// GamepadJustReleased answers whether key, a gamepad button, went up on gamepad,
// or, for the zero Gamepad, on any, during the last ProcessInput run, a release
// on focus loss or disconnection included. A gamepad that disconnected in that
// run still answers. It is correct only in the update that ran ProcessInput: see
// State.
func (s *state) GamepadJustReleased(gamepad Gamepad, key Key) bool {
	return s.containsGamepad(gamepad, func(candidate *gamepadState) bool { return candidate.buttons.released.has(key) })
}

// GamepadAxis answers where axis is on gamepad, or, for the zero Gamepad, the
// value furthest from rest of any, and 0 for one not connected. The value is as
// its source reports it: a stick let go rarely reads exactly 0, and the dead
// zone is the game's to choose. Every axis but the keyboard gamepad's and the
// agent's reads 0 while there are windows and none has the focus.
func (s *state) GamepadAxis(gamepad Gamepad, axis GamepadAxis) float32 {
	var furthest float32
	if !axis.isValid() {
		return furthest
	}
	for index := range s.gamepads {
		candidate := &s.gamepads[index]
		if s.gamepadsAtRest && candidate.isFromSocket() {
			continue
		}
		if value := candidate.axes[axis]; (gamepad == Gamepad{} || gamepad == candidate.gamepad) && max(value, -value) > max(furthest, -furthest) {
			furthest = value
		}
	}
	return furthest
}

// startRun forgets the edges of the run before, and the gamepads that
// disconnected in it.
func (s *state) startRun() {
	s.keyboardMouse.clearEdges()
	s.gamepads = slices.DeleteFunc(s.gamepads, func(gamepad gamepadState) bool { return !gamepad.connected })
	for index := range s.gamepads {
		s.gamepads[index].buttons.clearEdges()
	}
}

// rebuildLabels asks keyboardMouse for the label of every keyboard key.
func (s *state) rebuildLabels(keyboardMouse KeyboardMouseSocket) {
	for key := KeyUnknown + 1; key.isKeyboardKey(); key++ {
		s.labels[key] = keyboardMouse.Label(key)
	}
}

// pointer answers window's pointer, or the zero one if the window state did
// not know window at the last run. The zero Window is the only window it
// knew; it panics unless it knew exactly one.
func (s *state) pointer(window platform.Window) windowPointer {
	if window == (platform.Window{}) {
		if len(s.pointers) != 1 {
			panic(fmt.Sprintf("input: the zero Window reads the only window, but %d are known", len(s.pointers)))
		}
		return s.pointers[0]
	}
	if index := s.findPointer(window); index >= 0 {
		return s.pointers[index]
	}
	return windowPointer{}
}

// findPointer answers the index of window's pointer, or -1 if the window
// state did not know window at the last run.
func (s *state) findPointer(window platform.Window) int {
	return slices.IndexFunc(s.pointers, func(pointer windowPointer) bool { return pointer.window == window })
}

// containsGamepad answers whether matches is true of gamepad, or, for the zero
// Gamepad, of any, those that disconnected during the last run included.
func (s *state) containsGamepad(gamepad Gamepad, matches func(candidate *gamepadState) bool) bool {
	for index := range s.gamepads {
		if candidate := &s.gamepads[index]; (gamepad == Gamepad{} || gamepad == candidate.gamepad) && matches(candidate) {
			return true
		}
	}
	return false
}

// findGamepad answers the one gamepad names, or nil if it is not connected, as
// the zero Gamepad never is.
func (s *state) findGamepad(gamepad Gamepad) *gamepadState {
	return s.findConnected(func(candidate *gamepadState) bool { return candidate.gamepad == gamepad })
}

// findKeyboardGamepad answers the keyboard gamepad, or nil if it is not connected.
// It is valid until a gamepad connects.
func (s *state) findKeyboardGamepad() *gamepadState {
	return s.findConnected((*gamepadState).isKeyboard)
}

// findGamepadInSlot answers the gamepad the GamepadSocket reports connected in
// slot, or nil for none. It is valid until a gamepad connects.
func (s *state) findGamepadInSlot(slot int) *gamepadState {
	return s.findConnected(func(candidate *gamepadState) bool { return candidate.isFromSocket() && candidate.slot == slot })
}

// findConnected answers the first gamepad connected that matches is true of, or
// nil for none. It is valid until a gamepad connects.
func (s *state) findConnected(matches func(candidate *gamepadState) bool) *gamepadState {
	for index := range s.gamepads {
		if candidate := &s.gamepads[index]; candidate.connected && matches(candidate) {
			return candidate
		}
	}
	return nil
}
