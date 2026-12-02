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

// Paused answers whether the track named is paused. A name of no track
// panics.
func (c pauseControl) Paused(track string) bool {
	paused, _ := c.state.findTrack(track).pause.load()
	return paused
}
