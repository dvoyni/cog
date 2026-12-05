package platform

import (
	"errors"

	"github.com/dvoyni/cog/kernel"
)

// urlOpener is the URLOpener resource: it hands each URL to the URLSocket
// bound.
type urlOpener struct {
	// socket is the URLSocket, bound or not.
	socket kernel.ExclusiveSocket[URLSocket]
}

// ErrNoURLOpener is why opening a URL fails when no plugin binds the
// URLSocket.
var ErrNoURLOpener = errors.New("no URL opener is bound")

// Open asks the URLSocket bound to open url, such as in the system's browser,
// and answers why it could not: ErrNoURLOpener when nothing is bound.
func (o urlOpener) Open(url string) error {
	socket := o.socket.Get()
	if socket == nil {
		return ErrNoURLOpener
	}
	return socket.Open(url)
}
