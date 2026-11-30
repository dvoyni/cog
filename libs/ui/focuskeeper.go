package ui

import (
	"slices"

	"github.com/dvoyni/cog/libs/m"
)

// focusKeeper is an element that keeps its window's focus inside it, as a dialog does. A list
// of them holds each window's from the outermost to the innermost.
type focusKeeper[I, W comparable] struct {
	window W
	id     I
	// earlier is what had focus as the keeper took it, which has it again once the keeper
	// goes.
	earlier m.Maybe[followedElement[I]]
}

// findInnermostKeeper answers the ID of window's innermost of keepers, absent where it has
// none.
func findInnermostKeeper[I, W comparable](keepers []focusKeeper[I, W], window W) m.Maybe[I] {
	for _, keeper := range slices.Backward(keepers) {
		if keeper.window == window {
			return m.Some(keeper.id)
		}
	}
	return m.Maybe[I]{}
}
