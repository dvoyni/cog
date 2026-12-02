package metronome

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
type PauseControl = pauseControl
