package x11

import (
	"encoding/binary"
	"errors"
	"fmt"
	"strings"
)

// Setup is what the server tells at connecting.
type Setup struct {
	Release        uint32
	ResourceIDBase uint32
	ResourceIDMask uint32
	// MaxRequestLength is the longest request the server takes, in units of
	// four bytes.
	MaxRequestLength uint16
	MinKeycode       uint8
	MaxKeycode       uint8
	// Screen is the screen DISPLAY names.
	Screen Screen
}

// Screen is one of the server's screens.
type Screen struct {
	// Number is its index among the server's screens, as DISPLAY names it.
	Number            int
	Root              uint32
	DefaultColormap   uint32
	WhitePixel        uint32
	BlackPixel        uint32
	Width             uint16 // in pixels
	Height            uint16
	WidthMillimeters  uint16
	HeightMillimeters uint16
	RootVisual        uint32
	RootDepth         uint8
}

// The status a setup reply starts with.
const (
	setupFailed       = 0
	setupSuccess      = 1
	setupAuthenticate = 2
)

// The sizes of the setup's parts.
const (
	setupHeaderSize  = 8
	setupFixedSize   = 40 // to the vendor
	pixmapFormatSize = 8
	screenFixedSize  = 40 // to the depths
	depthFixedSize   = 8  // to the visuals
	visualSize       = 24
)

// setupRequest answers the request that opens the connection, little-endian
// at protocol 11.0, sending cookie as MIT-MAGIC-COOKIE-1 where it is not nil.
func setupRequest(cookie []byte) []byte {
	name := ""
	if cookie != nil {
		name = cookieName
	}
	b := []byte{'l', 0, 11, 0, 0, 0}
	b = binary.LittleEndian.AppendUint16(b, uint16(len(name)))
	b = binary.LittleEndian.AppendUint16(b, uint16(len(cookie)))
	b = append(b, 0, 0)
	b = append(b, name...)
	b = append(b, make([]byte, padding(len(name)))...)
	b = append(b, cookie...)
	return append(b, make([]byte, padding(len(cookie)))...)
}

// padding answers the bytes that pad n to a multiple of four.
func padding(n int) int { return -n & 3 }

// setupSize answers the size of the setup reply header, its first 8 bytes,
// starts.
func setupSize(header []byte) int {
	return setupHeaderSize + 4*int(binary.LittleEndian.Uint16(header[6:]))
}

// parse reads reply, the server's whole setup reply, into s, for the screen
// numbered screen.
func (s *Setup) parse(reply []byte, screen int) error {
	if len(reply) < setupHeaderSize || len(reply) < setupSize(reply) {
		return errors.New("x11: setup cut short")
	}
	switch reply[0] {
	case setupSuccess:
	case setupFailed:
		reason := strings.TrimSpace(string(reply[setupHeaderSize:min(len(reply), setupHeaderSize+int(reply[1]))]))
		return fmt.Errorf("x11: the server refused the connection: %s", reason)
	case setupAuthenticate:
		reason := strings.TrimRight(string(reply[setupHeaderSize:]), "\x00")
		return fmt.Errorf("x11: the server asks for more authentication: %s", reason)
	default:
		return fmt.Errorf("x11: setup status %d unknown", reply[0])
	}
	le := binary.LittleEndian
	if len(reply) < setupFixedSize {
		return errors.New("x11: setup cut short")
	}
	*s = Setup{
		Release:          le.Uint32(reply[8:]),
		ResourceIDBase:   le.Uint32(reply[12:]),
		ResourceIDMask:   le.Uint32(reply[16:]),
		MaxRequestLength: le.Uint16(reply[26:]),
		MinKeycode:       reply[34],
		MaxKeycode:       reply[35],
	}
	vendorLength, screens, formats := int(le.Uint16(reply[24:])), int(reply[28]), int(reply[29])
	if screen >= screens {
		return fmt.Errorf("x11: DISPLAY names screen %d, and the server has %d", screen, screens)
	}
	at := setupFixedSize + vendorLength + padding(vendorLength) + formats*pixmapFormatSize
	for i := 0; ; i++ {
		if len(reply) < at+screenFixedSize {
			return errors.New("x11: setup cut short")
		}
		b := reply[at:]
		if i == screen {
			s.Screen = Screen{
				Number:            screen,
				Root:              le.Uint32(b[0:]),
				DefaultColormap:   le.Uint32(b[4:]),
				WhitePixel:        le.Uint32(b[8:]),
				BlackPixel:        le.Uint32(b[12:]),
				Width:             le.Uint16(b[20:]),
				Height:            le.Uint16(b[22:]),
				WidthMillimeters:  le.Uint16(b[24:]),
				HeightMillimeters: le.Uint16(b[26:]),
				RootVisual:        le.Uint32(b[32:]),
				RootDepth:         b[38],
			}
			return nil
		}
		depths := int(b[39])
		at += screenFixedSize
		for range depths {
			if len(reply) < at+depthFixedSize {
				return errors.New("x11: setup cut short")
			}
			at += depthFixedSize + visualSize*int(le.Uint16(reply[at+2:]))
		}
	}
}
