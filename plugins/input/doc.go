// Package input is what a player does with a keyboard, a mouse and gamepads, as
// levels and as events. It holds no device code: implementing plugins,
// platformnative's or a test's among them, bind KeyboardMouseSocket and
// GamepadSocket, and input folds what they report, the same way for every one.
//
// The *State resource holds the keys held, which gameplay polls with IsHeld
// under the read lock, the key labels of the current layout, Label, each
// window's pointer, PointerPosition, IsPointerInside and PointerKind, and the
// keys pressed and released during the last ProcessInput run, JustPressed and
// JustReleased, correct only in the update that ran it. KeyEvent, TextEvent,
// LayoutChangedEvent, PointerMoveEvent, ScrollEvent, PointerEnterEvent and
// PointerLeaveEvent carry every change in the order it happened, for UI and
// text; a run's pointer moves in one window coalesce into one
// PointerMoveEvent. Positions are in window space, a window's logical points.
// While platform's cursor is locked in a window its pointer position stays and
// PointerMoveEvent's Delta carries the motion.
//
// A Key names a position on a US keyboard whatever the layout, Android's back
// key, a mouse button, or a gamepad button by its position, and prints as its
// name ("KeyW"), which
// ParseKey reads back. Text is not keys: TextEvent carries each character
// typed. Losing the focus, or the focused window going away, releases every held
// key of the keyboard and mouse and publishes the releases, after platform's
// FocusEvent or WindowClosedEvent. The KeyEvent of a release input makes up says
// so, with MadeUp. A ScrollEvent carries where the pointer was and the modifiers in
// force.
//
// Each gamepad connected is a Gamepad of its own, never used again, as
// GamepadConnectedEvent and GamepadDisconnectedEvent tell. Its buttons are
// Keys, whose KeyEvents carry it, and its sticks and triggers are axes, read
// with State's GamepadAxis. State's gamepad getters answer for one Gamepad or,
// given the zero one, for any. While there are windows and none has the focus,
// gamepad buttons are released and axes read at rest, but the keyboard
// gamepad's and the agent's.
//
// KeyGamepadOK and KeyGamepadCancel are held along with the button that means yes
// or no on that gamepad. The KeyboardGamepad resource maps keys to gamepad buttons
// and stick directions, which input presents as a gamepad of GamepadTypeKeyboard,
// so a game binds gamepad buttons alone; the EditedTextFields resource holds it off
// while the player types, but for the buttons it says stay pressable, and input
// tells the KeyboardMouseSocket where text fields are edited, for the system's
// text input to follow.
//
// A game takes a window's pointer out of play through the *HiddenPointers
// resource: it then counts as outside the window, and publishes no pointer
// event until it is shown, while the mouse is still followed. Through the
// *FingerMice resource it makes a window's mouse act as touch, a finger mouse:
// the pointer is in the window only while the left button is held, entering as
// it goes down and leaving as it comes up, and its events carry
// PointerKindTouch. Touch, the first finger or stylus down, drives its
// window's pointer the same way, and a touch the system cancels ends in a
// made-up release.
//
// An agent reads what input holds through input_state, a read-only capability
// input binds to mcp's socket when a plugin declares it, answering a
// StateResponse, and sends input as a player would through input_send, a
// SendRequest of steps input queues and folds after the sources' changes, the
// keys it presses held until it releases them, whatever the focus does. Its
// gamepad steps press and move a gamepad of its own, named "Agent", connected
// on the first of them and never disconnected, whose buttons and axes the focus
// leaves alone too.
//
// ProcessInput is pinned to the main thread and scheduled nowhere by input.
// The application schedules it, from the Tasks resource, right after
// platform's pump in the same handler, and returns it in the out dependency:
//
//	pump := ex.Schedule(platformTasks.ProcessEvents, kernel.NoArg{}, in)
//	input := ex.Schedule(inputTasks.ProcessInput, kernel.NoArg{}, pump.Handle())
//	return event, input.Handle()
//
// See docs/design.md.
package input
