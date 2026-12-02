package metronome

import (
	"sync/atomic"
	"time"
)

// trackPause is whether a track is paused and the time it has spent paused,
// in one atomic word, so the calls that pause and resume it from any goroutine
// and the track's goroutine, which reads it outside the kernel, take no lock
// and allocate nothing. While the track runs, the word holds the time it has
// spent paused; while it is paused, the track's own time frozen at the pause,
// the clock's time less the time spent paused before. Either is shifted left a
// bit, the lowest bit set while paused.
type trackPause struct {
	state atomic.Int64
	// changed wakes the track's goroutine once pause or resume has changed
	// state. It holds one value, so a wake is never lost nor blocks.
	changed chan struct{}
}

// set pauses the track at now, the clock's time, or resumes it, and wakes its
// goroutine. Either way the word's time becomes now less the time it held: a
// pause freezes the track's own time, now less the time spent paused, and a
// resume makes the time spent paused now less the frozen time. Pausing a
// paused track, or resuming a running one, changes nothing.
func (p *trackPause) set(paused bool, now time.Duration) {
	var pausedBit int64
	if paused {
		pausedBit = 1
	}
	for {
		state := p.state.Load()
		if state&1 == pausedBit {
			return
		}
		if p.state.CompareAndSwap(state, int64(now-time.Duration(state>>1))<<1|pausedBit) {
			p.wake()
			return
		}
	}
}

// load answers whether the track is paused and, while it runs, the time it
// has spent paused; zero while it is paused.
func (p *trackPause) load() (paused bool, spentPaused time.Duration) {
	state := p.state.Load()
	if state&1 == 1 {
		return true, 0
	}
	return false, time.Duration(state >> 1)
}

// wake wakes the track's goroutine, unless a wake is already waiting for it.
func (p *trackPause) wake() {
	select {
	case p.changed <- struct{}{}:
	default:
	}
}
