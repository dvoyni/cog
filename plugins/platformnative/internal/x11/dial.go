package x11

import (
	"fmt"
	"io"
	"os"
)

// Dial connects to the server display names, DISPLAY's value, trying the
// abstract socket and then the path. It authorizes with the authority
// file's MIT-MAGIC-COOKIE-1 for the display, or with none where the file
// has none, reads the setup and negotiates the extensions. It waits for the
// server's answers, as Sync does, sending each batch of requests together:
// the queries of every extension, then their versions.
func Dial(displayName string) (*Conn, error) {
	d, err := parseDisplay(displayName)
	if err != nil {
		return nil, err
	}
	var t transport
	for _, name := range d.socketNames(abstractSockets) {
		if t, err = dialSocket(name); err == nil {
			break
		}
	}
	if err != nil {
		return nil, fmt.Errorf("x11: connecting to DISPLAY %q: %w", displayName, err)
	}
	var cookie []byte
	if path := authorityPath(); path != "" {
		if file, err := os.ReadFile(path); err == nil {
			hostname, _ := os.Hostname()
			cookie = findCookie(file, hostname, d.number)
		}
	}
	c, err := start(t, d.screen, cookie)
	if err != nil {
		_ = t.close()
		return nil, err
	}
	return c, nil
}

// start starts a connection over t, a socket that waits, to the screen
// numbered screen, sending cookie: the setup, then the extensions. It
// leaves the socket never waiting.
func start(t transport, screen int, cookie []byte) (*Conn, error) {
	c := newConn(t)
	if _, err := t.write(setupRequest(cookie)); err != nil {
		return nil, err
	}
	reply := make([]byte, setupHeaderSize)
	if err := readFull(t, reply); err != nil {
		return nil, fmt.Errorf("x11: reading the setup: %w", err)
	}
	reply = append(reply, make([]byte, setupSize(reply)-setupHeaderSize)...)
	if err := readFull(t, reply[setupHeaderSize:]); err != nil {
		return nil, fmt.Errorf("x11: reading the setup: %w", err)
	}
	if err := c.setup.parse(reply, screen); err != nil {
		return nil, err
	}
	if err := c.negotiate(); err != nil {
		return nil, err
	}
	return c, nil
}

// readFull reads p whole from t, a socket that waits.
func readFull(t transport, p []byte) error {
	for len(p) > 0 {
		n, err := t.read(p)
		if err != nil {
			return err
		}
		if n == 0 {
			return io.ErrUnexpectedEOF
		}
		p = p[n:]
	}
	return nil
}
