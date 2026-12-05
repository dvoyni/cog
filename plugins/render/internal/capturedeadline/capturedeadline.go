// Package capturedeadline holds the part of render_capture's deadline a
// burst does not lengthen, apart from render so that rendertest's tests,
// which drive render_capture through a harness, can shorten it.
// render_inspection's wait, tested by render's own tests, is shortened
// through render's export_test.go instead.
package capturedeadline

import "time"

// floor is the part of render_capture's deadline a burst does not lengthen:
// v1's, 2 s. Only Set changes it.
var floor = 2 * time.Second

// Floor answers the part of render_capture's deadline a burst does not
// lengthen.
func Floor() time.Duration { return floor }

// Set has Floor answer d, for a test of the deadline to take milliseconds,
// and answers the function restoring what it answered before, which the
// test hands t.Cleanup.
func Set(d time.Duration) (restore func()) {
	previous := floor
	floor = d
	return func() { floor = previous }
}
