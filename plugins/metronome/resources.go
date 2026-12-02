package metronome

// PauseControl is the resource that pauses and resumes metronome's tracks by
// name, reached with kernel.Write[metronome.PauseControl], by a game's debug
// key, a test or an agent. Every call names the tracks it means, and only
// those stop: pause the update track and leave the render track beating, and
// frames still show the paused state.
//
// Its calls act at once, from the job holding the lock, on a pause state of
// metronome's own that the track goroutines read outside the kernel. Misuse
// panics, being a programming mistake: a name of no track, or a call naming
// none.
type PauseControl = pauseControl
