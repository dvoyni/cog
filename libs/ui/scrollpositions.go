package ui

import "github.com/dvoyni/cog/libs/m"

// ScrollPositions are where the scroll areas of an interface are scrolled to, by their IDs,
// while trees are laid out by them. A caller has them read what an Interface keeps, gives them
// to every tree before it lays any out, settles what is left of the trees' requests once all
// are, and has the Interface keep what changed, which nothing of it does till then:
//
//	state.ReadScrollPositions(&positions)
//	tree.SetScrollPositions(&positions)
//	tree.LayOut(screen, measurer)
//	// Place the tree laid out in its window.
//	trees.SettleScrollPositions(&positions)
//	state.KeepScrollPositions(&positions)
//
// The zero ScrollPositions has every area at its start. Used again, it allocates nothing once it
// has grown. It is not safe for concurrent use.
type ScrollPositions[I comparable] struct {
	// kept are the positions an Interface keeps, which is changed by KeepScrollPositions
	// alone, and changed those that are others now. A position is in its screen's units, and
	// one not kept is at the start.
	kept    map[I]m.Vec2
	changed map[I]m.Vec2
	// requested are the positions Tree.ScrollTo asked for, until they are settled.
	requested map[I]m.Vec2
}

// readFrom has positions be those of kept, with none changed and none requested.
func (positions *ScrollPositions[I]) readFrom(kept map[I]m.Vec2) {
	positions.kept = kept
	clear(positions.changed)
	clear(positions.requested)
}

// request has the area with id be at position, in place of what was requested for it before.
func (positions *ScrollPositions[I]) request(id I, position m.Vec2) {
	if positions.requested == nil {
		positions.requested = make(map[I]m.Vec2)
	}
	positions.requested[id] = position
}

// findPosition answers where the area with id, which is disabled or not, is to be: where it
// was requested to be, unless it is disabled, or else where it is.
func (positions *ScrollPositions[I]) findPosition(id I, isDisabled bool) m.Vec2 {
	if position, isRequested := positions.requested[id]; isRequested && !isDisabled {
		return position
	}
	if position, isChanged := positions.changed[id]; isChanged {
		return position
	}
	return positions.kept[id]
}

// keepPosition has the area with id be at position.
func (positions *ScrollPositions[I]) keepPosition(id I, position m.Vec2) {
	if _, isChanged := positions.changed[id]; !isChanged && position == positions.kept[id] {
		return
	}
	if positions.changed == nil {
		positions.changed = make(map[I]m.Vec2)
	}
	positions.changed[id] = position
}
