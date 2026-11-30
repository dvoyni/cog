package input

import "github.com/dvoyni/cog/kernel"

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
// window's pointer position and whether the pointer is inside it, the gamepads
// connected, with their held buttons and axes, and the keys pressed and
// released during that run. It is written only by ProcessInput; any job reads
// it under the read lock. Its pointer getters given the zero Window read the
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
