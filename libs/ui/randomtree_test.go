package ui_test

import (
	"math"
	"math/rand/v2"
	"strings"
	"unicode"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// randomTreeSeed seeds the random trees, each with its number beside it, so that
// the tree of a number is the same in every run.
const randomTreeSeed = 1016

// mostRandomElements is the most elements a random tree declares, and
// randomTreeDepth how deep it nests them.
const (
	mostRandomElements = 80
	randomTreeDepth    = 7
)

// screenAxis indexes what the checks take along each axis of the screen.
type screenAxis int

const (
	alongX screenAxis = iota
	alongY
)

// span is where something starts and ends along an axis, in pixels from the
// screen's top left.
type span struct {
	start, end float64
}

func (span span) length() float64 { return span.end - span.start }

// holds is whether inner lies in span, but for a hair.
func (span span) holds(inner span) bool {
	return inner.start >= span.start-findTolerance(inner.start) && inner.end <= span.end+findTolerance(inner.end)
}

// findTolerance answers how far from a place in pixels float32, and the units it
// is answered in, may leave it.
func findTolerance(pixels float64) float64 { return 0.02 + 4e-7*math.Abs(pixels) }

// randomLength is a length a random element was given, in units, and the share
// that replaces it once the length it is of is known.
type randomLength struct {
	exact float32
	share m.Maybe[float32]
}

// resolve answers the length in pixels, a share being of containingLength.
func (length randomLength) resolve(containingLength float64, pixelsPerUnit float32) float64 {
	if share, ok := length.share.Get(); ok {
		return float64(share * float32(containingLength))
	}
	return float64(length.exact * pixelsPerUnit)
}

// randomElement is what a random element was declared as, as far as the checks
// go by it. Its ID is its index among the tree's.
type randomElement struct {
	// declared is the element itself, the zero Element where isZero.
	declared element
	// children are the indexes of those inside it.
	children []int
	// isContainer is whether it was declared to hold children, and layout how it
	// lays them out.
	isContainer bool
	layout      ui.Layout
	// isZero is whether it was given as the zero Element, which no ID finds.
	isZero        bool
	ignoresLayout bool
	// isFloating is whether it hangs on what it is inside, and addedStates and
	// removedStates what State was given.
	isFloating    bool
	addedStates   ui.VisualStateFlags
	removedStates ui.VisualStateFlags
	// ignoresHitTest is whether it lets the pointer through.
	ignoresHitTest bool
	// cursor is the pointer's shape over it, where it was given one.
	cursor m.Maybe[ui.CursorShape]
	wraps  bool
	// mayNotShrink is whether a visual, a minimum or its weight may keep it, along
	// each axis, from shrinking to its padding.
	mayNotShrink [2]bool
	// mayHaveRowBaseline is whether it may have a baseline, and its height, being
	// neither a share nor stretched, does not keep it off its row's.
	mayHaveRowBaseline bool
	// padding is indexed by axis, then by the start or the end of it.
	padding            [2][2]randomLength
	gap                [2]randomLength
	alignmentY         m.Maybe[ui.Alignment]
	childrenAlignmentY ui.Alignment
	// scrolls is whether it scrolls along each axis.
	scrolls       [2]bool
	staysOnScreen bool
}

// landing is what LayOut found of one element.
type landing struct {
	rect      m.Rect
	isLaidOut bool
	layer     int32
	clip      m.Rect
	isCut     bool
	drawOrder int
	// boxes is where rect lies along each axis.
	boxes [2]span
}

// randomTree is a tree declared at random, with what it was declared as and the
// screen it is for.
type randomTree struct {
	tree     *tree
	random   *rand.Rand
	elements []randomElement
	// remainingElementCount is how many elements may still be declared.
	remainingElementCount int
	// isLoose is whether nothing set keeps an element from holding its children.
	// isNarrow is whether the screen does along X, and isShort whether it squeezes
	// them along Y, where everything then shrinks to its minimum.
	isLoose  bool
	isNarrow bool
	isShort  bool
	number   uint64
	// ratioPicture is the index of the root declareRatioPicture declares, and
	// pictureRatio and mostPictureHeight, which is in pixels, what it is declared
	// with.
	ratioPicture      int
	pictureRatio      float64
	mostPictureHeight float64
	// squeezedLines is the index of the wrapping horizontal declareSqueezedLines
	// declares.
	squeezedLines int
	// lengthScale is what every length in units is taken times.
	lengthScale   float32
	screen        m.Rect
	pixelsPerUnit float32
	floatingPoint bool
	// positions are the scroll positions it is laid out by.
	positions ui.ScrollPositions[gameID]
}

// newRandomTree declares the random tree of a number. A loose one sets nothing
// that could leave an element too small for what it holds, and its screen holds
// all of it, but for its width where isNarrow and its height where isShort.
func newRandomTree(number uint64, isLoose bool) *randomTree {
	random := &randomTree{
		tree:        newTree(),
		random:      rand.New(rand.NewPCG(randomTreeSeed, number)),
		isLoose:     isLoose,
		isNarrow:    isLoose && number%3 == 0,
		isShort:     isLoose && number%3 == 1,
		number:      number,
		lengthScale: 1,
		screen:      m.Rect{X: 12.5, Y: -30, Width: 20000, Height: 20000},
	}
	if !isLoose {
		// Sums over lines of large lengths are where float32 loses the most.
		if random.drawChance(4) {
			random.lengthScale = 20
		}
		random.screen.Width = random.makeLength(1000)
		random.screen.Height = random.makeLength(1000)
	}
	if random.isNarrow {
		random.screen.Width = random.makeLength(400)
	}
	if random.isShort {
		random.screen.Height = random.makeLength(400)
	}
	scales := [...]float32{1, 1, 1.5, 1.25, 1.75, 2, 1.1, 0.7, 3}
	random.pixelsPerUnit = scales[random.random.IntN(len(scales))]
	random.floatingPoint = random.drawChance(5)
	random.tree.SetPixelsPerUnit(random.pixelsPerUnit)
	random.tree.SetFloatingPointPosition(random.floatingPoint)

	random.remainingElementCount = 1 + random.random.IntN(mostRandomElements)
	for random.remainingElementCount > 0 {
		root := random.declareElement(0)
		random.tree.Add(int32(random.random.IntN(3)), root)
	}
	if !isLoose {
		random.declareRatioPicture()
		random.declareSqueezedLines()
		random.declareNestedColumns()
	}
	random.tree.SetScrollPositions(&random.positions)
	return random
}

// layOut lays the tree out on its screen, its scroll areas where they were asked to be.
func (random *randomTree) layOut() { random.tree.LayOut(random.screen, measurer{}) }

// findExactScroll answers how far the element at index has scrolled along an axis, and how far it
// can, in pixels, whole ones or not: not at all where it does not scroll there.
func (random *randomTree) findExactScroll(index int, axis screenAxis) (moved, furthest float64) {
	position, furthestPosition, _ := random.tree.ScrollPosition(gameID(index))
	moved = float64(position.X * random.pixelsPerUnit)
	furthest = float64(furthestPosition.X * random.pixelsPerUnit)
	if axis == alongY {
		moved = float64(position.Y * random.pixelsPerUnit)
		furthest = float64(furthestPosition.Y * random.pixelsPerUnit)
	}
	return moved, furthest
}

// findScroll answers how far the content of the element at index is moved along an axis, and
// how far it can be, in pixels: not at all where it does not scroll there.
func (random *randomTree) findScroll(index int, axis screenAxis) (moved, furthest float64) {
	moved, furthest = random.findExactScroll(index, axis)
	if !random.floatingPoint {
		moved = math.Round(moved)
		furthest = math.Round(furthest)
	}
	return moved, furthest
}

// findScrolledSpan answers where the content the element at index shows lies along an axis,
// its content box there lying at content: content itself where it does not scroll there,
// and all it scrolls, where that has been moved to, where it does.
func (random *randomTree) findScrolledSpan(index int, content span, axis screenAxis) span {
	moved, furthest := random.findScroll(index, axis)
	return span{start: content.start - moved, end: content.end + furthest - moved}
}

// layOutOtherwise lays the tree out with every element's layout changed to a
// random one, and then changes them back.
func (random *randomTree) layOutOtherwise() {
	for _, changed := range random.elements {
		if !changed.isZero {
			changed.declared.Layout(random.makeLayout())
		}
	}
	random.layOut()
	for _, changed := range random.elements {
		if !changed.isZero {
			changed.declared.Layout(changed.layout)
		}
	}
}

// findLandings answers what the last LayOut found of every element.
func (random *randomTree) findLandings() []landing {
	landings := make([]landing, len(random.elements))
	for index := range landings {
		id := gameID(index)
		found := &landings[index]
		found.rect, found.isLaidOut = random.tree.Rect(id)
		found.layer, _ = random.tree.Layer(id)
		found.clip, found.isCut = random.tree.Clip(id)
		found.drawOrder, _ = random.tree.DrawOrder(id)
		for _, axis := range [...]screenAxis{alongX, alongY} {
			found.boxes[axis] = random.scaleToPixels(found.rect, axis)
		}
	}
	return landings
}

// findParents answers the index of the element each is inside, by its own.
func (random *randomTree) findParents() map[int]int {
	parents := make(map[int]int)
	for index, declared := range random.elements {
		for _, child := range declared.children {
			parents[child] = index
		}
	}
	return parents
}

// scaleToPixels answers where rect lies along an axis, as layout held it: on
// whole pixels, where the tree is on them, but for what float32 lost.
func (random *randomTree) scaleToPixels(rect m.Rect, axis screenAxis) span {
	units := extentFromRectX(rect.Translate(m.Vec2{X: -random.screen.X}))
	if axis == alongY {
		units = extentFromRectY(rect.Translate(m.Vec2{Y: -random.screen.Y}))
	}
	pixels := span{start: float64(units.position) * float64(random.pixelsPerUnit)}
	pixels.end = pixels.start + float64(units.length)*float64(random.pixelsPerUnit)
	if !random.floatingPoint {
		pixels.start = math.Round(pixels.start)
		pixels.end = math.Round(pixels.end)
	}
	return pixels
}

// findContentSpan answers where the content box of the element at index lies
// along an axis, where its whole box lies at box.
func (random *randomTree) findContentSpan(index int, box span, axis screenAxis) span {
	padding := random.elements[index].padding[axis]
	start := random.roundUp(padding[0].resolve(box.length(), random.pixelsPerUnit))
	end := random.roundUp(padding[1].resolve(box.length(), random.pixelsPerUnit))
	content := span{start: box.start + max(start, 0), end: box.end - max(end, 0)}
	content.end = max(content.end, content.start)
	return content
}

// canShrink is whether the element at index, of a length along an axis, is surely
// above its minimum there and not kept from shrinking to it.
func (random *randomTree) canShrink(index int, length float64, axis screenAxis) bool {
	declared := random.elements[index]
	if declared.isContainer || declared.mayNotShrink[axis] {
		return false
	}
	// Such an element's minimum is its padding, or less.
	var minimum float64
	for _, padding := range declared.padding[axis] {
		// A share of a length known before layout counts towards the minimum.
		if padding.share.Present() {
			return false
		}
		minimum += max(random.roundUp(float64(padding.exact*random.pixelsPerUnit)), 0)
	}
	return length > minimum+findTolerance(length)
}

// maySitOnBaseline is whether the element at index is a horizontal that aligns
// its child at the index child on a baseline, where the child has one.
func (random *randomTree) maySitOnBaseline(index, child int) bool {
	parent := random.elements[index]
	alignment := random.elements[child].alignmentY.Or(parent.childrenAlignmentY)
	return parent.layout == ui.LayoutHorizontal && alignment == ui.AlignBaseline && random.elements[child].mayHaveRowBaseline
}

// roundUp rounds a length in pixels as layout rounds one its author set.
func (random *randomTree) roundUp(pixels float64) float64 {
	if random.floatingPoint {
		return pixels
	}
	return math.Ceil(pixels - 0.001)
}

// drawChance is true once in oneIn times.
func (random *randomTree) drawChance(oneIn int) bool { return random.random.IntN(oneIn) == 0 }

// makeLength answers a length of up to most units, a whole one half the time.
func (random *randomTree) makeLength(most int) float32 {
	if random.drawChance(2) {
		return float32(random.random.IntN(most+1)) * random.lengthScale
	}
	return random.random.Float32() * float32(most) * random.lengthScale
}

// makeSignedLength is makeLength, below zero once in four times.
func (random *randomTree) makeSignedLength(most int) float32 {
	if random.drawChance(4) {
		return -random.makeLength(most)
	}
	return random.makeLength(most)
}

// makeShare answers a share of up to 1.2, most often parts of a few.
func (random *randomTree) makeShare() float32 {
	if random.drawChance(3) {
		return random.random.Float32() * 1.2
	}
	parts := 1 + random.random.IntN(7)
	return float32(random.random.IntN(parts+1)) / float32(parts)
}

// makeWeight answers a weight to stretch or shrink by.
func (random *randomTree) makeWeight() float32 {
	weights := [...]float32{-1, 0, 1, 1, 2, 0.3}
	return weights[random.random.IntN(len(weights))]
}

// makeAlignment answers any alignment.
func (random *randomTree) makeAlignment() ui.Alignment {
	return ui.Alignment(random.random.IntN(int(ui.AlignBaseline) + 1))
}

// makeLayout answers any layout.
func (random *randomTree) makeLayout() ui.Layout {
	return ui.Layout(random.random.IntN(int(ui.LayoutGrid) + 1))
}

// makeText answers a text of words of one to seven letters.
func (random *randomTree) makeText() string {
	words := make([]string, 1+random.random.IntN(8))
	for index := range words {
		words[index] = strings.Repeat("x", 1+random.random.IntN(7))
	}
	return strings.Join(words, " ")
}

// declareElement declares the next element, depth elements deep, with what is
// inside it.
func (random *randomTree) declareElement(depth int) element {
	random.remainingElementCount--
	index := len(random.elements)
	random.elements = append(random.elements, randomElement{})
	if random.drawChance(40) {
		random.elements[index].isZero = true
		return element{}
	}
	declared := random.declareKind(index, depth).ID(gameID(index))
	random.elements[index].declared = declared
	random.setSpacing(declared, index)
	random.setAlignments(declared, index)
	random.setWeights(declared, index)
	random.setMaterials(declared)
	random.setStates(declared, index)
	random.setScrolling(declared, index)
	if random.drawChance(6) {
		random.elements[index].ignoresHitTest = true
		declared.IgnoreHitTest()
	}
	if random.drawChance(6) {
		declared.Draggable()
	}
	if random.drawChance(4) {
		declared.DragScroll()
	}
	if random.drawChance(4) {
		shape := ui.CursorShape(random.random.IntN(int(ui.CursorShapeWait) + 1))
		random.elements[index].cursor = m.Some(shape)
		declared.Cursor(shape)
	}
	if random.drawChance(2) {
		declared.Focusable()
	}
	if random.drawChance(6) {
		declared.AdjustableX()
	}
	if random.drawChance(6) {
		declared.AdjustableY()
	}
	if random.drawChance(6) {
		declared.KeepFocusInside()
	}
	if random.drawChance(6) {
		declared.FocusFirst()
	}
	if random.drawChance(6) {
		declared.FocusUp(gameID(index - 1)).FocusDown(gameID(index + 1)).
			FocusLeft(gameID(index)).FocusRight(gameID(index + 2))
	}
	if !random.isLoose {
		random.setSizes(declared, index)
		random.setPlacement(declared, index)
	} else if !random.elements[index].isContainer && random.drawChance(4) {
		declared.Width(random.makeLength(100)).Height(random.makeLength(100))
	}

	childCount := 0
	if random.elements[index].isContainer {
		childCount = random.random.IntN(8)
		// A long line now and then.
		if random.drawChance(20) {
			childCount += 40
		}
	}
	for range childCount {
		if random.remainingElementCount <= 0 || depth == randomTreeDepth {
			break
		}
		childIndex := len(random.elements)
		child := random.declareElement(depth + 1)
		random.elements[index].children = append(random.elements[index].children, childIndex)
		if !random.isLoose && !random.elements[childIndex].isZero && random.drawChance(20) {
			ui.WithFloating(declared, child)
			random.elements[childIndex].ignoresLayout = true
			random.elements[childIndex].isFloating = true
			continue
		}
		declared.Children(child)
	}
	return declared
}

// declareKind declares the element at index through a random call of the tree,
// always a container's where it is less than two elements deep.
func (random *randomTree) declareKind(index, depth int) element {
	noted := &random.elements[index]
	tree := random.tree
	kindCount := 16
	if depth < 2 {
		kindCount = 8
	}
	kind := random.random.IntN(kindCount)
	switch kind {
	case 0, 1, 2:
		noted.mayHaveRowBaseline = true
		return random.declareContainer(index, ui.LayoutHorizontal)
	case 3, 4:
		noted.mayHaveRowBaseline = true
		return random.declareContainer(index, ui.LayoutVertical)
	case 5:
		return random.declareContainer(index, ui.LayoutNone)
	case 6, 7:
		return random.declareContainer(index, ui.LayoutGrid)
	case 8:
		return tree.Spacer()
	case 9, 10:
		return tree.NewElement()
	case 15:
		return random.declareField(index)
	default:
		return random.declareVisual(index, kind-11)
	}
}

// declareContainer declares the element at index as one that lays out its children
// as layout, now and then through the constructor of another.
func (random *randomTree) declareContainer(index int, layout ui.Layout) element {
	noted := &random.elements[index]
	noted.isContainer = true
	noted.layout = layout
	if layout == ui.LayoutVertical && random.drawChance(4) {
		noted.childrenAlignmentY = ui.AlignCenter
		return random.setStrips(random.tree.Button(gameID(index)))
	}
	declaredLayout := layout
	if random.drawChance(4) {
		declaredLayout = random.makeLayout()
	}
	return random.setStrips(everyContainer[declaredLayout].declare(random.tree).Layout(layout))
}

// declareField declares the element at index as a text field, some with a visual of their own,
// with other params for some states, masked, limited and with a caret and a selection of their own.
func (random *randomTree) declareField(index int) element {
	noted := &random.elements[index]
	noted.mayNotShrink = [2]bool{true, true}
	noted.mayHaveRowBaseline = true
	field := random.tree.TextField(gameID(index), fieldVisual{}, fieldParams{text: random.makeText(), isAtEnd: random.drawChance(3)})
	if random.drawChance(2) {
		field.Visual(pictureVisual{}, pictureParams{width: random.makeLength(40), height: random.makeLength(40)})
	}
	if random.drawChance(3) {
		field.TextStateParams(random.makeStates(), fieldParams{size: random.makeLength(20)})
	}
	if index%3 == 0 {
		field.Mask('*').MaxLength(index).AllowRunes(unicode.IsLetter)
	}
	if random.drawChance(3) {
		field.Caret(pictureVisual{}, pictureParams{})
	}
	if random.drawChance(3) {
		field.CaretWidth(random.makeLength(5))
	}
	if random.drawChance(3) {
		field.Selection(pictureVisual{}, pictureParams{})
	}
	if random.drawChance(3) {
		noted.scrolls[alongY] = true
		noted.mayNotShrink[alongY] = false
		field.Multiline().SubmitOnEnter()
	}
	noted.cursor = m.Some(ui.CursorShapeText)
	return field
}

// declareVisual declares the element at index, showing a visual of one of four
// kinds, some with other params for some states.
func (random *randomTree) declareVisual(index, kind int) element {
	noted := &random.elements[index]
	tree := random.tree
	switch kind {
	case 0:
		noted.mayNotShrink = [2]bool{true, true}
		noted.mayHaveRowBaseline = true
		text := tree.Visual(textVisual{}, textParams{text: random.makeText(), wraps: !random.drawChance(4)})
		if random.drawChance(3) {
			text.StateParams(random.makeStates(), textParams{text: random.makeText(), wraps: random.drawChance(2)})
		}
		return text
	case 1:
		picture := tree.Visual(pictureVisual{}, pictureParams{width: random.makeLength(80), height: random.makeLength(80)})
		for random.drawChance(2) {
			picture.StateParams(random.makeStates(), pictureParams{width: random.makeLength(80), height: random.makeLength(80)})
		}
		// Stretched across a large screen, a picture outgrows it along the other
		// axis.
		if !random.isLoose && random.drawChance(2) {
			picture.PreserveAspectRatio()
		}
		return picture
	case 2:
		noted.mayNotShrink = [2]bool{true, true}
		minimum := m.Vec2{X: random.makeLength(20), Y: random.makeLength(20)}
		size := m.Vec2{X: minimum.X + random.makeLength(40), Y: minimum.Y + random.makeLength(40)}
		return tree.Visual(nineSliceVisual{}, nineSliceParams{size: size, minimum: minimum})
	default:
		noted.mayHaveRowBaseline = true
		glyph := glyphParams{width: random.makeLength(20), height: random.makeLength(30), ascent: random.makeSignedLength(30)}
		return tree.Visual(glyphVisual{}, glyph)
	}
}

// makeStates answers one state or a few, the game's own among them.
func (random *randomTree) makeStates() ui.VisualStateFlags {
	states := ui.VisualStateFlags(1) << random.random.IntN(8)
	if random.drawChance(3) {
		states |= random.makeStates()
	}
	return states
}

// setStates changes the states of some of the elements, declared being the one at
// index.
func (random *randomTree) setStates(declared element, index int) {
	if !random.drawChance(4) {
		return
	}
	noted := &random.elements[index]
	noted.addedStates = random.makeStates()
	if random.drawChance(2) {
		noted.removedStates = random.makeStates()
	}
	declared.State(noted.addedStates, noted.removedStates)
}

// setStrips gives a container columns or rows, some of the time, and both, which may
// leave children without a cell, only where the tree is not loose.
func (random *randomTree) setStrips(container element) element {
	setsColumns := random.drawChance(3)
	if setsColumns {
		container.Columns(random.random.IntN(6))
	}
	if random.drawChance(4) && !(setsColumns && random.isLoose) {
		container.Rows(random.random.IntN(6))
	}
	return container
}

// setPadding and setPaddingShare set the padding of a side, indexed by axis, then
// by the start or the end of it.
var (
	setPadding = [2][2]func(element, float32) element{
		{element.PaddingLeft, element.PaddingRight}, {element.PaddingTop, element.PaddingBottom},
	}
	setPaddingShare = [2][2]func(element, float32) element{
		{element.PaddingLeftRel, element.PaddingRightRel}, {element.PaddingTopRel, element.PaddingBottomRel},
	}
)

// setSpacing sets some of the padding and the gaps of declared, the element at
// index, and whether it wraps.
func (random *randomTree) setSpacing(declared element, index int) {
	noted := &random.elements[index]
	setGap := [2]func(element, float32) element{element.GapX, element.GapY}
	setGapShare := [2]func(element, float32) element{element.GapXRel, element.GapYRel}
	for axis := range 2 {
		for side := range 2 {
			padding := &noted.padding[axis][side]
			if random.drawChance(5) {
				padding.exact = random.makeSignedLength(15)
				setPadding[axis][side](declared, padding.exact)
			}
			if !random.isLoose && random.drawChance(25) {
				share := random.makeShare() / 4
				padding.share = m.Some(share)
				setPaddingShare[axis][side](declared, share)
			}
		}
		gap := &noted.gap[axis]
		if random.drawChance(3) {
			gap.exact = random.makeLength(10)
			if !random.isLoose && random.drawChance(8) {
				gap.exact = -gap.exact
			}
			setGap[axis](declared, gap.exact)
		}
		if !random.isLoose && random.drawChance(20) {
			share := random.makeShare() / 8
			gap.share = m.Some(share)
			setGapShare[axis](declared, share)
		}
	}
	if random.drawChance(4) {
		declared.Wrap()
		noted.wraps = true
	}
}

// setAlignments sets some of how declared, the element at index, and its
// children are aligned.
func (random *randomTree) setAlignments(declared element, index int) {
	if random.drawChance(4) {
		declared.AlignX(random.makeAlignment())
	}
	if random.drawChance(4) {
		alignment := random.makeAlignment()
		random.elements[index].alignmentY = m.Some(alignment)
		declared.AlignY(alignment)
	}
	if random.drawChance(3) {
		declared.ChildrenAlignmentX(random.makeAlignment())
	}
	if random.drawChance(3) {
		alignment := random.makeAlignment()
		random.elements[index].childrenAlignmentY = alignment
		declared.ChildrenAlignmentY(alignment)
	}
}

// setWeights sets some of the weights declared, the element at index, stretches
// and shrinks by, and its minimums.
func (random *randomTree) setWeights(declared element, index int) {
	noted := &random.elements[index]
	setStretch := [2]func(element, float32) element{element.StretchX, element.StretchY}
	setShrink := [2]func(element, float32) element{element.ShrinkX, element.ShrinkY}
	setMinimum := [2]func(element, float32) element{element.MinWidth, element.MinHeight}
	for axis := range 2 {
		if random.drawChance(6) {
			weight := random.makeWeight()
			setStretch[axis](declared, weight)
			if axis == int(alongY) && weight > 0 {
				noted.mayHaveRowBaseline = false
			}
		}
		// Squeezed, what does not shrink outgrows what holds it, and what has a
		// minimum of its own can be too small for what it holds.
		isSqueezed := random.isShort && axis == int(alongY)
		mayHaveMinimum := !isSqueezed || !noted.isContainer
		if random.drawChance(8) && !isSqueezed {
			weight := random.makeWeight()
			setShrink[axis](declared, weight)
			noted.mayNotShrink[axis] = noted.mayNotShrink[axis] || weight <= 0
		}
		if random.drawChance(12) && mayHaveMinimum {
			noted.mayNotShrink[axis] = true
			setMinimum[axis](declared, random.makeSignedLength(100))
		}
	}
}

// setScrolling makes some of the elements scroll areas, declared being the one at index, gives some
// scrollbars, and asks for some areas to be somewhere, past either end too.
func (random *randomTree) setScrolling(declared element, index int) {
	noted := &random.elements[index]
	setScroll := [2]func(element) element{element.ScrollX, element.ScrollY}
	setScrollbar := [2]func(scrolled, track, thumb element) element{element.ScrollbarX, element.ScrollbarY}
	for axis := range 2 {
		if random.drawChance(8) {
			noted.scrolls[axis] = true
			setScroll[axis](declared)
		}
		if random.drawChance(10) || noted.scrolls[axis] && random.drawChance(2) {
			setScrollbar[axis](declared, random.declareScrollbarPart(), random.declareScrollbarPart())
		}
	}
	if noted.scrolls != [2]bool{} && !random.drawChance(4) {
		random.tree.ScrollTo(gameID(index), m.Vec2{X: random.makeSignedLength(300), Y: random.makeSignedLength(300)})
	}
}

// declareScrollbarPart declares a scrollbar's track or thumb, with lengths and a padding that are set
// at random, holding a text or nothing.
func (random *randomTree) declareScrollbarPart() element {
	part := random.tree.NewElement()
	setLengths := [...]func(element, float32) element{
		element.Width, element.Height, element.MinWidth, element.MinHeight, element.MaxWidth, element.MaxHeight,
		element.PaddingTop, element.PaddingLeft,
	}
	for _, setLength := range setLengths {
		if random.drawChance(3) {
			setLength(part, random.makeSignedLength(20))
		}
	}
	if random.drawChance(4) {
		part.WidthRel(random.makeShare()).HeightRel(random.makeShare())
	}
	if random.drawChance(3) {
		part.Children(random.tree.Visual(textVisual{}, textParams{text: random.makeText(), wraps: random.drawChance(2)}))
	}
	return part
}

// setSizes sets some of what else sizes declared, the element at index.
func (random *randomTree) setSizes(declared element, index int) {
	setLengths := [...]func(element, float32) element{
		element.Width, element.Height, element.MaxWidth, element.MaxHeight,
	}
	for _, setLength := range setLengths {
		if random.drawChance(5) {
			setLength(declared, random.makeSignedLength(200))
		}
	}
	setShares := [...]func(element, float32) element{
		element.WidthRel, element.MaxWidthRel, element.MaxHeightRel,
	}
	if random.drawChance(14) {
		random.elements[index].mayHaveRowBaseline = false
		declared.HeightRel(random.makeShare())
	}
	for _, setShare := range setShares {
		if random.drawChance(14) {
			setShare(declared, random.makeShare())
		}
	}
	setMinimumShare := [2]func(element, float32) element{element.MinWidthRel, element.MinHeightRel}
	for axis := range 2 {
		if random.drawChance(14) {
			random.elements[index].mayNotShrink[axis] = true
			setMinimumShare[axis](declared, random.makeShare())
		}
	}
	setFlags := [...]func(element) element{
		element.IgnoreVisualSize, element.IgnoreChildrenSize, element.PreserveAspectRatio,
	}
	for _, setFlag := range setFlags {
		if random.drawChance(25) {
			setFlag(declared)
		}
	}
	if random.drawChance(20) {
		declared.AspectRatio(random.random.Float32() * 4)
	}
}

// setMaterials sets the materials of declared, some of the time.
func (random *randomTree) setMaterials(declared element) {
	setMaterials := [...]func(element, material) element{element.Material, element.TextMaterial}
	for _, setMaterial := range setMaterials {
		if random.drawChance(10) {
			setMaterial(declared, material{name: random.makeText()})
		}
	}
}

// setPlacement sets some of the edges and pivots of declared, the element at
// index, and what takes it out of its parent's layout, its clips and its layer.
func (random *randomTree) setPlacement(declared element, index int) {
	setLengths := [...]func(element, float32) element{
		element.Left, element.Right, element.Top, element.Bottom,
		element.PivotLeft, element.PivotRight, element.PivotTop, element.PivotBottom,
	}
	for _, setLength := range setLengths {
		if random.drawChance(12) {
			setLength(declared, random.makeSignedLength(30))
		}
	}
	setShares := [...]func(element, float32) element{
		element.LeftRel, element.RightRel, element.TopRel, element.BottomRel,
		element.PivotLeftRel, element.PivotRightRel, element.PivotTopRel, element.PivotBottomRel,
	}
	for _, setShare := range setShares {
		if random.drawChance(25) {
			setShare(declared, random.makeShare()-0.2)
		}
	}
	if random.drawChance(25) {
		declared.Fill()
	}
	if random.drawChance(20) {
		declared.IgnoreLayout()
		random.elements[index].ignoresLayout = true
	}
	if random.drawChance(25) {
		declared.StayOnScreen()
		random.elements[index].ignoresLayout = true
		random.elements[index].staysOnScreen = true
	}
	if random.drawChance(20) {
		declared.IgnoreClip()
	}
	// The trees are given no safe area, so a root that covers the screen lies where it would.
	if random.drawChance(20) {
		declared.CoverScreen()
	}
	if random.drawChance(15) {
		declared.Layer(int32(random.random.IntN(7) - 3))
	}
}

// declareRatioPicture declares a root that shows a picture, whose ratio gives it
// one length from the other, the other being set, or both within a relative
// maximum, inside padding that is mostly relative.
func (random *randomTree) declareRatioPicture() {
	random.ratioPicture = len(random.elements)
	var noted randomElement
	width := 1 + random.makeLength(80)
	height := 1 + random.makeLength(80)
	random.pictureRatio = float64(width / height)
	picture := declareImage(random.tree, gameID(random.ratioPicture), width, height).ShrinkX(0).ShrinkY(0)
	for axis := range 2 {
		for side := range 2 {
			padding := &noted.padding[axis][side]
			if random.drawChance(3) {
				padding.exact = random.makeSignedLength(15)
				setPadding[axis][side](picture, padding.exact)
			} else {
				share := random.makeShare() / 3
				padding.share = m.Some(share)
				setPaddingShare[axis][side](picture, share)
			}
		}
	}
	random.mostPictureHeight = math.Inf(1)
	switch random.random.IntN(4) {
	case 0:
		picture.Width(random.makeLength(200))
	case 1:
		picture.Height(random.makeLength(200))
	case 2:
		share := random.makeShare()
		// A screen's pixels are cut to whole ones.
		screenHeight := -random.roundUp(-float64(random.screen.Height * random.pixelsPerUnit))
		random.mostPictureHeight = random.roundUp(float64(share * float32(screenHeight)))
		picture.MaxHeightRel(share)
	default:
		picture.MaxWidthRel(random.makeShare())
	}
	noted.declared = picture
	random.elements = append(random.elements, noted)
	random.tree.Add(0, picture)
}

// declareSqueezedLines declares a column of a set height, often too short for what
// is in it: a wrapping horizontal, of a set height that holds its lines with a gap
// that is a share of it, and what can give way to it.
func (random *randomTree) declareSqueezedLines() {
	random.squeezedLines = len(random.elements)
	random.elements = append(random.elements, randomElement{})
	lines := random.tree.Horizontal().ID(gameID(random.squeezedLines)).Wrap().
		Width(random.makeLength(200)).GapYRel(random.makeShare() / 8)
	var boxes []int
	var heightSum float32
	for range 1 + random.random.IntN(6) {
		index := len(random.elements)
		height := random.makeLength(60)
		heightSum += height + 1
		box := declareBox(random.tree, gameID(index), random.makeLength(80), height).ShrinkY(0)
		random.elements = append(random.elements, randomElement{declared: box})
		boxes = append(boxes, index)
		lines.Children(box)
	}
	random.elements[random.squeezedLines] = randomElement{declared: lines, isContainer: true, layout: ui.LayoutHorizontal, wraps: true, children: boxes}
	// The gaps are at most three quarters of it.
	lines.Height(5*heightSum + 20)
	column := len(random.elements)
	rest := declareBox(random.tree, gameID(column+1), 10, random.makeLength(400))
	held := random.tree.Vertical(lines, rest).ID(gameID(column)).Height(random.makeLength(400)).ShrinkY(0)
	random.elements = append(random.elements,
		randomElement{declared: held, isContainer: true, layout: ui.LayoutVertical, children: []int{random.squeezedLines, column + 1}},
		randomElement{declared: rest})
	random.tree.Add(0, held)
}

// declareNestedColumns declares a root of wrapping verticals and of grids that choose
// their shapes, of set heights, one inside another, each beside texts that wrap.
func (random *randomTree) declareNestedColumns() {
	inner := len(random.elements)
	nested := declareBox(random.tree, gameID(inner), random.makeLength(40), random.makeLength(40))
	random.elements = append(random.elements, randomElement{declared: nested})
	for range 1 + random.random.IntN(4) {
		noted := randomElement{isContainer: true, layout: ui.LayoutVertical, wraps: true, children: []int{inner}}
		if random.drawChance(3) {
			noted.layout = ui.LayoutGrid
		}
		nested = everyContainer[noted.layout].declare(random.tree, nested).Wrap().Height(random.makeLength(150))
		for range random.random.IntN(6) {
			index := len(random.elements)
			text := declareWrapped(random.tree, gameID(index), random.makeText())
			random.elements = append(random.elements, randomElement{declared: text, mayNotShrink: [2]bool{true, true}})
			noted.children = append(noted.children, index)
			nested.Children(text)
		}
		inner = len(random.elements)
		noted.declared = nested.ID(gameID(inner))
		random.elements = append(random.elements, noted)
	}
	random.tree.Add(0, nested)
}
