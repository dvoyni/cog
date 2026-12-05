package input

import (
	"iter"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
)

// Tasks is the resource holding every task input offers others to schedule.
type Tasks struct {
	// ProcessInput collects the input changes since its last run, folds them
	// into the State and publishes the input events: a task pinned to the
	// main thread that input schedules nowhere. A handler schedules it right
	// after platform's pump and returns it in its out dependency, so the
	// track's in-flight limit sees both:
	//
	//	pump := ex.Schedule(platformTasks.ProcessEvents, kernel.NoArg{}, in)
	//	input := ex.Schedule(inputTasks.ProcessInput, kernel.NoArg{}, pump.Handle())
	//	return event, input.Handle()
	ProcessInput *kernel.Task[kernel.NoArg, kernel.NoResult]
}

// State is the resource of the input levels as of the last ProcessInput run,
// as a *State: the keys held and the key labels, which are global, each
// window's pointer position, whether the pointer is inside it and what drove it
// last, the gamepads connected, with their held buttons and axes, and the keys
// pressed and released during that run. It is written only by ProcessInput; any
// job reads it under the read lock. Its pointer getters given the zero Window read the
// only window platform's window state knew at that run, and panic unless it
// knew exactly one. Its gamepad getters given the zero Gamepad answer for any.
//
// The edges, JustPressed and JustReleased and a gamepad's, describe the last run, not the
// last time a reader looked. They are correct for the jobs a handler
// schedules after ProcessInput in the same publication, the update that
// processed the input. Every other reader sees them wrong: a job of another
// track, or of a later beat that ran no ProcessInput, sees the last run's
// edges again, and the steps of a fixed-step catch-up all see the same ones.
// Such a reader folds KeyEvents in its own handler instead.
type State = state

// HiddenPointers is the resource of the windows whose pointer the game hides,
// as a *HiddenPointers: a job changes it with SetHidden under the write lock,
// and the next ProcessInput run applies it. A window that closes is taken out
// of it.
//
// A hidden pointer is outside its window: State.IsPointerInside answers
// false, hiding it there publishes PointerLeaveEvent, and it publishes no
// pointer event until it is shown, which publishes PointerEnterEvent when the
// mouse is then inside. The mouse is still followed: State.PointerPosition
// answers where it is, and KeyEvent, with its position for a mouse button,
// and ScrollEvent are published as before, so whoever hit-tests them asks
// whether the pointer is inside. Hiding the pointer leaves the cursor, what
// is drawn at it, as it is: platform's WindowManager hides that.
type HiddenPointers = hiddenPointers

// FingerMice is the resource of the windows whose mouse the game makes act as
// touch, a finger mouse each, as a *FingerMice: a job changes it with
// SetFingerMouse under the write lock, and the next ProcessInput run applies
// it. A window that closes is taken out of it.
//
// A finger mouse's pointer is in its window only while its finger is down,
// KeyMouseLeft held: the button's press enters the pointer at the mouse,
// publishing PointerEnterEvent before its KeyEvent, and its release, a made-up
// one included, makes the pointer leave, publishing PointerLeaveEvent after its
// KeyEvent. With the finger up the mouse is still followed, as a hidden
// pointer's is, but it is outside the window: State.IsPointerInside answers
// false, and moves publish nothing, so nothing is hovered. The right and middle
// buttons and the wheel are as a mouse's. Its events carry PointerKindTouch,
// and State.PointerKind answers it. Turning it on with the finger up makes the
// pointer leave, and with KeyMouseLeft held over the window puts the finger
// down; turning it off puts the pointer back at the mouse, publishing
// PointerEnterEvent when the mouse is over the window. An agent's mouse through
// input_send is folded the same way, so its move, key_down and key_up of
// KeyMouseLeft are a tap.
type FingerMice = fingerMice

// KeyboardGamepad is the resource of the map from keys to the keyboard gamepad's
// buttons and stick directions, as the interface of its reads alone:
// ElevateKeyboardGamepad answers its writing side from a write handle, and the
// next ProcessInput run applies what the game wrote.
//
// While it maps anything, a gamepad of GamepadTypeKeyboard is connected, which
// presses what a key is mapped to as the key goes down, in the same run. Its OK is
// KeyGamepadSouth and its cancel KeyGamepadEast. The key still publishes its own
// KeyEvent, before its button's, and what releases the key, such as losing the
// focus, releases the button. A stick pushed two ways at once is at the end of both
// axes, or, the ways opposite, at rest between them; a mapped trigger moves its
// axis to its end. Two keys on one button hold it until the last is released. A key
// no longer mapped to what it holds releases it, and a key held as it is mapped
// presses nothing until it is pressed again.
//
// While EditedTextFields holds the focused window, the keyboard's keys press
// nothing on it but the buttons set pressable there.
type KeyboardGamepad interface {
	// Buttons answers each key mapped to a button, in Key order, with the
	// button. It is iterated under the lock the KeyboardGamepad is read under.
	Buttons() iter.Seq2[Key, Key]
	// StickDirections answers each key mapped to a stick direction, in Key
	// order, with the direction. It is iterated under the lock the
	// KeyboardGamepad is read under.
	StickDirections() iter.Seq2[Key, StickDirection]
}

// ElevateKeyboardGamepad answers the KeyboardGamepad a job holds the write lock on
// as a WriteKeyboardGamepad. Only the write handle gives it, so a job holding the
// read lock cannot map a key.
func ElevateKeyboardGamepad(handle kernel.Write[KeyboardGamepad]) WriteKeyboardGamepad {
	return keyboardGamepadWriter{keyboardGamepad: handle.Get().(*keyboardGamepad)}
}

// WriteKeyboardGamepad is KeyboardGamepad's writing side, which
// ElevateKeyboardGamepad answers; it is no resource. It is valid only while the job
// that elevated it runs. The keys it maps are the keyboard's and mouse's; any other
// panics.
type WriteKeyboardGamepad interface {
	KeyboardGamepad
	// MapButton maps key to button, a gamepad button, in place of what key was
	// mapped to. A button that is none panics, and so do KeyGamepadOK and
	// KeyGamepadCancel, which follow KeyGamepadSouth and KeyGamepadEast. A key
	// already held presses its button from its next press.
	MapButton(key, button Key)
	// MapStick maps key to direction, in place of what key was mapped to. A
	// direction that is none, as the zero one is, panics. A key already held
	// pushes the stick from its next press.
	MapStick(key Key, direction StickDirection)
	// Unmap maps key to nothing, releasing what it holds.
	Unmap(key Key)
	// Clear maps every key to nothing. A key mapped again to what it holds
	// before the next run goes on holding it.
	Clear()
}

// EditedTextFields is the resource of the windows in which a text field is being
// edited, as the interface of its reads alone: ElevateEditedTextFields answers its
// writing side from a write handle, to whoever edits text, such as ui, and the next
// ProcessInput run applies it. A window that closes is taken out of it.
//
// While it holds the focused window, typing holds the keyboard gamepad off, for
// everyone who reads it: the keyboard's keys press no button but those
// SetPressableButtons set, such as one that ends the editing, and push no stick,
// and what one held is released. A key that prints a character, as
// Key.PrintsCharacter says, or that SetEditingKeys set presses none at all. A key
// down while it is held off presses nothing until it is released and pressed again,
// so the Enter that submits a field does not go on to press a button. The keys' own
// events and levels are as ever.
//
// ProcessInput also tells the KeyboardMouseSocket of each window that enters it or
// leaves it, a window that closes among them, and where the text field edited there
// lies, as SetArea sets it, so the source can follow the editing with the system's
// text input.
type EditedTextFields interface {
	// IsEdited answers whether a text field is being edited in window.
	IsEdited(window platform.Window) bool
}

// ElevateEditedTextFields answers the EditedTextFields a job holds the write lock
// on as a WriteEditedTextFields. Only the write handle gives it, so a job holding
// the read lock cannot change it.
func ElevateEditedTextFields(handle kernel.Write[EditedTextFields]) WriteEditedTextFields {
	return editedTextFieldsWriter{editedTextFields: handle.Get().(*editedTextFields)}
}

// WriteEditedTextFields is EditedTextFields's writing side, which
// ElevateEditedTextFields answers; it is no resource. It is valid only while the
// job that elevated it runs.
type WriteEditedTextFields interface {
	EditedTextFields
	// SetEdited sets whether a text field is being edited in window, from the
	// next ProcessInput run. The zero Window, which names none here, panics. One
	// that was not edited has no pressable buttons, no editing keys and no area.
	SetEdited(window platform.Window, edited bool)
	// SetArea sets where the text field edited in window lies, area in window
	// space, and cursor, the distance of its cursor from area's left edge in
	// window-space points, in place of what was set before. The next ProcessInput
	// run passes it to the KeyboardMouseSocket where it changed, for the system to
	// place an input method's candidates beside the field. A window where none is
	// edited panics, as for SetPressableButtons.
	SetArea(window platform.Window, area platform.Rect, cursor int)
	// SetPressableButtons sets the keyboard gamepad's buttons that keys press all
	// the same while a text field of window is edited, in place of those set
	// before, KeyGamepadOK and KeyGamepadCancel standing for the buttons that mean
	// them there. A window where none is edited, as one that closed, panics, so it
	// follows SetEdited in the same job, and so does what is no gamepad button.
	SetPressableButtons(window platform.Window, buttons ...Key)
	// SetEditingKeys sets the keys that edit in the text field of window, which
	// press nothing on the keyboard gamepad, whatever they are mapped to, in place
	// of those set before. Those that print a character need not be among them. A
	// window where none is edited panics, as for SetPressableButtons, and so does
	// what is no key of the keyboard.
	SetEditingKeys(window platform.Window, keys ...Key)
}
