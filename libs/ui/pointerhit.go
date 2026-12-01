package ui

import "github.com/dvoyni/cog/libs/m"

// pointerHit is what a pointer is over.
type pointerHit[I, W comparable, M, D, T any] struct {
	// placed is the tree of the element that takes the pointer, nil where none does,
	// topmost that element, and target the pointer's target, nil where that has none.
	placed  *PlacedTree[I, W, M, D, T]
	topmost *declaredElement[I, M, D, T]
	target  *declaredElement[I, M, D, T]
	// position is where the pointer is, in the units of the tree's screen.
	position m.Vec2
}

// describeTarget answers the target, zero where there is none.
func (hit *pointerHit[I, W, M, D, T]) describeTarget() Target[I] {
	if hit.target == nil {
		return Target[I]{}
	}
	return Target[I]{
		ID:         hit.target.findTargetID(),
		Part:       hit.target.part,
		IsDisabled: hit.target.isDisabled(),
		Position:   hit.position,
		Rect:       hit.placed.Tree.scaleToUnits(hit.target.box()),
	}
}
