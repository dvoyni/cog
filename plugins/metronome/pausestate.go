package metronome

import (
	"fmt"
	"strings"
)

// pauseState is the pause state PauseControl acts on: the clock a pause is
// timed by, and the tracks, whose own trackPause their goroutines read. It is
// fixed once Init has built the tracks.
type pauseState struct {
	clock  Clock
	tracks []*track
}

// setPaused pauses the tracks named, or resumes them, at the clock's time. It
// first finds every one, so a name of no track, or no name, panics before any
// track is changed.
func (s *pauseState) setPaused(names []string, paused bool) {
	if len(names) == 0 {
		panic(fmt.Sprintf("metronome: no track named; the tracks are %s", s.listNames()))
	}
	for _, name := range names {
		s.findTrack(name)
	}
	now := s.clock.Now()
	for _, name := range names {
		s.findTrack(name).pause.set(paused, now)
	}
}

// findTrack answers the track named name, and panics if there is none.
func (s *pauseState) findTrack(name string) *track {
	for _, t := range s.tracks {
		if t.name == name {
			return t
		}
	}
	panic(fmt.Sprintf("metronome: no track named %q; the tracks are %s", name, s.listNames()))
}

// listNames answers the names of the tracks, quoted and comma-separated, for a
// panic to name.
func (s *pauseState) listNames() string {
	names := make([]string, len(s.tracks))
	for i, t := range s.tracks {
		names[i] = fmt.Sprintf("%q", t.name)
	}
	return strings.Join(names, ", ")
}
