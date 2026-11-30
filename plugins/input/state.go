package input

import (
	"fmt"
	"slices"

	"github.com/dvoyni/cog/plugins/platform"
)

// state is State, the resource.
type state struct {
	held     keySet
	pressed  keySet
	released keySet
	// pointers holds the pointer of every window platform's window state knew
	// at the last run, in the order they were opened.
	pointers []windowPointer
	// labels holds each Key's label in the current layout.
	labels [keyCount]rune
}

// IsHeld answers whether key is held down.
func (s *state) IsHeld(key Key) bool { return s.held.has(key) }

// JustPressed answers whether key went down during the last ProcessInput
// run; a repeat is no press. A key pressed and released in that one run
// answers true here and in JustReleased, and is not held. It is correct only
// in the update that ran ProcessInput: see State.
func (s *state) JustPressed(key Key) bool { return s.pressed.has(key) }

// JustReleased answers whether key went up during the last ProcessInput run,
// a release on focus loss included. It is correct only in the update that ran
// ProcessInput: see State.
func (s *state) JustReleased(key Key) bool { return s.released.has(key) }

// Label answers the character the current layout prints on key, unshifted,
// or 0: for a key that prints none, a mouse button, or with no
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
// HiddenPointers hides never is.
func (s *state) IsPointerInside(window platform.Window) bool {
	pointer := s.pointer(window)
	return pointer.inside && !pointer.hidden
}

// clearEdges forgets the edges of the run before, as a run starts.
func (s *state) clearEdges() {
	s.pressed = keySet{}
	s.released = keySet{}
}

// press marks key held, and just pressed if it was not held.
func (s *state) press(key Key) {
	if !s.held.has(key) {
		s.pressed.add(key)
	}
	s.held.add(key)
}

// release marks key not held, and just released.
func (s *state) release(key Key) {
	s.held.remove(key)
	s.released.add(key)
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

// keySet is a set of Keys, a bit each.
type keySet [(keyCount + 63) / 64]uint64

// has answers whether key is in the set; a value past the last Key never is.
func (set *keySet) has(key Key) bool {
	return key.isValid() && set[key/64]&(1<<(key%64)) != 0
}

// add puts key in the set.
func (set *keySet) add(key Key) { set[key/64] |= 1 << (key % 64) }

// remove takes key out of the set.
func (set *keySet) remove(key Key) { set[key/64] &^= 1 << (key % 64) }
