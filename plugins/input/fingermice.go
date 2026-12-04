package input

import (
	"slices"

	"github.com/dvoyni/cog/plugins/platform"
)

// fingerMice is FingerMice, the resource: the windows whose mouse is a finger
// mouse.
type fingerMice struct {
	windowSet
}

// SetFingerMouse makes window's mouse a finger mouse, or a mouse again when on
// is false, from the next ProcessInput run. A window may be given one before
// it opens, and one that closes has it no more. The zero Window, which names
// none here, panics.
func (m *fingerMice) SetFingerMouse(window platform.Window, on bool) {
	if window == (platform.Window{}) {
		panic("input: making the mouse of the zero Window, which names none, a finger mouse or a mouse")
	}
	m.set(window, on)
}

// IsFingerMouse answers whether window's mouse is a finger mouse.
func (m *fingerMice) IsFingerMouse(window platform.Window) bool {
	return slices.Contains(m.windows, window)
}
