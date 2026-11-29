package ui

import "github.com/dvoyni/cog/libs/m"

// authoredLength is a length as the author set it: exact, in the screen's units,
// or relative, a share of a containing length, or both, kept apart.
type authoredLength struct {
	exact m.Maybe[float32]
	share m.Maybe[float32]
}

// isSet is whether the author set the length, exact or relative.
func (authored authoredLength) isSet() bool {
	return authored.exact.Present() || authored.share.Present()
}

// resolve answers the length in scale's pixels against containingLength, which is
// in them too: the share of it where one is set and it is known, and otherwise
// the exact length, where one is set. The exact length comes rounded up, as all
// an author sets is; a share comes as it is, for what takes it to round, a line
// rounding its own together.
func (authored authoredLength) resolve(containingLength m.Maybe[float32], scale pixelScale) m.Maybe[float32] {
	if share, ok := authored.share.Get(); ok {
		if length, known := containingLength.Get(); known {
			return m.Some(share * length)
		}
	}
	if exact, ok := authored.exact.Get(); ok {
		return m.Some(scale.roundUp(exact * scale.pixelsPerUnit))
	}
	return m.Maybe[float32]{}
}
