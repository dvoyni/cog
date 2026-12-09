package metronome

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
)

// Handlers is the resource holding every event handler metronome subscribes,
// so a plugin listed after metronome orders its own around them with
// configurator.OrderSubscriptions, as a game saving on the suspend before the
// tracks pause would:
//
//	handlers, _ := configurator.Resource[metronome.Handlers]()
//	configurator.OrderSubscriptions(save, handlers.PauseTracks)
type Handlers struct {
	// PauseTracks handles platform.ApplicationSuspendedEvent: it schedules
	// the pause of every track that does not run while suspended, after the
	// jobs of the handlers before it.
	PauseTracks kernel.Sub[platform.ApplicationSuspendedEvent]
	// ResumeTracks handles platform.ApplicationResumedEvent: it schedules
	// the resume of the tracks the suspend paused, after the jobs of the
	// handlers before it.
	ResumeTracks kernel.Sub[platform.ApplicationResumedEvent]
}

// PauseControl is the resource that pauses, resumes and steps once
// metronome's tracks by name, reached with kernel.Write[metronome.PauseControl],
// by a game's debug key, a test or an agent. Every call names the tracks it
// means, and only those stop or move: pause the update track and leave the
// render track beating, and frames still show the paused state.
//
// Its calls act at once, from the job holding the lock, on a pause state of
// metronome's own that the track goroutines read outside the kernel; a step
// once is asked and publishes on those goroutines. Misuse panics, being a
// programming mistake: a name of no track, a call naming none, or a step once
// with a variable track first or a count outside 1 to 600.
//
// The application's suspend pauses tracks too, apart from it: a track it
// pauses or resumes while the application is suspended stays paused until
// the application comes back, and then is as it left it.
type PauseControl = pauseControl
