package ui

import (
	"math"

	"github.com/dvoyni/cog/libs/m"
)

// axis indexes what is kept for each screen axis.
type axis int

const (
	axisX axis = iota
	axisY
)

// layout is how an element places its children.
type layout uint8

const (
	// layoutNone places every child at the top left of the content box.
	layoutNone layout = iota
	// layoutHorizontal places children from left to right.
	layoutHorizontal
	// layoutVertical places children from top to bottom.
	layoutVertical
)

// declaredElement is one element as declared, with what layout found of it. It
// lies in one of its tree's chunks, which never move, until the tree hands it
// out again after a Reset.
//
// Layout is three passes, each one walk of the tree, entering a parent before
// its children and leaving it after them:
//
//   - measureWidths, coming up, finds the width and minimum width each element
//     sizes its parent with;
//   - layOutWidths gives the final widths going down, and coming up finds the
//     heights and minimum heights;
//   - layOutHeights, going down, gives the final heights and the places.
//
// The two axes share their code: measure finds one element's sizes along an
// axis from its children's, sizeChildren gives them their final ones and
// placeChildren their places. What is kept for an axis is indexed by it.
type declaredElement[I comparable, M, D, T any] struct {
	tree        *Tree[I, M, D, T]
	parent      *declaredElement[I, M, D, T]
	firstChild  *declaredElement[I, M, D, T]
	lastChild   *declaredElement[I, M, D, T]
	nextSibling *declaredElement[I, M, D, T]

	id            m.Maybe[I]
	authorSize    [2]m.Maybe[float32]
	authorMinimum [2]m.Maybe[float32]
	authorMaximum [2]m.Maybe[float32]
	// padding is indexed by axis, then by the start or the end of it.
	padding       [2][2]float32
	gap           [2]float32
	stretchWeight [2]float32
	shrinkWeight  [2]float32

	// exactSize is what the element sizes its parent with, and minimumSize and
	// maximumSize are what it is held within.
	exactSize   [2]float32
	minimumSize [2]float32
	maximumSize [2]float32
	// size and position are the element's rectangle.
	size     [2]float32
	position [2]float32

	layout layout
	// ignoresChildrenSize is whether the children give the element no size.
	ignoresChildrenSize bool
	// attached is whether it is a child or a root, which it may be only once.
	attached bool
	laidOut  bool
}

// addChild makes child, which is attached nowhere else, the last child of
// declared.
func (declared *declaredElement[I, M, D, T]) addChild(child *declaredElement[I, M, D, T]) {
	for ancestor := declared; ancestor != nil; ancestor = ancestor.parent {
		if ancestor == child {
			panic("ui: an element was put inside itself")
		}
	}
	child.parent = declared
	if declared.lastChild == nil {
		declared.firstChild = child
	} else {
		declared.lastChild.nextSibling = child
	}
	declared.lastChild = child
}

// measureWidths is the first pass: coming up, it finds the widths declared and
// everything inside it size their parents with.
func (declared *declaredElement[I, M, D, T]) measureWidths() {
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		child.measureWidths()
	}
	declared.measure(axisX)
}

// layOutWidths is the second pass: going down, it gives everything inside
// declared, whose own width is final, its width, and coming up it finds the
// heights each sizes its parent with.
func (declared *declaredElement[I, M, D, T]) layOutWidths() {
	declared.sizeChildren(axisX)
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		child.layOutWidths()
	}
	declared.measure(axisY)
}

// layOutHeights is the third pass: going down, it gives everything inside
// declared, whose own rectangle is final, its height and its place.
func (declared *declaredElement[I, M, D, T]) layOutHeights() {
	declared.laidOut = true
	declared.sizeChildren(axisY)
	declared.placeChildren(axisX)
	declared.placeChildren(axisY)
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		child.layOutHeights()
	}
}

// sizeAcross gives declared its length along an axis along which it shares its
// room with no sibling: a root on the screen, or a child in its parent's
// content box across the main axis. Stretching fills the room, unless the
// author set a size, shrinking keeps declared within it, and its minimum and
// maximum bound both.
func (declared *declaredElement[I, M, D, T]) sizeAcross(axis axis, room float32) {
	size := declared.exactSize[axis]
	if declared.stretchWeight[axis] > 0 && !declared.authorSize[axis].Present() {
		size = max(size, room)
	}
	if declared.shrinkWeight[axis] > 0 {
		size = min(size, room)
	}
	declared.size[axis] = m.Clamp(size, declared.minimumSize[axis], declared.maximumSize[axis])
}

// find answers the first of declared and everything inside it, in the tree's
// order, that has id and was laid out, or nil.
func (declared *declaredElement[I, M, D, T]) find(id I) *declaredElement[I, M, D, T] {
	if ownID, hasID := declared.id.Get(); hasID && ownID == id && declared.laidOut {
		return declared
	}
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		if found := child.find(id); found != nil {
			return found
		}
	}
	return nil
}

// rect is the element's rectangle, as layout found it.
func (declared *declaredElement[I, M, D, T]) rect() m.Rect {
	return m.Rect{
		X:      declared.position[axisX],
		Y:      declared.position[axisY],
		Width:  declared.size[axisX],
		Height: declared.size[axisY],
	}
}

// measure finds, along an axis, the size declared gives its parent and what it
// is held within, its children having found theirs. The minimum its author set
// beats the maximum its author set, which beats the minimum its content gives,
// and a size its author set beats that minimum too.
func (declared *declaredElement[I, M, D, T]) measure(axis axis) {
	var contentSize, contentMinimumSize float32
	if !declared.ignoresChildrenSize {
		isMainAxis := declared.isMainAxis(axis)
		childCount := 0
		for child := declared.firstChild; child != nil; child = child.nextSibling {
			if isMainAxis {
				contentSize += child.exactSize[axis]
				contentMinimumSize += child.minimumSize[axis]
			} else {
				contentSize = max(contentSize, child.exactSize[axis])
				contentMinimumSize = max(contentMinimumSize, child.minimumSize[axis])
			}
			childCount++
		}
		if isMainAxis {
			gaps := declared.gapAt(axis) * float32(max(childCount-1, 0))
			contentSize += gaps
			contentMinimumSize += gaps
		}
	}
	padding := declared.paddingAt(axis, 0) + declared.paddingAt(axis, 1)
	exactSize := max(contentSize, 0) + padding
	minimumSize := max(contentMinimumSize, 0) + padding

	maximumSize := float32(math.Inf(1))
	if authored, ok := declared.authorMaximum[axis].Get(); ok {
		maximumSize = max(roundUp(authored), 0)
	}
	if authored, ok := declared.authorSize[axis].Get(); ok {
		exactSize = max(roundUp(authored), 0)
		minimumSize = min(minimumSize, exactSize)
	}
	minimumSize = min(minimumSize, maximumSize)
	if authored, ok := declared.authorMinimum[axis].Get(); ok {
		minimumSize = max(roundUp(authored), 0)
		maximumSize = max(maximumSize, minimumSize)
	}

	declared.minimumSize[axis] = minimumSize
	declared.maximumSize[axis] = maximumSize
	declared.exactSize[axis] = m.Clamp(exactSize, minimumSize, maximumSize)
}

// sizeChildren gives each child its length along an axis, declared's own
// being final.
func (declared *declaredElement[I, M, D, T]) sizeChildren(axis axis) {
	if declared.firstChild == nil {
		return
	}
	room := max(declared.size[axis]-declared.paddingAt(axis, 0)-declared.paddingAt(axis, 1), 0)
	if declared.isMainAxis(axis) {
		declared.sizeLine(axis, room)
		return
	}
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		child.sizeAcross(axis, room)
	}
}

// sizeLine shares room, along the main axis, among declared's children and the
// gaps between them.
func (declared *declaredElement[I, M, D, T]) sizeLine(axis axis, room float32) {
	line := &declared.tree.line
	line.items = line.items[:0]
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		line.items = append(line.items, lineItem{
			size:          child.exactSize[axis],
			minimum:       child.minimumSize[axis],
			maximum:       child.maximumSize[axis],
			stretchWeight: child.stretchWeight[axis],
			shrinkWeight:  child.shrinkWeight[axis],
		})
	}
	line.fit(room - declared.gapAt(axis)*float32(max(len(line.items)-1, 0)))
	index := 0
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		child.size[axis] = line.items[index].size
		index++
	}
}

// placeChildren puts each child at its place along an axis in declared's content
// box, the sizes of both being final.
func (declared *declaredElement[I, M, D, T]) placeChildren(axis axis) {
	isMainAxis := declared.isMainAxis(axis)
	gap := declared.gapAt(axis)
	position := declared.position[axis] + declared.paddingAt(axis, 0)
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		child.position[axis] = position
		if isMainAxis {
			position += child.size[axis] + gap
		}
	}
}

// isMainAxis is whether declared lays its children out along an axis.
func (declared *declaredElement[I, M, D, T]) isMainAxis(axis axis) bool {
	return declared.layout == layoutHorizontal && axis == axisX ||
		declared.layout == layoutVertical && axis == axisY
}

// paddingAt is the padding at the start, side 0, or the end, side 1, of an
// axis.
func (declared *declaredElement[I, M, D, T]) paddingAt(axis axis, side int) float32 {
	return max(roundUp(declared.padding[axis][side]), 0)
}

// gapAt is the room between one child and the next along an axis.
func (declared *declaredElement[I, M, D, T]) gapAt(axis axis) float32 {
	return roundUp(declared.gap[axis])
}
