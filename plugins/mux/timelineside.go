package mux

import "time"

// timelineSide is what both sides of a timeline are, Timeline and
// WriteTimeline: a pointer to the timeline's state, and the reads both offer.
type timelineSide[M any, D comparable] struct {
	state *timelineState[M, D]
}

// Now answers the timeline's current time, on its own clock: the sum of the
// deltas Step has advanced it by, each times the speed then set, and of the
// jumps Skip has made.
func (s timelineSide[M, D]) Now() time.Duration { return s.state.now }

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
