package metronome

import (
	"context"
	"fmt"
	"strings"
	"sync"
	"time"
)

// maxStepOnceTimes is the most times one call steps tracks once.
const maxStepOnceTimes = 600

// pauseState is the pause state PauseControl acts on: the clock a pause is
// timed by, the tracks, whose own trackPause their goroutines read, and the
// walk of the steps once asked of them. Its tracks are fixed once Init has
// built them.
//
// The walk moves the tracks stepped once through the time asked of them as
// ManualClock.Advance moves a clock, deadline by deadline: walked is how far
// it has gone, and walkEnd how far it was asked to go, both zero while no
// track walks. The track goroutines move it on, each once its own track has
// settled, and broadcast settleChanged once it has ended.
type pauseState struct {
	clock  Clock
	tracks []*track
	// mutex is the plugin's, guarding the walk beside the tracks' settling
	// state, and settleChanged the plugin's condition on it.
	mutex         *sync.Mutex
	settleChanged *sync.Cond
	walked        time.Duration
	walkEnd       time.Duration
}

// setPaused pauses the tracks named, or resumes them, at the clock's time. It
// first finds every one, so a name of no track, or no name, panics before any
// track is changed. A track resumed leaves the walk under the same hold of
// the mutex, so a track walking is always paused.
func (s *pauseState) setPaused(names []string, paused bool) {
	s.checkNames(names)
	now := s.clock.Now()
	s.mutex.Lock()
	defer s.mutex.Unlock()
	walkLeft := false
	for _, name := range names {
		t := s.findTrack(name)
		t.pause.set(paused, now)
		if !paused && t.walking {
			t.walking = false
			walkLeft = true
		}
	}
	if walkLeft {
		s.walkOn()
	}
}

// stepOnce steps the tracks named once, times times, pausing first those
// running, and returns: the walk publishes their beats. The tracks join the
// walk where the steps asked before end, and walk the span of times steps of
// the first track named; a track named again while it still walks walks on
// to the new end. Misuse panics before any track is changed, as
// PauseControl.StepOnce says.
func (s *pauseState) stepOnce(times int, names []string) {
	if times < 1 || times > maxStepOnceTimes {
		panic(fmt.Sprintf("metronome: stepping once %d times, not 1 to %d", times, maxStepOnceTimes))
	}
	s.checkNames(names)
	first := s.findTrack(names[0])
	if first.settings.Step == 0 {
		panic(fmt.Sprintf("metronome: stepping once first the variable track %q; the first track named counts the steps, and must be fixed-step", first.name))
	}
	span := time.Duration(times) * first.settings.Step
	now := s.clock.Now()
	s.mutex.Lock()
	defer s.mutex.Unlock()
	for _, name := range names {
		t := s.findTrack(name)
		t.pause.set(true, now)
		if !t.walking {
			t.walking = true
			t.walkFrom = s.walkEnd
			t.walkBeatOwed = false
			t.walkBeatenAt = t.walkFrom
		}
		t.walkTo = s.walkEnd + span
		t.pause.wake()
	}
	s.walkEnd += span
}

// waitSteppedOnce returns once every step once asked has settled, the walk's
// last beats finished, or with ctx's error if ctx ends first.
func (s *pauseState) waitSteppedOnce(ctx context.Context) error {
	return waitUntil(ctx, s.mutex, s.settleChanged, func() bool { return s.walkEnd == 0 })
}

// walkOn moves the walk on once every track walking has settled where it
// stands. A variable track whose part of the walk ends there beats first,
// once the fixed-step tracks have settled. Then the tracks whose part ends
// there leave, and the walk moves to the next place a track has something to
// do, moving each track's own time on by its part of the way, and wakes the
// tracks walking. With no track left, the walk ends. The caller holds the
// mutex.
func (s *pauseState) walkOn() {
	// A track walking has settled once it has followed its pause, has no
	// beat in flight, and owes none where the walk stands.
	for _, t := range s.tracks {
		if t.walking && !(t.paused && t.inFlightCount == 0 && !t.owesInWalk(s.walked, t.pause.loadOwnTime())) {
			return
		}
	}
	variableBeatOwed := false
	for _, t := range s.tracks {
		if t.walking && t.settings.Step == 0 && t.walkTo == s.walked && t.walkBeatenAt != s.walked {
			t.walkBeatOwed = true
			t.pause.wake()
			variableBeatOwed = true
		}
	}
	if variableBeatOwed {
		return
	}
	next := s.walkEnd
	walking := false
	for _, t := range s.tracks {
		if !t.walking {
			continue
		}
		if t.walkTo <= s.walked {
			t.walking = false
			continue
		}
		next = min(next, t.nextWalkStop(s.walked))
		walking = true
	}
	if !walking {
		s.walked = 0
		s.walkEnd = 0
		s.settleChanged.Broadcast()
		return
	}
	// No track walking ends before next, so each moves on from where the walk
	// stands, or from where it joins, to next.
	for _, t := range s.tracks {
		if t.walking {
			t.pause.advance(max(next, t.walkFrom) - max(s.walked, t.walkFrom))
			t.pause.wake()
		}
	}
	s.walked = next
}

// checkNames panics unless names name at least one track, and each a track.
func (s *pauseState) checkNames(names []string) {
	if len(names) == 0 {
		panic(fmt.Sprintf("metronome: no track named; the tracks are %s", s.listNames()))
	}
	for _, name := range names {
		s.findTrack(name)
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
