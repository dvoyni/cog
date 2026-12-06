package x11

import (
	"encoding/binary"
	"fmt"
)

// An Atom is an X atom.
type Atom uint32

// InternAtoms interns each of names, sending them together, and waits for
// the server's answers, writing the atom of names[i] into atoms[i]. It is
// made while the connection starts, as Sync is.
func (c *Conn) InternAtoms(names []string, atoms []Atom) error {
	var failed error
	interned := func(tag uint64, reply []byte) {
		if reply[0] == KindError {
			failed = fmt.Errorf("x11: interning %s: %w", names[tag], ErrorOf(reply))
			return
		}
		atoms[tag] = Atom(binary.LittleEndian.Uint32(reply[8:]))
	}
	for i, name := range names {
		e := c.Begin(opcodeInternAtom, 0) // not only if it exists
		e.Uint16(uint16(len(name)))
		e.Pad(2)
		e.String(name)
		if _, err := c.Call(interned, uint64(i)); err != nil {
			return err
		}
	}
	if err := c.Sync(); err != nil {
		return err
	}
	return failed
}
