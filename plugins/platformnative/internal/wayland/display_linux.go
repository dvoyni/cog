//go:build amd64 || arm64

package wayland

import (
	"errors"
	"fmt"
	"syscall"

	"golang.org/x/sys/unix"
)

// Display is a wl_display*: the connection to the compositor, and the
// proxy of its wl_display object.
type Display uintptr

// ErrNoCompositor is what Connect answers where no compositor answers at
// WAYLAND_DISPLAY, or WAYLAND_DISPLAY is not set and none answers at
// wayland-0.
var ErrNoCompositor = errors.New("wayland: no compositor answered")

// Connect connects to the compositor WAYLAND_DISPLAY names, in
// XDG_RUNTIME_DIR, as libwayland does, and answers the connection. Load
// comes first.
func Connect() (Display, error) {
	callArguments[0] = 0
	display := Display(call(displayConnect, 1))
	if display == 0 {
		return 0, ErrNoCompositor
	}
	return display, nil
}

// Disconnect closes the connection, which every proxy made over it was
// destroyed before.
func (d Display) Disconnect() {
	callArguments[0] = uintptr(d)
	call(displayDisconnect, 1)
}

// GetRegistry asks for the compositor's registry, which announces its
// globals, and answers it.
func (d Display) GetRegistry() Proxy {
	requestArguments[0] = 0
	return marshal(Proxy(d), displayGetRegistry, RegistryInterface, Version(Proxy(d)))
}

// Roundtrip sends every request made, and waits until the compositor has
// handled them, dispatching, so that the events they made are buffered. It
// answers the connection's error where it broke.
func (d Display) Roundtrip() error {
	callArguments[0] = uintptr(d)
	if int32(call(displayRoundtrip, 1)) < 0 {
		return d.readError()
	}
	return nil
}

// pollArguments holds what Read polls the connection with: its descriptor,
// and a zero timeout, so that a poll allocates nothing and never waits.
var pollArguments struct {
	descriptors [1]unix.PollFd
	timeout     unix.Timespec
}

// Read reads and dispatches what the compositor has sent, without waiting:
// it dispatches what is queued already, sends every request made, polls the
// connection, and reads and dispatches what is there, so that the events
// are buffered. Requests the socket cannot take at once stay queued for the
// next Read. It answers the connection's error where it broke, and
// allocates nothing once the buffer has grown to a pump's events.
func (d Display) Read() error {
	for {
		callArguments[0] = uintptr(d)
		if int32(call(displayPrepareRead, 1)) == 0 {
			break
		}
		callArguments[0] = uintptr(d)
		if int32(call(displayDispatchPending, 1)) < 0 {
			return d.readError()
		}
	}
	callArguments[0] = uintptr(d)
	if int32(call(displayFlush, 1)) < 0 {
		if err := d.readError(); err != nil {
			callArguments[0] = uintptr(d)
			call(displayCancelRead, 1)
			return err
		}
	}
	callArguments[0] = uintptr(d)
	pollArguments.descriptors[0] = unix.PollFd{Fd: int32(call(displayGetFd, 1)), Events: unix.POLLIN}
	if ready, _ := unix.Ppoll(pollArguments.descriptors[:], &pollArguments.timeout, nil); ready <= 0 {
		callArguments[0] = uintptr(d)
		call(displayCancelRead, 1)
		return nil
	}
	callArguments[0] = uintptr(d)
	if int32(call(displayReadEvents, 1)) < 0 {
		return d.readError()
	}
	callArguments[0] = uintptr(d)
	if int32(call(displayDispatchPending, 1)) < 0 {
		return d.readError()
	}
	return nil
}

// readError answers the error that broke the connection, and nil while it
// holds.
func (d Display) readError() error {
	callArguments[0] = uintptr(d)
	if errno := syscall.Errno(call(displayGetError, 1)); errno != 0 {
		return fmt.Errorf("wayland: the connection to the compositor broke: %w", errno)
	}
	return nil
}
