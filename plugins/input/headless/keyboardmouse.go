package headless

import (
	"sync"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// KeyboardMouse is the input.KeyboardMouseSocket the plugin binds and hands
// to Config.TakeKeyboardMouse, whose keyboard and mouse are the test's calls:
// each queues what it reports, in order, for the next ProcessInput run, and
// needs no window of the operating system's. It keeps
// what input tells it of the text fields edited, for IsEdited and EditedArea. A window it
// names is one platform's window state knows by that run, or what it queued is
// dropped, as input says. input calls it on the main thread; a test calls it
// from any goroutine.
type KeyboardMouse struct {
	mutex sync.Mutex
	// changes are what the next AppendChanges reports.
	changes []input.Change
	// held holds each key pressed and not since released, or forgotten at a
	// focus loss, for its modifier.
	held map[input.Key]bool
	// modifiers are those SetModifiers set.
	modifiers input.Modifiers
	// positions holds where the pointer last was in each window it was moved
	// in, and pointerWindow the one it is in, zero for none.
	positions     map[platform.Window]platform.Point
	pointerWindow platform.Window
	// edited holds each window input said a text field is edited in, with
	// the area it last said.
	edited map[platform.Window]editedArea
}

// editedArea is where input said a window's edited text field lies.
type editedArea struct {
	rect   platform.Rect
	cursor int
}

// newKeyboardMouse answers a keyboard and mouse with no key held and the
// pointer in no window, for the plugin to bind to input.KeyboardMouseSocket.
func newKeyboardMouse() *KeyboardMouse {
	return &KeyboardMouse{held: map[input.Key]bool{}, positions: map[platform.Window]platform.Point{}, edited: map[platform.Window]editedArea{}}
}

// AppendChanges appends what the test's calls queued since its last call to
// changes, and answers it.
func (k *KeyboardMouse) AppendChanges(changes []input.Change) []input.Change {
	k.mutex.Lock()
	defer k.mutex.Unlock()
	changes = append(changes, k.changes...)
	k.changes = k.changes[:0]
	return changes
}

// Label answers 0: a headless keyboard has no layout.
func (*KeyboardMouse) Label(input.Key) rune { return 0 }

// SetEdited keeps whether a text field is edited in window, for IsEdited and
// EditedArea to answer. One newly edited has no area.
func (k *KeyboardMouse) SetEdited(window platform.Window, edited bool) {
	k.mutex.Lock()
	defer k.mutex.Unlock()
	if edited {
		k.edited[window] = editedArea{}
	} else {
		delete(k.edited, window)
	}
}

// SetEditedArea keeps where the text field edited in window lies, for
// EditedArea to answer.
func (k *KeyboardMouse) SetEditedArea(window platform.Window, area platform.Rect, cursor int) {
	k.mutex.Lock()
	defer k.mutex.Unlock()
	k.edited[window] = editedArea{rect: area, cursor: cursor}
}

// IsEdited answers whether input last said a text field is edited in window.
func (k *KeyboardMouse) IsEdited(window platform.Window) bool {
	k.mutex.Lock()
	defer k.mutex.Unlock()
	_, edited := k.edited[window]
	return edited
}

// EditedArea answers where input last said the text field edited in window
// lies, in window space, and its cursor's distance from area's left edge: the
// zero Rect and 0 where it said none, or no area.
func (k *KeyboardMouse) EditedArea(window platform.Window) (area platform.Rect, cursor int) {
	k.mutex.Lock()
	defer k.mutex.Unlock()
	edited := k.edited[window]
	return edited.rect, edited.cursor
}

// MovePointer moves the pointer to position in window, in its window space,
// leaving the window it was in and entering this one first when it is another.
// The motion a locked window moves by is the one from the pointer's last
// position in window.
func (k *KeyboardMouse) MovePointer(window platform.Window, position platform.Point) {
	k.mutex.Lock()
	defer k.mutex.Unlock()
	if window != k.pointerWindow {
		k.leave()
		k.pointerWindow = window
		k.changes = append(k.changes, input.Change{Kind: input.ChangePointerEnter, Window: window, Position: position})
	}
	move := input.Change{Kind: input.ChangePointerMove, Window: window, Position: position}
	if last, ok := k.positions[window]; ok {
		move.PointerDelta = platform.Point{X: position.X - last.X, Y: position.Y - last.Y}
	}
	k.positions[window] = position
	k.changes = append(k.changes, move)
}

// MovePointerOut moves the pointer out of the window it is in, into none.
func (k *KeyboardMouse) MovePointerOut() {
	k.mutex.Lock()
	defer k.mutex.Unlock()
	k.leave()
}

// PressKey presses key in window, the focused one, or, for a mouse button, the
// one under the pointer, at its last position there. Pressing a keyboard key
// already held repeats it, as input tells. The modifiers are those whose keys
// are held, key's own among them, and those SetModifiers set.
func (k *KeyboardMouse) PressKey(window platform.Window, key input.Key) {
	k.mutex.Lock()
	defer k.mutex.Unlock()
	k.held[key] = true
	k.report(window, key, true)
}

// ReleaseKey releases key in window, as PressKey presses it.
func (k *KeyboardMouse) ReleaseKey(window platform.Window, key input.Key) {
	k.mutex.Lock()
	defer k.mutex.Unlock()
	delete(k.held, key)
	k.report(window, key, false)
}

// Type types text in window, the focused one, one character after another. It
// presses no key.
func (k *KeyboardMouse) Type(window platform.Window, text string) {
	k.mutex.Lock()
	defer k.mutex.Unlock()
	for _, character := range text {
		k.changes = append(k.changes, input.Change{Kind: input.ChangeText, Window: window, Char: character})
	}
}

// Scroll scrolls by delta over window, the one under the pointer, at its last
// position there, in lines, as a wheel does, or in window-space points, as a
// touchpad does. The modifiers are those whose keys are held, and those
// SetModifiers set.
func (k *KeyboardMouse) Scroll(window platform.Window, delta platform.Point, lines bool) {
	k.mutex.Lock()
	defer k.mutex.Unlock()
	k.changes = append(k.changes, input.Change{
		Kind:        input.ChangeScroll,
		Window:      window,
		ScrollDelta: delta,
		ScrollLines: lines,
		Position:    k.positions[window],
		Modifiers:   k.findModifiers(),
	})
}

// SetModifiers sets the modifiers in force beside those whose keys are held, zero
// for none, as the keys and scrolls from here on carry them: a Shift pressed while
// no window has the focus, of whose key nothing is reported, or Caps Lock.
func (k *KeyboardMouse) SetModifiers(modifiers input.Modifiers) {
	k.mutex.Lock()
	defer k.mutex.Unlock()
	k.modifiers = modifiers
}

// SetFocused reports window's gain of the focus, or its loss when focused is
// false, in order with the keys, a loss releasing those held. It is the
// keyboard's account alone: the window state and FocusEvent follow platform's
// WindowsSocket, as headless Windows.SetFocused reports it, so a test calls
// both.
func (k *KeyboardMouse) SetFocused(window platform.Window, focused bool) {
	k.mutex.Lock()
	defer k.mutex.Unlock()
	if !focused {
		clear(k.held)
	}
	k.changes = append(k.changes, input.Change{Kind: input.ChangeFocus, Window: window, Focused: focused})
}

// leave reports the pointer gone from the window it is in, if any, into none.
func (k *KeyboardMouse) leave() {
	if k.pointerWindow != (platform.Window{}) {
		k.changes = append(k.changes, input.Change{Kind: input.ChangePointerLeave, Window: k.pointerWindow})
		k.pointerWindow = platform.Window{}
	}
}

// report reports key pressed in window, or released when pressed is false,
// with the modifiers held.
func (k *KeyboardMouse) report(window platform.Window, key input.Key, pressed bool) {
	change := input.Change{Kind: input.ChangeKey, Window: window, Key: key, Pressed: pressed, Modifiers: k.findModifiers()}
	if key.IsMouseButton() {
		change.Position = k.positions[window]
	}
	k.changes = append(k.changes, change)
}

// findModifiers answers the modifiers in force.
func (k *KeyboardMouse) findModifiers() input.Modifiers {
	modifiers := k.modifiers
	for modifierKey, modifier := range modifierKeys {
		if k.held[modifierKey] {
			modifiers |= modifier
		}
	}
	return modifiers
}

// modifierKeys is the modifier each modifier key holds down.
var modifierKeys = map[input.Key]input.Modifiers{
	input.KeyLeftShift:    input.ModifierShift,
	input.KeyRightShift:   input.ModifierShift,
	input.KeyLeftControl:  input.ModifierControl,
	input.KeyRightControl: input.ModifierControl,
	input.KeyLeftAlt:      input.ModifierAlt,
	input.KeyRightAlt:     input.ModifierAlt,
	input.KeyLeftSuper:    input.ModifierSuper,
	input.KeyRightSuper:   input.ModifierSuper,
}
