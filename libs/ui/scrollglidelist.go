package ui

import (
	"slices"

	"github.com/dvoyni/cog/libs/m"
)

// scrollGlideList are the glides and coasts that are on, each a scroll area's along one axis,
// along which it has no other.
type scrollGlideList[I comparable] []scrollGlide[I]

// find answers the glide of the area with id along an axis, valid as long as its place, nil
// where there is none.
func (glides scrollGlideList[I]) find(id I, axis axis) *scrollGlide[I] {
	index := slices.IndexFunc(glides, func(glide scrollGlide[I]) bool { return glide.id == id && glide.axis == axis })
	if index < 0 {
		return nil
	}
	return &glides[index]
}

// findDestination answers where the area with id, at position along an axis and able to get
// to furthest, is headed there: where its glide ends, or position where it has none.
func (glides scrollGlideList[I]) findDestination(id I, axis axis, position, furthest float32) float32 {
	if glide := glides.find(id, axis); glide != nil {
		position = glide.destination
	}
	return m.Clamp(position, 0, furthest)
}

// start has glide be on, in place of the one its area has along its axis, if any.
func (glides *scrollGlideList[I]) start(glide scrollGlide[I]) {
	if earlier := glides.find(glide.id, glide.axis); earlier != nil {
		*earlier = glide
		return
	}
	*glides = append(*glides, glide)
}

// stop ends the glides and coasts of the area with id along axes, where they have got to.
func (glides *scrollGlideList[I]) stop(id I, axes axisFlags) {
	*glides = slices.DeleteFunc(*glides, func(glide scrollGlide[I]) bool {
		return glide.id == id && axes&(1<<glide.axis) != 0
	})
}

// stopCoasts ends the coasts of the area with id along axes, where they have got to, and answers
// whether there were any.
func (glides *scrollGlideList[I]) stopCoasts(id I, axes axisFlags) bool {
	earlierCount := len(*glides)
	*glides = slices.DeleteFunc(*glides, func(glide scrollGlide[I]) bool {
		return glide.isCoast && glide.id == id && axes&(1<<glide.axis) != 0
	})
	return len(*glides) < earlierCount
}
