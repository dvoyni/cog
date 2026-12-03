package mux

import (
	"sort"
	"time"
)

// cueList holds the cues of type C raised on a timeline, in the order
// raised: those a job may still read, and at its front those raised before
// the Step before the last ended, which the next Raise of a C drops.
type cueList[C any] struct {
	entries []cueEntry[C]
}

// add appends entry, dropping first the cues no job reads once
// entry.stepCount Steps have ended.
func (l *cueList[C]) add(entry cueEntry[C]) {
	if dropped := l.countDropped(entry.stepCount); dropped != 0 {
		l.entries = l.entries[:copy(l.entries, l.entries[dropped:])]
	}
	l.entries = append(l.entries, entry)
}

// countDropped answers how many entries, at the front, were raised before
// the Step before the last ended, once stepCount Steps have: those no job
// reads any more. Entries are raised in step order, so it searches them.
func (l *cueList[C]) countDropped(stepCount uint64) int {
	return sort.Search(len(l.entries), func(index int) bool { return l.entries[index].stepCount+1 >= stepCount })
}

// cueEntry is a cue raised on a timeline, when it was due, and how many
// Steps had ended when it was raised.
type cueEntry[C any] struct {
	due       time.Duration
	stepCount uint64
	cue       C
}
