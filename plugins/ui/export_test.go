package ui

import (
	"testing"
	"time"
)

// InspectionCallEvent is the private event arming a call of ui_inspection, for ui's tests
// to see each call armed.
type InspectionCallEvent = inspectionCallEvent

// SetInspectionWaitLimit has ui_inspection wait at most limit for a frame until t
// ends, and answers the limit it waits by default, so a test of the limit
// takes milliseconds.
func SetInspectionWaitLimit(t testing.TB, limit time.Duration) time.Duration {
	defaultLimit := inspectionWaitLimit
	inspectionWaitLimit = limit
	t.Cleanup(func() { inspectionWaitLimit = defaultLimit })
	return defaultLimit
}
