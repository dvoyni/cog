package metronome

import (
	"context"
	"fmt"
	"strings"
	"sync"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// maxStepOnceTimes is the most times one call steps tracks once.
const maxStepOnceTimes = 600

// pauseState is the pause state PauseControl acts on: the clock a pause is
// timed by, the tracks, whose own trackPause their goroutines read, and the
// walk of the steps once asked of them, and whether the application is
// suspended. Its tracks are fixed once Init has built them.
//
// A track is paused while PauseControl holds it paused, or while the
// application is suspended, unless its Settings say it runs while suspended:
// the two are kept apart, so a track the game paused stays paused once the
// application resumes, and one the game resumed while it was suspended beats
// again then.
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
	// suspended is whether the application is suspended, guarded by the
	// mutex, and suspendChanged wakes the suspended pump once it has changed.
	// It holds one value, so a wake is never lost nor blocks.
	suspended      bool
	suspendChanged chan struct{}
}

// setPaused pauses the tracks named, or resumes them, at the clock's time. It
// first finds every one, so a name of no track, or no name, panics before any
// track is changed. A track resumed leaves the walk under the same hold of
// the mutex, so a track walking is always paused, and drops the beats a step
// with a variable track first still owes it; it stays paused while the
// application is suspended, unless it runs while suspended.
func (s *pauseState) setPaused(names []string, paused bool) {
	if err := s.checkNames(names); err != nil {
		panic("metronome: " + err.Error())
	}
	now := s.clock.Now()
	s.mutex.Lock()
	defer s.mutex.Unlock()
	walkLeft := false
	for _, name := range names {
		t := s.findTrack(name)
		t.controlPaused = paused
		s.applyPause(t, now)
		if !paused {
			walkLeft = walkLeft || t.walking
			t.walking = false
			t.steppedBeatsOwed = 0
		}
	}
	if walkLeft {
		s.walkOn()
	}
	if !paused {
		s.settleChanged.Broadcast()
	}
}

// stepOnce steps the tracks named once, times times, pausing first those
// running, and returns: the walk publishes their beats. The tracks join the
// walk where the steps asked before end, and walk the span of times steps of
// the first track named; a track named again while it still walks walks on
// to the new end. With a variable track first, every track named is
// variable, and each owes times beats more where its own time stands,
// outside the walk. Misuse panics before any track is changed, as
// PauseControl.StepOnce says.
func (s *pauseState) stepOnce(times int, names []string) {
	if err := s.checkStepOnce(times, names); err != nil {
		panic("metronome: " + err.Error())
	}
	span := time.Duration(times) * s.findTrack(names[0]).settings.Step
	now := s.clock.Now()
	s.mutex.Lock()
	defer s.mutex.Unlock()
	for _, name := range names {
		t := s.findTrack(name)
		t.controlPaused = true
		s.applyPause(t, now)
		t.pause.wake()
		if span == 0 {
			t.steppedBeatsOwed += times
			continue
		}
		if !t.walking {
			t.walking = true
			t.walkFrom = s.walkEnd
			t.walkBeatOwed = false
			t.walkBeatenAt = t.walkFrom
		}
		t.walkTo = s.walkEnd + span
	}
	s.walkEnd += span
}

// setSuspended pauses, at the clock's time, every track that does not run
// while suspended, or resumes, as the application is suspended or comes back,
// and wakes the suspended pump. A track PauseControl holds paused stays
// paused either way. Suspending a suspended application, or resuming one
// that runs, changes nothing.
func (s *pauseState) setSuspended(suspended bool) {
	now := s.clock.Now()
	s.mutex.Lock()
	defer s.mutex.Unlock()
	if s.suspended == suspended {
		return
	}
	s.suspended = suspended
	for _, t := range s.tracks {
		s.applyPause(t, now)
	}
	select {
	case s.suspendChanged <- struct{}{}:
	default:
	}
	s.settleChanged.Broadcast()
}

// applyPause pauses t at now, or resumes it, as PauseControl and the
// application's suspend say together. The caller holds the mutex.
func (s *pauseState) applyPause(t *track, now time.Duration) {
	t.pause.set(t.controlPaused || s.suspended && !t.settings.RunWhileSuspended, now)
}

// waitSteppedOnce returns once every step once asked has settled, the walk's
// last beats and those owed with a variable track first finished, or with
// ctx's error if ctx ends first.
func (s *pauseState) waitSteppedOnce(ctx context.Context) error {
	return waitUntil(ctx, s.mutex, s.settleChanged, s.isSteppedOnce)
}

// waitPaused returns once each track named has stopped, or is not running:
// its goroutine has followed the pause, so it publishes no beat the pause
// found due, and no beat of it is in flight. It returns with ctx's error if
// ctx ends first. Without it an answer could precede the last beat of a
// track paused, which then moves what the agent observes.
func (s *pauseState) waitPaused(ctx context.Context, names []string) error {
	return waitUntil(ctx, s.mutex, s.settleChanged, func() bool {
		for _, name := range names {
			if t := s.findTrack(name); t.running && (!t.paused || t.inFlightCount > 0) {
				return false
			}
		}
		return true
	})
}

// isSteppedOnce answers whether every step once asked has settled: the walk
// has ended, and no track owes a beat stepped with a variable track first or
// has one in flight while paused. The caller holds the mutex.
func (s *pauseState) isSteppedOnce() bool {
	if s.walkEnd != 0 {
		return false
	}
	for _, t := range s.tracks {
		if paused, _ := t.pause.load(); t.steppedBeatsOwed > 0 || paused && t.inFlightCount > 0 {
			return false
		}
	}
	return true
}

// answerTime is metronome_time's body. It pauses, resumes or steps once the
// tracks request names, a pause waiting until the tracks named have stopped,
// their last beats finished, and a step until every step once asked has
// settled, and answers every track as the call left it, with the beats the
// first track named published meanwhile; status changes nothing. Misuse
// answers Unavailable before any track is changed: an action of none of
// these, or what PauseControl panics on, for the same reason. A step
// outliving ctx goes on publishing, and a pause or a step outliving it
// answers ctx's cause.
func (s *pauseState) answerTime(ctx context.Context, _ *kernel.Kernel, request TimeRequest) (TimeResponse, error) {
	var err error
	var act func()
	var wait func() error
	switch request.Action {
	case "status":
		return s.makeTimeResponse(nil, 0), nil
	case "pause", "resume":
		paused := request.Action == "pause"
		err = s.checkNames(request.Tracks)
		act = func() { s.setPaused(request.Tracks, paused) }
		if paused {
			wait = func() error { return s.waitPaused(ctx, request.Tracks) }
		}
	case "stepOnce":
		times := request.Times
		if times == 0 {
			times = 1
		}
		err = s.checkStepOnce(times, request.Tracks)
		act = func() { s.stepOnce(times, request.Tracks) }
		wait = func() error { return s.waitSteppedOnce(ctx) }
	default:
		err = fmt.Errorf("%q is no action: use pause, resume, stepOnce or status", request.Action)
	}
	if err != nil {
		return TimeResponse{}, capability.Unavailable{Reason: err.Error()}
	}
	first := s.findTrack(request.Tracks[0])
	s.mutex.Lock()
	tickBefore := first.tick
	s.mutex.Unlock()
	act()
	if wait != nil && wait() != nil {
		return TimeResponse{}, context.Cause(ctx)
	}
	return s.makeTimeResponse(first, tickBefore), nil
}

// makeTimeResponse answers every track as it stands, and the beats first
// published since its tick was tickBefore; none for a nil first. It copies
// what it reads, under the mutex the ticks are guarded by.
func (s *pauseState) makeTimeResponse(first *track, tickBefore uint64) TimeResponse {
	s.mutex.Lock()
	defer s.mutex.Unlock()
	response := TimeResponse{Tracks: make([]TrackEntry, len(s.tracks))}
	for i, t := range s.tracks {
		entry := TrackEntry{Name: t.name, Kind: "fixedStep", Step: t.settings.Step.Seconds(), Paused: t.controlPaused, Suspended: !t.controlPaused && s.suspended && !t.settings.RunWhileSuspended, Tick: t.tick}
		if t.settings.Step == 0 {
			entry.Kind = "variable"
			entry.MinInterval = t.settings.MinInterval.Seconds()
		}
		response.Tracks[i] = entry
	}
	if first != nil {
		response.Beats = int(first.tick - tickBefore)
	}
	return response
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

// checkNames answers why names cannot be paused or resumed, naming the
// tracks there are: no name, or a name of no track; nil when each names a
// track.
func (s *pauseState) checkNames(names []string) error {
	if len(names) == 0 {
		return fmt.Errorf("no track named; the tracks are %s", s.listNames())
	}
	for _, name := range names {
		if s.trackNamed(name) == nil {
			return fmt.Errorf("no track named %q; the tracks are %s", name, s.listNames())
		}
	}
	return nil
}

// checkStepOnce answers why the tracks names cannot be stepped once times
// times: times outside 1 to 600, a mistake checkNames answers, or a
// fixed-step track after a variable track first; nil when they can.
func (s *pauseState) checkStepOnce(times int, names []string) error {
	if times < 1 || times > maxStepOnceTimes {
		return fmt.Errorf("stepping once %d times, not 1 to %d", times, maxStepOnceTimes)
	}
	if err := s.checkNames(names); err != nil {
		return err
	}
	first := s.findTrack(names[0])
	if first.settings.Step > 0 {
		return nil
	}
	for _, name := range names[1:] {
		if t := s.findTrack(name); t.settings.Step > 0 {
			return fmt.Errorf("stepping once the fixed-step track %q after the variable track %q; a variable track first beats the variable tracks named alone, moving no time, so name a fixed-step track first to move time; the tracks are %s", t.name, first.name, s.listNames())
		}
	}
	return nil
}

// findTrack answers the track named name, and panics if there is none.
func (s *pauseState) findTrack(name string) *track {
	if t := s.trackNamed(name); t != nil {
		return t
	}
	panic(fmt.Sprintf("metronome: no track named %q; the tracks are %s", name, s.listNames()))
}

// trackNamed answers the track named name, or nil if there is none.
func (s *pauseState) trackNamed(name string) *track {
	for _, t := range s.tracks {
		if t.name == name {
			return t
		}
	}
	return nil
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
