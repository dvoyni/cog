package metronome

import "reflect"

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
// With a fixed-step track first, the count is beats of that track: times of
// its steps are the span stepped. Every track named moves its own time on by
// that span, and only those move. The fixed-step ones publish what falls due
// in it deadline by deadline, as ManualClock.Advance walks a clock, each beat
// settling before the walk moves on; a variable one beats once, at the end,
// its Delta the span since its last beat, clamped to MaxDelta as any beat's.
// The beats publish back to back, waiting for the in-flight limit but
// ignoring MaxDebt, so no step is dropped. The tracks stay paused after, and
// resuming one owes nothing for the time stepped.
//
// With a variable track first, every track named must be variable: each
// beats times times where its own time stands, moving no time, so a paused
// render track draws the state it was paused on while the update track holds
// still. Its first beat's Delta is the time from its last beat to the pause,
// and the others' zero; MinInterval holds none of them back.
//
// A StepOnce while an earlier one still publishes walks after it: the tracks
// it names join where the earlier span ends, and a track named by both walks
// on through. A StepOnce with a variable track first does not walk: its
// beats publish at once, beside any walk, where each track's own time stands.
// Resuming a track takes it out of what is left to walk, and drops the beats
// a variable track first still owes it.
//
// It allocates nothing. A name of no track, no name, a fixed-step track after
// a variable track first, or times outside 1 to 600 panics, stepping none.
func (c pauseControl) StepOnce(times int, tracks ...string) { c.state.stepOnce(times, tracks) }

// TrackName answers the name of the track publishing events of type E, as
// Config.Tracks declares it, and whether one does, so a plugin steps or
// pauses the track its handlers run on without being told its name: render
// finds the track of gfx.RenderEvent. It allocates nothing.
func (c pauseControl) TrackName[E any]() (string, bool) {
	eventType := reflect.TypeFor[E]()
	for _, t := range c.state.tracks {
		if t.eventType == eventType {
			return t.name, true
		}
	}
	return "", false
}

// Paused answers whether PauseControl holds the track named paused, by Pause
// or StepOnce, apart from the application's suspend, which holds it paused
// too while it lasts. A name of no track panics.
func (c pauseControl) Paused(track string) bool {
	t := c.state.findTrack(track)
	c.state.mutex.Lock()
	defer c.state.mutex.Unlock()
	return t.controlPaused
}
