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
	// layoutGrid has no main axis: it places each child in a cell of its columns
	// and rows.
	layoutGrid
)

// declaredElement is one element as declared, with what layout found of it. It
// lies in one of its tree's chunks, which never move, until the tree hands it
// out again after a Reset.
//
// Layout is three passes, each one walk of the tree, entering a parent before
// its children and leaving it after them:
//
//   - measureWidths records going down what a share counts against before any
//     size is final and which heights are known by then, and coming up asks each
//     visual for its size and minimum and finds the width and minimum width
//     each element sizes its parent with, a grid's shape and, inside a grid
//     that goes by heights to choose one, its height with nothing wrapped;
//   - layOutWidths gives the final widths going down, where a grid may choose
//     its shape again, and coming up asks a visual for its height at that width
//     and finds the heights, minimum heights and baselines;
//   - layOutHeights, going down, gives the final heights, the places and the
//     clips.
//
// The two axes share their code: measure finds one element's sizes along an
// axis from its visual's and its children's, sizeChildren gives them their
// final ones and placeChildren their places. What is kept for an axis is indexed
// by it.
//
// A grid with both its columns and rows set marks, going down in the first pass
// and before anything else, the children it has no cell for. No pass reaches
// those or anything inside them, so laidOut stays false there.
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
	// least it does so with. Between the first two passes its height is the one
	// with nothing wrapped, where needsUnwrappedHeight.
	exactSize   [2]float32
	minimumSize [2]float32
	// contentMinimumSize is the least what the element holds lets it be, with
	// its padding.
	contentMinimumSize [2]float32
	// visual is what the element shows, nil where it shows nothing.
	visual elementVisual[M]
	// visualSize and visualMinimumSize are what the visual answered DefaultSize
	// and MinimumSize with, as it answered them, in units.
	visualSize        [2]float32
	visualMinimumSize [2]float32
	// aspectRatio is the width over height the author set, zero where none is.
	aspectRatio float32
	// heightBeforeWidths is the height the element will have, where that is known
	// before any width is: only there does a ratio give a width from it.
	heightBeforeWidths m.Maybe[float32]
	// baseline is how far below the element's top its first baseline lies, once
	// a horizontal has asked, which baselineFound says.
	baseline      m.Maybe[float32]
	baselineFound bool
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
	// authorTrackCount is the columns, at axisX, and the rows, at axisY, the
	// author set, zero where unset, and gridShape what the first pass makes of
	// them for a grid, or the second where the grid chooses its shape again.
	authorTrackCount [2]int
	gridShape        gridShape
	// cellOffset is how far into its grid's content box the element's cell
	// starts, and cellSize the cell's size.
	cellOffset [2]float32
	cellSize   [2]float32
	// hasNoCell is whether the element is a child its grid has no cell for,
	// which is out of the grid's layout and is not laid out itself.
	hasNoCell bool
	// needsUnwrappedHeight is whether a grid around the element goes by heights
	// to choose its shape, so that the first pass finds the element's.
	needsUnwrappedHeight bool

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
	// ignoresVisualSize is whether the visual gives the element no size, and
	// preservesAspectRatio whether the element keeps the visual's ratio.
	ignoresVisualSize    bool
	preservesAspectRatio bool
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

// sizeAsRoot runs the first two passes over declared and everything inside it,
// and gives it, as a root, its size on a screen of width by height.
func (declared *declaredElement[I, M, D, T]) sizeAsRoot(width, height float32) {
	declared.measureWidths([2]m.Maybe[float32]{m.Some(width), m.Some(height)})
	declared.sizeAcross(axisX, width)
	declared.layOutWidths()
	declared.sizeAcross(axisY, height)
}

// measureWidths is the first pass: going down, it records which of the lengths
// that declared and everything inside it take shares of are known before
// layout, and which heights are known before any width, and coming up it asks
// the visuals for their sizes and finds the widths they all size their parents
// with. containingSize is declared's own.
func (declared *declaredElement[I, M, D, T]) measureWidths(containingSize [2]m.Maybe[float32]) {
	declared.containingSize = containingSize
	declared.baselineFound = false
	// Only a grid choosing its shape with a height set goes by heights.
	parent := declared.parent
	declared.needsUnwrappedHeight = parent != nil && (parent.needsUnwrappedHeight ||
		parent.layout == layoutGrid && parent.choosesGridShape() && parent.authorSize[axisY].exact.Present())
	declared.heightBeforeWidths = declared.findHeightBeforeWidths()
	if declared.firstChild != nil {
		if declared.layout == layoutGrid {
			declared.markChildrenWithoutCells()
		}
		var wholeBoxSize, contentBoxSize [2]m.Maybe[float32]
		for _, axis := range [2]axis{axisX, axisY} {
			wholeBoxSize[axis] = declared.sizeBeforeLayout(axis)
			// A grid's children take their shares of their cells, whose sizes
			// nothing set on the grid gives.
			if size, ok := wholeBoxSize[axis].Get(); ok && declared.layout != layoutGrid {
				start, end := declared.paddingAlong(axis, m.Maybe[float32]{})
				contentBoxSize[axis] = m.Some(max(size-start-end, 0))
			}
		}
		for child := declared.firstChild; child != nil; child = child.nextSibling {
			switch {
			case child.hasNoCell:
			case child.ignoresLayout:
				child.measureWidths(wholeBoxSize)
			default:
				child.measureWidths(contentBoxSize)
			}
		}
	}
	declared.askVisualSizes()
	if declared.layout == layoutGrid {
		declared.gridShape = declared.findGridShape()
	}
	declared.measure(axisX)
	if declared.needsUnwrappedHeight {
		declared.measureUnwrappedHeight()
	}
}

// layOutWidths is the second pass: going down, it gives everything inside
// declared, whose own width is final, its width, and coming up it finds the
// heights each sizes its parent with.
func (declared *declaredElement[I, M, D, T]) layOutWidths() {
	declared.sizeChildren(axisX)
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		if !child.hasNoCell {
			child.layOutWidths()
		}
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
		if !child.hasNoCell {
			child.layOutHeights(childrenClip)
		}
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
// box across the main axis, a grid's child in its cell, or one that ignores
// layout in its parent's whole box. A share is of that room.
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
// alignment: nothing on a child of a horizontal, vertical or grid element, where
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
	case AlignSpaceAround:
		return AlignCenter
	case AlignBaseline:
		// Only a horizontal's children share a baseline, along Y.
		if axis != axisY || declared.parent == nil || declared.parent.layout != layoutHorizontal {
			return AlignCenter
		}
	}
	return alignment
}

// rowBaseline answers the baseline declared's parent sits it on: none unless the
// parent is a horizontal that aligns it so, declared does not fill it across,
// and declared has one.
func (declared *declaredElement[I, M, D, T]) rowBaseline() m.Maybe[float32] {
	if declared.alignmentAcross(axisY) != AlignBaseline || declared.stretchWeight[axisY] > 0 {
		return m.Maybe[float32]{}
	}
	return declared.findBaseline()
}

// baselineExtents answers how far above the baseline declared's children share
// those on it reach, their ascent, and how far below it, their descent, and
// whether any sits on it.
func (declared *declaredElement[I, M, D, T]) baselineExtents() (ascent, descent float32, isShared bool) {
	for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
		if baseline, ok := child.rowBaseline().Get(); ok {
			ascent = max(ascent, baseline)
			descent = max(descent, child.exactSize[axisY]-baseline)
			isShared = true
		}
	}
	return ascent, descent, isShared
}

// findBaseline answers how far below declared's top its first baseline lies, its
// width being final and its height the one it sizes its parent with, asking its
// visual once a layout.
func (declared *declaredElement[I, M, D, T]) findBaseline() m.Maybe[float32] {
	if !declared.baselineFound {
		declared.baseline = declared.measureBaseline()
		declared.baselineFound = true
	}
	return declared.baseline
}

// measureBaseline is the visual's baseline where it has one, and otherwise a
// vertical's first child's, or a horizontal's: the one its children share, and
// where none sits on one, its first child's. A child that ignores layout is
// none of these. Any other element, a grid among them, has none.
func (declared *declaredElement[I, M, D, T]) measureBaseline() m.Maybe[float32] {
	height := declared.exactSize[axisY]
	top, bottom := declared.paddingAlong(axisY, m.Some(height))
	if declared.visual != nil {
		left, right := declared.paddingAlong(axisX, m.Some(declared.size[axisX]))
		scale := declared.tree.scale
		width := scale.scaleLengthToUnits(max(declared.size[axisX]-left-right, 0))
		contentHeight := scale.scaleLengthToUnits(max(height-top-bottom, 0))
		if baseline, ok := declared.visual.baseline(declared.tree.measurer, width, contentHeight); ok {
			return m.Some(top + scale.roundUpToPixels(baseline))
		}
	}
	firstChild := declared.firstChild.skipOutOfLayout()
	if declared.layout == layoutNone || declared.layout == layoutGrid || firstChild == nil {
		return m.Maybe[float32]{}
	}
	if declared.layout == layoutHorizontal {
		if ascent, _, isShared := declared.baselineExtents(); isShared {
			return m.Some(top + ascent)
		}
	}
	baseline, ok := firstChild.findBaseline().Get()
	if !ok {
		return m.Maybe[float32]{}
	}
	var offset float32
	if declared.layout == layoutHorizontal {
		// The child is sized and placed across as the third pass will do it, which
		// gives it its height anew.
		room := max(height-top-bottom, 0)
		firstChild.sizeAcross(axisY, room)
		offset = firstChild.offsetAcross(axisY, room)
	}
	return m.Some(top + offset + baseline)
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

// skipOutOfLayout answers declared, or the first sibling after it that is in its
// parent's layout, or nil where there is none, declared being nil too. A child
// that ignores layout is out of it, as is one a grid has no cell for.
func (declared *declaredElement[I, M, D, T]) skipOutOfLayout() *declaredElement[I, M, D, T] {
	for declared != nil && (declared.ignoresLayout || declared.hasNoCell) {
		declared = declared.nextSibling
	}
	return declared
}

// find answers the first of declared and everything inside it, in the tree's
// order, that has id and was laid out, or nil. A child its grid has no cell for,
// and what is inside it, is passed over: an earlier layout may have reached it,
// when it had one.
func (declared *declaredElement[I, M, D, T]) find(id I) *declaredElement[I, M, D, T] {
	if ownID, hasID := declared.id.Get(); hasID && ownID == id && declared.laidOut {
		return declared
	}
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		if child.hasNoCell {
			continue
		}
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
// is held within, its children having found theirs. What the author did not set
// is the ratio's, where one fills the axis, and otherwise the larger of what the
// visual and the children give, with the padding.
func (declared *declaredElement[I, M, D, T]) measure(axis axis) {
	var contentSize, contentMinimumSize float32
	switch {
	case declared.ignoresChildrenSize:
	case declared.layout == layoutGrid:
		contentSize, contentMinimumSize = declared.sumTracks(axis)
	default:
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
		if declared.layout == layoutHorizontal && axis == axisY {
			ascent, descent, _ := declared.baselineExtents()
			contentSize = max(contentSize, ascent+descent)
		}
	}
	visualSize, visualMinimumSize := declared.findVisualSizes(axis)
	contentSize = max(contentSize, visualSize)
	contentMinimumSize = max(contentMinimumSize, visualMinimumSize)
	start, end := declared.paddingAlong(axis, m.Maybe[float32]{})
	declared.contentMinimumSize[axis] = max(contentMinimumSize, 0) + start + end

	authored := declared.authoredSize(axis, declared.containingSize[axis])
	ratioSize := declared.sizeFromRatio(axis, declared.size[axisX], axis == axisY)
	exactSize := authored.Or(ratioSize.Or(max(contentSize, 0) + start + end))
	minimumSize, maximumSize := declared.limits(axis, declared.containingSize[axis], authored)
	declared.minimumSize[axis] = minimumSize
	declared.exactSize[axis] = m.Clamp(exactSize, minimumSize, maximumSize)
}

// measureUnwrappedHeight finds, coming up in the first pass, the height
// declared would size its parent with were nothing in it wrapped, which a grid
// choosing its shape reads of its children before any of them has a width. It
// is kept as declared's exact height until the second pass finds the one at the
// final width. Baselines, which are asked at a final width, add nothing to it.
func (declared *declaredElement[I, M, D, T]) measureUnwrappedHeight() {
	var contentHeight float32
	switch {
	case declared.ignoresChildrenSize:
	case declared.layout == layoutGrid:
		contentHeight, _ = declared.sumTracks(axisY)
	default:
		isMainAxis := declared.isMainAxis(axisY)
		childCount := 0
		for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
			if isMainAxis {
				contentHeight += child.exactSize[axisY]
			} else {
				height, _ := child.sizesGivenAcross(axisY)
				contentHeight = max(contentHeight, height)
			}
			childCount++
		}
		if isMainAxis {
			contentHeight += declared.gapAt(axisY, m.Maybe[float32]{}) * float32(max(childCount-1, 0))
		}
	}
	if !declared.ignoresVisualSize {
		contentHeight = max(contentHeight, declared.tree.scale.roundUpToPixels(declared.visualSize[axisY]))
	}
	top, bottom := declared.paddingAlong(axisY, m.Maybe[float32]{})

	// No width is final yet, so a ratio takes the height from the one declared
	// sizes its parent with.
	ratioSize := declared.sizeFromRatio(axisY, declared.exactSize[axisX], false)
	authored := declared.authoredSize(axisY, declared.containingSize[axisY])
	height := authored.Or(ratioSize.Or(max(contentHeight, 0) + top + bottom))
	// The content's minimum height is not known before widths.
	declared.exactSize[axisY] = declared.holdToAuthoredLimits(axisY, declared.containingSize[axisY], height)
}

// findHeightBeforeWidths answers the height declared will have, where that is
// known before any width is: one set on it, or one the room it is in gives it,
// between two opposite edges or by stretching it across, where that room's
// height is itself known.
func (declared *declaredElement[I, M, D, T]) findHeightBeforeWidths() m.Maybe[float32] {
	// room is the height of what declared is sized in: its parent's content box,
	// the parent's whole box where it ignores layout, or the screen.
	room := declared.containingSize[axisY]
	if parent := declared.parent; parent != nil {
		room = parent.heightBeforeWidths
		// A grid's child is sized in its cell, whose height is not known before
		// widths.
		if parent.layout == layoutGrid && !declared.ignoresLayout {
			room = m.Maybe[float32]{}
		}
		if height, ok := room.Get(); ok && !declared.ignoresLayout {
			start, end := parent.paddingAlong(axisY, m.Maybe[float32]{})
			room = m.Some(max(height-start-end, 0))
		}
	}
	// As in sizeAcross, nothing stretches or shrinks what ignores layout, and
	// along its main axis a line's child is not stretched across.
	canStretchAndShrink := !declared.ignoresLayout &&
		(declared.parent == nil || !declared.parent.isMainAxis(axisY))
	roomHeight, isRoomKnown := room.Get()
	height, ok := declared.authoredSize(axisY, room).Get()
	if !ok {
		if !isRoomKnown {
			return m.Maybe[float32]{}
		}
		placement := declared.placementAlong(axisY)
		isPlacedByEdgeOrPivot := placement.edge[0].isSet() || placement.edge[1].isSet() || placement.pivot[0].isSet()
		stretches := declared.stretchWeight[axisY] > 0 || declared.alignmentAcross(axisY) == AlignStretch
		if between, hasTwoEdges := placement.sizeBetweenEdges(roomHeight, declared.tree.scale).Get(); hasTwoEdges {
			height = between
		} else if canStretchAndShrink && stretches && !isPlacedByEdgeOrPivot {
			height = roomHeight
		} else {
			return m.Maybe[float32]{}
		}
	} else if isRoomKnown && canStretchAndShrink && declared.shrinkWeight[axisY] > 0 {
		height = min(height, roomHeight)
	}
	return m.Some(declared.holdToAuthoredLimits(axisY, room, height))
}

// askVisualSizes asks the visual for the sizes it needs no width for.
func (declared *declaredElement[I, M, D, T]) askVisualSizes() {
	declared.visualSize = [2]float32{}
	declared.visualMinimumSize = [2]float32{}
	if declared.visual == nil {
		return
	}
	// An ignored size is still asked for where the ratio kept is the visual's.
	if !declared.ignoresVisualSize || declared.preservesAspectRatio {
		size := declared.visual.defaultSize(declared.tree.measurer)
		declared.visualSize = [2]float32{size.X, size.Y}
	}
	if !declared.ignoresVisualSize {
		minimumSize := declared.visual.minimumSize(declared.tree.measurer)
		declared.visualMinimumSize = [2]float32{minimumSize.X, minimumSize.Y}
	}
}

// sizeFromRatio answers the length the ratio declared keeps gives it along an
// axis neither the author's size nor two opposite edges set: a width from the
// height known before any width, and a height from that one, or else from width,
// which a relative padding is a share of only where isWidthFinal.
func (declared *declaredElement[I, M, D, T]) sizeFromRatio(
	axis axis, width float32, isWidthFinal bool,
) m.Maybe[float32] {
	// The author's ratio is of the whole box, and the visual's of the content
	// box, inside the padding.
	ratio := declared.aspectRatio
	isOfContentBox := false
	if ratio == 0 && declared.preservesAspectRatio && declared.visualSize[axisX] > 0 && declared.visualSize[axisY] > 0 {
		ratio = declared.visualSize[axisX] / declared.visualSize[axisY]
		isOfContentBox = true
	}
	heightBeforeWidths, isHeightKnown := declared.heightBeforeWidths.Get()
	placement := declared.placementAlong(axis)
	hasTwoEdges := placement.edge[0].isSet() && placement.edge[1].isSet()
	switch {
	// A width follows a known height alone, and a height still to come as a
	// share, or a length between two edges, is what sizes an axis, so no ratio
	// does.
	case ratio == 0, hasTwoEdges,
		axis == axisX && !isHeightKnown, axis == axisY && declared.authorSize[axisY].share.Present():
		return m.Maybe[float32]{}
	case axis == axisY && isHeightKnown:
		return declared.heightBeforeWidths
	}

	var left, right, top, bottom float32
	if isOfContentBox {
		var finalWidth m.Maybe[float32]
		if isWidthFinal {
			finalWidth = m.Some(width)
		}
		left, right = declared.paddingAlong(axisX, finalWidth)
		top, bottom = declared.paddingAlong(axisY, m.Maybe[float32]{})
	}
	if axis == axisX {
		return m.Some(declared.tree.scale.roundUp(max(heightBeforeWidths-top-bottom, 0)*ratio) + left + right)
	}
	return m.Some(declared.tree.scale.roundUp(max(width-left-right, 0)/ratio) + top + bottom)
}

// findVisualSizes answers the size the visual gives the content box along an
// axis, in pixels, and the least it lets it be, both zero where it gives none.
// The visual answers and is told units. Along Y the
// element's width is final, and a visual whose height depends on it is asked for
// that height, which is both.
func (declared *declaredElement[I, M, D, T]) findVisualSizes(axis axis) (size, minimumSize float32) {
	if declared.visual == nil || declared.ignoresVisualSize {
		return 0, 0
	}
	scale := declared.tree.scale
	size = declared.visualSize[axis]
	minimumSize = declared.visualMinimumSize[axis]
	if axis == axisY {
		start, end := declared.paddingAlong(axisX, m.Some(declared.size[axisX]))
		width := scale.scaleLengthToUnits(max(declared.size[axisX]-start-end, 0))
		if height, ok := declared.visual.heightForWidth(declared.tree.measurer, width); ok {
			size = height
			minimumSize = height
		}
	}
	return max(scale.roundUpToPixels(size), 0), max(scale.roundUpToPixels(minimumSize), 0)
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

// holdToAuthoredLimits answers length held within the minimum and maximum the
// author set along an axis, the minimum beating the maximum. What the content
// gives holds nothing here.
func (declared *declaredElement[I, M, D, T]) holdToAuthoredLimits(
	axis axis, containingSize m.Maybe[float32], length float32,
) float32 {
	authoredMinimum, maximumSize := declared.authoredLimits(axis, containingSize)
	minimumSize := authoredMinimum.Or(0)
	return m.Clamp(length, minimumSize, max(maximumSize, minimumSize))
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
	if declared.layout == layoutGrid {
		declared.sizeCells(axis, room)
		return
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
	if declared.layout == layoutGrid {
		for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
			child.position[axis] = start + child.cellOffset[axis] + child.offsetAcross(axis, child.cellSize[axis])
		}
		return
	}
	if declared.isMainAxis(axis) {
		declared.placeLine(axis, start, room)
		return
	}
	for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
		child.position[axis] = start + child.offsetAcross(axis, room)
	}
	if declared.layout != layoutHorizontal {
		return
	}
	// Across a horizontal, which is along Y, what sits on the baseline goes to
	// it.
	ascent, _, isShared := declared.baselineExtents()
	if !isShared {
		return
	}
	for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
		if baseline, ok := child.rowBaseline().Get(); ok {
			child.position[axis] = start + ascent - baseline
		}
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

// markChildrenWithoutCells marks the children a grid has no cell for: where its
// columns and its rows are both set, those in its layout past the last cell.
func (declared *declaredElement[I, M, D, T]) markChildrenWithoutCells() {
	columnCount := declared.authorTrackCount[axisX]
	rowCount := declared.authorTrackCount[axisY]
	cellIndex := 0
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		// Every child is marked anew, one that has come to ignore layout since a
		// Measure too. Dividing, where multiplying the counts could overflow.
		child.hasNoCell = !child.ignoresLayout && columnCount > 0 && rowCount > 0 && cellIndex/columnCount >= rowCount
		if !child.ignoresLayout {
			cellIndex++
		}
	}
}

// findGridShape answers the columns and rows a grid has for the children in its
// layout: those set on it, or else those it chooses by what is set on it.
func (declared *declaredElement[I, M, D, T]) findGridShape() gridShape {
	if declared.choosesGridShape() {
		return declared.chooseGridShape(declared.findSetContentSize(axisX), declared.gapAt(axisX, m.Maybe[float32]{}))
	}
	cellCount := 0
	for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
		cellCount++
	}
	return makeGridShape(declared.authorTrackCount, cellCount)
}

// choosesGridShape is whether neither columns nor rows are set on a grid, which
// then chooses how many it has of both.
func (declared *declaredElement[I, M, D, T]) choosesGridShape() bool {
	return declared.authorTrackCount == [2]int{}
}

// chooseGridShape answers the shape a grid that chooses one picks, going by
// width, that of its content box, where it is to go by a width, with gapX
// between two columns, and by the height set on it. Its children have found
// their exact widths and their heights with nothing wrapped.
func (declared *declaredElement[I, M, D, T]) chooseGridShape(width m.Maybe[float32], gapX float32) gridShape {
	cellCount := 0
	var largestCell [2]float32
	for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
		largestCell[axisX] = max(largestCell[axisX], child.exactSize[axisX])
		largestCell[axisY] = max(largestCell[axisY], child.exactSize[axisY])
		cellCount++
	}
	room := [2]m.Maybe[float32]{width, declared.findSetContentSize(axisY)}
	gap := [2]float32{gapX, declared.gapAt(axisY, m.Maybe[float32]{})}
	return makeChosenGridShape(cellCount, room, largestCell, gap)
}

// findSetContentSize answers the length of the content box along an axis, where
// what is set on the element itself gives it one: the exact size set there, or,
// along X, the exact maximum where no size is set, within the exact limits and
// less the exact padding. A share gives none.
func (declared *declaredElement[I, M, D, T]) findSetContentSize(axis axis) m.Maybe[float32] {
	size, ok := declared.authoredSize(axis, m.Maybe[float32]{}).Get()
	if !ok {
		if axis != axisX || !declared.authorMaximum[axis].exact.Present() {
			return m.Maybe[float32]{}
		}
		_, size = declared.authoredLimits(axis, m.Maybe[float32]{})
	}
	size = declared.holdToAuthoredLimits(axis, m.Maybe[float32]{}, size)
	start, end := declared.paddingAlong(axis, m.Maybe[float32]{})
	return m.Some(max(size-start-end, 0))
}

// fillTracks fills the tree's line with a grid's columns along X, or its rows
// along Y, each as large as the largest child in it and with the largest
// minimum there.
func (declared *declaredElement[I, M, D, T]) fillTracks(axis axis) *line {
	line := &declared.tree.line
	line.items = line.items[:0]
	for range declared.gridShape.trackCount[axis] {
		line.items = append(line.items, lineItem{})
	}
	cellIndex := 0
	for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
		track := &line.items[declared.gridShape.trackOf(axis, cellIndex)]
		track.size = max(track.size, child.exactSize[axis])
		track.minimum = max(track.minimum, child.minimumSize[axis])
		cellIndex++
	}
	return line
}

// sumTracks answers what a grid's columns along X, or its rows along Y, give its
// size and that size's minimum: theirs side by side, with the exact gaps between
// them. A grid that chooses its shape can be left with one column, so its
// minimum width is the largest of its children's.
func (declared *declaredElement[I, M, D, T]) sumTracks(axis axis) (size, minimumSize float32) {
	line := declared.fillTracks(axis)
	size = declared.gapAt(axis, m.Maybe[float32]{}) * float32(len(line.items)-1)
	minimumSize = size
	var widestMinimum float32
	for _, track := range line.items {
		size += track.size
		minimumSize += track.minimum
		widestMinimum = max(widestMinimum, track.minimum)
	}
	if axis == axisX && declared.choosesGridShape() {
		minimumSize = widestMinimum
	}
	return size, minimumSize
}

// sizeCells fits a grid's columns along X, or its rows along Y, into room, the
// length of its content box, and sizes each child in its cell.
func (declared *declaredElement[I, M, D, T]) sizeCells(axis axis, room float32) {
	// A grid that chose its shape keeps it unless its parent gives it a width
	// other than the one it asked for, and then chooses for the width it got.
	// Its children still have their heights with nothing wrapped.
	widthChange := max(declared.size[axisX]-declared.exactSize[axisX], declared.exactSize[axisX]-declared.size[axisX])
	if axis == axisX && declared.choosesGridShape() && widthChange > roundingTolerance {
		declared.gridShape = declared.chooseGridShape(m.Some(room), declared.gapAt(axisX, m.Some(room)))
	}
	line := declared.fillTracks(axis)
	line.fitTracks(room, declared.gapAt(axis, m.Some(room)), declared.tree.scale)
	cellIndex := 0
	for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
		track := line.items[declared.gridShape.trackOf(axis, cellIndex)]
		child.cellOffset[axis] = track.offset
		child.cellSize[axis] = track.size
		child.sizeAcross(axis, track.size)
		cellIndex++
	}
}
