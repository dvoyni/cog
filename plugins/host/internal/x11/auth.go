package x11

import (
	"bytes"
	"encoding/binary"
	"os"
	"path/filepath"
)

// cookieName is the one authorization the connection sends.
const cookieName = "MIT-MAGIC-COOKIE-1"

// The families of an authority file's entry the connection matches: a
// local socket's, its address the host's name, and any address.
const (
	familyLocal = 256
	familyWild  = 65535
)

// authorityPath answers the authority file's path: XAUTHORITY, else
// .Xauthority in HOME, else none.
func authorityPath() string {
	if path := os.Getenv("XAUTHORITY"); path != "" {
		return path
	}
	if home := os.Getenv("HOME"); home != "" {
		return filepath.Join(home, ".Xauthority")
	}
	return ""
}

// findCookie answers the MIT-MAGIC-COOKIE-1 of file, an authority file,
// for the display number of the host hostname over a local socket: the
// first entry whose family is local with hostname as its address, or wild,
// and whose number is number or empty. It answers nil where none matches,
// and the connection then sends no authorization.
func findCookie(file []byte, hostname, number string) []byte {
	for len(file) >= 2 {
		family := binary.BigEndian.Uint16(file)
		file = file[2:]
		var fields [4][]byte // address, number, name and data
		for i := range fields {
			if len(file) < 2 {
				return nil
			}
			n := int(binary.BigEndian.Uint16(file))
			if len(file) < 2+n {
				return nil
			}
			fields[i], file = file[2:2+n], file[2+n:]
		}
		address, entryNumber, name, data := fields[0], fields[1], fields[2], fields[3]
		hostMatches := family == familyWild || family == familyLocal && string(address) == hostname
		numberMatches := len(entryNumber) == 0 || string(entryNumber) == number
		if hostMatches && numberMatches && string(name) == cookieName {
			return bytes.Clone(data)
		}
	}
	return nil
}
