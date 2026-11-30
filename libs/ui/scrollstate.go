package ui

import (
	"slices"
	"time"

	"github.com/dvoyni/cog/libs/m"
)

// scrollState is where the scroll areas of an interface are, declared or not, in the units of
// their screens, and where they glide to.
type scrollState[I comparable] struct {
	// positions are those not at the start.
	positions map[I][2]float32
	glides    scrollGlideList[I]
}

// findDestination answers where the area with id, which can get to furthest along an axis, is
// headed there.
func (state *scrollState[I]) findDestination(id I, axis axis, furthest float32) float32 {
	return state.glides.findDestination(id, axis, state.positions[id][axis], furthest)
}

// setPosition has the area with id be at position, from which its glides go on.
func (state *scrollState[I]) setPosition(id I, position [2]float32) {
	if position == [2]float32{} {
		delete(state.positions, id)
		return
	}
	if state.positions == nil {
		state.positions = make(map[I][2]float32)
	}
	state.positions[id] = position
}

// moveBy ends the glide of the area with id along an axis where it is, and moves it on from
// there by distance, within its start and furthest.
func (state *scrollState[I]) moveBy(id I, axis axis, distance, furthest float32) {
	state.moveTo(id, axis, m.Clamp(state.positions[id][axis]+distance, 0, furthest))
}

// moveTo ends the glide of the area with id along an axis, and has it be at position there.
func (state *scrollState[I]) moveTo(id I, axis axis, position float32) {
	state.glides.stop(id, 1<<axis)
	moved := state.positions[id]
	moved[axis] = position
	state.setPosition(id, moved)
}

// step has what glides do so for timePassed.
func (state *scrollState[I]) step(timePassed time.Duration) {
	for index := range state.glides {
		glide := &state.glides[index]
		position := state.positions[glide.id]
		position[glide.axis] = glide.step(position[glide.axis], timePassed)
		state.setPosition(glide.id, position)
	}
	state.glides = slices.DeleteFunc(state.glides, func(glide scrollGlide[I]) bool { return glide.timeLeft == 0 })
}
