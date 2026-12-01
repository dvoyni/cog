package ui

import "time"

// ScrollPositions are where the scroll areas of an interface are scrolled to, and are gliding
// to, by their IDs, while trees are laid out by them. A caller has them read what an Interface keeps, gives them
// to every tree before it lays any out, settles what is left of the trees' requests once all
// are and have the Interface's SettleTextFields move what is edited, and has the Interface keep what
// changed, which nothing of it does till then:
//
//	state.ReadScrollPositions(&positions)
//	tree.SetScrollPositions(&positions)
//	tree.LayOut(screen, measurer)
//	// Place the tree laid out in its window.
//	trees.SettleScrollPositions(&positions)
//	state.SettleTextFields(trees, measurer)
//	state.KeepScrollPositions(&positions)
//
// The zero ScrollPositions has every area at its start. Used again, it allocates nothing once it
// has grown. It is not safe for concurrent use.
type ScrollPositions[I comparable] struct {
	// kept are the positions an Interface keeps, which is changed by KeepScrollPositions
	// alone, and changed those that are others now. A position is in its screen's units, and
	// one not kept is at the start.
	kept    map[I][2]float32
	changed map[I][2]float32
	// requested are the positions Tree.ScrollTo asked for, until they are settled.
	requested map[I][2]float32
	// glides are the Interface's, with what a layout starts and stops of them, and glideTime
	// how long one takes, zero where nothing glides.
	glides    scrollGlideList[I]
	glideTime time.Duration
}

// readFrom has positions be those of state, with none changed and none requested, each glide
// begun taking glideTime.
func (positions *ScrollPositions[I]) readFrom(state *scrollState[I], glideTime time.Duration) {
	positions.kept = state.positions
	clear(positions.changed)
	clear(positions.requested)
	clear(positions.glides)
	positions.glides = append(positions.glides[:0], state.glides...)
	positions.glideTime = glideTime
}

// request has the area with id be at position, in place of what was requested for it before,
// and stops its glides.
func (positions *ScrollPositions[I]) request(id I, position [2]float32) {
	positions.glides.stop(id, axisFlagX|axisFlagY)
	if positions.requested == nil {
		positions.requested = make(map[I][2]float32)
	}
	positions.requested[id] = position
}

// findPosition answers where the area with id is to be: where it was requested to be, or else
// where it is.
func (positions *ScrollPositions[I]) findPosition(id I) [2]float32 {
	if position, isRequested := positions.requested[id]; isRequested {
		return position
	}
	if position, isChanged := positions.changed[id]; isChanged {
		return position
	}
	return positions.kept[id]
}

// holdPosition has the area with id, whose position was earlier, be at position, within its
// content, and ends its coasts along the axes along which that held it.
func (positions *ScrollPositions[I]) holdPosition(id I, earlier, position [2]float32) {
	for _, axis := range [2]axis{axisX, axisY} {
		if position[axis] != earlier[axis] {
			positions.glides.stopCoasts(id, 1<<axis)
		}
	}
	positions.keepPosition(id, position)
}

// keepPosition has the area with id be at position.
func (positions *ScrollPositions[I]) keepPosition(id I, position [2]float32) {
	if _, isChanged := positions.changed[id]; !isChanged && position == positions.kept[id] {
		return
	}
	if positions.changed == nil {
		positions.changed = make(map[I][2]float32)
	}
	positions.changed[id] = position
}
