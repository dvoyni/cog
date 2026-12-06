package x11

import (
	"encoding/binary"
	"fmt"
)

// Error is an X error, what a packet whose first byte is KindError holds.
type Error struct {
	Code        uint8
	Sequence    uint16 // the low 16 bits of the failed request's sequence number
	Value       uint32 // the resource ID, atom or value that failed, by Code
	MinorOpcode uint16
	MajorOpcode uint8
}

// ErrorOf reads the error packet holds.
func ErrorOf(packet []byte) Error {
	le := binary.LittleEndian
	return Error{
		Code:        packet[1],
		Sequence:    le.Uint16(packet[2:]),
		Value:       le.Uint32(packet[4:]),
		MinorOpcode: le.Uint16(packet[8:]),
		MajorOpcode: packet[10],
	}
}

func (e Error) Error() string {
	return fmt.Sprintf("x11: error %d of request %d.%d, value %#x", e.Code, e.MajorOpcode, e.MinorOpcode, e.Value)
}
