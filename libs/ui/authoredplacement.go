package ui

import "github.com/dvoyni/cog/libs/m"

// authoredPlacement is what the author places an element with along one axis in
// place of alignment: its edges and its pivots. An edge is the distance from a
// side of what the element is placed in to the same side of the element, a share
// being of the length of what it is placed in. A pivot is how far in from a side
// of the element the point lies that the edge of that side places, a share being
// of the element's own length, and one below zero being zero.
type authoredPlacement struct {
	// edge and pivot are indexed by the start or the end of the axis.
	edge  [2]authoredLength
	pivot [2]authoredLength
}

// noPlacement places nothing.
var noPlacement authoredPlacement

// sizeBetweenEdges answers the length two opposite edges give the element in
// what it is placed in, of containingLength, where there are two: the length
// that puts each pivot at its edge, rounded up. Relative pivots that add up to
// one or more leave it none.
func (placement *authoredPlacement) sizeBetweenEdges(containingLength float32, scale pixelScale) m.Maybe[float32] {
	if !placement.edge[0].isSet() || !placement.edge[1].isSet() {
		return m.Maybe[float32]{}
	}
	start := placement.edgeIn(0, containingLength, scale).Or(0)
	end := placement.edgeIn(1, containingLength, scale).Or(0)
	// The element's length is exactLength, the room between the edges and the
	// exact pivots, and the relative pivots, which are shares of that length.
	// remainingShare is what of it they leave to exactLength.
	exactLength := containingLength - start - end
	remainingShare := float32(1)
	for side, pivot := range placement.pivot {
		// Of a length of zero a relative pivot is nothing, so only an exact one
		// adds.
		exactLength += placement.pivotIn(side, 0, scale)
		remainingShare -= max(pivot.share.Or(0), 0)
	}
	if remainingShare <= 0 {
		return m.Some[float32](0)
	}
	return m.Some(scale.roundUp(exactLength / remainingShare))
}

// offsetIn answers how far from the start of what it is placed in, of
// containingLength, the element of the final length size lies, rounded down,
// where the axis is placed by this. The start edge wins over the end one.
func (placement *authoredPlacement) offsetIn(containingLength, size float32, scale pixelScale) m.Maybe[float32] {
	if start, ok := placement.edgeIn(0, containingLength, scale).Get(); ok {
		return m.Some(scale.roundDown(start - placement.pivotIn(0, size, scale)))
	}
	if end, ok := placement.edgeIn(1, containingLength, scale).Get(); ok {
		return m.Some(scale.roundDown(containingLength - end - size + placement.pivotIn(1, size, scale)))
	}
	if placement.pivot[0].isSet() {
		return m.Some(scale.roundDown(-placement.pivotIn(0, size, scale)))
	}
	return m.Maybe[float32]{}
}

// edgeIn is the edge at a side, whole, where one is set.
func (placement *authoredPlacement) edgeIn(side int, containingLength float32, scale pixelScale) m.Maybe[float32] {
	return placement.edge[side].resolve(m.Some(containingLength), scale)
}

// pivotIn is the pivot at a side of an element of the length size, zero where
// none is set.
func (placement *authoredPlacement) pivotIn(side int, size float32, scale pixelScale) float32 {
	return max(placement.pivot[side].resolveUnrounded(m.Some(size), scale).Or(0), 0)
}
