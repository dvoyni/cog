package mux

import (
	"iter"
	"time"
)

// timelineSide is what both sides of a timeline are, Timeline and
// WriteTimeline: a pointer to the timeline's state, and the reads both offer.
type timelineSide[M any, D comparable] struct {
	state *timelineState[M, D]
}

// Now answers the timeline's current time, on its own clock: the sum of the
// deltas Step has advanced it by, each times the speed then set, and of the
// jumps Skip has made.
func (s timelineSide[M, D]) Now() time.Duration { return s.state.now }

// Cues answers a walk over the cues of type C raised on the timeline, each
// with when it was due, in the order raised, as WriteTimeline.Raise
// describes: after a Step, those raised since the Step before it ended, by
// updates and by the callbacks the Step called. The game reads them in a job
// it orders after Step, holding the read lock on the timeline, so the job
// plays a cue's sound or publishes its event in the same frame:
//
//	for due := range timeline.Get().Cues[HitSound]() {
//		// A hit Skip passed is not heard late.
//		if timeline.Get().Now()-due < 100*time.Millisecond {
//			queue.Get().Play("sounds/hit.ogg", 0, sfx.VoiceOptions{})
//		}
//	}
//
// A type never raised walks nothing. Ranging over the walk allocates
// nothing, to its end or to a break.
func (s timelineSide[M, D]) Cues[C any]() iter.Seq2[time.Duration, C] {
	return func(yield func(time.Duration, C) bool) {
		list := s.state.findCueList[C]()
		if list == nil {
			return
		}
		for _, entry := range list.entries[list.countDropped(s.state.stepCount):] {
			if !yield(entry.due, entry.cue) {
				return
			}
		}
	}
}

// LastEnd answers when everything scheduled on the timeline has finished:
// the end of its last override to end or the start of its last callback to
// come, whichever is later, or Now when neither is later. What a callback
// schedules counts once Step calls it, so a callback still to come may move
// LastEnd later. A sequence that MakeSequence starts at LastEnd queues behind
// everything the timeline holds, as an AI's move queues behind the player's.
//
// LastEnd visits every override on the timeline, so it costs in proportion
// to them, as Skip does.
func (s timelineSide[M, D]) LastEnd() time.Duration {
	end := s.state.findLastOverrideEnd()
	// The callbacks are kept latest first.
	if len(s.state.callbacks) != 0 {
		end = max(end, s.state.callbacks[0].start)
	}
	return end
}

// IsIdle answers whether nothing plays on the timeline or is still to come:
// no callback waits, no override ends after Now, and the last Step sampled
// none, so every address reads OverrideStateAbsent. A game gates input, the
// AI's turn or a modal on it, so that each waits for the narration of a move
// to finish. After Skip or Cancel, it answers false until the next Step, as
// the overrides they ended show until then.
//
// IsIdle visits the overrides on the timeline until it finds one that shows
// or has not ended, so it costs at most what LastEnd costs.
func (s timelineSide[M, D]) IsIdle() bool {
	state := s.state
	if len(state.callbacks) != 0 {
		return false
	}
	for _, path := range state.pathStates {
		if path != nil && !path.isIdle(state.now) {
			return false
		}
	}
	return true
}
