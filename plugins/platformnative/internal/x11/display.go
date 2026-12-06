package x11

import (
	"errors"
	"fmt"
	"strconv"
	"strings"
)

// display is what DISPLAY names, [host]:number[.screen], of a local server.
type display struct {
	number string // the display's number, as the authority file writes it
	screen int
}

// parseDisplay reads s, a DISPLAY, refusing a host other than unix: X11 over
// TCP is not supported.
func parseDisplay(s string) (display, error) {
	if s == "" {
		return display{}, errors.New("x11: DISPLAY is not set")
	}
	colon := strings.LastIndexByte(s, ':')
	if colon < 0 {
		return display{}, fmt.Errorf("x11: DISPLAY %q names no display", s)
	}
	if host := s[:colon]; host != "" && host != "unix" {
		return display{}, fmt.Errorf("x11: DISPLAY %q names the host %q, and X11 over TCP is not supported", s, host)
	}
	number, screen, hasScreen := strings.Cut(s[colon+1:], ".")
	d := display{number: number}
	if _, err := strconv.ParseUint(number, 10, 16); err != nil {
		return display{}, fmt.Errorf("x11: DISPLAY %q names no display", s)
	}
	if hasScreen {
		n, err := strconv.ParseUint(screen, 10, 8)
		if err != nil {
			return display{}, fmt.Errorf("x11: DISPLAY %q names no screen", s)
		}
		d.screen = int(n)
	}
	return d, nil
}

// socketNames answers the unix sockets the display listens on, in the order
// libxcb tries them: the abstract name, where the system has abstract
// sockets, and then the path.
func (d display) socketNames(abstract bool) []string {
	path := "/tmp/.X11-unix/X" + d.number
	if abstract {
		return []string{"@" + path, path}
	}
	return []string{path}
}
