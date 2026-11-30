package ui

import engine "github.com/dvoyni/cog/libs/ui"

// Alignment is where children sit in the room their parent has to spare along an
// axis, and how that room is spread among them, as libs/ui's says.
type Alignment = engine.Alignment

// The alignments, as libs/ui documents each.
const (
	AlignStart        = engine.AlignStart
	AlignCenter       = engine.AlignCenter
	AlignEnd          = engine.AlignEnd
	AlignStretch      = engine.AlignStretch
	AlignSpaceBetween = engine.AlignSpaceBetween
	AlignSpaceAround  = engine.AlignSpaceAround
	AlignBaseline     = engine.AlignBaseline

	// AlignTop, AlignMiddle and AlignBottom are the names for the Y axis.
	AlignTop    = engine.AlignTop
	AlignMiddle = engine.AlignMiddle
	AlignBottom = engine.AlignBottom

	// AlignLeft and AlignRight are the names for the X axis.
	AlignLeft  = engine.AlignLeft
	AlignRight = engine.AlignRight
)
