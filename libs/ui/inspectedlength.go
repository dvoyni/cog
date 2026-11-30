package ui

import "github.com/dvoyni/cog/libs/m"

// InspectedLength is a length as it was set: Exact in the screen's units and Share, the
// Rel form's, as a share, each absent where it was not set.
type InspectedLength struct {
	Exact m.Maybe[float32]
	Share m.Maybe[float32]
}

// inspectedLengthFromAuthoredLength answers authored as it was set.
func inspectedLengthFromAuthoredLength(authored authoredLength) InspectedLength {
	return InspectedLength{Exact: authored.exact, Share: authored.share}
}
