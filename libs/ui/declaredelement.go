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
	// layoutNone has no main axis: it places each child in the content box by
	// that child's alignment on both axes.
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
//   - measureWidths records going down what a share counts against before any
//     size is final, and coming up finds the width and minimum width each
//     element sizes its parent with;
//   - layOutWidths gives the final widths going down, and coming up finds the
//     heights and minimum heights;
//   - layOutHeights, going down, gives the final heights, the places and the
//     clips.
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
	authorSize    [2]authoredLength
	authorMinimum [2]authoredLength
	authorMaximum [2]authoredLength
	// padding is indexed by axis, then by the start or the end of it.
	padding       [2][2]authoredLength
	gap           [2]authoredLength
	stretchWeight [2]float32
	shrinkWeight  [2]float32
	// alignment is the element's own across its parent, and childrenAlignment
	// the one it gives its children.
	alignment         [2]m.Maybe[Alignment]
	childrenAlignment [2]Alignment
	// placement is the edges and pivots set on the element, indexed by axis.
	placement [2]authoredPlacement

	// containingSize is the length of the parent's content box, of its whole box
	// for an element that ignores layout, or of the screen for a root, where the
	// parent's size is a number its setters give, which is known before layout:
	// only there do shares count while the parent is sized.
	containingSize [2]m.Maybe[float32]
	// exactSize is what the element sizes its parent with, and minimumSize the
	// least it does so with.
	exactSize   [2]float32
	minimumSize [2]float32
	// contentMinimumSize is the least what the element holds lets it be, with
	// its padding.
	contentMinimumSize [2]float32
	// size and position are the element's rectangle, in the pixels of the tree's
	// scale, its position from the screen's top left, as every length layout
	// finds is in them.
	size     [2]float32
	position [2]float32

	// rootLayer is the layer the element's root was added on, which Add gives the
	// root and LayOut copies down. layer is the one LayOut finds the element on,
	// counting from rootLayer where layerOffset, which Layer sets, says by how
	// much.
	rootLayer   int32
	layer       int32
	layerOffset m.Maybe[int32]
	// clip is what LayOut finds the element is cut to, where it sticks out of
	// what holds it, in pixels as the rectangle is.
	clip m.Maybe[m.Rect]

	layout layout
	// ignoresLayout is whether the element is out of its parent's layout: it is
	// sized and placed in the parent's whole box, and is no part of what sizes
	// the parent or what the parent shares among its children.
	ignoresLayout bool
	// ignoresChildrenSize is whether the children give the element no size.
	ignoresChildrenSize bool
	// ignoresClip is whether nothing around the element cuts it.
	ignoresClip bool
	// staysOnScreen is whether the element is slid back onto the screen once it
	// is placed.
	staysOnScreen bool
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

// measureWidths is the first pass: going down, it records which of the lengths
// that declared and everything inside it take shares of are known before
// layout, and coming up it finds the widths they size their parents with.
// containingSize is declared's own.
func (declared *declaredElement[I, M, D, T]) measureWidths(containingSize [2]m.Maybe[float32]) {
	declared.containingSize = containingSize
	if declared.firstChild != nil {
		var wholeBoxSize, contentBoxSize [2]m.Maybe[float32]
		for _, axis := range [2]axis{axisX, axisY} {
			wholeBoxSize[axis] = declared.sizeBeforeLayout(axis)
			if size, ok := wholeBoxSize[axis].Get(); ok {
				start, end := declared.paddingAlong(axis, m.Maybe[float32]{})
				contentBoxSize[axis] = m.Some(max(size-start-end, 0))
			}
		}
		for child := declared.firstChild; child != nil; child = child.nextSibling {
			if child.ignoresLayout {
				child.measureWidths(wholeBoxSize)
			} else {
				child.measureWidths(contentBoxSize)
			}
		}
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

// layOutHeights is the third pass. It slides declared, whose own rectangle is
// otherwise final, back onto the screen where StayOnScreen has it, and going
// down gives everything inside it its height and its place, and each its layer
// and its clip. ancestorClip is the rectangle the elements around declared cut
// it to, nothing where none of them does.
func (declared *declaredElement[I, M, D, T]) layOutHeights(ancestorClip m.Maybe[m.Rect]) {
	declared.keepOnScreen()
	childrenClip := declared.settleLayerAndClip(ancestorClip)
	declared.sizeChildren(axisY)
	declared.placeChildren(axisX)
	declared.placeChildren(axisY)
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		child.layOutHeights(childrenClip)
	}
}

// settleLayerAndClip settles, declared's rectangle being final, the layer it
// is on, which is its parent's unless Layer set it, and what it is cut to, and
// takes it among those the tree draws. It answers the rectangle declared's
// children are cut to.
//
// An element is cut only where it sticks out of ancestorClip: to what of that
// is on the screen. The screen is no part of ancestorClip itself, as nothing
// shows outside it however an element is cut.
func (declared *declaredElement[I, M, D, T]) settleLayerAndClip(
	ancestorClip m.Maybe[m.Rect],
) m.Maybe[m.Rect] {
	declared.laidOut = true
	if parent := declared.parent; parent != nil {
		declared.rootLayer = parent.rootLayer
		declared.layer = parent.layer
	} else {
		declared.layer = declared.rootLayer
	}
	if offset, ok := declared.layerOffset.Get(); ok {
		declared.layer = declared.rootLayer + offset
	}
	declared.tree.drawnElements = append(declared.tree.drawnElements, declared)

	declared.clip = m.Maybe[m.Rect]{}
	box := declared.box()
	bounds, ok := ancestorClip.Get()
	if !ok || declared.ignoresClip {
		return m.Some(box)
	}
	toleratedBounds := bounds.Inset(m.Vec2{X: -stickOutTolerance, Y: -stickOutTolerance})
	if !toleratedBounds.Contains(box.Min()) || !toleratedBounds.Contains(box.Max()) {
		screenSize := declared.tree.screenSize
		clip, _ := bounds.Intersection(m.Rect{Width: screenSize[axisX], Height: screenSize[axisY]})
		declared.clip = m.Some(clip)
	}
	box, _ = box.Intersection(bounds)
	return m.Some(box)
}

// sizeAcross gives declared its length along an axis along which it shares its
// room with no sibling: a root on the screen, a child in its parent's content
// box across the main axis, or one that ignores layout in its parent's whole
// box. A share is of that room.
//
// Two opposite edges give the length between them, unless the author set a
// size. Otherwise stretching, which AlignStretch asks for too, fills the room,
// unless the author set a size or an edge or pivot places declared there, and
// shrinking keeps declared within the room; what ignores layout is neither
// stretched nor shrunk. Its minimum and maximum bound every length.
func (declared *declaredElement[I, M, D, T]) sizeAcross(axis axis, room float32) {
	authored := declared.authoredSize(axis, m.Some(room))
	size := authored.Or(declared.exactSize[axis])
	placement := declared.placementAlong(axis)
	between, hasBetween := placement.sizeBetweenEdges(room, declared.tree.scale).Get()
	if hasBetween && !authored.Present() {
		size = between
	} else if !declared.ignoresLayout {
		isPlacedByEdgeOrPivot := placement.edge[0].isSet() || placement.edge[1].isSet() || placement.pivot[0].isSet()
		stretches := declared.stretchWeight[axis] > 0 || declared.alignmentAcross(axis) == AlignStretch
		if stretches && !authored.Present() && !isPlacedByEdgeOrPivot {
			size = max(size, room)
		}
		if declared.shrinkWeight[axis] > 0 {
			size = min(size, room)
		}
	}
	minimumSize, maximumSize := declared.limits(axis, m.Some(room), authored)
	declared.size[axis] = m.Clamp(size, minimumSize, maximumSize)
}

// placementAlong is what declared is placed by along an axis in place of
// alignment: nothing on a child of a horizontal or vertical element, where
// edges and pivots do nothing, unless the child ignores layout.
func (declared *declaredElement[I, M, D, T]) placementAlong(axis axis) authoredPlacement {
	if declared.parent != nil && declared.parent.layout != layoutNone && !declared.ignoresLayout {
		return authoredPlacement{}
	}
	return declared.placement[axis]
}

// sizesGivenAcross answers what declared gives, along an axis across which it
// shares its parent with no sibling, to the size its parent takes from its
// children and to that size's minimum: its own two, its exact edges around them,
// one below zero adding nothing, or, where two relative edges give its size,
// nothing but the minimum its author set.
func (declared *declaredElement[I, M, D, T]) sizesGivenAcross(axis axis) (size, minimumSize float32) {
	placement := declared.placementAlong(axis)
	hasTwoRelativeEdges := placement.edge[0].share.Present() && placement.edge[1].share.Present()
	if hasTwoRelativeEdges && !declared.authorSize[axis].isSet() {
		authoredMinimum, _ := declared.authoredLimits(axis, declared.containingSize[axis])
		return authoredMinimum.Or(0), authoredMinimum.Or(0)
	}
	start := max(placement.edge[0].resolve(m.Maybe[float32]{}, declared.tree.scale).Or(0), 0)
	end := max(placement.edge[1].resolve(m.Maybe[float32]{}, declared.tree.scale).Or(0), 0)
	return declared.exactSize[axis] + start + end, declared.minimumSize[axis] + start + end
}

// alignmentAcross is how declared sits along an axis along which it shares its
// room with no sibling: by its own alignment, or else the one its parent gives
// its children, a root having no parent to give it one.
func (declared *declaredElement[I, M, D, T]) alignmentAcross(axis axis) Alignment {
	alignment, ok := declared.alignment[axis].Get()
	if !ok && declared.parent != nil {
		alignment = declared.parent.childrenAlignment[axis]
	}
	switch alignment {
	case AlignSpaceBetween:
		return AlignStretch
	case AlignSpaceAround, AlignBaseline:
		return AlignCenter
	}
	return alignment
}

// offsetAcross is how far from the start of a room declared lies, its length
// being final, along an axis along which it shares the room with no sibling: by
// its edges and pivots, or else by its alignment. Aligned with no room to spare
// it lies at the start, unless it ignores layout: then it is centred or put at
// the end however large it is.
func (declared *declaredElement[I, M, D, T]) offsetAcross(axis axis, room float32) float32 {
	scale := declared.tree.scale
	if offset, ok := declared.placementAlong(axis).offsetIn(room, declared.size[axis], scale).Get(); ok {
		return offset
	}
	freeRoom := room - declared.size[axis]
	if !declared.ignoresLayout {
		freeRoom = max(freeRoom, 0)
	}
	// Across, an element lies as a line of one would.
	leadingRoom, _ := declared.alignmentAcross(axis).spreadRoom(freeRoom, 1)
	return scale.roundDown(leadingRoom)
}

// skipOutOfLayout answers declared, or the first sibling after it that does not
// ignore layout, or nil where there is none, declared being nil too.
func (declared *declaredElement[I, M, D, T]) skipOutOfLayout() *declaredElement[I, M, D, T] {
	for declared != nil && declared.ignoresLayout {
		declared = declared.nextSibling
	}
	return declared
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

// box is the element's rectangle as layout found it, in pixels.
func (declared *declaredElement[I, M, D, T]) box() m.Rect {
	return m.Rect{
		X:      declared.position[axisX],
		Y:      declared.position[axisY],
		Width:  declared.size[axisX],
		Height: declared.size[axisY],
	}
}

// measure finds, along an axis, the size declared gives its parent and what it
// is held within, its children having found theirs.
func (declared *declaredElement[I, M, D, T]) measure(axis axis) {
	var contentSize, contentMinimumSize float32
	if !declared.ignoresChildrenSize {
		isMainAxis := declared.isMainAxis(axis)
		childCount := 0
		for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
			if isMainAxis {
				contentSize += child.exactSize[axis]
				contentMinimumSize += child.minimumSize[axis]
			} else {
				size, minimumSize := child.sizesGivenAcross(axis)
				contentSize = max(contentSize, size)
				contentMinimumSize = max(contentMinimumSize, minimumSize)
			}
			childCount++
		}
		if isMainAxis {
			gaps := declared.gapAt(axis, m.Maybe[float32]{}) * float32(max(childCount-1, 0))
			contentSize += gaps
			contentMinimumSize += gaps
		}
	}
	start, end := declared.paddingAlong(axis, m.Maybe[float32]{})
	declared.contentMinimumSize[axis] = max(contentMinimumSize, 0) + start + end

	authored := declared.authoredSize(axis, declared.containingSize[axis])
	exactSize := authored.Or(max(contentSize, 0) + start + end)
	minimumSize, maximumSize := declared.limits(axis, declared.containingSize[axis], authored)
	declared.minimumSize[axis] = minimumSize
	declared.exactSize[axis] = m.Clamp(exactSize, minimumSize, maximumSize)
}

// authoredSize answers the size the author set along an axis against
// containingSize, whole and not below zero.
func (declared *declaredElement[I, M, D, T]) authoredSize(axis axis, containingSize m.Maybe[float32]) m.Maybe[float32] {
	authored := declared.authorSize[axis].resolve(containingSize, declared.tree.scale)
	if length, ok := authored.Get(); ok {
		return m.Some(max(declared.tree.scale.roundUp(length), 0))
	}
	return authored
}

// authoredLimits answers the minimum and maximum the author set along an axis,
// shares counting where containingSize is known. An exact and a relative one
// both apply, the tighter winning. The maximum is infinite where none is set.
func (declared *declaredElement[I, M, D, T]) authoredLimits(
	axis axis, containingSize m.Maybe[float32],
) (minimumSize m.Maybe[float32], maximumSize float32) {
	scale := declared.tree.scale
	maximumSize = float32(math.Inf(1))
	if length, ok := declared.authorMaximum[axis].resolve(m.Maybe[float32]{}, scale).Get(); ok {
		maximumSize = max(length, 0)
	}
	if length, ok := declared.authorMinimum[axis].resolve(m.Maybe[float32]{}, scale).Get(); ok {
		minimumSize = m.Some(max(length, 0))
	}
	containingLength, known := containingSize.Get()
	if !known {
		return minimumSize, maximumSize
	}
	if share, ok := declared.authorMaximum[axis].share.Get(); ok {
		maximumSize = min(maximumSize, max(scale.roundUp(share*containingLength), 0))
	}
	if share, ok := declared.authorMinimum[axis].share.Get(); ok {
		minimumSize = m.Some(max(minimumSize.Or(0), scale.roundUp(share*containingLength)))
	}
	return minimumSize, maximumSize
}

// limits answers what declared is held within along an axis, authored being the
// size its author set there. The minimum its author set beats the maximum its
// author set, which beats the minimum its content gives, and the size its
// author set beats that minimum too.
func (declared *declaredElement[I, M, D, T]) limits(
	axis axis, containingSize, authored m.Maybe[float32],
) (minimumSize, maximumSize float32) {
	authoredMinimum, maximumSize := declared.authoredLimits(axis, containingSize)
	if length, ok := authoredMinimum.Get(); ok {
		return length, max(maximumSize, length)
	}
	minimumSize = declared.contentMinimumSize[axis]
	if length, ok := authored.Get(); ok {
		minimumSize = min(minimumSize, length)
	}
	return min(minimumSize, maximumSize), maximumSize
}

// sizeBeforeLayout is the size declared's setters give it along an axis, where
// that is known before layout: its exact one, or its share of a containing size
// known by then, within the limits set the same way.
func (declared *declaredElement[I, M, D, T]) sizeBeforeLayout(axis axis) m.Maybe[float32] {
	authored := declared.authoredSize(axis, declared.containingSize[axis])
	length, ok := authored.Get()
	if !ok {
		return authored
	}
	// The content's minimum, not found yet, does not count: the size the author
	// set beats it.
	minimumSize, maximumSize := declared.limits(axis, declared.containingSize[axis], authored)
	return m.Some(m.Clamp(length, minimumSize, maximumSize))
}

// sizeChildren gives each child its length along an axis, declared's own
// being final.
func (declared *declaredElement[I, M, D, T]) sizeChildren(axis axis) {
	if declared.firstChild == nil {
		return
	}
	start, end := declared.paddingAlong(axis, m.Some(declared.size[axis]))
	room := max(declared.size[axis]-start-end, 0)
	// What ignores layout is sized in the whole box, however the rest are laid
	// out.
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		if child.ignoresLayout {
			child.sizeAcross(axis, declared.size[axis])
		}
	}
	if declared.isMainAxis(axis) {
		declared.sizeLine(axis, room)
		return
	}
	for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
		child.sizeAcross(axis, room)
	}
}

// sizeLine shares room, along the main axis, among declared's children and the
// gaps between them.
func (declared *declaredElement[I, M, D, T]) sizeLine(axis axis, room float32) {
	line := &declared.tree.line
	line.items = line.items[:0]
	for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
		// A share along a line stays unrounded: the line rounds its sizes
		// together.
		authored := child.authorSize[axis].resolve(m.Some(room), declared.tree.scale)
		if length, ok := authored.Get(); ok {
			authored = m.Some(max(length, 0))
		}
		minimumSize, maximumSize := child.limits(axis, m.Some(room), authored)
		stretchWeight := child.stretchWeight[axis]
		if stretchWeight <= 0 && declared.childrenAlignment[axis] == AlignStretch && !authored.Present() {
			stretchWeight = 1
		}
		line.items = append(line.items, lineItem{
			size:          m.Clamp(authored.Or(child.exactSize[axis]), minimumSize, maximumSize),
			minimum:       minimumSize,
			maximum:       maximumSize,
			stretchWeight: stretchWeight,
			shrinkWeight:  child.shrinkWeight[axis],
		})
	}
	gaps := declared.gapAt(axis, m.Some(room)) * float32(max(len(line.items)-1, 0))
	line.fit(room-gaps, declared.tree.scale)
	index := 0
	for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
		child.size[axis] = line.items[index].size
		index++
	}
}

// placeChildren puts each child at its place along an axis in declared's content
// box, or in its whole box one that ignores layout, the sizes of both being
// final.
func (declared *declaredElement[I, M, D, T]) placeChildren(axis axis) {
	if declared.firstChild == nil {
		return
	}
	paddingStart, paddingEnd := declared.paddingAlong(axis, m.Some(declared.size[axis]))
	start := declared.position[axis] + paddingStart
	room := max(declared.size[axis]-paddingStart-paddingEnd, 0)
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		if child.ignoresLayout {
			child.position[axis] = declared.position[axis] + child.offsetAcross(axis, declared.size[axis])
		}
	}
	if declared.isMainAxis(axis) {
		declared.placeLine(axis, start, room)
		return
	}
	for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
		child.position[axis] = start + child.offsetAcross(axis, room)
	}
}

// keepOnScreen slides declared, once placed, back onto the screen where it
// stays on screen: along an axis it is longer than the screen on, to the
// screen's start. What it holds, placed after it, goes with it.
func (declared *declaredElement[I, M, D, T]) keepOnScreen() {
	if !declared.staysOnScreen {
		return
	}
	for _, axis := range [2]axis{axisX, axisY} {
		screenSize := declared.tree.screenSize[axis]
		declared.position[axis] = max(min(declared.position[axis], screenSize-declared.size[axis]), 0)
	}
}

// placeLine puts declared's children one after another along the main axis,
// from start, their gaps between them, and spreads what room they leave as
// declared's alignment says.
func (declared *declaredElement[I, M, D, T]) placeLine(axis axis, start, room float32) {
	gap := declared.gapAt(axis, m.Some(room))
	var usedRoom float32
	childCount := 0
	for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
		usedRoom += child.size[axis]
		childCount++
	}
	usedRoom += gap * float32(max(childCount-1, 0))
	freeRoom := max(room-usedRoom, 0)
	leadingRoom, roomBetween := declared.childrenAlignment[axis].spreadRoom(freeRoom, childCount)

	position := start
	index := 0
	for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
		// What is spread is rounded down as a whole at each child, so the room
		// is split into whole pixels that add up to it.
		offset := declared.tree.scale.roundDown(leadingRoom + float32(index)*roomBetween)
		child.position[axis] = position + offset
		position += child.size[axis] + gap
		index++
	}
}

// isMainAxis is whether declared lays its children out along an axis.
func (declared *declaredElement[I, M, D, T]) isMainAxis(axis axis) bool {
	return declared.layout == layoutHorizontal && axis == axisX ||
		declared.layout == layoutVertical && axis == axisY
}

// paddingAlong is the padding at the start and at the end of an axis, a share
// being of finalLength, the element's own length there. While the element's
// parent is sized that length is not final, and the exact padding counts.
func (declared *declaredElement[I, M, D, T]) paddingAlong(
	axis axis, finalLength m.Maybe[float32],
) (start, end float32) {
	scale := declared.tree.scale
	start = max(scale.roundUp(declared.padding[axis][0].resolve(finalLength, scale).Or(0)), 0)
	end = max(scale.roundUp(declared.padding[axis][1].resolve(finalLength, scale).Or(0)), 0)
	return start, end
}

// gapAt is the room between one child and the next along an axis, a share being
// of contentLength, the length of the element's content box there. While the
// element's parent is sized that length is not final, and the exact gap counts.
func (declared *declaredElement[I, M, D, T]) gapAt(axis axis, contentLength m.Maybe[float32]) float32 {
	scale := declared.tree.scale
	return scale.roundUp(declared.gap[axis].resolve(contentLength, scale).Or(0))
}
