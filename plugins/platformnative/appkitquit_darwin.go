//go:build amd64 || arm64

package platformnative

import (
	"time"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/appkit"
)

// requestCloses appends to changes a close request of every window open, in
// the order they opened, which is what a quit the user or the system asks
// becomes, and answers changes.
func (state *nativeState) requestCloses(changes []platform.WindowChange) []platform.WindowChange {
	for _, open := range state.windows {
		changes = append(changes, platform.WindowChange{Kind: platform.WindowChangeCloseRequested, Window: open.window})
	}
	return changes
}

// defaultSessionEndTimeout is how long a session end is held where
// Config.SessionEndTimeout is zero.
const defaultSessionEndTimeout = 5 * time.Second

// appKitSessionEnd is the end of the user's session the system waits on,
// its quit Apple event held by the application's delegate until every
// window has closed or the timeout has passed.
type appKitSessionEnd struct {
	// timeout is how long a session end is held.
	timeout time.Duration
	// deadline is when the session end held proceeds whatever the windows,
	// zero while none is held.
	deadline time.Time
}

// newAppKitSessionEnd answers a session end held for timeout, zero meaning
// defaultSessionEndTimeout.
func newAppKitSessionEnd(timeout time.Duration) appKitSessionEnd {
	if timeout == 0 {
		timeout = defaultSessionEndTimeout
	}
	return appKitSessionEnd{timeout: timeout}
}

// hold starts the timeout of a session end the delegate held, unless one is
// held already.
func (s *appKitSessionEnd) hold() {
	if s.deadline.IsZero() {
		s.deadline = time.Now().Add(s.timeout)
	}
}

// endOnceClosed lets the session end held proceed, which ends the process,
// where open windows are none or its timeout has passed.
func (s *appKitSessionEnd) endOnceClosed(open int) {
	if s.deadline.IsZero() || open > 0 && time.Now().Before(s.deadline) {
		return
	}
	s.deadline = time.Time{}
	appkit.EndSession()
}
