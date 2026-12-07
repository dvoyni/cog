//go:build unix

package x11

import (
	"io"
	"runtime"
	"syscall"
)

// abstractSockets tells whether the system has Linux's abstract socket
// namespace.
const abstractSockets = runtime.GOOS == "linux"

// socket is a connected unix stream socket.
type socket int

// dialSocket connects to the unix socket name, a path or '@' and an abstract
// name, its descriptor left waiting until the connection has started.
func dialSocket(name string) (transport, error) {
	syscall.ForkLock.RLock()
	fd, err := syscall.Socket(syscall.AF_UNIX, syscall.SOCK_STREAM, 0)
	if err == nil {
		syscall.CloseOnExec(fd)
	}
	syscall.ForkLock.RUnlock()
	if err != nil {
		return nil, err
	}
	if err := syscall.Connect(fd, &syscall.SockaddrUnix{Name: name}); err != nil {
		_ = syscall.Close(fd)
		return nil, err
	}
	return socket(fd), nil
}

func (s socket) read(p []byte) (int, error) {
	for {
		n, err := syscall.Read(int(s), p)
		switch {
		case err == syscall.EINTR:
			continue
		case err == syscall.EAGAIN:
			return 0, nil
		case err != nil:
			return 0, err
		case n == 0 && len(p) > 0:
			return 0, io.EOF
		}
		return n, nil
	}
}

func (s socket) write(p []byte) (int, error) {
	for {
		n, err := syscall.Write(int(s), p)
		switch {
		case err == syscall.EINTR:
			continue
		case err == syscall.EAGAIN:
			return 0, nil
		case err != nil:
			return 0, err
		}
		return n, nil
	}
}

func (s socket) wait(wait bool) error { return syscall.SetNonblock(int(s), !wait) }

func (s socket) close() error { return syscall.Close(int(s)) }
