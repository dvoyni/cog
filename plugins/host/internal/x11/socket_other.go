//go:build !unix

package x11

import "errors"

// abstractSockets tells whether the system has Linux's abstract socket
// namespace.
const abstractSockets = false

// dialSocket answers errors.ErrUnsupported: X11 is reached over unix
// sockets, which this system lacks.
func dialSocket(string) (transport, error) { return nil, errors.ErrUnsupported }
