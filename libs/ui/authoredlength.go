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
// the exact length, where one is set. It is whole: rounded up, as all an author
// sets is.
func (authored authoredLength) resolve(containingLength m.Maybe[float32], scale pixelScale) m.Maybe[float32] {
	if length, ok := authored.resolveShare(containingLength).Get(); ok {
		return m.Some(scale.roundUp(length))
	}
	return authored.resolveExact(scale)
}

// resolveUnrounded is resolve with a share as it comes, for what takes it to
// round, a line rounding its own together.
func (authored authoredLength) resolveUnrounded(containingLength m.Maybe[float32], scale pixelScale) m.Maybe[float32] {
	if length := authored.resolveShare(containingLength); length.Present() {
		return length
	}
	return authored.resolveExact(scale)
}

// resolveShare answers the share of containingLength, as it comes, where one is
// set and that is known.
func (authored authoredLength) resolveShare(containingLength m.Maybe[float32]) m.Maybe[float32] {
	share, isSet := authored.share.Get()
	length, isKnown := containingLength.Get()
	if !isSet || !isKnown {
		return m.Maybe[float32]{}
	}
	return m.Some(share * length)
}

// resolveExact answers the exact length in scale's pixels, whole, where one is
// set.
func (authored authoredLength) resolveExact(scale pixelScale) m.Maybe[float32] {
	exact, isSet := authored.exact.Get()
	if !isSet {
		return m.Maybe[float32]{}
	}
	return m.Some(scale.roundUpToPixels(exact))
}
