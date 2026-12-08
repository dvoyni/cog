//go:build (windows || darwin) && (amd64 || arm64)

package host

import (
	"time"

	"github.com/dvoyni/cog/plugins/platform"
)

// requestCloses appends to changes a close request of every window open, in
// the order they opened, which is what a quit the user or the system asks
// becomes, forced when the system carries the quit out whatever the game
// does, as at a session's end, and answers changes.
func (state *nativeState) requestCloses(changes []platform.WindowChange, forced bool) []platform.WindowChange {
	for _, open := range state.windows {
		changes = append(changes, platform.WindowChange{Kind: platform.WindowChangeCloseRequested, Window: open.window, Forced: forced})
	}
	return changes
}

// defaultSessionEndTimeout is how long a session end is held where
// Config.SessionEndTimeout is zero.
const defaultSessionEndTimeout = 5 * time.Second

// sessionEnd is the end of the user's session the system waits on, held
// until every window has closed or the timeout has passed.
type sessionEnd struct {
	// timeout is how long a session end is held, zero meaning
	// defaultSessionEndTimeout.
	timeout time.Duration
	// deadline is when the session end held proceeds whatever the windows,
	// zero while none is held.
	deadline time.Time
}

// hold starts the timeout of a session end the system asked, unless one is
// held already, and answers whether it started one.
func (s *sessionEnd) hold() bool {
	if !s.deadline.IsZero() {
		return false
	}
	timeout := s.timeout
	if timeout == 0 {
		timeout = defaultSessionEndTimeout
	}
	s.deadline = time.Now().Add(timeout)
	return true
}

// proceed answers whether the session end held proceeds now, where open
// windows are none or its timeout has passed, and holds it no longer if so.
func (s *sessionEnd) proceed(open int) bool {
	if s.deadline.IsZero() || open > 0 && time.Now().Before(s.deadline) {
		return false
	}
	s.deadline = time.Time{}
	return true
}
