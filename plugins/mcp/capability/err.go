package capability

import "errors"

// Unavailable is a capability's answer that it cannot serve a call now: an
// expected outcome, not a fault, which the agent reads before it picks
// something else to do. Its Reason names the likely cause, not only the
// condition: "no frame was rendered within 2s: the game may be paused,
// minimised, or not rendering".
type Unavailable struct {
	// Reason is what the agent reads.
	Reason string
}

// Error answers the Reason.
func (u Unavailable) Error() string { return u.Reason }

// ErrUnanswered is what a call answers when its capability never answered it:
// the task serving it panicked, its panic logged by the kernel, or the kernel
// was stopping and ran no task.
var ErrUnanswered = errors.New("capability: the call was not answered: its task panicked or the game is shutting down; see the game's log")
