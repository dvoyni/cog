package ui

import (
	"cmp"
	"fmt"
	"math"
	"reflect"
	"slices"

	"github.com/dvoyni/cog/libs/m"
)

// elementChunkLength is how many elements are allocated at once.
const elementChunkLength = 256

// defaultElementCount is how many elements a tree starts with.
const defaultElementCount = 1024

// Tree holds the elements one declarer makes, with those among them it adds to
// the screen as roots, lays them out and draws them. Its constructors answer the
// elements, which are preallocated and handed out again after each Reset, so
// declaring, laying out and drawing an unchanged screen allocates nothing.
//
// I is the game's own ID type. M is what visuals measure with, D what they draw
// with, and T the material they are painted by: the library only hands them on.
//
// The zero Tree is an empty one, which allocates its elements as they are first
// declared. A Tree is not safe for concurrent use.
type Tree[I comparable, M, D, T any] struct {
	// elementChunks hold the elements. A chunk never moves, so the pointers
	// between elements and in Element stay good as the tree grows.
	elementChunks []*[elementChunkLength]declaredElement[I, M, D, T]
	declaredCount int
	roots         []*declaredElement[I, M, D, T]
	// drawnElements are those the last LayOut reached, in the order they are
	// drawn: by layer, and within one in the order of the tree.
	drawnElements []*declaredElement[I, M, D, T]
	// elementsByID holds the first in the tree of those the last LayOut reached that
	// have an ID, which leads to the others of it.
	elementsByID map[I]*declaredElement[I, M, D, T]
	// focusKeepers are those the last LayOut reached that have an ID and keep focus inside
	// them, in the order of the tree, and hasFocusKeeperWithoutID whether it reached one
	// that is to keep it and has none.
	focusKeepers            []*declaredElement[I, M, D, T]
	hasFocusKeeperWithoutID bool
	// nextScale is what the next LayOut and Measure go by, zero pixels to a unit
	// standing for one, and scale what the last LayOut did, which what it found is
	// answered by and Measure puts back once it has run. screenOrigin is the top
	// left of that LayOut's screen, in units, and screenSize its size, in pixels,
	// both indexed by axis.
	nextScale    pixelScale
	scale        pixelScale
	screenOrigin [2]float32
	screenSize   [2]float32
	// nextSafeArea is the safe area SetSafeArea last gave, in units, absent for the
	// whole screen, and safeArea what of it the last LayOut laid the roots out
	// inside, in pixels from its screen's top left.
	nextSafeArea m.Maybe[m.Rect]
	safeArea     m.Rect
	// line is what layout shares a main axis in, one line at a time, fits a
	// grid's columns or rows in and keeps the lengths of lines across in.
	line line
	// focusNeighbors hold the elements' focus neighbours, of those that name any.
	focusNeighbors chunkedStore[focusNeighbors[I]]
	// textFields are what makes elements text fields, of those that are.
	textFields chunkedStore[textField[M, D, T]]
	// selectionBoxes are where what is selected lies in the text fields settled as edited since
	// the last LayOut, in units, one field's after another's.
	selectionBoxes []m.Rect
	// textMasks are how the masked texts of the text fields show, kept from one LayOut to the next that
	// comes across them, or a Measure before it, so that one that stays as it is is not made again.
	textMasks []*textMask
	// textFieldRequests are what was asked of text fields since the last Reset, until an Interface
	// takes it.
	textFieldRequests []textFieldRequest[I]
	// visualStores hold the elements' visuals with their params, a
	// *visualStore for each type of params, so that none is boxed. There are as
	// few as there are types, so one is found by trying each.
	visualStores []clearableStore
	// measurer is what visuals measure with while LayOut or Measure runs, and the
	// zero M otherwise.
	measurer M
	// isMeasuringUnwrapped is whether the heights being measured are those with
	// nothing wrapped, which a wrapping vertical breaks its columns by.
	isMeasuringUnwrapped bool
	// declarationNumber counts the Resets and the declarations ended, to refuse an
	// Element of before one.
	declarationNumber uint64
	// declarationEnded is whether EndDeclaration was called since the last Reset.
	declarationEnded bool
	// scrollAreas are what its elements that scroll, or have a scrollbar, do it by.
	scrollAreas []scrollArea[I, M, D, T]
	// scrollPositions are what LayOut finds and keeps positions in, nil where every area
	// is at its start. scrollRequests are what ScrollTo asked for, and idsToShow what
	// ScrollIntoView did.
	scrollPositions *ScrollPositions[I]
	scrollRequests  []scrollRequest[I]
	idsToShow       []I
	// hasScrollAreaWithoutID is whether the last LayOut reached an element that scrolls
	// and has no ID.
	hasScrollAreaWithoutID bool
}

// NewTree answers a tree with room for elementCount elements, zero meaning
// 1024. It grows past that, allocating, as more are declared. A count below
// zero panics.
func NewTree[I comparable, M, D, T any](elementCount int) *Tree[I, M, D, T] {
	if elementCount < 0 {
		panic(fmt.Sprintf("ui: a tree cannot start with %d elements", elementCount))
	}
	if elementCount == 0 {
		elementCount = defaultElementCount
	}
	tree := &Tree[I, M, D, T]{
		elementChunks: make([]*[elementChunkLength]declaredElement[I, M, D, T],
			(elementCount+elementChunkLength-1)/elementChunkLength),
	}
	for index := range tree.elementChunks {
		tree.elementChunks[index] = new([elementChunkLength]declaredElement[I, M, D, T])
	}
	return tree
}

// NewElement declares an empty element, to be set up by its setters. Its
// children, if given any, each lie at the top left of its content box unless
// placed or aligned otherwise.
func (tree *Tree[I, M, D, T]) NewElement() Element[I, M, D, T] {
	return tree.declare(LayoutNone)
}

// Overlay declares an element whose children each lie at the top left of its
// content box unless placed by their edges and pivots or aligned otherwise, a
// later one over an earlier.
//
// Call it directly: picked into a variable first, as in declare := tree.Overlay,
// and then called with children, it allocates for them.
func (tree *Tree[I, M, D, T]) Overlay(children ...Element[I, M, D, T]) Element[I, M, D, T] {
	return tree.declare(LayoutNone).Children(children...)
}

// Horizontal declares an element that places its children from left to right,
// GapX apart, spread along it by ChildrenAlignmentX.
//
// Call it directly: picked into a variable first, as in declare := tree.Horizontal,
// and then called with children, it allocates for them.
func (tree *Tree[I, M, D, T]) Horizontal(children ...Element[I, M, D, T]) Element[I, M, D, T] {
	return tree.declare(LayoutHorizontal).Children(children...)
}

// Vertical declares an element that places its children from top to bottom,
// GapY apart, spread along it by ChildrenAlignmentY.
//
// Call it directly: picked into a variable first, as in declare := tree.Vertical,
// and then called with children, it allocates for them.
func (tree *Tree[I, M, D, T]) Vertical(children ...Element[I, M, D, T]) Element[I, M, D, T] {
	return tree.declare(LayoutVertical).Children(children...)
}

// Grid declares an element that places each child in a cell of its columns and
// rows, GapX apart along X and GapY along Y. Columns fills it row by row and
// Rows column by column, and with neither it chooses its shape. With both, a
// child past the last cell has none: it is not laid out, nor is anything inside
// it, so Rect finds none of them. A child that ignores layout takes no cell, and
// the zero Element, as an empty child, takes one.
//
// A column is as wide as the widest of the children in it, and a row as tall as
// the tallest. A grid wider than its columns and gaps adds the room to spare to
// each by that width, in equal shares where no column has one, and a narrower
// one takes from each by its room above its minimum, the largest minimum of its
// children. So a column whose children have no width of their own, as spacers
// and shares have none, gets none while another holds something. Rows follow the
// same rule. A grid's own minimum is the sum of its columns' or rows' with the
// gaps, except that the minimum width of one with neither Columns nor Rows is
// the largest of its children's. The columns and rows set on a grid are there,
// with their gaps, however few its children.
//
// A grid with neither Columns nor Rows chooses by the width and height set on it
// before layout, as a wrapping vertical's height is set: by Width or Height, or
// by WidthRel or HeightRel of a size that is itself set, within the minimum and
// maximum, and, where no width is set, by MaxWidth or MaxWidthRel. Two edges,
// stretching and a maximum height alone set none. With both, its cells are as
// near its largest child in shape as a count of columns gets them, filled row by
// row. With a width alone it has as many columns of its widest child as fit, and
// with a height alone as many rows of its tallest, filled column by column,
// never more of either than it has children. With neither, or where the children
// have no width or height to count by, it is near square: as many columns as the
// square root of their number, rounded up. A child's height here is the one it
// has with nothing wrapped.
//
// It keeps that shape unless it ends up another width than the one it sized its
// parent with, as one its parent stretches or shrinks does, and then chooses for
// that width: the best fit where its height is set, and otherwise as many
// columns as fit.
//
// A child is sized and aligned in its cell as an overlay's child is in its
// content box, edges and pivots aside, which do nothing here. Its shares are of
// the cell, and do not count while the grid is sized. A grid has no baseline but
// its visual's.
//
// A cell cuts nothing, being no element: a child larger than its cell shows past
// it, over its neighbours, and is clipped only where it sticks out of the grid.
//
// Call it directly: picked into a variable first, as in declare := tree.Grid,
// and then called with children, it allocates for them.
func (tree *Tree[I, M, D, T]) Grid(children ...Element[I, M, D, T]) Element[I, M, D, T] {
	return tree.declare(LayoutGrid).Children(children...)
}

// Spacer declares an element that holds room among its siblings. It stretches
// on both axes, with a weight of 1: along a horizontal or vertical it takes
// what is to spare, beyond a size set on it, and across, it fills its parent,
// or its cell in a grid, where no size is set.
func (tree *Tree[I, M, D, T]) Spacer() Element[I, M, D, T] {
	return tree.declare(LayoutNone).StretchX(1).StretchY(1)
}

// Button declares an element with id that places its children from top to bottom,
// together in the middle of it and each stretched across it, and that can have focus.
// What is pressed and clicked is any element with an ID: a button is a focusable vertical
// with one, so aligned, and shows what its visual and its children do. One that cannot be
// used is State(VisualStateFlagDisabled, 0).
//
// Call it directly: picked into a variable first, as in declare := tree.Button, and
// then called with children, it allocates for them.
func (tree *Tree[I, M, D, T]) Button(id I, children ...Element[I, M, D, T]) Element[I, M, D, T] {
	return tree.declare(LayoutVertical).ID(id).Focusable().Children(children...).
		ChildrenAlignmentX(AlignStretch).ChildrenAlignmentY(AlignCenter)
}

// TextField declares an element with id that shows a text of the caller's with visual, as
// params have it, and lets the player edit it: one that can have focus, with
// CursorShapeText over it. An Interface tells of each change by InteractionEdit, with the
// new text, which the caller declares the field with in its turn.
//
// The text draws in the content box, over what Element.Visual sets, which is the field's
// background, and is cut to the field where it is larger. It gives the field its height, and
// no width. Element.TextStateParams gives it params for a state, and Element.Caret and
// Element.Selection a caret and a selection of the caller's own. Element.Mask hides the text, and
// Element.MaxLength and Element.AllowRunes limit what is typed into it. What is inside the field is
// drawn over all of them, as a label that shows while the text is empty is, which goes with
// IgnoreHitTest. One that cannot be edited is State(VisualStateFlagDisabled, 0). A nil visual panics.
func (tree *Tree[I, M, D, T]) TextField[P any](id I, visual TextFieldVisual[M, D, T, P], params P) Element[I, M, D, T] {
	if visual == nil {
		panic("ui: TextField was given no visual")
	}
	element := tree.NewElement().ID(id).Focusable().Cursor(CursorShapeText)
	field := tree.textFields.take()
	field.text = tree.storeText(visual, params)
	element.declared.textField = field
	return element
}

// Visual declares an element that shows visual with params, as Element.Visual
// sets them on one declared otherwise.
func (tree *Tree[I, M, D, T]) Visual[P any](visual Visual[M, D, T, P], params P) Element[I, M, D, T] {
	return tree.NewElement().Visual(visual, params)
}

// Add adds roots, after those the tree has. Each is placed inside the safe area
// SetSafeArea gives, the whole screen LayOut is given unless set, or on that whole
// screen where it is CoverScreen, as an overlay places a child: what a setter says
// of the screen for a root is of that room. layer is the canvas layer they go on,
// from which Layer counts, and which orders what is drawn and nothing of layout.
//
// Each root takes its one place: one that has a parent or is a root already
// panics, as do one of another tree and one from before the tree's last Reset.
// A zero root is an empty element.
func (tree *Tree[I, M, D, T]) Add(layer int32, roots ...Element[I, M, D, T]) {
	for _, root := range roots {
		declared := tree.attach(root, nil)
		declared.rootLayer = layer
		tree.roots = append(tree.roots, declared)
	}
}

// Reset takes every element back for the tree to be declared anew, and lets go of
// their IDs, visuals and params, of the scroll positions it was given and of what it was
// asked to scroll and of text fields. Every Element declared before it panics when used.
func (tree *Tree[I, M, D, T]) Reset() {
	tree.declarationNumber++
	tree.declarationEnded = false
	for _, chunk := range tree.elementChunks {
		used := chunk[:min(tree.declaredCount, elementChunkLength)]
		clear(used)
		for index := range used {
			// A stale Element is told by its tree.
			used[index].tree = tree
		}
		tree.declaredCount -= len(used)
	}
	for _, store := range tree.visualStores {
		store.clear()
	}
	tree.focusNeighbors.clear()
	tree.textFields.clear()
	tree.roots = tree.roots[:0]
	tree.scrollAreas = tree.scrollAreas[:0]
	tree.scrollPositions = nil
	clear(tree.scrollRequests)
	tree.scrollRequests = tree.scrollRequests[:0]
	clear(tree.idsToShow)
	tree.idsToShow = tree.idsToShow[:0]
	tree.clearTextFieldRequests()
	tree.clearDrawn()
}

// EndDeclaration leaves the tree as it was declared and laid out, to be drawn and
// asked about while the next declaration goes on in another tree: every Element
// declared before it panics when used, as after a Reset, and so does a
// constructor until the next one.
func (tree *Tree[I, M, D, T]) EndDeclaration() {
	tree.declarationNumber++
	tree.declarationEnded = true
}

// SetPixelsPerUnit sets how many framebuffer pixels a unit of the screen is, 1.5
// for a screen at 150%, zero meaning 1. LayOut puts every place and size on
// whole pixels counted from the screen's top left, and answers them in units: a
// length the author gives is rounded up to a whole pixel, a room is split into
// pixels that add up to it, and what is centred is rounded down. A number below
// zero, an infinite one and NaN panic. It holds from the next LayOut, after a
// Reset too.
func (tree *Tree[I, M, D, T]) SetPixelsPerUnit(pixelsPerUnit float32) {
	if !(pixelsPerUnit >= 0) || math.IsInf(float64(pixelsPerUnit), 1) {
		panic(fmt.Sprintf("ui: a unit cannot be %v pixels", pixelsPerUnit))
	}
	tree.nextScale.pixelsPerUnit = pixelsPerUnit
}

// SetFloatingPointPosition turns whole pixels off, with true: every length and
// place is then as arithmetic leaves it, the screen's size too, and nothing is
// rounded. It is off unless set, and holds from the next LayOut, after a Reset
// too.
func (tree *Tree[I, M, D, T]) SetFloatingPointPosition(floatingPointPosition bool) {
	tree.nextScale.floatingPoint = floatingPointPosition
}

// SetSafeArea sets the safe area, the part of the screen nothing covers, in the
// screen's units as LayOut's screen is given: every root but a CoverScreen one is
// laid out inside what of it lies on the screen, cut inward to whole pixels, or in
// none at the screen's nearest edge where none of it does. It is the whole screen
// unless set, and holds from the next LayOut, after a Reset too. A number that is
// infinite or NaN panics.
func (tree *Tree[I, M, D, T]) SetSafeArea(area m.Rect) {
	requireFinite("SetSafeArea", area.X)
	requireFinite("SetSafeArea", area.Y)
	requireFinite("SetSafeArea", area.Width)
	requireFinite("SetSafeArea", area.Height)
	tree.nextSafeArea = m.Some(area.Normalize())
}

// LayOut gives every root, and every element inside one, its rectangle on
// screen, in the screen's units: the safe area SetSafeArea gave, or the whole
// screen for a CoverScreen root, holds a root as an overlay's content box holds a
// child, so a root lies at its top left unless placed by its edges and pivots or
// aligned otherwise, is shrunk to fit it, fills it where it stretches, and takes
// its shares of it.
//
// measurer is what the visuals measure with: each is asked for each of its sizes
// once, and the tree does not keep measurer past the call.
//
// An element's size along an axis is the one set on it, or else the larger of
// what its visual and its children give, or what a ratio it keeps gives, within
// its minimum and maximum. A parent is sized from its children's exact sizes as
// they are before any is stretched or shrunk into it, and then gives each child
// its share of it, where one is set: it is not sized again. A share counts while
// the parent is sized too only where the parent's size along the axis is a number
// set on it, or a share of one, the screen's being set. A horizontal stretches
// and shrinks along its width among all its children at once, a vertical along
// its height, one that wraps among those of each line, and every other parent
// child by child.
//
// Every place and size is a whole number of the screen's framebuffer pixels,
// SetPixelsPerUnit of them to a unit: what is set is rounded up, as a share and
// what a visual answers are, the sizes along a horizontal or vertical, line by
// line where it wraps, are rounded together, a centring offset rounds down, and
// the screen's own size is cut to whole pixels. SetFloatingPointPosition turns
// all of this off. LayOut finds each element's layer, clip and place in the
// order of drawing too. A layer past what an int32 holds panics.
//
// A grid fits its columns and rows into its content box first, rounded together
// too, and then sizes each child on its own in its cell, as Grid says.
func (tree *Tree[I, M, D, T]) LayOut(screen m.Rect, measurer M) {
	tree.measurer = measurer
	defer func() { tree.measurer = *new(M) }()
	tree.scale = tree.nextScale
	tree.scale.pixelsPerUnit = cmp.Or(tree.scale.pixelsPerUnit, 1)
	tree.screenOrigin = [2]float32{screen.X, screen.Y}
	width := tree.scale.roundDownToPixels(screen.Width)
	height := tree.scale.roundDownToPixels(screen.Height)
	tree.screenSize = [2]float32{width, height}
	tree.safeArea = tree.findSafeArea(screen)
	tree.clearDrawn()
	for _, root := range tree.roots {
		room := tree.findRootRoom(root)
		root.sizeAsRoot(room.Width, room.Height)
		root.position = [2]float32{room.X + root.offsetAcross(axisX, room.Width), room.Y + root.offsetAcross(axisY, room.Height)}
		root.layOutHeights(m.Maybe[m.Rect]{})
	}
	// Most screens come out of the walk in order, which is cheaper to see than
	// to sort again.
	if !slices.IsSortedFunc(tree.drawnElements, compareDrawOrders) {
		slices.SortFunc(tree.drawnElements, compareDrawOrders)
	}
	tree.textMasks = slices.DeleteFunc(tree.textMasks, func(mask *textMask) bool { return !mask.isUsed })
	for _, mask := range tree.textMasks {
		mask.isUsed = false
	}
}

// AppendVisualLayers appends to layers those the last LayOut found elements with a
// visual on, each once and the lowest first, and answers it. It counts an element cut
// to nothing too, so that the layers stay as they are while content moves out of
// sight.
func (tree *Tree[I, M, D, T]) AppendVisualLayers(layers []int32) []int32 {
	appendedStart := len(layers)
	for _, declared := range tree.drawnElements {
		isAppended := len(layers) > appendedStart && layers[len(layers)-1] == declared.layer
		if declared.showsAnything() && !isAppended {
			layers = append(layers, declared.layer)
		}
	}
	return layers
}

// Draw has the visual of each element the last LayOut reached draw it, in the
// order DrawOrder numbers them by, with the params StateParams gave for the states
// the element is in, if any. An element with no visual draws nothing, and neither
// does one with content to scroll and no area, nor one out of sight, cut to nothing or
// with its box wholly outside its clip, as rows scrolled away are: not even what its
// visual would draw past its box, which shows only while some of the box can. A text
// field draws its visual, if it has one, its selection, its text and its caret.
//
// measurer is what the visuals measure with as they draw, and the tree does not keep it
// past the call. place answers what an element is drawn with, on its layer and cut to
// its clip, or false to draw nothing of it. It is called for each element, right before its visual
// draws.
//
// Drawing changes nothing of the tree, so a tree can be drawn again and again,
// after EndDeclaration too.
func (tree *Tree[I, M, D, T]) Draw(measurer M, place func(element DrawnElement[M, T]) (D, bool)) {
	for drawOrder, declared := range tree.drawnElements {
		if !declared.showsAnything() || declared.isOutOfSight() {
			continue
		}
		clip := declared.clip
		if cut, ok := clip.Get(); ok {
			clip = m.Some(tree.scaleToUnits(cut))
		}
		var contentClip m.Maybe[m.Rect]
		if declared.isScrollArea() && declared.scrollArea().furthest != [2]float32{} {
			box := declared.box()
			if box.Width <= 0 || box.Height <= 0 {
				continue
			}
			contentClip = m.Some(tree.scaleToUnits(box))
		}
		element := DrawnElement[M, T]{
			Box:           tree.scaleToUnits(declared.box()),
			ContentBox:    tree.scaleToUnits(declared.scrolledContentBox()),
			Layer:         declared.layer,
			Clip:          clip,
			ContentClip:   contentClip,
			VisualStates:  declared.visualStates,
			Measurer:      measurer,
			MeasuredWidth: declared.measuredWidth(),
			Material:      declared.material,
			TextMaterial:  declared.textMaterial,
			DrawOrder:     drawOrder,
		}
		drawing, ok := place(element)
		switch {
		case !ok:
		case declared.textField != nil:
			declared.drawTextField(drawing, element)
		default:
			declared.visual.draw(drawing, element)
		}
	}
}

// Measure answers the size element would have as a root on a screen of
// available's size, in the screen's units, its visuals and everything inside it
// counted, measurer being what they measure with. It is sized as LayOut sizes a
// root, whether or not it is a child or a root already: an element is measured
// on its own, whatever its parent will make of it.
//
// It goes by the pixels SetPixelsPerUnit and SetFloatingPointPosition last set,
// as the next LayOut will, available cut to whole ones as a screen is.
//
// It places nothing and takes no element's one place, so what is measured can be
// added or given to a parent afterwards, and its setters called on. The zero
// Element measures nothing. An element a LayOut has reached panics, since
// measuring would undo its rectangle, as do one of another tree and one from
// before the tree's last Reset.
func (tree *Tree[I, M, D, T]) Measure(element Element[I, M, D, T], available m.Vec2, measurer M) m.Vec2 {
	if element.declared == nil {
		return m.Vec2{}
	}
	declared := tree.requireOwn(element)
	if declared.laidOut {
		panic("ui: Measure was given an element LayOut has reached: measure it before laying the tree out")
	}
	tree.measurer = measurer
	defer func() { tree.measurer = *new(M) }()
	laidOutScale := tree.scale
	tree.scale = tree.nextScale
	tree.scale.pixelsPerUnit = cmp.Or(tree.scale.pixelsPerUnit, 1)
	defer func() { tree.scale = laidOutScale }()
	// A root has no parent to take an alignment or a known height from.
	parent := declared.parent
	declared.parent = nil
	defer func() { declared.parent = parent }()
	declared.sizeAsRoot(tree.scale.roundDownToPixels(available.X), tree.scale.roundDownToPixels(available.Y))
	// The box's size alone: Measure places nothing.
	return tree.scaleToUnits(declared.box()).Size()
}

// Rect answers where LayOut put the element with id, and whether there is one:
// its whole rectangle, in the screen's units. Where several share the ID, it is
// the first in the tree, whatever order the calls that made them ran in: roots
// in the order they were added, a parent before its children, children in their
// order. An element the last LayOut did not reach, as one of no root or one a grid
// has no cell for, has no rectangle, and one it did is found by the ID it had then.
//
// Finding an element by its ID takes as long in a large tree as in a small one.
func (tree *Tree[I, M, D, T]) Rect(id I) (m.Rect, bool) {
	if found, ok := tree.elementsByID[id]; ok {
		return tree.scaleToUnits(found.box()), true
	}
	return m.Rect{}, false
}

// Layer answers the layer LayOut found the element with id on, and whether there
// is one: the layer its root was added on, or as far from it as Layer set on the
// element or on the nearest around it says. Which element an ID names is as for
// Rect.
func (tree *Tree[I, M, D, T]) Layer(id I) (int32, bool) {
	if found, ok := tree.elementsByID[id]; ok {
		return found.layer, true
	}
	return 0, false
}

// Clip answers what LayOut found the element with id is cut to, in the screen's
// units, and whether it is cut at all. Which element an ID names is as for Rect.
//
// An element is cut only where its rectangle sticks out of what the elements
// around it leave to be seen, each cutting its children to its own rectangle,
// and then to what of that is on the screen, which may be nothing, a rectangle
// of no area. An element that fits is not cut, so what it draws past its own
// rectangle shows. IgnoreClip frees an element of those around it, and what
// sticks out of the screen alone needs no clip.
func (tree *Tree[I, M, D, T]) Clip(id I) (m.Rect, bool) {
	if found, ok := tree.elementsByID[id]; ok {
		if clip, ok := found.clip.Get(); ok {
			return tree.scaleToUnits(clip), true
		}
	}
	return m.Rect{}, false
}

// DrawOrder answers where the element with id comes among all those LayOut
// reached in the order they are drawn, counted from 0, and whether there is one.
// A lower layer is drawn first, and within a layer an element earlier in the
// tree, as Rect orders it, so of two the one with the greater number lies on
// top.
func (tree *Tree[I, M, D, T]) DrawOrder(id I) (int, bool) {
	if found, ok := tree.elementsByID[id]; ok {
		return slices.BinarySearchFunc(tree.drawnElements, found, compareDrawOrders)
	}
	return 0, false
}

// CaretRect answers where the caret of the text field with id lies, as the Interface's
// SettleTextFields found it after LayOut, in the screen's units, and whether that field is
// edited: the box the caret is drawn in, kept inside the field, whether it shows or blinks.
// Which element an ID names is as for Rect.
func (tree *Tree[I, M, D, T]) CaretRect(id I) (m.Rect, bool) {
	if found, ok := tree.elementsByID[id]; ok && found.textField != nil {
		if edit, ok := found.textField.edit.Get(); ok {
			return edit.CaretBox, true
		}
	}
	return m.Rect{}, false
}

// Inspect writes the tree down as it is: what each of its elements was declared as
// and what the last LayOut made of it. reports are those its caller was handed, or
// found itself, about the tree, which are written down with it as given.
//
// It allocates, and changes nothing of the tree, so a tree can be inspected as it is
// drawn, after EndDeclaration too. What is set on an element after LayOut is written
// down beside what that LayOut found without it.
func (tree *Tree[I, M, D, T]) Inspect(reports []error) InspectedTree[I, T] {
	inspected := InspectedTree[I, T]{
		PixelsPerUnit:         tree.scale.pixelsPerUnit,
		FloatingPointPosition: tree.scale.floatingPoint,
		Elements:              make([]InspectedElement[I, T], 0, tree.declaredCount),
		Reports:               slices.Clone(reports),
	}
	if tree.scale.pixelsPerUnit != 0 {
		inspected.Screen = tree.scaleToUnits(m.Rect{Width: tree.screenSize[axisX], Height: tree.screenSize[axisY]})
		inspected.SafeArea = tree.scaleToUnits(tree.safeArea)
	}
	drawOrders := make(map[*declaredElement[I, M, D, T]]int, len(tree.drawnElements))
	for drawOrder, declared := range tree.drawnElements {
		drawOrders[declared] = drawOrder
	}
	for _, root := range tree.roots {
		inspected.addElement(root, -1, drawOrders)
	}
	return inspected
}

// SetScrollPositions has the next LayOut scroll by positions and keep in them where its scroll
// areas are, and enters in them what ScrollTo asked for since the last Reset. It is called for
// every tree of an interface, once declared, before any of them is laid out, so that a tree
// may ask for what another holds. Without it every area lies at its start.
func (tree *Tree[I, M, D, T]) SetScrollPositions(positions *ScrollPositions[I]) {
	tree.scrollPositions = positions
	for _, request := range tree.scrollRequests {
		positions.request(request.id, [2]float32{request.position.X, request.position.Y})
	}
}

// ScrollTo asks for the scroll area with id to be at position from the next LayOut on: how far
// its content is moved along each axis, in its screen's units, from zero to the end of its
// content, which a position past it stands for. The last call for an ID wins, and stops the
// area where it glides.
//
// The area may be another tree's of the same interface, and may be disabled. One that none has
// is there once it is declared, however much later. A number that is infinite or NaN panics.
func (tree *Tree[I, M, D, T]) ScrollTo(id I, position m.Vec2) {
	requireFinite("ScrollTo", position.X)
	requireFinite("ScrollTo", position.Y)
	tree.scrollRequests = append(tree.scrollRequests, scrollRequest[I]{id: id, position: position})
}

// ScrollIntoView asks for the element with id, the first that has it, to be shown by the
// scroll areas around it, each gliding just far enough from where it is headed, or moved there
// at once under Interface.SetInstantScroll, once the next LayOut has placed it, after every
// ScrollTo: it may be of another tree of the same interface, or have been added just now. One
// larger than its area's visible box is shown from its start. An area that is disabled moves
// all the same, and an element not declared moves nothing. Asked for again in each update, it
// is followed, and shown already it changes nothing.
func (tree *Tree[I, M, D, T]) ScrollIntoView(id I) {
	tree.idsToShow = append(tree.idsToShow, id)
}

// ScrollPosition answers how far the scroll area with id has moved its content along each axis
// as of the last LayOut, how far it can, both in the screen's units, and whether there is one.
// Where several share the ID it is the first in the tree that scrolls.
func (tree *Tree[I, M, D, T]) ScrollPosition(id I) (position, furthest m.Vec2, ok bool) {
	found := tree.findScrollArea(id)
	if found == nil {
		return m.Vec2{}, m.Vec2{}, false
	}
	area := found.scrollArea()
	return area.describePosition(), m.Vec2{X: area.furthest[axisX], Y: area.furthest[axisY]}, true
}

// StartEditing asks for the text field with id to be edited, with the caret at the end of its
// text, as the next ApplyInput begins, which tells of it by InteractionEditStart. The field may be
// of another tree of the same interface: of one window where it is declared in several, the one
// this tree is seen in if it is there. A field that is edited already is as it was, and one that is
// not declared, is disabled or can have no focus is not edited. It moves no focus.
//
// What StartEditing, StopEditing, SetSelection, InsertText and DeleteBackward ask is done in the
// order it was asked in, the trees taken as they are drawn, once what moved focus as the trees were
// laid out has been told of, and before any input.
func (tree *Tree[I, M, D, T]) StartEditing(id I) {
	tree.textFieldRequests = append(tree.textFieldRequests, textFieldRequest[I]{kind: textFieldRequestStartEditing, id: id})
}

// StopEditing asks for the editing of the text field edited in the window the tree is seen in to
// end, as the next ApplyInput begins, which tells of it by InteractionEditEnd. Focus goes back as it
// does when the player ends it.
func (tree *Tree[I, M, D, T]) StopEditing() {
	tree.textFieldRequests = append(tree.textFieldRequests, textFieldRequest[I]{kind: textFieldRequestStopEditing})
}

// SetSelection asks for the text field with id, found as StartEditing finds it, to have its text
// selected between from and to, in bytes, with the caret at to, which may come before from, as
// Interface.Selection answers them, or is there with nothing selected where they are equal. The player sees it once the tree is laid out. A
// field not edited keeps it for InsertText and DeleteBackward. A place past the text's end stands
// for that until the text reaches it, and one inside a character for its start. One below zero
// panics.
func (tree *Tree[I, M, D, T]) SetSelection(id I, from, to int) {
	if from < 0 || to < 0 {
		panic(fmt.Sprintf("ui: SetSelection was given %d and %d, and a text has no place below zero", from, to))
	}
	tree.textFieldRequests = append(tree.textFieldRequests, textFieldRequest[I]{
		kind: textFieldRequestSetSelection, id: id, selection: textSelection{caret: to, otherEnd: from},
	})
}

// InsertText asks for text to be inserted into the text field with id, found as StartEditing finds
// it, at its caret, in place of what is selected, as if it were typed: control characters, line
// breaks but for newlines in a field that is Multiline, and what Element.AllowRunes and
// Element.MaxLength do not allow, are left out. The next
// ApplyInput does it, and tells of it by InteractionEdit. A field not edited has its caret where the
// last editing or SetSelection left it, and one that neither ever was at the end of its text. One
// that is disabled, or can have no focus, takes none.
func (tree *Tree[I, M, D, T]) InsertText(id I, text string) {
	tree.textFieldRequests = append(tree.textFieldRequests, textFieldRequest[I]{kind: textFieldRequestEdit, id: id, text: text})
}

// DeleteBackward asks for the character before the caret of the text field with id to be removed,
// or what is selected in it, when and where InsertText would insert.
func (tree *Tree[I, M, D, T]) DeleteBackward(id I) {
	tree.textFieldRequests = append(tree.textFieldRequests, textFieldRequest[I]{
		kind: textFieldRequestEdit, id: id, action: EditingActionDeleteBackward,
	})
}

// AppendReports appends to reports the mistakes the last LayOut came across and carried past,
// each once, and answers it: ErrScrollAreaWithoutID and ErrFocusKeeperWithoutID are those there
// are.
func (tree *Tree[I, M, D, T]) AppendReports(reports []error) []error {
	if tree.hasScrollAreaWithoutID {
		reports = append(reports, ErrScrollAreaWithoutID)
	}
	if tree.hasFocusKeeperWithoutID {
		reports = append(reports, ErrFocusKeeperWithoutID)
	}
	return reports
}

// clearDrawn empties the account of the elements a LayOut reached, and of its mistakes.
func (tree *Tree[I, M, D, T]) clearDrawn() {
	tree.hasScrollAreaWithoutID = false
	tree.drawnElements = tree.drawnElements[:0]
	tree.selectionBoxes = tree.selectionBoxes[:0]
	clear(tree.elementsByID)
	tree.focusKeepers = tree.focusKeepers[:0]
	tree.hasFocusKeeperWithoutID = false
}

// clearTextFieldRequests lets go of what was asked of text fields.
func (tree *Tree[I, M, D, T]) clearTextFieldRequests() {
	clear(tree.textFieldRequests)
	tree.textFieldRequests = tree.textFieldRequests[:0]
}

// addDrawn adds declared to the elements LayOut reached, after those it reached
// before.
func (tree *Tree[I, M, D, T]) addDrawn(declared *declaredElement[I, M, D, T]) {
	declared.orderInTree = int32(len(tree.drawnElements))
	tree.drawnElements = append(tree.drawnElements, declared)
	id, hasID := declared.id.Get()
	if !hasID {
		tree.hasFocusKeeperWithoutID = tree.hasFocusKeeperWithoutID || declared.keepsFocusInside
		return
	}
	if declared.keepsFocusInside {
		tree.focusKeepers = append(tree.focusKeepers, declared)
	}
	declared.nextSharingID = nil
	if first, ok := tree.elementsByID[id]; ok {
		declared.nextSharingID = first.nextSharingID
		first.nextSharingID = declared
		return
	}
	if tree.elementsByID == nil {
		tree.elementsByID = make(map[I]*declaredElement[I, M, D, T])
	}
	tree.elementsByID[id] = declared
}

// findScrollArea answers the first element with id the last LayOut reached that scrolls, nil
// where there is none.
func (tree *Tree[I, M, D, T]) findScrollArea(id I) *declaredElement[I, M, D, T] {
	var first *declaredElement[I, M, D, T]
	for found := tree.elementsByID[id]; found != nil; found = found.nextSharingID {
		if found.isScrollArea() && (first == nil || found.orderInTree < first.orderInTree) {
			first = found
		}
	}
	return first
}

// compareDrawOrders answers which of two elements is drawn first: the one on the lower
// layer, or of one layer the one earlier in the tree.
func compareDrawOrders[I comparable, M, D, T any](earlier, later *declaredElement[I, M, D, T]) int {
	if earlier.layer != later.layer {
		return cmp.Compare(earlier.layer, later.layer)
	}
	return cmp.Compare(earlier.orderInTree, later.orderInTree)
}

// findElement answers part of the first element with id the last LayOut reached, the first that has
// it where that is none of PartNone, nil where there is none.
func (tree *Tree[I, M, D, T]) findElement(id I, part Part) *declaredElement[I, M, D, T] {
	if part == PartNone {
		return tree.elementsByID[id]
	}
	var first *declaredElement[I, M, D, T]
	for found := tree.elementsByID[id]; found != nil; found = found.nextSharingID {
		target := found.findPart(part)
		if target != nil && (first == nil || target.orderInTree < first.orderInTree) {
			first = target
		}
	}
	return first
}

// addInteractionStates puts part of every element with id in states, beside those it is in and as
// far as a disabled one takes them, and settles anew what is inside it.
func (tree *Tree[I, M, D, T]) addInteractionStates(id I, part Part, states VisualStateFlags) {
	for found := tree.elementsByID[id]; found != nil; found = found.nextSharingID {
		if target := found.findPart(part); target != nil {
			target.interactionStates |= states
			target.settleVisualStatesAnew()
		}
	}
}

// findSafeArea answers the part of screen, in units, the roots but CoverScreen ones are
// laid out inside, in pixels from its top left: what of the safe area lies on the screen
// LayOut cut to whole pixels, its sides rounded inward, and the whole of it with none set.
func (tree *Tree[I, M, D, T]) findSafeArea(screen m.Rect) m.Rect {
	size := tree.screenSize
	area, ok := tree.nextSafeArea.Get()
	if !ok {
		return m.Rect{Width: size[axisX], Height: size[axisY]}
	}
	scale := tree.scale
	start := [2]float32{area.X - screen.X, area.Y - screen.Y}
	end := [2]float32{start[axisX] + area.Width, start[axisY] + area.Height}
	for _, axis := range [2]axis{axisX, axisY} {
		start[axis] = m.Clamp(scale.roundUp(start[axis]*scale.pixelsPerUnit), 0, size[axis])
		end[axis] = m.Clamp(scale.roundDown(end[axis]*scale.pixelsPerUnit), start[axis], size[axis])
	}
	return m.Rect{X: start[axisX], Y: start[axisY], Width: end[axisX] - start[axisX], Height: end[axisY] - start[axisY]}
}

// findRootRoom answers what root is laid out in, in pixels from the screen's top left:
// the whole screen where it covers it, and otherwise the safe area.
func (tree *Tree[I, M, D, T]) findRootRoom(root *declaredElement[I, M, D, T]) m.Rect {
	if root.coversScreen {
		return m.Rect{Width: tree.screenSize[axisX], Height: tree.screenSize[axisY]}
	}
	return tree.safeArea
}

// scaleToUnits answers a rectangle of layout's, in pixels from the screen's
// top left, in the screen's units, by the scale in force.
func (tree *Tree[I, M, D, T]) scaleToUnits(rect m.Rect) m.Rect {
	pixelsPerUnit := tree.scale.pixelsPerUnit
	return m.Rect{
		X:      tree.screenOrigin[axisX] + rect.X/pixelsPerUnit,
		Y:      tree.screenOrigin[axisY] + rect.Y/pixelsPerUnit,
		Width:  rect.Width / pixelsPerUnit,
		Height: rect.Height / pixelsPerUnit,
	}
}

// declare takes the next element, adding a chunk when those there are, are
// full. It panics once the declaration has ended.
func (tree *Tree[I, M, D, T]) declare(childLayout Layout) Element[I, M, D, T] {
	if tree.declarationEnded {
		panic("ui: an element was declared in a tree whose declaration has ended: Reset it first")
	}
	chunkIndex := tree.declaredCount / elementChunkLength
	if chunkIndex == len(tree.elementChunks) {
		tree.elementChunks = append(tree.elementChunks, new([elementChunkLength]declaredElement[I, M, D, T]))
	}
	declared := &tree.elementChunks[chunkIndex][tree.declaredCount%elementChunkLength]
	tree.declaredCount++
	// The rest of it is zero, as it was made or as Reset cleared it.
	declared.tree = tree
	declared.layout = childLayout
	declared.shrinkWeight = [2]float32{1, 1}
	return Element[I, M, D, T]{declared: declared, declarationNumber: tree.declarationNumber}
}

// attach marks the element reference names as a child of parent, or as a root
// where that is nil, and answers it, declaring an empty one for the zero Element.
func (tree *Tree[I, M, D, T]) attach(
	reference Element[I, M, D, T], parent *declaredElement[I, M, D, T],
) *declaredElement[I, M, D, T] {
	if reference.declared == nil {
		reference = tree.NewElement()
	}
	declared := tree.requireOwn(reference)
	if declared.attached {
		panic("ui: an element was given a second parent: it is a child or a root already")
	}
	if parent != nil && declared.holds(parent) {
		panic("ui: an element was put inside itself")
	}
	declared.attached = true
	return declared
}

// requireOwn answers the element reference names, panicking for one of another
// tree, as requireCurrent does for the zero Element and a stale one.
func (tree *Tree[I, M, D, T]) requireOwn(reference Element[I, M, D, T]) *declaredElement[I, M, D, T] {
	declared := reference.requireCurrent()
	if declared.tree != tree {
		panic("ui: an Element of another tree was given to this one")
	}
	return declared
}

// storeVisual keeps visual with params until the next Reset.
func (tree *Tree[I, M, D, T]) storeVisual[P any](
	visual Visual[M, D, T, P], params P,
) elementVisual[M, D, T] {
	bound := tree.findVisualStore[P]().boundVisuals.take()
	bound.visual = visual
	bound.params = params
	return bound
}

// storeStateParams keeps params until the next Reset for visual, an element's or a text field's
// text's, nil where it shows none, to draw with in states. It panics for no visual, for no states
// and for params of another type than the visual's.
func (tree *Tree[I, M, D, T]) storeStateParams[P any](
	visual elementVisual[M, D, T], states VisualStateFlags, params P,
) {
	if visual == nil {
		panic("ui: params for a visual state were given to an element that shows no visual: set its visual first")
	}
	bound, ok := visual.(stateParamsTaker[P])
	if !ok {
		panic(fmt.Sprintf("ui: params for a visual state are of type %v, which the element's visual does not take", reflect.TypeFor[P]()))
	}
	bound.addStateParams(states, tree.findVisualStore[P]().stateParams.take(), params)
}

// storeText keeps visual, a text field's, with params until the next Reset.
func (tree *Tree[I, M, D, T]) storeText[P any](
	visual TextFieldVisual[M, D, T, P], params P,
) fieldText[M, D, T] {
	bound := tree.findVisualStore[P]().boundTexts.take()
	bound.visual = visual
	bound.fieldVisual = visual
	bound.params = params
	return bound
}

// findTextMask answers how the text of field shows masked by mask, adding it where there is none
// yet, and has it kept past the end of the LayOut that runs, or that comes next.
func (tree *Tree[I, M, D, T]) findTextMask(field fieldText[M, D, T], mask rune) *textMask {
	text := field.findText()
	index := slices.IndexFunc(tree.textMasks, func(found *textMask) bool { return found.mask == mask && found.text == text })
	if index < 0 {
		index = len(tree.textMasks)
		tree.textMasks = append(tree.textMasks, newTextMask(text, mask, field.appendCharacterStarts(tree.measurer, text, nil)))
	}
	found := tree.textMasks[index]
	found.isUsed = true
	return found
}

// findVisualStore answers the store of the visuals with params of one type, adding it
// where there is none yet.
func (tree *Tree[I, M, D, T]) findVisualStore[P any]() *visualStore[M, D, T, P] {
	for _, existing := range tree.visualStores {
		if store, ok := existing.(*visualStore[M, D, T, P]); ok {
			return store
		}
	}
	store := &visualStore[M, D, T, P]{}
	tree.visualStores = append(tree.visualStores, store)
	return store
}

// clearableStore is a *visualStore of params of any type.
type clearableStore interface {
	clear()
}

// visualStore holds the visuals bound to params of one type, with the params of that
// type they draw with in some states.
type visualStore[M, D, T, P any] struct {
	boundVisuals chunkedStore[boundVisual[M, D, T, P]]
	boundTexts   chunkedStore[boundText[M, D, T, P]]
	stateParams  chunkedStore[stateParams[P]]
}

// clear lets go of the visuals and params it holds, whose places are free again.
func (store *visualStore[M, D, T, P]) clear() {
	store.boundVisuals.clear()
	store.boundTexts.clear()
	store.stateParams.clear()
}

// scrollRequest is what one call of ScrollTo asked for.
type scrollRequest[I comparable] struct {
	id       I
	position m.Vec2
}
