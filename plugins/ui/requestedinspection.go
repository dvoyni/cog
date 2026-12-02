package ui

import (
	"sync"
	"sync/atomic"
)

// requestedInspection is what Inspector's RequestInspection asks for, until it is
// delivered, with the reports logged since, whichever job makes them. inspectionState and
// ui's reporter share it.
type requestedInspection struct {
	// isPending is set from a request until its delivery, a request while one is pending
	// joining it, and read without the mutex.
	isPending atomic.Bool
	// mutex guards reports, those logged while the request is pending, lastRecordedTick,
	// the tick of the last frame written down, for any request, and what the
	// inspectionState keeps.
	mutex            sync.Mutex
	reports          []Report
	lastRecordedTick uint64
}

// setPending sets a request pending, a request while one is pending joining it, and
// answers the tick of the first frame not yet written down, under the mutex, so no frame
// is written down between: only a frame of this tick or later, one ui draws from now on or
// is drawing, is written down for the request from now on, every frame written down before
// being of an earlier tick.
func (r *requestedInspection) setPending() uint64 {
	r.mutex.Lock()
	defer r.mutex.Unlock()
	r.isPending.Store(true)
	return r.lastRecordedTick + 1
}

// addReport notes report, just logged, while the request is pending.
func (r *requestedInspection) addReport(report Report) {
	if !r.isPending.Load() {
		return
	}
	r.mutex.Lock()
	defer r.mutex.Unlock()
	// The request may have been delivered since.
	if r.isPending.Load() {
		r.reports = append(r.reports, report)
	}
}
