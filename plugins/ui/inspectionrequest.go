package ui

import (
	"sync"
	"sync/atomic"
)

// inspectionRequest is what Inspector's RequestInspection asks for, until it is
// delivered, with the reports logged since, whichever job makes them. inspectionState and
// ui's reporter share it.
type inspectionRequest struct {
	// isPending is set from a request until its delivery, a request while one is pending
	// joining it, and read without the mutex.
	isPending atomic.Bool
	// mutex guards reports, those logged while the request is pending, and what the
	// inspectionState keeps.
	mutex   sync.Mutex
	reports []Report
}

// addReport notes report, just logged, while the request is pending.
func (r *inspectionRequest) addReport(report Report) {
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
