package sfx

import "iter"

// endingRing is the private resource of the last endings, for sfx_voices
// alone: the flush writes each ending into it beside its VoiceEndedEvent, over
// the oldest, and the capability's task reads it. A game and its tests
// subscribe to VoiceEndedEvent, which is unbounded and ordered; the ring is
// for the one reader that cannot subscribe, an agent, to which a one-shot
// over between two calls is otherwise invisible.
//
// It is made Config.EndingsHeld long once, in Init, and an ending overwrites
// an entry in place, so a flush that writes it allocates nothing.
type endingRing struct {
	entries []endingEntry
	// writtenCount counts the endings ever written: the next is written to
	// entry writtenCount modulo the ring's length, and a ring that has not
	// filled yet answers only what it holds.
	writtenCount int
	// flushCount counts sfx's flushes, 1 at the first: sfx sees no beat, so
	// an ending is stamped with the count of the flush it happened in.
	flushCount uint64
}

// newEndingRing answers an empty ring of endingsHeld entries.
func newEndingRing(endingsHeld int) *endingRing {
	return &endingRing{entries: make([]endingEntry, endingsHeld)}
}

// write keeps the ending of a voice that played path, for reason, stamped
// with the flush count, over the oldest entry once the ring is full.
func (r *endingRing) write(path string, reason Reason) {
	r.entries[r.writtenCount%len(r.entries)] = endingEntry{Path: path, Reason: reason.String(), FlushCount: r.flushCount}
	r.writtenCount++
}

// all yields the endings the ring holds, oldest first, the order they
// happened in.
func (r *endingRing) all() iter.Seq[endingEntry] {
	return func(yield func(endingEntry) bool) {
		for written := max(r.writtenCount-len(r.entries), 0); written < r.writtenCount; written++ {
			if !yield(r.entries[written%len(r.entries)]) {
				return
			}
		}
	}
}

// endingEntry is one ending of the ring, as sfx_voices answers it: the path of
// the clip the voice played, taken as it ended, since its slot is cleared
// before the endings are published; why it ended, Reason's String; and the
// count of the flush it ended in.
type endingEntry struct {
	Path       string `json:"path"`
	Reason     string `json:"reason"`
	FlushCount uint64 `json:"flushCount"`
}
