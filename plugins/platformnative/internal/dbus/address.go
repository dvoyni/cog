package dbus

import (
	"errors"
	"net/url"
	"os"
	"strings"
)

var errNoSocket = errors.New("dbus: the address names no unix socket this system can reach")

// SessionBusAddress answers the session bus's address,
// $DBUS_SESSION_BUS_ADDRESS, which the session sets, or "" without one.
func SessionBusAddress() string { return os.Getenv("DBUS_SESSION_BUS_ADDRESS") }

// socketNames answers the unix sockets a D-Bus address names, in its order,
// each a path or, where abstract is true, as on Linux, '@' and a name in the
// abstract namespace, as syscall.SockaddrUnix takes it. Other transports,
// such as tcp and launchd, are left out.
func socketNames(address string, abstract bool) ([]string, error) {
	var names []string
	for _, entry := range strings.Split(address, ";") {
		transport, params, ok := strings.Cut(entry, ":")
		if !ok || transport != "unix" {
			continue
		}
		for _, param := range strings.Split(params, ",") {
			key, value, _ := strings.Cut(param, "=")
			value, err := url.PathUnescape(value)
			if err != nil {
				return nil, err
			}
			switch {
			case key == "path" && value != "":
				names = append(names, value)
			case key == "abstract" && value != "" && abstract:
				names = append(names, "@"+value)
			}
		}
	}
	if len(names) == 0 {
		return nil, errNoSocket
	}
	return names, nil
}
