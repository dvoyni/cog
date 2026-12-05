package ui

import (
	"cmp"
	"fmt"
	"math"
	"slices"

	"github.com/dvoyni/cog/libs/m"
)

// axis indexes what is kept for each screen axis.
type axis int

const (
	axisX axis = iota
	axisY
)

// axisFlags are none, one or both of the axes.
type axisFlags uint8

const (
	axisFlagX axisFlags = 1 << axisX
	axisFlagY axisFlags = 1 << axisY
)

// paddingRoundingStepCount is how many times a length around relative padding is
// grown to make up for the padding rounding up: as many as shares of up to nine
// tenths of the length take.
const paddingRoundingStepCount = 8

// declaredElement is one element as declared, with what layout found of it. It
// lies in one of its tree's chunks, which never move, until a Reset clears it for
// the tree to hand out again.
//
// Layout is three passes, each one walk of the tree, entering a parent before
// its children and leaving it after them:
//
//   - measureWidths records going down what a share counts against before any
//     size is final and which heights are known by then, and coming up asks each
//     visual for its size and minimum, finds a grid's shape, breaks a wrapping
//     vertical element into columns and finds the width and minimum width each
//     element sizes its parent with;
//   - layOutWidths gives the final widths going down, breaking a wrapping
//     horizontal element into lines and letting a grid choose its shape again,
//     and coming up asks a visual for its height at that width and finds the
//     heights, minimum heights and baselines;
//   - layOutHeights, going down, gives the final heights, the places, those of a
//     scroll area's content moved by its position, and the clips.
//
// The two axes share their code: measure finds one element's sizes along an
// axis from its visual's and its children's, sizeChildren gives them their
// final ones and placeChildren their places. What is kept for an axis is indexed
// by it.
//
// The children in the layout of any element but a grid are taken line by line,
// from a line's first child to the one findNextLine answers: all of them are one
// line unless the element wraps.
//
// Within the first pass, what lies in the layout of a wrapping vertical or of a grid
// that chooses its shape, either of a set height, is walked once more, for the
// heights it has with nothing wrapped: once, however many of them hold it.
//
// A grid with both its columns and rows set marks, going down in the first pass
// and before anything else, the children it has no cell for. No pass reaches
// those or anything inside them, so laidOut stays false there.
//
// Parts, which size nothing but themselves, are passed over until the third pass, once
// the content of what they are parts of is placed. Those that show are then sized, by
// both first passes, and placed, and the walk goes on into them.
type declaredElement[I comparable, M, D, T any] struct {
	tree       *Tree[I, M, D, T]
	parent     *declaredElement[I, M, D, T]
	firstChild *declaredElement[I, M, D, T]
	// lastChild is the last that is no part.
	lastChild   *declaredElement[I, M, D, T]
	nextSibling *declaredElement[I, M, D, T]

	// Every walk over the children reads some of these of each, as it does the links.
	layout Layout
	// ignoresLayout is whether the element is out of its parent's layout: it is
	// sized and placed in the parent's whole box, and is no part of what sizes
	// the parent or what the parent shares among its children.
	ignoresLayout bool
	// isLeftOut is whether the element is left out, and is not laid out itself: as a child
	// its grid has no cell for, which is out of the grid's layout, or as a part that does not
	// show.
	isLeftOut bool
	// ignoresChildrenSize is whether the children give the element no size.
	ignoresChildrenSize bool
	// ignoresClip is whether nothing around the element cuts it.
	ignoresClip bool
	// staysOnScreen is whether the element is slid back onto the screen once it
	// is placed, and coversScreen whether, as a root, it is laid out against the
	// whole screen rather than the safe area.
	staysOnScreen bool
	coversScreen  bool
	// ignoresVisualSize is whether the visual gives the element no size, and
	// preservesAspectRatio whether the element keeps the visual's ratio.
	ignoresVisualSize    bool
	preservesAspectRatio bool
	// wraps is whether Wrap asked for the children in lines, and startsNewLine
	// whether layout broke the parent's lines before the element, so that it is
	// the first of a line after the first.
	wraps         bool
	startsNewLine bool
	// breaksLines is whether layout breaks the children into lines, each with its own
	// room across the main axis: those of a wrapping horizontal, or of a wrapping
	// vertical whose height is set. Any other children are one line, which has the
	// whole content box.
	breaksLines bool
	// measuredUnwrapped is whether this layout has found the height the element has
	// with nothing wrapped, which every wrapping vertical and choosing grid of a set
	// height around it goes by. It is kept until the second pass finds another.
	measuredUnwrapped bool
	// isFloating is whether WithFloating hung the element on its parent, which a
	// child that ignores layout and clips need not be.
	isFloating bool
	// ignoresHitTest is whether the element lets the pointer through.
	ignoresHitTest bool
	// isFocusable is whether the element can have focus, where it has an ID.
	isFocusable bool
	// setsMaterial and setsTextMaterial are whether Material and TextMaterial were
	// called, so that the element takes none of its parent's.
	setsMaterial     bool
	setsTextMaterial bool
	// attached is whether it is a child or a root, which it may be only once.
	attached bool
	// setsStretch and setsShrink are whether the author set the weights along an axis,
	// which Inspect tells from what they are unless set. They are kept apart from the
	// weights so that the element stays small.
	setsStretch [2]bool
	setsShrink  [2]bool
	// laidOut is whether a layout has reached the element since it was declared,
	// which an earlier one than the last may have, when its grid had a cell for it.
	laidOut bool
	// scrolledAxes are those the element scrolls its content along.
	scrolledAxes axisFlags

	id m.Maybe[I]
	// nextSharingID leads to another element the last LayOut reached that has the
	// same ID, all of them from the one the tree's elementsByID holds.
	nextSharingID *declaredElement[I, M, D, T]
	// focusNeighbors are the elements the author named for focus to move to, nil where
	// none was.
	focusNeighbors *focusNeighbors[I]
	// textField is what makes the element a text field, nil where it is none.
	textField     *textField[M, D, T]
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
	childrenAlignment [2]m.Maybe[Alignment]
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
	// unlimitedSize is exactSize as it was before a minimum or a maximum held it.
	unlimitedSize [2]float32
	// contentSize is what the element holds asks for, with its padding, whatever was
	// set on it, and contentMinimumSize the least that lets it be.
	contentSize        [2]float32
	contentMinimumSize [2]float32
	// visual is what the element shows, nil where it shows nothing.
	visual elementVisual[M, D, T]
	// visualSize and visualMinimumSize are what the visual answered DefaultSize
	// and MinimumSize with, as it answered them, in units, the height it answered for
	// its width taking the place of the minimum one.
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
	// isDraggable is whether a button held on the element drags it, scrollsByDrag whether
	// the left one held on what it scrolls drags that, and cursor the pointer's shape over
	// it, where Cursor set one. keepsFocusInside is whether the element keeps its window's
	// focus inside it, where it has an ID, and isFocusedFirst whether it has focus first of
	// what is inside one. adjustedAxes are those whose directions it takes for itself while
	// it has focus. They lie where the fields around them leave room, so that the element
	// stays small.
	isDraggable      bool
	scrollsByDrag    bool
	keepsFocusInside bool
	isFocusedFirst   bool
	adjustedAxes     axisFlags
	cursor           m.Maybe[CursorShape]
	// part is the part of a scroll area's scrollbar the element is, PartNone where it is none.
	part Part
	// scrollAreaNumber is the place among its tree's of what the element scrolls by, counted
	// from 1, zero where it neither scrolls nor has a scrollbar. It is no pointer so that the
	// element stays small.
	scrollAreaNumber int32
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
	// orderInTree is how many elements LayOut reached before this one.
	orderInTree int32
	// addedStates and removedStates are what State changes the parent's states by,
	// interactionStates those an Interface finds for the element's own ID once it is
	// laid out, and visualStates the states the element is in.
	addedStates       VisualStateFlags
	removedStates     VisualStateFlags
	interactionStates VisualStateFlags
	visualStates      VisualStateFlags
	// clip is what LayOut finds the element is cut to, where it sticks out of
	// what holds it, in pixels as the rectangle is.
	clip m.Maybe[m.Rect]
	// material and textMaterial are what the element is painted by: those Material and
	// TextMaterial set, or else the parent's, which LayOut copies down.
	material     T
	textMaterial T
	// authorStripCount is the columns, at axisX, and the rows, at axisY, the
	// author set, zero where unset, and gridShape what the first pass makes of
	// them for a grid, or the second where the grid chooses its shape again.
	authorStripCount [2]int32
	gridShape        gridShape
	// cellOffset is how far into its grid's content box the element's cell
	// starts, and cellSize the cell's size.
	cellOffset [2]float32
	cellSize   [2]float32
}

// holds is whether other is declared or inside it.
func (declared *declaredElement[I, M, D, T]) holds(other *declaredElement[I, M, D, T]) bool {
	// Without children it holds itself alone, so declaring a chain from the top
	// down does not walk up all of it at every step.
	if declared.firstChild == nil {
		return other == declared
	}
	for other != nil && other != declared {
		other = other.parent
	}
	return other == declared
}

// addChild makes child, which is attached nowhere else, the last child of
// declared but for its parts.
func (declared *declaredElement[I, M, D, T]) addChild(child *declaredElement[I, M, D, T]) {
	child.parent = declared
	if declared.lastChild == nil {
		child.nextSibling = declared.firstChild
		declared.firstChild = child
	} else {
		child.nextSibling = declared.lastChild.nextSibling
		declared.lastChild.nextSibling = child
	}
	declared.lastChild = child
}

// addPart makes child, which is attached nowhere else, part of declared, a child after all that are
// none, and over them.
func (declared *declaredElement[I, M, D, T]) addPart(child *declaredElement[I, M, D, T], part Part) {
	child.parent = declared
	child.part = part
	child.ignoresLayout = true
	end := &declared.firstChild
	if declared.lastChild != nil {
		end = &declared.lastChild.nextSibling
	}
	for *end != nil {
		end = &(*end).nextSibling
	}
	*end = child
}

// addScrollArea gives declared what it scrolls by, or has a scrollbar by, where it has none yet.
func (declared *declaredElement[I, M, D, T]) addScrollArea() {
	if declared.scrollAreaNumber == 0 {
		tree := declared.tree
		tree.scrollAreas = append(tree.scrollAreas, scrollArea[I, M, D, T]{})
		declared.scrollAreaNumber = int32(len(tree.scrollAreas))
	}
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
	declared.startsNewLine = false
	declared.measuredUnwrapped = false
	declared.heightBeforeWidths = declared.findHeightBeforeWidths()
	columnBreakHeight, breaksIntoColumns := declared.findColumnBreakHeight().Get()
	declared.breaksLines = breaksIntoColumns || declared.isWrappingHorizontal()
	if declared.firstChild != nil {
		if declared.layout == LayoutGrid {
			declared.markChildrenWithoutCells()
		}
		var wholeBoxSize, contentBoxSize [2]m.Maybe[float32]
		for _, axis := range [2]axis{axisX, axisY} {
			wholeBoxSize[axis] = declared.sizeBeforeLayout(axis)
			// A grid's children take their shares of their cells, whose sizes
			// nothing set on the grid gives.
			if size, ok := wholeBoxSize[axis].Get(); ok && declared.layout != LayoutGrid {
				start, end := declared.paddingAlong(axis, wholeBoxSize[axis])
				contentBoxSize[axis] = m.Some(max(size-start-end, 0))
			}
		}
		for child := declared.firstChild; child != nil; child = child.nextSibling {
			if declared.layout != LayoutGrid {
				// It may have been a grid until Layout changed it. Whether a part shows is
				// found in the third pass.
				child.isLeftOut = child.part != PartNone
			}
			switch {
			case child.isLeftOut:
			case child.ignoresLayout:
				child.measureWidths(wholeBoxSize)
			default:
				child.measureWidths(contentBoxSize)
			}
		}
	}
	declared.askVisualSizes()
	if declared.layout == LayoutGrid {
		declared.gridShape = declared.findGridShape()
	}
	if breaksIntoColumns {
		declared.breakIntoColumns(columnBreakHeight)
	}
	declared.measure(axisX)
}

// layOutWidths is the second pass: going down, it gives everything inside
// declared, whose own width is final, its width, and coming up it finds the
// heights each sizes its parent with.
func (declared *declaredElement[I, M, D, T]) layOutWidths() {
	if declared.firstChild != nil {
		declared.sizeChildren(axisX)
		for child := declared.firstChild; child != nil; child = child.nextSibling {
			if !child.isLeftOut {
				child.layOutWidths()
			}
		}
	}
	declared.measure(axisY)
}

// layOutHeights is the third pass. It slides declared, whose own rectangle is
// otherwise final, back onto the screen where StayOnScreen has it, and going
// down gives everything inside it its height and its place, and each its layer,
// its clip and its visual states. ancestorClip is the rectangle the elements
// around declared cut it to, nothing where none of them does.
func (declared *declaredElement[I, M, D, T]) layOutHeights(ancestorClip m.Maybe[m.Rect]) {
	declared.keepOnScreen()
	if declared.ignoresClip {
		ancestorClip = m.Maybe[m.Rect]{}
	}
	declared.settleLayer()
	declared.settleClip(ancestorClip)
	declared.settleMaterials()
	declared.interactionStates = 0
	if declared.textField != nil {
		declared.textField.edit = m.Maybe[InspectedEdit]{}
	}
	declared.settleVisualStates()
	if declared.firstChild == nil {
		if declared.isScrollArea() {
			declared.scrollContent()
		}
		return
	}
	declared.sizeChildren(axisY)
	declared.placeContent()
	if declared.isScrollArea() || declared.part.isTrack() {
		declared.sizeParts()
		declared.placeParts()
	}
	childrenClip := declared.findChildrenClip(ancestorClip)
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		if !child.isLeftOut {
			child.layOutHeights(childrenClip)
		}
	}
}

// settleMaterials settles what declared is painted by: what was set on it, or else what
// its parent is, the zero T with none.
func (declared *declaredElement[I, M, D, T]) settleMaterials() {
	parent := declared.parent
	if parent == nil {
		return
	}
	if !declared.setsMaterial {
		declared.material = parent.material
	}
	if !declared.setsTextMaterial {
		declared.textMaterial = parent.textMaterial
	}
}

// settleLayer settles the layer declared is on, which is its parent's unless Layer
// set it, and takes declared among those the tree draws.
func (declared *declaredElement[I, M, D, T]) settleLayer() {
	declared.laidOut = true
	if parent := declared.parent; parent != nil {
		declared.rootLayer = parent.rootLayer
		declared.layer = parent.layer
	} else {
		declared.layer = declared.rootLayer
	}
	if offset, ok := declared.layerOffset.Get(); ok {
		layer := int64(declared.rootLayer) + int64(offset)
		if layer < math.MinInt32 || layer > math.MaxInt32 {
			panic(fmt.Sprintf("ui: Layer(%d) of a root on layer %d is past what an int32 holds", offset, declared.rootLayer))
		}
		declared.layer = int32(layer)
	}
	declared.tree.addDrawn(declared)
}

// settleClip settles, declared's rectangle being final, what it is cut to.
//
// An element is cut only where it sticks out of ancestorClip: to what of that
// is on the screen. The screen is no part of ancestorClip itself, as nothing
// shows outside it however an element is cut.
func (declared *declaredElement[I, M, D, T]) settleClip(ancestorClip m.Maybe[m.Rect]) {
	declared.clip = m.Maybe[m.Rect]{}
	bounds, ok := ancestorClip.Get()
	if !ok {
		return
	}
	box := declared.box()
	toleratedBounds := bounds.Inset(m.Vec2{X: -stickOutTolerance, Y: -stickOutTolerance})
	if !toleratedBounds.Contains(box.Min()) || !toleratedBounds.Contains(box.Max()) {
		screenSize := declared.tree.screenSize
		clip, _ := bounds.Intersection(m.Rect{Width: screenSize[axisX], Height: screenSize[axisY]})
		declared.clip = m.Some(clip)
	}
}

// settleVisualStates settles the states declared is in: its parent's, of which a
// floating element takes none, and those found for its own ID, as State changes them all.
// One that is disabled takes none of its own but focus, which it keeps. A scrollbar is hovered
// and pressed apart from its area.
func (declared *declaredElement[I, M, D, T]) settleVisualStates() {
	var inherited VisualStateFlags
	if declared.parent != nil && !declared.isFloating {
		inherited = declared.parent.visualStates
		if declared.part.isTrack() {
			inherited &^= VisualStateFlagHovered | VisualStateFlagPressed
		}
	}
	declared.visualStates = inherited&^declared.removedStates | declared.addedStates
	if declared.interactionStates == 0 {
		return
	}
	found := declared.interactionStates
	if declared.isDisabled() {
		found &= VisualStateFlagFocused
	}
	declared.visualStates |= found &^ declared.removedStates
}

// settleVisualStatesAnew settles the states of declared, laid out since its own were last
// changed, and, where they are others than they were, of everything inside it.
func (declared *declaredElement[I, M, D, T]) settleVisualStatesAnew() {
	earlier := declared.visualStates
	declared.settleVisualStates()
	if declared.visualStates == earlier {
		return
	}
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		if !child.isLeftOut {
			child.settleVisualStatesAnew()
		}
	}
}

// showsAnything is whether declared draws anything, being a text field or having a visual.
func (declared *declaredElement[I, M, D, T]) showsAnything() bool {
	return declared.visual != nil || declared.textField != nil
}

// isOutOfSight is whether declared, as the last LayOut placed it, shows nothing for where it
// lies: cut to nothing, or with its box wholly outside its clip. A box only touching the clip
// is not, as one of no size inside it is not.
func (declared *declaredElement[I, M, D, T]) isOutOfSight() bool {
	clip, ok := declared.clip.Get()
	return ok && (clip.Width <= 0 || clip.Height <= 0 || !declared.box().Intersects(clip))
}

// isDisabled is whether the states declared is in switch it off.
func (declared *declaredElement[I, M, D, T]) isDisabled() bool {
	return declared.visualStates&VisualStateFlagDisabled != 0
}

// isInside is whether declared is inside the focus keeper with the ID keeper, as everything
// is where that is absent.
func (declared *declaredElement[I, M, D, T]) isInside(keeper m.Maybe[I]) bool {
	id, ok := keeper.Get()
	return !ok || declared.id != keeper && declared.isKeptBy(id)
}

// isKeptBy is whether declared is the focus keeper with id, or inside it.
func (declared *declaredElement[I, M, D, T]) isKeptBy(id I) bool {
	for ; declared != nil; declared = declared.parent {
		if declared.keepsFocusInside && declared.id == m.Some(id) {
			return true
		}
	}
	return false
}

// findTarget answers the pointer's target where declared is the topmost element under
// it: the first of declared and the elements around it that findTargetID answers an ID of, nil
// where there is none. It answers false where one that ignores hit tests, before any of those,
// lets the pointer through.
func (declared *declaredElement[I, M, D, T]) findTarget() (*declaredElement[I, M, D, T], bool) {
	for ; declared != nil; declared = declared.parent {
		if declared.ignoresHitTest {
			return nil, false
		}
		if declared.findTargetID().Present() {
			return declared, true
		}
	}
	return nil, true
}

// findTargetID answers the ID declared is told of by as a target: its own or, for a part, that of
// the element it is one of. It is absent where that has none.
func (declared *declaredElement[I, M, D, T]) findTargetID() m.Maybe[I] {
	if declared.part != PartNone {
		return declared.findScrolledArea().id
	}
	return declared.id
}

// findCursorShape answers the pointer's shape over declared: the one set on it, or else on
// the nearest around it that has one, none where none has.
func (declared *declaredElement[I, M, D, T]) findCursorShape() m.Maybe[CursorShape] {
	for ; declared != nil; declared = declared.parent {
		if declared.cursor.Present() {
			return declared.cursor
		}
	}
	return m.Maybe[CursorShape]{}
}

// showsAt is whether pixel, counted from the screen's top left, lies in the part of
// declared's rectangle that shows.
func (declared *declaredElement[I, M, D, T]) showsAt(pixel m.Vec2) bool {
	if clip, ok := declared.clip.Get(); ok && !holdsPoint(clip, pixel) {
		return false
	}
	return holdsPoint(declared.box(), pixel)
}

// holdsPoint is whether point lies in rect, whose far edges lie outside it, so that an
// edge two rectangles share is one's.
func holdsPoint(rect m.Rect, point m.Vec2) bool {
	return point.X >= rect.X && point.X < rect.X+rect.Width && point.Y >= rect.Y && point.Y < rect.Y+rect.Height
}

// findChildrenClip answers the rectangle declared's children are cut to: its own,
// as far as ancestorClip, which it is cut to itself, leaves it.
func (declared *declaredElement[I, M, D, T]) findChildrenClip(ancestorClip m.Maybe[m.Rect]) m.Maybe[m.Rect] {
	box := declared.box()
	if bounds, ok := ancestorClip.Get(); ok {
		box, _ = box.Intersection(bounds)
	}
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
// shrinking keeps declared within the room, unless that is a scroll area's visible
// box; what ignores layout is neither stretched nor shrunk. Its minimum and maximum
// bound every length.
func (declared *declaredElement[I, M, D, T]) sizeAcross(axis axis, room float32) {
	declared.sizeInLine(axis, room, room)
}

// sizeInLine is sizeAcross for a child of a line, whose room is the line's: its
// shares stay of containingLength, its parent's content box.
func (declared *declaredElement[I, M, D, T]) sizeInLine(axis axis, containingLength, room float32) {
	authored := declared.authoredSize(axis, m.Some(containingLength))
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
		// Little outgrows its room, so the parent is seldom looked at.
		if size > room && declared.shrinkWeight[axis] > 0 && !declared.isScrolledAcross(axis) {
			size = room
		}
	}
	minimumSize, maximumSize := declared.limits(axis, m.Some(containingLength), authored)
	declared.size[axis] = m.Clamp(size, minimumSize, maximumSize)
}

// placementAlong is what declared is placed by along an axis in place of
// alignment: nothing on a child of a horizontal, vertical or grid element, where
// edges and pivots do nothing, unless the child ignores layout.
func (declared *declaredElement[I, M, D, T]) placementAlong(axis axis) *authoredPlacement {
	if declared.parent != nil && declared.parent.layout != LayoutNone && !declared.ignoresLayout {
		return &noPlacement
	}
	return &declared.placement[axis]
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
	start := max(placement.edge[0].resolveExact(declared.tree.scale).Or(0), 0)
	end := max(placement.edge[1].resolveExact(declared.tree.scale).Or(0), 0)
	return declared.exactSize[axis] + start + end, declared.minimumSize[axis] + start + end
}

// alignmentAcross is how declared sits along an axis along which it shares its
// room with no sibling: by its own alignment, or else the one its parent gives
// its children, a root having no parent to give it one.
func (declared *declaredElement[I, M, D, T]) alignmentAcross(axis axis) Alignment {
	alignment, ok := declared.alignment[axis].Get()
	if !ok && declared.parent != nil {
		alignment = declared.parent.childrenAlignment[axis].Or(AlignStart)
	}
	switch alignment {
	case AlignSpaceBetween:
		return AlignStretch
	case AlignSpaceAround:
		return AlignCenter
	case AlignBaseline:
		// Only a horizontal's children share a baseline, along Y.
		if axis != axisY || declared.parent == nil || declared.parent.layout != LayoutHorizontal {
			return AlignCenter
		}
	}
	return alignment
}

// rowBaseline answers the baseline declared's parent sits it on: none unless the
// parent is a horizontal that aligns it so, declared neither fills it across nor
// has a share of it for its height, and declared has one. Nor is there one yet
// while heights are measured with nothing wrapped, no width being final.
func (declared *declaredElement[I, M, D, T]) rowBaseline() m.Maybe[float32] {
	if declared.tree.isMeasuringUnwrapped || declared.alignmentAcross(axisY) != AlignBaseline ||
		declared.stretchWeight[axisY] > 0 || declared.authorSize[axisY].share.Present() {
		return m.Maybe[float32]{}
	}
	return declared.findBaseline()
}

// findBaselineExtents answers how far the line of children from declared to before
// lineEnd reaches from the baseline those on it share.
func (declared *declaredElement[I, M, D, T]) findBaselineExtents(
	lineEnd *declaredElement[I, M, D, T],
) baselineExtents {
	var extents baselineExtents
	for child := declared; child != lineEnd; child = child.nextSibling.skipOutOfLayout() {
		if baseline, ok := child.rowBaseline().Get(); ok {
			extents.ascent = max(extents.ascent, baseline)
			extents.descent = max(extents.descent, child.exactSize[axisY]-baseline)
			extents.minimumDescent = max(extents.minimumDescent, child.minimumSize[axisY]-baseline)
			extents.isShared = true
		}
	}
	return extents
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

// measureBaseline is that of a text field's text, or else the visual's baseline
// where it has one, and otherwise a vertical's first child's, or a horizontal's:
// the one the children of its first line share, and where none sits on one, its
// first child's. A child that ignores layout is none of these. Any other element,
// a grid among them, has none.
func (declared *declaredElement[I, M, D, T]) measureBaseline() m.Maybe[float32] {
	height := declared.exactSize[axisY]
	top, bottom := declared.paddingAlong(axisY, m.Some(height))
	baselineVisual := declared.visual
	if declared.textField != nil {
		baselineVisual = declared.textField.text
	}
	if baselineVisual != nil {
		scale := declared.tree.scale
		contentHeight := scale.scaleLengthToUnits(declared.findVisualLength(axisY, max(height-top-bottom, 0)))
		if declared.textField != nil && declared.textField.text.isMultiline() {
			contentHeight = declared.textField.textSize.Y
		}
		if baseline, ok := baselineVisual.baseline(declared.tree.measurer, declared.measuredWidth(), contentHeight); ok {
			return m.Some(top + scale.roundUpToPixels(baseline))
		}
	}
	firstChild := declared.firstChild.skipOutOfLayout()
	if declared.layout == LayoutNone || declared.layout == LayoutGrid || firstChild == nil {
		return m.Maybe[float32]{}
	}
	var lineEnd *declaredElement[I, M, D, T]
	if declared.layout == LayoutHorizontal {
		lineEnd = firstChild.findNextLine()
		if extents := firstChild.findBaselineExtents(lineEnd); extents.isShared {
			return m.Some(top + extents.ascent)
		}
	}
	baseline, ok := firstChild.findBaseline().Get()
	if !ok {
		return m.Maybe[float32]{}
	}
	var offset float32
	if declared.layout == LayoutHorizontal {
		// The child is sized and placed across as the third pass will do it, which
		// gives it its height anew.
		contentHeight := max(height-top-bottom, 0)
		room := contentHeight
		if declared.isWrappingHorizontal() {
			room, _ = declared.measureLine(axisY, 0, firstChild, lineEnd)
		}
		firstChild.sizeInLine(axisY, contentHeight, room)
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
	return float32(scale.roundDown(leadingRoom))
}

// skipOutOfLayout answers declared, or the first sibling after it that is in its
// parent's layout, or nil where there is none, declared being nil too. A child
// that ignores layout is out of it, as is one that is left out.
func (declared *declaredElement[I, M, D, T]) skipOutOfLayout() *declaredElement[I, M, D, T] {
	for declared != nil && (declared.ignoresLayout || declared.isLeftOut) {
		declared = declared.nextSibling
	}
	return declared
}

// findNextLine answers the child that begins the line after the one declared is
// the first child of, among those in the layout, or nil where that line is the
// last.
func (declared *declaredElement[I, M, D, T]) findNextLine() *declaredElement[I, M, D, T] {
	if !declared.parent.wraps {
		return nil
	}
	sibling := declared.nextSibling.skipOutOfLayout()
	for sibling != nil && !sibling.startsNewLine {
		sibling = sibling.nextSibling.skipOutOfLayout()
	}
	return sibling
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

// contentBox is box less the padding, in pixels.
func (declared *declaredElement[I, M, D, T]) contentBox() m.Rect {
	left, width := declared.contentRange(axisX)
	top, height := declared.contentRange(axisY)
	return m.Rect{X: left, Y: top, Width: width, Height: height}
}

// contentRange answers where the element's content box starts along an axis, in
// pixels from the screen's top left, once its place is final, and how long it is, its
// size being final.
func (declared *declaredElement[I, M, D, T]) contentRange(axis axis) (start, length float32) {
	paddingStart, paddingEnd := declared.paddingAlong(axis, m.Some(declared.size[axis]))
	return declared.position[axis] + paddingStart, max(declared.size[axis]-paddingStart-paddingEnd, 0)
}

// measuredWidth answers the width of the content box in units, as declared's visual is
// told it, its width being final.
func (declared *declaredElement[I, M, D, T]) measuredWidth() float32 {
	_, contentWidth := declared.contentRange(axisX)
	return declared.tree.scale.scaleLengthToUnits(declared.findVisualLength(axisX, contentWidth))
}

// measure finds, along an axis, the size declared gives its parent and what it
// is held within, its children having found theirs. What the author did not set
// is the ratio's, where one fills the axis, and otherwise the larger of what the
// visual, the children and, along Y, a text field's text give, with the padding.
func (declared *declaredElement[I, M, D, T]) measure(axis axis) {
	lengthFromRatio, mostFromRatio := declared.findLengthFromRatio(axis)
	length := declared.findLengthWhileMeasured(axis, lengthFromRatio)
	start, end := declared.paddingAlong(axis, length)
	var contentLength m.Maybe[float32]
	if known, ok := length.Get(); ok {
		contentLength = m.Some(max(known-start-end, 0))
	}
	var contentSize, contentMinimumSize float32
	if !declared.ignoresChildrenSize {
		contentSize, contentMinimumSize = declared.measureLines(axis, contentLength)
	}
	visualSize, visualMinimumSize := declared.findVisualSizes(axis)
	contentSize = max(contentSize, visualSize)
	contentMinimumSize = max(contentMinimumSize, visualMinimumSize)
	if declared.textField != nil && axis == axisY {
		field := declared.textField
		switch {
		case !field.text.isMultiline():
		case declared.tree.isMeasuringUnwrapped:
			field.textSize = field.text.defaultSize(declared.tree.measurer)
		default:
			field.textSize = field.text.findSize(declared.tree.measurer, declared.measuredWidth())
		}
		textHeight := declared.tree.scale.roundUpToPixels(field.textSize.Y)
		contentSize = max(contentSize, textHeight)
		contentMinimumSize = max(contentMinimumSize, textHeight)
		visualSize = max(visualSize, textHeight)
	}
	contentSize = max(contentSize, 0) + start + end
	declared.contentSize[axis] = contentSize
	declared.contentMinimumSize[axis] = max(contentMinimumSize, 0) + start + end
	if declared.scrollsAlong(axis) {
		declared.contentMinimumSize[axis] = 0
		declared.scrollArea().visualLength[axis] = visualSize
	}

	authored := declared.authoredSize(axis, declared.containingSize[axis])
	declared.unlimitedSize[axis] = authored.Or(lengthFromRatio.Or(min(contentSize, mostFromRatio)))
	minimumSize, maximumSize := declared.limits(axis, declared.containingSize[axis], authored)
	declared.minimumSize[axis] = minimumSize
	declared.exactSize[axis] = m.Clamp(declared.unlimitedSize[axis], minimumSize, maximumSize)
}

// measureLines answers what declared's children give its size along an axis,
// and the least they let it be: along the main axis what the longest line
// gives, and across it the lines one after another with their gaps. A grid has
// no lines: its columns or rows give both, which are there with no children too.
// contentLength is the length of the content box, where a relative gap is of one.
func (declared *declaredElement[I, M, D, T]) measureLines(
	axis axis, contentLength m.Maybe[float32],
) (size, minimumSize float32) {
	if declared.layout == LayoutGrid {
		return declared.sumStrips(axis, declared.gapAt(axis, contentLength))
	}
	if declared.firstChild == nil {
		return 0, 0
	}
	gap := declared.gapAt(axis, contentLength)
	isMainAxis := declared.isMainAxis(axis)
	lineCount := 0
	var lineEnd *declaredElement[I, M, D, T]
	for firstInLine := declared.firstChild.skipOutOfLayout(); firstInLine != nil; firstInLine = lineEnd {
		lineEnd = firstInLine.findNextLine()
		lineSize, lineMinimumSize := declared.measureLine(axis, gap, firstInLine, lineEnd)
		if isMainAxis {
			size = max(size, lineSize)
			minimumSize = max(minimumSize, lineMinimumSize)
		} else {
			size += lineSize
			minimumSize += lineMinimumSize
		}
		lineCount++
	}
	if !isMainAxis && lineCount > 1 {
		gaps := gap * float32(lineCount-1)
		size += gaps
		minimumSize += gaps
	}
	return size, minimumSize
}

// measureLine answers what the line of declared's children from firstInLine to
// before lineEnd gives along an axis, and the least it lets declared be: along
// the main axis its children one after another with their gaps, and across it
// the longest of them, or what a horizontal's need to sit on their baseline.
// gap, the one along the axis, counts along the main axis alone.
//
// A wrapping horizontal is one line along its main axis until it is broken, and
// lets itself be as narrow as its widest child, since a narrower one only breaks
// into more lines. Across, its lines never get shorter than they are.
func (declared *declaredElement[I, M, D, T]) measureLine(
	axis axis, gap float32, firstInLine, lineEnd *declaredElement[I, M, D, T],
) (size, minimumSize float32) {
	isMainAxis := declared.isMainAxis(axis)
	childCount := 0
	// The sums are float64, as a line's are.
	var sizeSum, minimumSum float64
	var widestMinimumSize float32
	for child := firstInLine; child != lineEnd; child = child.nextSibling.skipOutOfLayout() {
		if isMainAxis {
			sizeSum += float64(child.exactSize[axis])
			minimumSum += float64(child.minimumSize[axis])
			widestMinimumSize = max(widestMinimumSize, child.minimumSize[axis])
		} else {
			childSize, childMinimumSize := child.sizesGivenAcross(axis)
			size = max(size, childSize)
			minimumSize = max(minimumSize, childMinimumSize)
		}
		childCount++
	}
	if isMainAxis {
		gaps := float64(gap) * float64(max(childCount-1, 0))
		size = float32(sizeSum + gaps)
		minimumSize = float32(minimumSum + gaps)
		if declared.isWrappingHorizontal() {
			minimumSize = widestMinimumSize
		}
	}
	if declared.layout == LayoutHorizontal && axis == axisY {
		extents := firstInLine.findBaselineExtents(lineEnd)
		size = max(size, extents.ascent+extents.descent)
		minimumSize = max(minimumSize, extents.ascent+extents.minimumDescent)
		if declared.wraps {
			minimumSize = size
		}
	}
	return size, minimumSize
}

// findHeightBeforeWidths answers the height declared will have, where that is
// known before any width is: one set on it, or one the room it is in gives it,
// between two opposite edges or by stretching it across, where that room's
// height is itself known.
func (declared *declaredElement[I, M, D, T]) findHeightBeforeWidths() m.Maybe[float32] {
	room := declared.findRoomBeforeWidths()
	// A wrapping horizontal's child is in a line as tall as what is in it, which
	// is not known before widths, so it is stretched or shrunk to no height.
	isInWrappedLine := !declared.ignoresLayout && declared.parent != nil && declared.parent.isWrappingHorizontal()
	// As in sizeAcross, nothing stretches or shrinks what ignores layout, and
	// along its main axis a line's child is not stretched across.
	canStretchAndShrink := !declared.ignoresLayout && !isInWrappedLine &&
		(declared.parent == nil || !declared.parent.isMainAxis(axisY))
	roomHeight, isRoomKnown := room.Get()
	height, ok := declared.authoredSize(axisY, room).Get()
	// A share of its parent that did not count while the parent was sized gives
	// its line nothing, so shrinking may cut it to a line height not yet known.
	if isInWrappedLine && declared.authorSize[axisY].share.Present() &&
		!declared.containingSize[axisY].Present() && declared.shrinkWeight[axisY] > 0 {
		return m.Maybe[float32]{}
	}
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
	} else if isRoomKnown && canStretchAndShrink && declared.shrinkWeight[axisY] > 0 && !declared.isScrolledAcross(axisY) {
		height = min(height, roomHeight)
	}
	minimumSize, maximumSize := declared.authoredLimits(axisY, room)
	return m.Some(m.Clamp(height, minimumSize.Or(0), maximumSize))
}

// findRoomBeforeWidths answers the height of what declared is sized in, its
// parent's content box, the parent's whole box where it ignores layout, or the
// screen, where that height is known before any width is.
func (declared *declaredElement[I, M, D, T]) findRoomBeforeWidths() m.Maybe[float32] {
	parent := declared.parent
	switch {
	case parent == nil:
		return declared.containingSize[axisY]
	case declared.ignoresLayout:
		return parent.heightBeforeWidths
	case parent.layout == LayoutGrid:
		// A grid's child is sized in its cell, whose height is not known before
		// widths.
		return m.Maybe[float32]{}
	}
	height, ok := parent.heightBeforeWidths.Get()
	if !ok {
		return m.Maybe[float32]{}
	}
	start, end := parent.paddingAlong(axisY, m.Some(height))
	return m.Some(max(height-start-end, 0))
}

// askVisualSizes asks the visual for the sizes it needs no width for, and a text field's text, as it
// shows, for its own, unless that wraps.
func (declared *declaredElement[I, M, D, T]) askVisualSizes() {
	declared.visualSize = [2]float32{}
	declared.visualMinimumSize = [2]float32{}
	if field := declared.textField; field != nil {
		if mask, ok := field.mask.Get(); ok {
			field.textMask = declared.tree.findTextMask(field.text, mask)
			field.text.setMask(field.textMask)
		}
		if !field.text.isMultiline() {
			field.textSize = field.text.defaultSize(declared.tree.measurer)
		}
	}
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

// findLengthFromRatio answers the length the ratio declared keeps gives it along
// an axis, where that fills the axis: not one two opposite edges set, nor a height
// still to come as a share. What its author set beats it. A width comes from the
// height known before any width, where one is. A height is that one, or else comes
// from the final width.
//
// Where no height is known before widths it answers the most the content may make
// the width, which is infinite otherwise: the one the ratio gives from the most
// the author lets declared be tall, as far as that is known by then.
func (declared *declaredElement[I, M, D, T]) findLengthFromRatio(
	axis axis,
) (length m.Maybe[float32], most float32) {
	most = float32(math.Inf(1))
	ratio, isOfContentBox := declared.findRatio()
	if ratio == 0 || axis == axisY && declared.authorSize[axisY].share.Present() {
		return length, most
	}
	placement := declared.placementAlong(axis)
	if placement.edge[0].isSet() && placement.edge[1].isSet() {
		return length, most
	}
	height, isHeightKnown := declared.heightBeforeWidths.Get()
	switch {
	case isHeightKnown && axis == axisY:
		length = m.Some(height)
	case isHeightKnown:
		length = m.Some(declared.applyRatio(axisX, height, ratio, isOfContentBox))
	case axis == axisY:
		// The width is final by the time a height is asked for.
		length = m.Some(declared.applyRatio(axisY, declared.size[axisX], ratio, isOfContentBox))
	case declared.authorMaximum[axisY].isSet():
		_, maximumHeight := declared.authoredLimits(axisY, declared.findRoomBeforeWidths())
		// A relative one that is not known yet is none.
		if maximumHeight < most {
			most = declared.applyRatio(axisX, maximumHeight, ratio, isOfContentBox)
		}
	}
	return length, most
}

// applyRatio answers the length along an axis that ratio, of width to height,
// gives declared from otherLength, the one along the other axis. Both are of the
// whole box, and isOfContentBox is whether the ratio is of the content box.
func (declared *declaredElement[I, M, D, T]) applyRatio(
	axis axis, otherLength, ratio float32, isOfContentBox bool,
) float32 {
	if isOfContentBox {
		start, end := declared.paddingAlong(axisX+axisY-axis, m.Some(otherLength))
		otherLength = max(otherLength-start-end, 0)
	}
	length := otherLength * ratio
	if axis == axisY {
		length = otherLength / ratio
	}
	length = declared.tree.scale.roundUp(length)
	if isOfContentBox {
		return declared.findLengthAround(axis, length)
	}
	return length
}

// findLengthAround answers the length declared has along an axis for its content
// box to have contentLength there, relative padding being shares of the length
// answered. Where the two shares add up to 1 or more no length holds them and any
// content, and the exact padding counts.
func (declared *declaredElement[I, M, D, T]) findLengthAround(axis axis, contentLength float32) float32 {
	shareSum := declared.sumPaddingShares(axis)
	if shareSum >= 1 {
		start, end := declared.paddingAlong(axis, m.Maybe[float32]{})
		return contentLength + start + end
	}
	// The shares of no length are nothing, so what is left is the padding that has
	// none.
	start, end := declared.paddingAlong(axis, m.Some[float32](0))
	if shareSum == 0 {
		return contentLength + start + end
	}
	length := declared.tree.scale.roundUp(float32(float64(contentLength+start+end) / (1 - shareSum)))
	// Each share is rounded up, which takes a pixel or so of the content box, and
	// the shares of the length that gives it back may round up to more.
	for range paddingRoundingStepCount {
		start, end = declared.paddingAlong(axis, m.Some(length))
		if contentLength+start+end <= length {
			break
		}
		length = contentLength + start + end
	}
	return length
}

// findRatio answers the ratio of width to height declared keeps, zero where it
// keeps none: the author's, of the whole box, or else the visual's, which
// isOfContentBox says is of the content box, inside the padding.
func (declared *declaredElement[I, M, D, T]) findRatio() (ratio float32, isOfContentBox bool) {
	if declared.aspectRatio == 0 && declared.preservesAspectRatio &&
		declared.visualSize[axisX] > 0 && declared.visualSize[axisY] > 0 {
		return declared.visualSize[axisX] / declared.visualSize[axisY], true
	}
	return declared.aspectRatio, false
}

// findVisualSizes answers the size the visual gives the content box along an
// axis, in pixels, and the least it lets it be, both zero where it gives none.
// The visual answers and is told units. Along Y the element's width is final, and
// a visual whose height depends on it is asked for that height, which is both,
// unless heights are being measured with nothing wrapped.
func (declared *declaredElement[I, M, D, T]) findVisualSizes(axis axis) (size, minimumSize float32) {
	if declared.visual == nil || declared.ignoresVisualSize {
		return 0, 0
	}
	scale := declared.tree.scale
	size = declared.visualSize[axis]
	minimumSize = declared.visualMinimumSize[axis]
	if axis == axisY && !declared.tree.isMeasuringUnwrapped {
		if height, ok := declared.visual.heightForWidth(declared.tree.measurer, declared.measuredWidth()); ok {
			// Nothing asks for the minimum it replaces again: an inspection tells it.
			declared.visualMinimumSize[axisY] = height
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
		return m.Some(max(length, 0))
	}
	return authored
}

// authoredLimits answers the minimum and maximum the author set along an axis,
// whole, shares counting where containingSize is known. An exact and a relative
// one both apply, the tighter winning, and the minimum beats the maximum, which is
// infinite where none is set.
func (declared *declaredElement[I, M, D, T]) authoredLimits(
	axis axis, containingSize m.Maybe[float32],
) (minimumSize m.Maybe[float32], maximumSize float32) {
	minimumSize, maximumSize = declared.unroundedAuthoredLimits(axis, containingSize)
	if !declared.authorMinimum[axis].share.Present() && !declared.authorMaximum[axis].share.Present() {
		return minimumSize, maximumSize
	}
	scale := declared.tree.scale
	if length, ok := minimumSize.Get(); ok {
		minimumSize = m.Some(scale.roundUp(length))
	}
	return minimumSize, scale.roundUp(maximumSize)
}

// unroundedAuthoredLimits is authoredLimits with shares as they come, for a line,
// which rounds its sizes together.
func (declared *declaredElement[I, M, D, T]) unroundedAuthoredLimits(
	axis axis, containingSize m.Maybe[float32],
) (minimumSize m.Maybe[float32], maximumSize float32) {
	maximumSize = float32(math.Inf(1))
	if !declared.authorMinimum[axis].isSet() && !declared.authorMaximum[axis].isSet() {
		return minimumSize, maximumSize
	}
	scale := declared.tree.scale
	if length, ok := declared.authorMaximum[axis].resolveExact(scale).Get(); ok {
		maximumSize = max(length, 0)
	}
	if length, ok := declared.authorMinimum[axis].resolveExact(scale).Get(); ok {
		minimumSize = m.Some(max(length, 0))
	}
	if length, ok := declared.authorMaximum[axis].resolveShare(containingSize).Get(); ok {
		maximumSize = min(maximumSize, max(length, 0))
	}
	if length, ok := declared.authorMinimum[axis].resolveShare(containingSize).Get(); ok {
		minimumSize = m.Some(max(minimumSize.Or(0), length))
	}
	return minimumSize, max(maximumSize, minimumSize.Or(0))
}

// limits answers what declared is held within along an axis, authored being the
// size its author set there. The minimum its author set beats the maximum its
// author set, which beats the minimum its content gives, and the size its
// author set beats that minimum too.
func (declared *declaredElement[I, M, D, T]) limits(
	axis axis, containingSize, authored m.Maybe[float32],
) (minimumSize, maximumSize float32) {
	authoredMinimum, maximumSize := declared.authoredLimits(axis, containingSize)
	return authoredMinimum.Or(min(declared.minimumFromContent(axis, authored), maximumSize)), maximumSize
}

// unroundedLimits is limits with shares as they come, for a line, which rounds its
// sizes together.
func (declared *declaredElement[I, M, D, T]) unroundedLimits(
	axis axis, containingSize, authored m.Maybe[float32],
) (minimumSize, maximumSize float32) {
	authoredMinimum, maximumSize := declared.unroundedAuthoredLimits(axis, containingSize)
	return authoredMinimum.Or(min(declared.minimumFromContent(axis, authored), maximumSize)), maximumSize
}

// minimumFromContent is the least declared's content lets it be along an axis,
// which the size its author set, authored, beats.
func (declared *declaredElement[I, M, D, T]) minimumFromContent(axis axis, authored m.Maybe[float32]) float32 {
	minimumSize := declared.contentMinimumSize[axis]
	return min(minimumSize, authored.Or(minimumSize))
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

// sizeChildren gives each child, of which there are some, its length along an axis,
// declared's own being final.
func (declared *declaredElement[I, M, D, T]) sizeChildren(axis axis) {
	_, room := declared.contentRange(axis)
	// What ignores layout is sized in the whole box, however the rest are laid
	// out.
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		if child.ignoresLayout {
			child.sizeAcross(axis, declared.size[axis])
		}
	}
	if declared.layout == LayoutGrid {
		declared.sizeCells(axis, room)
		return
	}
	var lineEnd *declaredElement[I, M, D, T]
	if declared.isMainAxis(axis) {
		// A horizontal's width is final only now. A vertical's columns are broken
		// already.
		if declared.isWrappingHorizontal() {
			declared.breakIntoLines(axis, room)
		}
		for firstInLine := declared.firstChild.skipOutOfLayout(); firstInLine != nil; firstInLine = lineEnd {
			lineEnd = firstInLine.findNextLine()
			declared.sizeLine(axis, room, firstInLine, lineEnd)
		}
		return
	}
	firstInLayout := declared.firstChild.skipOutOfLayout()
	if !declared.breaksLines {
		declared.sizeAcrossLine(axis, room, room, firstInLayout, nil)
		return
	}
	linesAcross := declared.fitLinesAcross(axis, room)
	index := 0
	for firstInLine := firstInLayout; firstInLine != nil; firstInLine = lineEnd {
		lineEnd = firstInLine.findNextLine()
		declared.sizeAcrossLine(axis, room, float32(linesAcross[index].size), firstInLine, lineEnd)
		index++
	}
}

// sizeAcrossLine gives the children of the line from firstInLine to before
// lineEnd their lengths across the main axis in room, the line's, contentLength
// being the content box's. What sits on a horizontal's baseline has only the room
// from its top down.
func (declared *declaredElement[I, M, D, T]) sizeAcrossLine(
	axis axis, contentLength, room float32, firstInLine, lineEnd *declaredElement[I, M, D, T],
) {
	var extents baselineExtents
	if declared.layout == LayoutHorizontal {
		extents = firstInLine.findBaselineExtents(lineEnd)
	}
	for child := firstInLine; child != lineEnd; child = child.nextSibling.skipOutOfLayout() {
		childRoom := room
		if extents.isShared {
			childRoom -= extents.ascent - child.rowBaseline().Or(extents.ascent)
		}
		child.sizeInLine(axis, contentLength, childRoom)
	}
}

// sizeLine shares room, along the main axis, among the children of the line from
// firstInLine to before lineEnd and the gaps between them.
func (declared *declaredElement[I, M, D, T]) sizeLine(
	axis axis, room float32, firstInLine, lineEnd *declaredElement[I, M, D, T],
) {
	line := &declared.tree.line
	line.items = line.items[:0]
	for child := firstInLine; child != lineEnd; child = child.nextSibling.skipOutOfLayout() {
		child.fillLineItem(line.addItem(), axis, room)
	}
	gaps := declared.gapAt(axis, m.Some(room)) * float32(max(len(line.items)-1, 0))
	if declared.scrollsAlong(axis) {
		line.holdSizes()
	}
	line.fit(float64(room-gaps), declared.tree.scale)
	index := 0
	for child := firstInLine; child != lineEnd; child = child.nextSibling.skipOutOfLayout() {
		child.size[axis] = float32(line.items[index].size)
		index++
	}
}

// fillLineItem makes item declared as it goes into a line of its parent's, along
// the main axis, in room, the parent's content box: the length it has before the
// line is fitted, what holds it and the weights it stretches and shrinks by. It
// leaves what the line finds of an item as it is.
func (declared *declaredElement[I, M, D, T]) fillLineItem(item *lineItem, axis axis, room float32) {
	// Shares along a line stay unrounded: the line rounds its sizes together.
	authored := declared.authorSize[axis].resolveUnrounded(m.Some(room), declared.tree.scale)
	if length, ok := authored.Get(); ok {
		authored = m.Some(max(length, 0))
	}
	minimumSize, maximumSize := declared.unroundedLimits(axis, m.Some(room), authored)
	size := declared.exactSize[axis]
	if declared.containingSize[axis].Present() {
		// The line holds it within its limits unrounded, so it starts from the size
		// before shares, rounded up, held it.
		size = declared.unlimitedSize[axis]
	}
	stretchWeight := declared.stretchWeight[axis]
	if stretchWeight <= 0 && declared.parent.childrenAlignment[axis].Or(AlignStart) == AlignStretch && !authored.Present() {
		stretchWeight = 1
	}
	item.size = float64(m.Clamp(authored.Or(size), minimumSize, maximumSize))
	item.minimum = float64(minimumSize)
	item.maximum = float64(maximumSize)
	item.stretchWeight = float64(stretchWeight)
	item.shrinkWeight = float64(declared.shrinkWeight[axis])
}

// isWrappingHorizontal is whether declared is a horizontal that wraps, whose
// lines are broken at its final width.
func (declared *declaredElement[I, M, D, T]) isWrappingHorizontal() bool {
	return declared.wraps && declared.layout == LayoutHorizontal
}

// findColumnBreakHeight answers the height declared breaks its columns at: a
// wrapping vertical's, where that is set. No other element has one.
func (declared *declaredElement[I, M, D, T]) findColumnBreakHeight() m.Maybe[float32] {
	if !declared.wraps || declared.layout != LayoutVertical {
		return m.Maybe[float32]{}
	}
	return declared.sizeBeforeLayout(axisY)
}

// breakIntoColumns breaks, in the first pass, the children of a wrapping vertical
// of height into columns, by the heights they would have with nothing wrapped.
// The columns are not broken again.
func (declared *declaredElement[I, M, D, T]) breakIntoColumns(height float32) {
	declared.measureChildrenUnwrapped()
	start, end := declared.paddingAlong(axisY, m.Some(height))
	declared.breakIntoLines(axisY, max(height-start-end, 0))
}

// measureChildrenUnwrapped finds, in the first pass, the heights the children in
// declared's layout, and everything in theirs, would have with nothing wrapped.
// It overwrites the tree's line.
func (declared *declaredElement[I, M, D, T]) measureChildrenUnwrapped() {
	declared.tree.isMeasuringUnwrapped = true
	for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
		child.measureUnwrappedHeights()
	}
	declared.tree.isMeasuringUnwrapped = false
}

// measureUnwrappedHeights finds the heights declared and everything in its
// layout would size their parents with were nothing wrapped, each as wide as it
// sizes its parent with. The second pass finds them anew.
func (declared *declaredElement[I, M, D, T]) measureUnwrappedHeights() {
	if declared.measuredUnwrapped {
		return
	}
	declared.measuredUnwrapped = true
	for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
		child.measureUnwrappedHeights()
	}
	declared.size[axisX] = declared.exactSize[axisX]
	declared.measure(axisY)
}

// breakIntoLines marks which of declared's children begin a line after the
// first: each line holds as many as their lengths along axis, the main one, and
// the gaps between them fit into room, the content box, and one at least.
func (declared *declaredElement[I, M, D, T]) breakIntoLines(axis axis, room float32) {
	gap := declared.gapAt(axis, m.Some(room))
	firstInLayout := declared.firstChild.skipOutOfLayout()
	var item lineItem
	var lengthSum float64
	childCount := 0
	for child := firstInLayout; child != nil; child = child.nextSibling.skipOutOfLayout() {
		child.fillLineItem(&item, axis, room)
		// The line is summed as measureLine sums one, lengths first and gaps
		// after, so that what arithmetic leaves does not break an element sized
		// to its own content, nor shares adding up to the room.
		usedRoom := lengthSum + item.size + float64(gap)*float64(childCount)
		child.startsNewLine = child != firstInLayout && usedRoom > float64(room)+stickOutTolerance
		if child.startsNewLine {
			lengthSum = 0
			childCount = 0
		}
		lengthSum += item.size
		childCount++
	}
}

// fitLinesAcross answers the room each line of declared, which breaks its children
// into lines, gives them across the main axis, in their order, room being the
// content box's: each line's length across, a wrapping vertical's columns narrowing
// where they are too wide together. What it answers is the tree's line, good until
// another line is sized.
func (declared *declaredElement[I, M, D, T]) fitLinesAcross(axis axis, room float32) []lineItem {
	line := &declared.tree.line
	line.items = line.items[:0]
	var lineEnd *declaredElement[I, M, D, T]
	for firstInLine := declared.firstChild.skipOutOfLayout(); firstInLine != nil; firstInLine = lineEnd {
		lineEnd = firstInLine.findNextLine()
		size, minimumSize := declared.measureLine(axis, 0, firstInLine, lineEnd)
		item := line.addItem()
		item.size = float64(size)
		item.minimum = float64(minimumSize)
	}
	if declared.layout == LayoutVertical {
		// Columns never widen into room to spare, as a grid's do.
		shortfall := float64(declared.gapAt(axis, m.Some(room)))*float64(max(len(line.items)-1, 0)) - float64(room)
		for index := range line.items {
			shortfall += line.items[index].size
		}
		if declared.scrollsAlong(axis) {
			line.holdSizes()
		}
		line.narrow(shortfall)
		line.roundSizes(declared.tree.scale)
	}
	return line.items
}

// placeChildren puts each child, of which there are some, at its place along an axis
// in declared's content box, or in its whole box one that ignores layout, the sizes
// of both being final.
func (declared *declaredElement[I, M, D, T]) placeChildren(axis axis) {
	start, room := declared.contentRange(axis)
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		if child.ignoresLayout {
			child.position[axis] = declared.position[axis] + child.offsetAcross(axis, declared.size[axis])
		}
	}
	if declared.layout == LayoutGrid {
		for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
			child.position[axis] = start + child.cellOffset[axis] + child.offsetAcross(axis, child.cellSize[axis])
		}
		return
	}
	var lineEnd *declaredElement[I, M, D, T]
	if declared.isMainAxis(axis) {
		for firstInLine := declared.firstChild.skipOutOfLayout(); firstInLine != nil; firstInLine = lineEnd {
			lineEnd = firstInLine.findNextLine()
			declared.placeLine(axis, start, room, firstInLine, lineEnd)
		}
		return
	}
	firstInLayout := declared.firstChild.skipOutOfLayout()
	if !declared.breaksLines {
		declared.placeAcrossLine(axis, start, room, firstInLayout, nil)
		return
	}
	linesAcross := declared.fitLinesAcross(axis, room)
	gap := declared.gapAt(axis, m.Some(room))
	position := start
	index := 0
	for firstInLine := firstInLayout; firstInLine != nil; firstInLine = lineEnd {
		lineEnd = firstInLine.findNextLine()
		lineRoom := float32(linesAcross[index].size)
		declared.placeAcrossLine(axis, position, lineRoom, firstInLine, lineEnd)
		position += lineRoom + gap
		index++
	}
}

// placeAcrossLine puts the children of the line from firstInLine to before
// lineEnd at their places across the main axis, in the room of the line, which
// begins at start.
func (declared *declaredElement[I, M, D, T]) placeAcrossLine(
	axis axis, start, room float32, firstInLine, lineEnd *declaredElement[I, M, D, T],
) {
	for child := firstInLine; child != lineEnd; child = child.nextSibling.skipOutOfLayout() {
		child.position[axis] = start + child.offsetAcross(axis, room)
	}
	if declared.layout != LayoutHorizontal {
		return
	}
	// Across a horizontal, which is along Y, what sits on the baseline goes to
	// it.
	extents := firstInLine.findBaselineExtents(lineEnd)
	if !extents.isShared {
		return
	}
	for child := firstInLine; child != lineEnd; child = child.nextSibling.skipOutOfLayout() {
		if baseline, ok := child.rowBaseline().Get(); ok {
			child.position[axis] = start + extents.ascent - baseline
		}
	}
}

// keepOnScreen slides declared, once placed, back into the room its root was
// laid out in where it stays on screen: along an axis it is longer than the room
// on, to the room's start. What it holds, placed after it, goes with it.
func (declared *declaredElement[I, M, D, T]) keepOnScreen() {
	if !declared.staysOnScreen {
		return
	}
	root := declared
	for root.parent != nil {
		root = root.parent
	}
	room := declared.tree.findRootRoom(root)
	start := [2]float32{room.X, room.Y}
	end := [2]float32{room.X + room.Width, room.Y + room.Height}
	for _, axis := range [2]axis{axisX, axisY} {
		declared.position[axis] = max(min(declared.position[axis], end[axis]-declared.size[axis]), start[axis])
	}
}

// placeLine puts the children of the line from firstInLine to before lineEnd one
// after another along the main axis, from start, their gaps between them, and
// spreads what room they leave as declared's alignment says.
func (declared *declaredElement[I, M, D, T]) placeLine(
	axis axis, start, room float32, firstInLine, lineEnd *declaredElement[I, M, D, T],
) {
	gap := declared.gapAt(axis, m.Some(room))
	var usedRoom float64
	childCount := 0
	for child := firstInLine; child != lineEnd; child = child.nextSibling.skipOutOfLayout() {
		usedRoom += float64(child.size[axis])
		childCount++
	}
	usedRoom += float64(gap) * float64(max(childCount-1, 0))
	freeRoom := max(float32(float64(room)-usedRoom), 0)
	leadingRoom, roomBetween := declared.childrenAlignment[axis].Or(AlignStart).spreadRoom(freeRoom, childCount)

	position := start
	index := 0
	for child := firstInLine; child != lineEnd; child = child.nextSibling.skipOutOfLayout() {
		// What is spread is rounded down as a whole at each child, so the room
		// is split into whole pixels that add up to it.
		offset := declared.tree.scale.roundDown(leadingRoom + float64(index)*roomBetween)
		child.position[axis] = position + float32(offset)
		position += child.size[axis] + gap
		index++
	}
}

// isMainAxis is whether declared lays its children out along an axis.
func (declared *declaredElement[I, M, D, T]) isMainAxis(axis axis) bool {
	return declared.layout == LayoutHorizontal && axis == axisX ||
		declared.layout == LayoutVertical && axis == axisY
}

// paddingAlong is the padding at the start and at the end of an axis, a share
// being of length, the element's own there: its final one, or one known before
// layout gives it that. Where none is known the exact padding counts.
func (declared *declaredElement[I, M, D, T]) paddingAlong(
	axis axis, length m.Maybe[float32],
) (start, end float32) {
	padding := &declared.padding[axis]
	if !padding[0].isSet() && !padding[1].isSet() {
		return 0, 0
	}
	scale := declared.tree.scale
	start = max(padding[0].resolve(length, scale).Or(0), 0)
	end = max(padding[1].resolve(length, scale).Or(0), 0)
	return start, end
}

// sumPaddingShares answers what share of declared's length along an axis its
// relative padding is, both sides of it.
func (declared *declaredElement[I, M, D, T]) sumPaddingShares(axis axis) float64 {
	var shareSum float64
	for _, padding := range &declared.padding[axis] {
		shareSum += max(float64(padding.share.Or(0)), 0)
	}
	return shareSum
}

// findLengthWhileMeasured answers the length of declared's whole box its relative
// padding and gap along an axis are shares of while it is measured: a width its
// setters give it or a height known before any width, or else the one its ratio
// gives, lengthFromRatio, within its author's limits, unless shares of 1 or more
// leave nothing of that. There is none where it has no such padding or gap.
func (declared *declaredElement[I, M, D, T]) findLengthWhileMeasured(
	axis axis, lengthFromRatio m.Maybe[float32],
) m.Maybe[float32] {
	// Few elements have them, and only those need the length found.
	padding := &declared.padding[axis]
	if !padding[0].share.Present() && !padding[1].share.Present() && !declared.gap[axis].share.Present() {
		return m.Maybe[float32]{}
	}
	length := declared.heightBeforeWidths
	if axis == axisX {
		length = declared.sizeBeforeLayout(axis)
	}
	if fromRatio, ok := lengthFromRatio.Get(); ok && !length.Present() && declared.sumPaddingShares(axis) < 1 {
		minimumSize, maximumSize := declared.authoredLimits(axis, declared.containingSize[axis])
		length = m.Some(m.Clamp(fromRatio, minimumSize.Or(0), maximumSize))
	}
	return length
}

// gapAt is the room between one child and the next along an axis, a share being
// of contentLength, the length of the element's content box there. Where that is
// not known the exact gap counts.
func (declared *declaredElement[I, M, D, T]) gapAt(axis axis, contentLength m.Maybe[float32]) float32 {
	return declared.gap[axis].resolve(contentLength, declared.tree.scale).Or(0)
}

// markChildrenWithoutCells marks the children a grid has no cell for: where its
// columns and its rows are both set, those in its layout past the last cell.
func (declared *declaredElement[I, M, D, T]) markChildrenWithoutCells() {
	columnCount := int(declared.authorStripCount[axisX])
	rowCount := int(declared.authorStripCount[axisY])
	cellIndex := 0
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		// Every child is marked anew, one that has come to ignore layout since a
		// Measure too.
		child.isLeftOut = child.part != PartNone || !child.ignoresLayout && columnCount > 0 && rowCount > 0 && cellIndex >= columnCount*rowCount
		if !child.ignoresLayout {
			cellIndex++
		}
	}
}

// findGridShape answers the columns and rows a grid has for the children in its
// layout: those set on it, or else those it chooses by what is set on it.
func (declared *declaredElement[I, M, D, T]) findGridShape() gridShape {
	if declared.hasNoAuthorStripCount() {
		// Only a grid with a height set goes by its children's heights.
		if declared.sizeBeforeLayout(axisY).Present() {
			declared.measureChildrenUnwrapped()
		}
		return declared.chooseGridShape(declared.findSetContentSize(axisX))
	}
	cellCount := 0
	for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
		cellCount++
	}
	return makeGridShape([2]int{int(declared.authorStripCount[axisX]), int(declared.authorStripCount[axisY])}, cellCount)
}

// hasNoAuthorStripCount is whether neither columns nor rows are set on a grid,
// which then chooses how many it has of both.
func (declared *declaredElement[I, M, D, T]) hasNoAuthorStripCount() bool {
	return declared.authorStripCount == [2]int32{}
}

// chooseGridShape answers the shape a grid that chooses one picks, going by
// width, that of its content box, where it is to go by a width, and by the
// height set on it. Its children have found their exact widths, and where it has
// a height set their heights with nothing wrapped.
func (declared *declaredElement[I, M, D, T]) chooseGridShape(width m.Maybe[float32]) gridShape {
	cellCount := 0
	var largestChildSize [2]float32
	for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
		largestChildSize[axisX] = max(largestChildSize[axisX], child.exactSize[axisX])
		largestChildSize[axisY] = max(largestChildSize[axisY], child.exactSize[axisY])
		cellCount++
	}
	height := declared.findSetContentSize(axisY)
	room := [2]m.Maybe[float32]{width, height}
	gap := [2]float32{declared.gapAt(axisX, width), declared.gapAt(axisY, height)}
	return makeChosenGridShape(cellCount, room, largestChildSize, gap)
}

// findSetContentSize answers the length of the content box along an axis, where
// the element's setters give it one before layout: the size set there, as a
// wrapping vertical's height is set, or, along X where none is, the maximum.
func (declared *declaredElement[I, M, D, T]) findSetContentSize(axis axis) m.Maybe[float32] {
	size, ok := declared.sizeBeforeLayout(axis).Get()
	if !ok {
		if axis != axisX {
			return m.Maybe[float32]{}
		}
		_, maximumSize := declared.authoredLimits(axis, declared.containingSize[axis])
		if math.IsInf(float64(maximumSize), 1) {
			return m.Maybe[float32]{}
		}
		size = maximumSize
	}
	start, end := declared.paddingAlong(axis, m.Some(size))
	return m.Some(max(size-start-end, 0))
}

// fillStrips fills the tree's line with a grid's columns along X, or its rows
// along Y, each as large as the largest child in it and with the largest
// minimum there.
func (declared *declaredElement[I, M, D, T]) fillStrips(axis axis) *line {
	line := &declared.tree.line
	line.items = line.items[:0]
	for range declared.gridShape.stripCount[axis] {
		line.addItem()
	}
	cellIndex := 0
	for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
		strip := &line.items[declared.gridShape.stripOf(axis, cellIndex)]
		strip.size = max(strip.size, float64(child.exactSize[axis]))
		strip.minimum = max(strip.minimum, float64(child.minimumSize[axis]))
		cellIndex++
	}
	return line
}

// sumStrips answers what a grid's columns along X, or its rows along Y, give its
// size and that size's minimum: theirs side by side, with the gaps between them.
// A grid that chooses its shape can be left with one column, so its minimum width
// is the largest of its children's. gap is the one along the axis.
func (declared *declaredElement[I, M, D, T]) sumStrips(axis axis, gap float32) (size, minimumSize float32) {
	line := declared.fillStrips(axis)
	sizeSum := float64(gap) * float64(len(line.items)-1)
	minimumSum := sizeSum
	var widestMinimum float64
	for index := range line.items {
		strip := &line.items[index]
		sizeSum += strip.size
		minimumSum += strip.minimum
		widestMinimum = max(widestMinimum, strip.minimum)
	}
	if axis == axisX && declared.hasNoAuthorStripCount() {
		minimumSum = widestMinimum
	}
	return float32(sizeSum), float32(minimumSum)
}

// sizeCells fits a grid's columns along X, or its rows along Y, into room, the
// length of its content box, and sizes each child in its cell.
func (declared *declaredElement[I, M, D, T]) sizeCells(axis axis, room float32) {
	// A grid that chose its shape keeps it unless its parent gives it a width
	// other than the one it asked for, and then chooses for the width it got.
	// Its children still have their heights with nothing wrapped.
	widthChange := max(declared.size[axisX]-declared.exactSize[axisX], declared.exactSize[axisX]-declared.size[axisX])
	if axis == axisX && declared.hasNoAuthorStripCount() && widthChange > roundingTolerance {
		declared.gridShape = declared.chooseGridShape(m.Some(room))
	}
	line := declared.fillStrips(axis)
	if declared.scrollsAlong(axis) {
		line.holdSizes()
	}
	line.fitStrips(float64(room), float64(declared.gapAt(axis, m.Some(room))), declared.tree.scale)
	if declared.scrollsAlong(axis) {
		lastStrip := &line.items[len(line.items)-1]
		declared.scrollArea().stripsLength[axis] = float32(lastStrip.offset + lastStrip.size)
	}
	cellIndex := 0
	for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
		strip := &line.items[declared.gridShape.stripOf(axis, cellIndex)]
		child.cellOffset[axis] = float32(strip.offset)
		child.cellSize[axis] = float32(strip.size)
		child.sizeAcross(axis, child.cellSize[axis])
		cellIndex++
	}
}

// isAdjustableAlong is whether declared takes the directions along an axis for itself while it
// has focus.
func (declared *declaredElement[I, M, D, T]) isAdjustableAlong(axis axis) bool {
	return declared.adjustedAxes&(1<<axis) != 0
}

// findPart answers part of declared, declared itself where that is PartNone, nil where the last
// layout showed none.
func (declared *declaredElement[I, M, D, T]) findPart(part Part) *declaredElement[I, M, D, T] {
	if part == PartNone {
		return declared
	}
	if declared.scrollAreaNumber == 0 {
		return nil
	}
	scrollbar := &declared.scrollArea().scrollbars[part.axis()]
	switch {
	case !scrollbar.isShown():
		return nil
	case part.isThumb():
		return scrollbar.thumb
	}
	return scrollbar.track
}

// findScrolledArea answers the element whose scrollbar declared is a part of.
func (declared *declaredElement[I, M, D, T]) findScrolledArea() *declaredElement[I, M, D, T] {
	if declared.part.isThumb() {
		return declared.parent.parent
	}
	return declared.parent
}

// isScrollArea is whether declared scrolls its content along any axis.
func (declared *declaredElement[I, M, D, T]) isScrollArea() bool { return declared.scrolledAxes != 0 }

// findAreaAround answers the first of declared, which may be nil, and the elements around it that
// scrolls and has an ID, nil where there is none. One with no ID stays at its start.
func (declared *declaredElement[I, M, D, T]) findAreaAround() *declaredElement[I, M, D, T] {
	for declared != nil && !(declared.isScrollArea() && declared.id.Present()) {
		declared = declared.parent
	}
	return declared
}

// scrollsAlong is whether declared scrolls its content along an axis.
func (declared *declaredElement[I, M, D, T]) scrollsAlong(axis axis) bool {
	return declared.scrolledAxes&(1<<axis) != 0
}

// findMovableArea answers the first of declared, which may be nil, and the elements around it
// that the player can scroll along an axis, as one that is disabled, or all of whose content
// shows, cannot be. It answers nil where there is none.
func (declared *declaredElement[I, M, D, T]) findMovableArea(axis axis) *declaredElement[I, M, D, T] {
	area := declared.findAreaAround()
	for area != nil && (area.isDisabled() || area.scrollArea().furthest[axis] == 0) {
		area = area.parent.findAreaAround()
	}
	return area
}

// scrollArea is what declared, which scrolls or has a scrollbar, does it by, good until another
// element is made one that does.
func (declared *declaredElement[I, M, D, T]) scrollArea() *scrollArea[I, M, D, T] {
	return &declared.tree.scrollAreas[declared.scrollAreaNumber-1]
}

// isScrolledAcross is whether the room declared is sized in along an axis, along which it
// shares that with no sibling, is the visible box of a scroll area along that axis, declared
// being in its layout. A grid's cell and a wrapped line are none.
func (declared *declaredElement[I, M, D, T]) isScrolledAcross(axis axis) bool {
	parent := declared.parent
	return parent != nil && parent.scrollsAlong(axis) && parent.layout != LayoutGrid && !parent.breaksLines
}

// findVisualLength answers the length along an axis of what declared's visual draws in its
// content box, which is contentLength there, once the visual has been asked: where declared
// scrolls it is no less than the visual asked for.
func (declared *declaredElement[I, M, D, T]) findVisualLength(axis axis, contentLength float32) float32 {
	if !declared.scrollsAlong(axis) {
		return contentLength
	}
	return max(contentLength, declared.scrollArea().visualLength[axis])
}

// placeContent puts each child at its place along both axes, and moves what declared
// scrolls by its position, the sizes of both, and declared's own place, being final.
func (declared *declaredElement[I, M, D, T]) placeContent() {
	if declared.firstChild != nil {
		declared.placeChildren(axisX)
		declared.placeChildren(axisY)
	}
	if declared.isScrollArea() {
		declared.scrollContent()
	}
}

// scrollContent finds how far declared, which scrolls and has just placed its children, can
// scroll, holds its position within that, and moves the children in its layout by it.
func (declared *declaredElement[I, M, D, T]) scrollContent() {
	tree := declared.tree
	area := declared.scrollArea()
	var kept [2]float32
	id, hasID := declared.id.Get()
	if !hasID {
		tree.hasScrollAreaWithoutID = true
	} else if tree.scrollPositions != nil {
		kept = tree.scrollPositions.findPosition(id)
	}
	for _, axis := range [2]axis{axisX, axisY} {
		_, visibleLength := declared.contentRange(axis)
		area.contentLength[axis] = visibleLength
		if declared.scrollsAlong(axis) {
			area.contentLength[axis] = declared.findContentLength(axis)
		}
		area.settlePosition(axis, kept[axis], visibleLength, tree.scale)
	}
	if hasID && tree.scrollPositions != nil {
		tree.scrollPositions.holdPosition(id, kept, area.position)
	}
	if area.drawnPosition == [2]float32{} {
		return
	}
	for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
		child.position[axisX] -= area.drawnPosition[axisX]
		child.position[axisY] -= area.drawnPosition[axisY]
	}
}

// findContentLength answers how long what declared, which scrolls along an axis, holds is
// there, its children being placed as with nothing scrolled: as far as its children, its
// strips or its visual reach, and the visible box at least.
func (declared *declaredElement[I, M, D, T]) findContentLength(axis axis) float32 {
	start, length := declared.contentRange(axis)
	length = max(declared.findVisualLength(axis, length), declared.findPictureLength(axis))
	if declared.layout == LayoutGrid {
		length = max(length, declared.scrollArea().stripsLength[axis])
	}
	for child := declared.firstChild.skipOutOfLayout(); child != nil; child = child.nextSibling.skipOutOfLayout() {
		length = max(length, child.position[axis]+child.size[axis]-start)
	}
	return length
}

// findPictureLength answers the length along an axis the visual's ratio gives the picture
// from the content box's length along the other, where declared keeps that ratio and does
// not scroll along the other, and zero anywhere else.
func (declared *declaredElement[I, M, D, T]) findPictureLength(axis axis) float32 {
	otherAxis := axisX + axisY - axis
	ratio, isOfContentBox := declared.findRatio()
	if ratio == 0 || !isOfContentBox || declared.scrollsAlong(otherAxis) {
		return 0
	}
	// Both lengths are the content box's, so no padding is taken off or added.
	_, otherLength := declared.contentRange(otherAxis)
	return declared.applyRatio(axis, otherLength, ratio, false)
}

// sizeParts finds which of declared's parts show, its content being placed and its own size final,
// and gives those their sizes: a scroll area's tracks, or a track's thumb.
func (declared *declaredElement[I, M, D, T]) sizeParts() {
	if declared.isScrollArea() {
		declared.sizeTracks()
	}
	if declared.part.isTrack() {
		declared.sizeThumb()
	}
}

// placeParts puts declared's parts that show at their places, their sizes and declared's place
// being final.
func (declared *declaredElement[I, M, D, T]) placeParts() {
	if declared.isScrollArea() {
		declared.placeTracks()
	}
	if declared.part.isTrack() {
		declared.placeThumb()
	}
}

// sizeTracks finds which of declared's scrollbars show and gives their tracks their sizes: each as
// thick as it is and as long as declared, less the thickness of the other.
func (declared *declaredElement[I, M, D, T]) sizeTracks() {
	area := declared.scrollArea()
	room := [2]m.Maybe[float32]{m.Some(declared.size[axisX]), m.Some(declared.size[axisY])}
	for _, axis := range [2]axis{axisX, axisY} {
		track := area.scrollbars[axis].track
		if track != nil && area.furthest[axis] > 0 {
			track.isLeftOut = false
			track.measureWidths(room)
		}
	}
	for _, axis := range [2]axis{axisX, axisY} {
		length := declared.size[axis]
		if other := &area.scrollbars[axisX+axisY-axis]; other.isShown() {
			thickness := other.track.findThickness(axis, length, other.track.contentSize[axis])
			other.track.takeLength(axis, thickness)
			length = max(length-thickness, 0)
		}
		if scrollbar := &area.scrollbars[axis]; scrollbar.isShown() {
			scrollbar.track.takeLength(axis, length)
		}
	}
}

// sizeThumb gives the thumb of declared, a track, its size: as much of its length as shows of the
// content, and as thick as its content box.
func (declared *declaredElement[I, M, D, T]) sizeThumb() {
	area := declared.parent
	along := declared.part.axis()
	thumb := area.scrollArea().scrollbars[along].thumb
	_, width := declared.contentRange(axisX)
	_, height := declared.contentRange(axisY)
	thumb.isLeftOut = false
	thumb.measureWidths([2]m.Maybe[float32]{m.Some(width), m.Some(height)})
	for _, axis := range [2]axis{axisX, axisY} {
		if axis == along {
			thumb.takeLength(axis, area.findThumbLength(axis))
			continue
		}
		_, room := declared.contentRange(axis)
		thumb.takeLength(axis, thumb.findThickness(axis, room, room))
	}
}

// takeLength gives declared, a part, its length along an axis, X first, which settles the widths of
// what is inside it.
func (declared *declaredElement[I, M, D, T]) takeLength(axis axis, length float32) {
	declared.size[axis] = length
	if axis == axisX {
		declared.layOutWidths()
	}
}

// findThickness answers how thick declared, a part, is along an axis, across the one its scrollbar
// scrolls along: as its author set it, against room, or else unset, within its limits.
func (declared *declaredElement[I, M, D, T]) findThickness(axis axis, room, unset float32) float32 {
	authored := declared.authoredSize(axis, m.Some(room))
	minimumSize, maximumSize := declared.limits(axis, m.Some(room), authored)
	return m.Clamp(authored.Or(unset), minimumSize, maximumSize)
}

// findThumbLength answers how long the thumb of declared's scrollbar along an axis is, its track
// being sized: as much of the track as shows of the content, within the limits its author set, and
// where that is no minimum, as long as the track is thick and the thumb's content needs.
func (declared *declaredElement[I, M, D, T]) findThumbLength(axis axis) float32 {
	area := declared.scrollArea()
	scrollbar := &area.scrollbars[axis]
	_, room := scrollbar.track.contentRange(axis)
	_, visibleLength := declared.contentRange(axis)
	length := declared.tree.scale.roundUp(room * visibleLength / area.contentLength[axis])
	minimumSize, maximumSize := scrollbar.thumb.authoredLimits(axis, m.Some(room))
	unset := max(scrollbar.track.size[axisX+axisY-axis], scrollbar.thumb.contentMinimumSize[axis])
	return min(m.Clamp(length, minimumSize.Or(unset), maximumSize), room)
}

// placeTracks puts the tracks of declared's scrollbars that show at its right and at its bottom.
func (declared *declaredElement[I, M, D, T]) placeTracks() {
	for _, axis := range [2]axis{axisX, axisY} {
		if scrollbar := &declared.scrollArea().scrollbars[axis]; scrollbar.isShown() {
			track := scrollbar.track
			across := axisX + axisY - axis
			track.position[axis] = declared.position[axis]
			track.position[across] = declared.position[across] + declared.size[across] - track.size[across]
		}
	}
}

// placeThumb puts the thumb of declared, a track, as far along it as its area has scrolled.
func (declared *declaredElement[I, M, D, T]) placeThumb() {
	area := declared.parent
	axis := declared.part.axis()
	across := axisX + axisY - axis
	thumb := area.scrollArea().scrollbars[axis].thumb
	start, _ := declared.contentRange(axis)
	offset := area.findThumbRoom(axis).findThumbOffset(area.scrollArea().position[axis])
	thumb.position[axis] = start + declared.tree.scale.roundToNearestPixel(offset)
	thumb.position[across], _ = declared.contentRange(across)
}

// findThumbRoom answers the room the thumb of declared's scrollbar along an axis, which is shown,
// moves in.
func (declared *declaredElement[I, M, D, T]) findThumbRoom(axis axis) thumbRoom {
	area := declared.scrollArea()
	scrollbar := &area.scrollbars[axis]
	tree := declared.tree
	start, length := scrollbar.track.contentRange(axis)
	return thumbRoom{
		start:       tree.screenOrigin[axis] + start/tree.scale.pixelsPerUnit,
		length:      length / tree.scale.pixelsPerUnit,
		thumbLength: scrollbar.thumb.size[axis] / tree.scale.pixelsPerUnit,
		furthest:    area.furthest[axis],
	}
}

// scrolledContentBox is the content box as what lies in it is drawn, in pixels: where
// declared scrolls, as long as its content and moved by its position.
func (declared *declaredElement[I, M, D, T]) scrolledContentBox() m.Rect {
	box := declared.contentBox()
	if declared.isScrollArea() {
		area := declared.scrollArea()
		box.X -= area.drawnPosition[axisX]
		box.Y -= area.drawnPosition[axisY]
		box.Width = area.contentLength[axisX]
		box.Height = area.contentLength[axisY]
	}
	return box
}

// scrollIntoView has the content of each scroll area around declared, laid out, glide just far
// enough to show it there above edge, a place on the screen in pixels, from its start where it
// is longer than what of the visible box lies above edge. Where nothing glides it moves it there
// instead, keeping where each then is, and places anew what that moves. One around another
// shows what the inner one will of declared. It answers where what of declared shows will then
// lie, as scrollAreasAround does.
func (declared *declaredElement[I, M, D, T]) scrollIntoView(edge float32) (start, length [2]float32) {
	if declared.tree.scrollPositions == nil {
		return declared.position, declared.size
	}
	var outermostMoved *declaredElement[I, M, D, T]
	start, length = declared.scrollAreasAround(func(area *declaredElement[I, M, D, T], start, length [2]float32) [2]float32 {
		// Shown above edge, declared is shown with what lies below edge of the visible box after it.
		visibleStart, visibleLength := area.contentRange(axisY)
		length[axisY] += max(visibleStart+visibleLength-max(edge, visibleStart), 0)
		movement := area.scrollToShow(start, length)
		if movement != [2]float32{} && area.tree.scrollPositions.glideTime == 0 {
			outermostMoved = area
		}
		return movement
	})
	if outermostMoved != nil {
		outermostMoved.placeAnew(outermostMoved.findAncestorClip())
	}
	return start, length
}

// keepClearOf shows declared, laid out, clear of covered, in the units of its screen, as
// Interface.KeepEditedFieldClear says.
func (declared *declaredElement[I, M, D, T]) keepClearOf(covered m.Rect) {
	tree := declared.tree
	pixelsPerUnit := tree.scale.pixelsPerUnit
	left := (covered.X - tree.screenOrigin[axisX]) * pixelsPerUnit
	right := left + covered.Width*pixelsPerUnit
	if !(covered.Width > 0 && covered.Height > 0) || declared.position[axisX] >= right || declared.position[axisX]+declared.size[axisX] <= left {
		return
	}
	edge := (covered.Y - tree.screenOrigin[axisY]) * pixelsPerUnit
	start, length := declared.scrollIntoView(edge)
	root := declared
	for root.parent != nil {
		root = root.parent
	}
	shift := start[axisY] + length[axisY] - edge
	if !(shift > 0) || root.coversScreen {
		return
	}
	root.position[axisY] -= tree.scale.roundUp(shift)
	root.placeAnew(m.Maybe[m.Rect]{})
}

// scrollAreasAround has scrollToShow scroll each scroll area around declared, laid out, from the
// innermost on, for what lies in its content at start, length long, to show: declared, or what
// the area inside it shows of that. scrollToShow answers how far the content will then have
// moved from where it is drawn. It answers where what of declared shows will then lie, in pixels
// of the screen.
func (declared *declaredElement[I, M, D, T]) scrollAreasAround(
	scrollToShow func(area *declaredElement[I, M, D, T], start, length [2]float32) (movement [2]float32),
) (start, length [2]float32) {
	start = declared.position
	length = declared.size
	for child := declared; child.parent != nil; child = child.parent {
		area := child.parent
		// What ignores layout stays put on an area.
		if child.ignoresLayout || !area.isScrollArea() {
			continue
		}
		movement := scrollToShow(area, start, length)
		for _, axis := range [2]axis{axisX, axisY} {
			start[axis] -= movement[axis]
			if area.scrollsAlong(axis) {
				visibleStart, visibleLength := area.contentRange(axis)
				end := min(start[axis]+length[axis], visibleStart+visibleLength)
				start[axis] = max(start[axis], visibleStart)
				length[axis] = max(end-start[axis], 0)
			}
		}
	}
	return start, length
}

// scrollToShow has declared, where it has an ID, be headed just far enough from where it is
// headed for what lies in its content at start, length long, to show. It glides there, or is
// there at once where nothing glides, its position kept and nothing placed anew. It answers how
// far the content will then have moved from where it is drawn.
func (declared *declaredElement[I, M, D, T]) scrollToShow(start, length [2]float32) (movement [2]float32) {
	id, hasID := declared.id.Get()
	if !hasID {
		return movement
	}
	positions := declared.tree.scrollPositions
	area := declared.scrollArea()
	for _, axis := range [2]axis{axisX, axisY} {
		earlier := positions.glides.findDestination(id, axis, area.position[axis], area.furthest[axis])
		destination := declared.findDestinationToShow(axis, earlier, start[axis], length[axis])
		movement[axis] = declared.findMovement(axis, destination)
		switch {
		case destination == earlier:
		case positions.glideTime > 0:
			positions.glides.start(scrollGlide[I]{id: id, axis: axis, destination: destination, timeLeft: positions.glideTime})
		default:
			declared.scrollTo(id, axis, destination)
		}
	}
	return movement
}

// scrollTo has declared, which scrolls and has id, be at destination along an axis at once, its position
// kept and nothing placed anew, and ends its glide there.
func (declared *declaredElement[I, M, D, T]) scrollTo(id I, axis axis, destination float32) {
	positions := declared.tree.scrollPositions
	area := declared.scrollArea()
	positions.glides.stop(id, 1<<axis)
	_, visibleLength := declared.contentRange(axis)
	area.settlePosition(axis, destination, visibleLength, declared.tree.scale)
	positions.keepPosition(id, area.position)
}

// findDestinationToShow answers where along an axis, just far enough from earlier, declared,
// which scrolls, is to be headed for what lies in its content at start, length long, to show,
// from its start where it is longer than the visible box.
func (declared *declaredElement[I, M, D, T]) findDestinationToShow(axis axis, earlier, start, length float32) float32 {
	scale := declared.tree.scale
	visibleStart, visibleLength := declared.contentRange(axis)
	visibleEnd := visibleStart + visibleLength
	earlierDrawn := scale.roundToNearestPixel(earlier)
	destination := earlier
	// What is shown lies there once a glide that is on has ended.
	shownStart := start - declared.findMovement(axis, earlier)
	shownEnd := shownStart + length
	if shownStart < visibleStart || length > visibleLength {
		destination = (earlierDrawn + shownStart - visibleStart) / scale.pixelsPerUnit
	} else if shownEnd > visibleEnd {
		destination = (earlierDrawn + shownEnd - visibleEnd) / scale.pixelsPerUnit
	}
	return m.Clamp(destination, 0, declared.scrollArea().furthest[axis])
}

// findMovement answers how far along an axis the content of declared, which scrolls, will have
// moved from where it is drawn once its position is destination, in pixels.
func (declared *declaredElement[I, M, D, T]) findMovement(axis axis, destination float32) float32 {
	return declared.tree.scale.roundToNearestPixel(destination) - declared.scrollArea().drawnPosition[axis]
}

// placeAnew puts declared, laid out and moved since with what holds it, back onto the screen
// where it stays there, settles its clip, and places everything inside it. Nothing else a
// layout finds changes by where an element is.
func (declared *declaredElement[I, M, D, T]) placeAnew(ancestorClip m.Maybe[m.Rect]) {
	declared.keepOnScreen()
	if declared.ignoresClip {
		ancestorClip = m.Maybe[m.Rect]{}
	}
	declared.settleClip(ancestorClip)
	declared.placeContent()
	declared.placeParts()
	childrenClip := declared.findChildrenClip(ancestorClip)
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		if !child.isLeftOut {
			child.placeAnew(childrenClip)
		}
	}
}

// findAncestorClip answers the rectangle the elements around declared, laid out, cut it to,
// as layOutHeights is told it, or nothing where none of them does.
func (declared *declaredElement[I, M, D, T]) findAncestorClip() m.Maybe[m.Rect] {
	if declared.ignoresClip || declared.parent == nil {
		return m.Maybe[m.Rect]{}
	}
	return declared.parent.findChildrenClip(declared.parent.findAncestorClip())
}

// requireTextField answers what makes declared a text field, and panics where it is none, for the
// setter called name.
func (declared *declaredElement[I, M, D, T]) requireTextField(name string) *textField[M, D, T] {
	if declared.textField == nil {
		panic("ui: " + name + " was called on an element that is no text field")
	}
	return declared.textField
}

// findTextRoom answers the size of the content box of declared, a text field laid out and in its
// states, in units, as its text's visual is told it: as high as a text that wraps, which lies at its
// top.
func (declared *declaredElement[I, M, D, T]) findTextRoom(measurer M) m.Vec2 {
	size := m.Vec2{X: declared.measuredWidth(), Y: declared.scrolledContentBox().Height / declared.tree.scale.pixelsPerUnit}
	if field := declared.textField; field.text.isMultiline() {
		size.Y = field.text.findTextSize(measurer, declared.visualStates, size.X, field.textSize).Y
	}
	return size
}

// findShownText answers what of the text of declared, a text field laid out, shows in its content box,
// in units from the top left of the room of its text, which is moved to the left by scroll.
func (declared *declaredElement[I, M, D, T]) findShownText(scroll float32) m.Rect {
	shown := declared.tree.scaleToUnits(declared.contentBox())
	text := declared.tree.scaleToUnits(declared.scrolledContentBox())
	return m.Rect{X: shown.X - text.X + scroll, Y: shown.Y - text.Y, Width: shown.Width, Height: shown.Height}
}

// findTextPoint answers where position, in the units of the screen, lies from the top left of the room
// of the text of declared, a text field laid out, which is moved to the left by scroll.
func (declared *declaredElement[I, M, D, T]) findTextPoint(position m.Vec2, scroll float32) m.Vec2 {
	point := position.Sub(declared.tree.scaleToUnits(declared.scrolledContentBox()).Min())
	point.X += scroll
	return point
}

// settleEdit finds how declared, a text field laid out and in its states, shows that it is edited
// with selection in its text, which has been moved by scroll: where that does not wrap and is wider
// than the field, moved on just far enough to show the caret. One that wraps is scrolled as far as
// that takes where isCaretMoved. unitsPerPoint is the width of a caret that CaretWidth gave none.
func (declared *declaredElement[I, M, D, T]) settleEdit(
	measurer M, selection textSelection, scroll, unitsPerPoint float32, isCaretShown, isCaretMoved bool,
) {
	tree := declared.tree
	scale := tree.scale
	field := declared.textField
	size := declared.findTextRoom(measurer)
	caretRect, textRect := field.text.findCaretRect(measurer, declared.visualStates, field.text.findText(), size, selection.caret)
	caretLine := scale.roundRectToPixels(caretRect)
	if isCaretMoved && field.text.isMultiline() {
		declared.scrollToCaret(caretLine)
	}
	contentBox := declared.scrolledContentBox()
	caretWidthInPixels := scale.roundUpToPixels(cmp.Or(field.caretWidth.Or(0), unitsPerPoint))
	furthestLeft := (contentBox.Width - caretWidthInPixels) / scale.pixelsPerUnit
	if field.text.isMultiline() || textRect.Width*scale.pixelsPerUnit <= contentBox.Width+stickOutTolerance {
		scroll = 0
	} else {
		// There is room for a caret after the text's end.
		scroll = m.Clamp(scroll, min(textRect.X, 0), max(textRect.X+textRect.Width-furthestLeft, 0))
		scroll = max(scroll, caretRect.X-furthestLeft)
		scroll = min(scroll, caretRect.X)
		scroll = scale.roundToNearestPixel(scroll) / scale.pixelsPerUnit
	}
	caretBox, isInside := m.Rect{
		X:      contentBox.X + scale.roundToNearestPixel(max(min(caretRect.X-scroll, furthestLeft), 0)),
		Y:      contentBox.Y + caretLine.Y,
		Width:  caretWidthInPixels,
		Height: caretLine.Height,
	}.Intersection(declared.box())
	field.edit = m.Some(InspectedEdit{
		CaretOffset:  selection.caret,
		CaretBox:     tree.scaleToUnits(caretBox),
		IsCaretShown: isCaretShown && isInside && caretBox.Height > 0,

		SelectionFrom:  selection.from(),
		SelectionTo:    selection.to(),
		SelectionBoxes: declared.settleSelection(measurer, selection, size, scroll),

		Scroll: scroll,
	})
}

// scrollToCaret has declared, a text field laid out that scrolls along Y, be just far enough from where
// it is, at once, for caretLine, in pixels of its content, to show, and places anew what that moves.
func (declared *declaredElement[I, M, D, T]) scrollToCaret(caretLine m.Rect) {
	if declared.tree.scrollPositions == nil {
		return
	}
	id, _ := declared.id.Get()
	start := declared.scrolledContentBox().Y + caretLine.Y
	earlier := declared.scrollArea().position[axisY]
	destination := declared.findDestinationToShow(axisY, earlier, start, caretLine.Height)
	declared.scrollTo(id, axisY, destination)
	if destination != earlier {
		declared.placeAnew(declared.findAncestorClip())
	}
}

// settleSelection answers where what selection has of the text of declared, a text field laid out
// and in its states, lies in it, moved to the left by scroll, which the tree keeps until it is laid
// out anew. size is that of its content box.
func (declared *declaredElement[I, M, D, T]) settleSelection(
	measurer M, selection textSelection, size m.Vec2, scroll float32,
) []m.Rect {
	if selection.caret == selection.otherEnd {
		return nil
	}
	tree := declared.tree
	contentBox := declared.scrolledContentBox()
	first := len(tree.selectionBoxes)
	tree.selectionBoxes = declared.textField.text.appendSelectionRects(
		measurer, declared.visualStates, size, selection.from(), selection.to(), tree.selectionBoxes)
	boxes := tree.selectionBoxes[first:first]
	for _, rect := range tree.selectionBoxes[first:] {
		rect.X -= scroll
		box := tree.scale.roundRectToPixels(rect)
		box.X += contentBox.X
		box.Y += contentBox.Y
		if box, isInside := box.Intersection(declared.box()); isInside && box.Width > 0 && box.Height > 0 {
			boxes = append(boxes, tree.scaleToUnits(box))
		}
	}
	tree.selectionBoxes = tree.selectionBoxes[:first+len(boxes)]
	return slices.Clip(boxes)
}

// drawTextField draws declared, a text field, into drawing, element being told of it: its
// visual, if it shows one, its selection over that, its text over both, and its caret over all.
func (declared *declaredElement[I, M, D, T]) drawTextField(drawing D, element DrawnElement[M, T]) {
	if declared.visual != nil {
		declared.visual.draw(drawing, element)
	}
	field := declared.textField
	edit := field.edit.Or(InspectedEdit{})
	text := element
	text.ContentBox.X -= edit.Scroll
	textSize := field.text.findTextSize(element.Measurer, element.VisualStates, element.MeasuredWidth, field.textSize)
	tolerance := stickOutTolerance / declared.tree.scale.pixelsPerUnit
	if textSize.X > element.ContentBox.Width+tolerance || textSize.Y > element.ContentBox.Height+tolerance {
		text.ContentClip = m.Some(element.Box)
	}
	if field.text.isMultiline() {
		text.ContentBox.Height = textSize.Y
	}
	for _, box := range edit.SelectionBoxes {
		if selection := element.makePart(box); field.selection != nil {
			field.selection.draw(drawing, selection)
		} else {
			field.text.drawSelection(drawing, selection)
		}
	}
	// A clip of no area would cut nothing.
	if !text.ContentClip.Present() || element.Box.Width > 0 && element.Box.Height > 0 {
		field.text.draw(drawing, text)
	}
	if !edit.IsCaretShown {
		return
	}
	if caret := element.makePart(edit.CaretBox); field.caret != nil {
		field.caret.draw(drawing, caret)
	} else {
		field.text.drawCaret(drawing, caret)
	}
}
