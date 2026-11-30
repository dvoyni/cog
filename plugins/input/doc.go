// Package input is what a player does with a keyboard and a mouse, as levels
// and as events. It holds no device code: an implementing plugin, gogpu's or a
// test's, binds KeyboardMouseSocket, and input folds what it reports, the same
// way for every one.
//
// The *State resource holds the keys held, which gameplay polls with IsHeld
// under the read lock, the key labels of the current layout, Label, each
// window's pointer, PointerPosition and IsPointerInside, and the keys pressed
// and released during the last ProcessInput run, JustPressed and JustReleased,
// correct only in the update that ran it. KeyEvent, TextEvent,
// LayoutChangedEvent, PointerMoveEvent, ScrollEvent, PointerEnterEvent and
// PointerLeaveEvent carry every change in the order it happened, for UI and
// text; a run's pointer moves in one window coalesce into one
// PointerMoveEvent. Positions are in window space, a window's logical points.
// While platform's cursor is locked in a window its pointer position stays and
// PointerMoveEvent's Delta carries the motion.
//
// A Key names a position on a US keyboard whatever the layout, or a mouse
// button, and prints as its name ("KeyW"), which ParseKey reads back. Text is
// not keys: TextEvent carries each character typed. Losing the focus, or the
// focused window going away, releases every held key and publishes the
// releases, after platform's FocusEvent or WindowClosedEvent.
//
// A game takes a window's pointer out of play through the *HiddenPointers
// resource: it then counts as outside the window, and publishes no pointer
// event until it is shown, while the mouse is still followed.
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
