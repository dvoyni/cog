package metronome

// pauseControl is what PauseControl names. It holds one private pointer, to
// the pause state its track goroutines read, so Get copies a word.
type pauseControl struct{ state *pauseState }

// Pause pauses the tracks named, each by its name in Config.Tracks. A paused
// track publishes no beat until it is resumed, its beats in flight finishing
// as they would, and counts as settled. The time it spends paused does not
// exist for it: once resumed, it owes nothing for that time, and its Lost and
// TimeFromStart leave it out. A track interpolating against a paused track
// keeps beating, its InterpolatedTick the paused track's last tick and its
// Alpha the largest float32 below 1.
//
// Only the tracks named stop. Pausing a paused track changes nothing. It
// allocates nothing. A name of no track, or no name, panics, pausing none.
func (c pauseControl) Pause(tracks ...string) { c.state.setPaused(tracks, true) }

// Resume resumes the tracks named, each by its name in Config.Tracks: each
// beats again from where it was paused, its deadlines shifted by the time it
// spent paused, so it owes nothing for that time.
//
// Resuming a running track changes nothing. It allocates nothing. A name of no
// track, or no name, panics, resuming none.
func (c pauseControl) Resume(tracks ...string) { c.state.setPaused(tracks, false) }

// StepOnce steps the tracks named once, times times, each by its name in
// Config.Tracks, and returns at once: their beats publish on the tracks'
// goroutines, as a task never waits. A running track named is paused first.
//
// The count is beats of the first track named, which must be fixed-step:
// times of its steps are the span stepped. Every track named moves its own
// time on by that span, and only those move. The fixed-step ones publish what
// falls due in it deadline by deadline, as ManualClock.Advance walks a clock,
// each beat settling before the walk moves on; a variable one beats once, at
// the end, its Delta the span since its last beat, clamped to MaxDelta as any
// beat's. The beats publish back to back, waiting for the in-flight limit
// but ignoring MaxDebt, so no step is dropped. The tracks stay paused after,
// and resuming one owes nothing for the time stepped.
//
// A StepOnce while an earlier one still publishes walks after it: the tracks
// it names join where the earlier span ends, and a track named by both walks
// on through. Resuming a track takes it out of what is left to walk.
//
// It allocates nothing. A name of no track, no name, a variable track first,
// or times outside 1 to 600 panics, stepping none.
func (c pauseControl) StepOnce(times int, tracks ...string) { c.state.stepOnce(times, tracks) }

// Paused answers whether the track named is paused. A name of no track
// panics.
func (c pauseControl) Paused(track string) bool {
	paused, _ := c.state.findTrack(track).pause.load()
	return paused
}
