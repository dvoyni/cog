package ui_test

import (
	"fmt"
	"math"
	"reflect"
	"strconv"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// randomTreeCount is how many random trees each test lays out, and
// shortRandomTreeCount how many under -short.
const (
	randomTreeCount      = 2000
	shortRandomTreeCount = 300
)

// forEachRandomTree runs check on every random tree, each a subtest named by its
// number, laid out, with where its elements landed. The subtests run in parallel,
// each tree its own, and forEachRandomTree returns once every one has finished, so
// check keeps what it counts across trees in an atomic.
func forEachRandomTree(
	t *testing.T, isLoose bool, check func(t *testing.T, random *randomTree, landings []landing),
) {
	count := randomTreeCount
	if testing.Short() {
		count = shortRandomTreeCount
	}
	t.Run("trees", func(t *testing.T) {
		for number := range count {
			t.Run(fmt.Sprint(number), func(t *testing.T) {
				t.Parallel()
				random := newRandomTree(uint64(number), isLoose)
				random.layOut()
				check(t, random, random.findLandings())
			})
		}
	})
}

func TestARandomTreeLaidOutTwiceLandsTheSame(t *testing.T) {
	forEachRandomTree(t, false, func(t *testing.T, random *randomTree, landings []landing) {
		drawn := draw(random.tree)
		random.layOut()
		expectLandings(t, "laid out again", random.findLandings(), landings)
		if !reflect.DeepEqual(draw(random.tree), drawn) {
			t.Error("laid out again, the tree is drawn otherwise")
		}

		// Nothing is left of another screen, wherever it made the tree land.
		same := newRandomTree(random.number, false)
		same.tree.SetPixelsPerUnit(random.pixelsPerUnit + 0.5)
		same.tree.SetFloatingPointPosition(!random.floatingPoint)
		same.tree.LayOut(m.Rect{Width: 321.5, Height: 123.5}, measurer{})
		same.tree.SetPixelsPerUnit(random.pixelsPerUnit)
		same.tree.SetFloatingPointPosition(random.floatingPoint)
		same.layOut()
		expectLandings(t, "laid out on another screen first", same.findLandings(), landings)

		// Nor of other layouts.
		random.layOutOtherwise()
		random.layOut()
		expectLandings(t, "laid out otherwise first", random.findLandings(), landings)
	})
}

// expectLandings fails t unless every element landed, as situation says, as it
// did in want.
func expectLandings(t *testing.T, situation string, got, want []landing) {
	t.Helper()
	for index := range want {
		if got[index] != want[index] {
			t.Errorf("%s, element %d landed as %+v, and before as %+v", situation, index, got[index], want[index])
		}
	}
}

func TestNoStateMovesOrResizesAnElementOfARandomTree(t *testing.T) {
	forEachRandomTree(t, false, func(t *testing.T, random *randomTree, landings []landing) {
		for _, changed := range random.elements {
			if !changed.isZero {
				changed.declared.State(allStates, 0)
			}
		}
		random.layOut()
		expectLandings(t, "in every state", random.findLandings(), landings)
	})
}

func TestAnElementOfARandomTreeIsInItsParentsStatesAsItChangesThem(t *testing.T) {
	forEachRandomTree(t, false, func(t *testing.T, random *randomTree, _ []landing) {
		parents := random.findParents()
		for index, declared := range random.elements {
			if !declared.isZero {
				// Its picture tells which it is.
				declared.declared.Visual(pictureVisual{}, pictureParams{name: fmt.Sprint(index), width: 1, height: 1})
			}
		}
		var findStates func(index int) ui.VisualStateFlags
		findStates = func(index int) ui.VisualStateFlags {
			declared := random.elements[index]
			var inherited ui.VisualStateFlags
			if parent, ok := parents[index]; ok && !declared.isFloating {
				inherited = findStates(parent)
			}
			return inherited&^declared.removedStates | declared.addedStates
		}

		random.layOut()

		for _, note := range draw(random.tree) {
			picture, isPicture := note.params.(pictureParams)
			if !isPicture {
				// A text field's text, over its picture.
				continue
			}
			index, _ := strconv.Atoi(picture.name)
			if want := findStates(index); note.element.VisualStates != want {
				t.Errorf("element %d is in states %b, want %b", index, note.element.VisualStates, want)
			}
		}
	})
}

func TestNoSizeInARandomTreeIsNegativeOrNotANumber(t *testing.T) {
	forEachRandomTree(t, false, func(t *testing.T, _ *randomTree, landings []landing) {
		for index, found := range landings {
			for _, rect := range [...]m.Rect{found.rect, found.clip} {
				isSized := rect.Width >= 0 && rect.Width <= math.MaxFloat32 && rect.Height >= 0 && rect.Height <= math.MaxFloat32
				isPlaced := math.Abs(float64(rect.X)) <= math.MaxFloat32 && math.Abs(float64(rect.Y)) <= math.MaxFloat32
				if !isSized || !isPlaced {
					t.Errorf("element %d landed as %+v", index, found)
				}
			}
		}
	})
}

func TestARandomTreeLiesOnWholePixels(t *testing.T) {
	forEachRandomTree(t, false, func(t *testing.T, random *randomTree, landings []landing) {
		if random.floatingPoint {
			return
		}
		for index, found := range landings {
			for _, length := range [...]float32{
				found.rect.X - random.screen.X, found.rect.Y - random.screen.Y, found.rect.Width, found.rect.Height,
			} {
				pixels := float64(length) * float64(random.pixelsPerUnit)
				if found.isLaidOut && math.Abs(pixels-math.Round(pixels)) > findTolerance(pixels) {
					t.Errorf("element %d lies at %+v, which has %v pixels in it", index, found.rect, pixels)
				}
			}
		}
	})
}

func TestChildrenOfAFittingLineOfARandomTreeLieInsideIt(t *testing.T) {
	forEachRandomTree(t, false, func(t *testing.T, random *randomTree, landings []landing) {
		for index, declared := range random.elements {
			switch {
			case !landings[index].isLaidOut:
			case declared.layout == ui.LayoutHorizontal:
				checkLines(t, random, landings, index, alongX)
			case declared.layout == ui.LayoutVertical:
				checkLines(t, random, landings, index, alongY)
			}
		}
	})
}

// checkLines fails t unless the children in the layout of the element at index,
// which lie along mainAxis in one line or more, are as checkLine has each line
// of them. Across, a child no longer than the content box, or that could shrink
// to it, lies inside it, unless it lies in one of several lines. A baseline may put
// what cannot shrink lower than it has room for, but never above the box.
//
// The zero Element's size is not known, and a gap below zero lays a child over
// the one before, so along the main axis an element with either is passed over.
func checkLines(t *testing.T, random *randomTree, landings []landing, index int, mainAxis screenAxis) {
	t.Helper()
	declared := random.elements[index]
	crossAxis := alongY - mainAxis
	content := random.findContentSpan(index, landings[index].boxes[mainAxis], mainAxis)
	contentAcross := random.findContentSpan(index, landings[index].boxes[crossAxis], crossAxis)
	gap := random.roundUp(declared.gap[mainAxis].resolve(content.length(), random.pixelsPerUnit))
	content = random.findScrolledSpan(index, content, mainAxis)
	contentAcross = random.findScrolledSpan(index, contentAcross, crossAxis)
	isKnown := gap >= 0
	// line is the children of the last line so far, which ends at lineEnd.
	var line []int
	var lineEnd float64
	for _, child := range declared.children {
		if random.elements[child].isZero {
			isKnown = false
			continue
		}
		if random.elements[child].ignoresLayout {
			continue
		}
		box := landings[child].boxes[mainAxis]
		boxAcross := landings[child].boxes[crossAxis]
		fitsAcross := random.canShrink(child, boxAcross.length(), crossAxis) ||
			!random.maySitOnBaseline(index, child) && boxAcross.length() <= contentAcross.length()
		if fitsAcross && !contentAcross.holds(boxAcross) && !declared.wraps {
			t.Errorf("child %d lies at %v across line %d, want inside %v", child, boxAcross, index, contentAcross)
		}
		if boxAcross.start < contentAcross.start-findTolerance(boxAcross.start) && !declared.wraps {
			t.Errorf("child %d lies at %v across line %d, want no higher or further left than %v",
				child, boxAcross, index, contentAcross)
		}
		if declared.wraps && len(line) > 0 && box.start < lineEnd+gap-findTolerance(lineEnd) {
			if isKnown {
				checkLine(t, random, landings, line, content, gap, mainAxis)
			}
			line = line[:0]
		}
		line = append(line, child)
		lineEnd = box.end
	}
	if isKnown {
		checkLine(t, random, landings, line, content, gap, mainAxis)
	}
}

// checkLine fails t unless the children of line lie in content one after another,
// with gap or more between them, where that holds them all, or where one of them
// could shrink for it to.
func checkLine(
	t *testing.T, random *randomTree, landings []landing, line []int, content span, gap float64, mainAxis screenAxis,
) {
	t.Helper()
	length := gap * float64(max(len(line)-1, 0))
	canShrink := false
	for _, child := range line {
		childLength := landings[child].boxes[mainAxis].length()
		length += childLength
		canShrink = canShrink || random.canShrink(child, childLength, mainAxis)
	}
	if !content.holds(span{start: content.start, end: content.start + length}) {
		if canShrink {
			t.Errorf("children %v are %v long together in %v, though one could shrink", line, length, content)
		}
		return
	}
	place := content.start
	for _, child := range line {
		box := landings[child].boxes[mainAxis]
		if room := (span{start: place, end: content.end}); !room.holds(box) {
			t.Errorf("child %d of line %v lies at %v, want inside %v", child, line, box, room)
		}
		place = box.end + gap
	}
}

// A picture keeps its ratio in its content box, whichever length the ratio gave,
// whatever share of it its padding is, and within a relative maximum height.
func TestAPictureOfARandomTreeKeepsItsRatioInsideItsPadding(t *testing.T) {
	forEachRandomTree(t, false, func(t *testing.T, random *randomTree, landings []landing) {
		boxes := landings[random.ratioPicture].boxes
		width := random.findContentSpan(random.ratioPicture, boxes[alongX], alongX).length()
		height := random.findContentSpan(random.ratioPicture, boxes[alongY], alongY).length()
		tolerance := findTolerance(max(boxes[alongX].length(), boxes[alongY].length()))
		if boxes[alongY].length() > random.mostPictureHeight+tolerance {
			t.Errorf("the picture lies at %v, want it no taller than %v", boxes, random.mostPictureHeight)
		}
		// Either length is the other's, which rounds a pixel up.
		if !random.floatingPoint {
			tolerance++
		}
		widthError := math.Abs(width - height*random.pictureRatio)
		heightError := math.Abs(height - width/random.pictureRatio)
		if widthError > tolerance && heightError > tolerance {
			t.Errorf("the picture's content box is %v by %v, want the ratio %v", width, height, random.pictureRatio)
		}
	})
}

// The lines of a wrapping horizontal with a relative gap, of a set height that
// holds them, lie inside it however short what holds it is.
func TestTheLinesOfASqueezedWrappingHorizontalOfARandomTreeLieInsideIt(t *testing.T) {
	forEachRandomTree(t, false, func(t *testing.T, random *randomTree, landings []landing) {
		lines := landings[random.squeezedLines].boxes[alongY]
		for _, child := range random.elements[random.squeezedLines].children {
			if box := landings[child].boxes[alongY]; !lines.holds(box) {
				t.Errorf("child %d lies at %v, want inside %v", child, box, lines)
			}
		}
	})
}

// In a tree that sets no maximum, share, edge or size on what holds children, on
// a screen with room to spare, every line fits, and every grid and overlay holds
// its children. Where the screen is too narrow, heights still follow the widths.
func TestChildrenOfALooseRandomTreeLieInsideTheirParents(t *testing.T) {
	forEachRandomTree(t, true, func(t *testing.T, random *randomTree, landings []landing) {
		for index, declared := range random.elements {
			for _, axis := range [...]screenAxis{alongX, alongY} {
				if random.isNarrow && axis == alongX {
					continue
				}
				content := random.findContentSpan(index, landings[index].boxes[axis], axis)
				content = random.findScrolledSpan(index, content, axis)
				for _, child := range declared.children {
					if box := landings[child].boxes[axis]; landings[child].isLaidOut && !content.holds(box) {
						t.Errorf("child %d of element %d lies at %v along axis %d, want inside %v",
							child, index, box, axis, content)
					}
				}
			}
		}
	})
}

// Scrolling moves what an area holds by its position, with what is inside that, and changes
// no size, wherever the areas were asked to be.
func TestScrollingARandomTreeMovesWhatItsAreasHoldAndResizesNothing(t *testing.T) {
	forEachRandomTree(t, false, func(t *testing.T, random *randomTree, landings []landing) {
		unscrolled := newRandomTree(random.number, false)
		unscrolled.positions = ui.ScrollPositions[gameID]{}
		unscrolled.layOut()
		unscrolledLandings := unscrolled.findLandings()
		parents := random.findParents()
		// findMovement answers how far the element at index is moved, and false where it, or
		// what it is inside, is put back onto the screen, wherever it is moved to.
		var findMovement func(index int, axis screenAxis) (float64, bool)
		findMovement = func(index int, axis screenAxis) (float64, bool) {
			parent, hasParent := parents[index]
			switch {
			case random.elements[index].staysOnScreen:
				return 0, false
			case !hasParent:
				return 0, true
			}
			movement, isKnown := findMovement(parent, axis)
			if !random.elements[index].ignoresLayout {
				moved, _ := random.findScroll(parent, axis)
				movement += moved
			}
			return movement, isKnown
		}
		for index, found := range landings {
			if !found.isLaidOut {
				continue
			}
			for _, axis := range [...]screenAxis{alongX, alongY} {
				box := found.boxes[axis]
				want := unscrolledLandings[index].boxes[axis]
				movement, isKnown := findMovement(index, axis)
				want.start -= movement
				want.end -= movement
				if math.Abs(box.length()-want.length()) > findTolerance(want.end) ||
					isKnown && math.Abs(box.start-want.start) > findTolerance(want.start)+findTolerance(movement) {
					t.Errorf("element %d lies at %v along axis %d, want at %v", index, box, axis, want)
				}
			}
		}
	})
}

// A scroll area's content ends where the last of what it holds does, and its position lies
// within it.
func TestAScrollAreaOfARandomTreeReachesAsFarAsWhatItHolds(t *testing.T) {
	forEachRandomTree(t, false, func(t *testing.T, random *randomTree, landings []landing) {
		for index, declared := range random.elements {
			for _, axis := range [...]screenAxis{alongX, alongY} {
				moved, furthest := random.findScroll(index, axis)
				if moved < 0 || moved > furthest || furthest > 0 && !declared.scrolls[axis] {
					t.Errorf("element %d is scrolled by %v of %v along axis %d", index, moved, furthest, axis)
				}
				if !declared.scrolls[axis] || !declared.isContainer || declared.layout == ui.LayoutGrid || !landings[index].isLaidOut {
					continue
				}
				content := random.findContentSpan(index, landings[index].boxes[axis], axis)
				scrolled := random.findScrolledSpan(index, content, axis)
				end := scrolled.start + content.length()
				isKnown := true
				for _, child := range declared.children {
					isKnown = isKnown && !random.elements[child].isZero
					if !random.elements[child].ignoresLayout {
						end = max(end, landings[child].boxes[axis].end)
					}
				}
				if isKnown && math.Abs(scrolled.end-end) > 2*findTolerance(scrolled.end) {
					t.Errorf("the content of element %d lies at %v along axis %d, want its end at %v", index, scrolled, axis, end)
				}
			}
		}
	})
}

// What ScrollIntoView moved lands where a layout by the positions it left puts it.
func TestScrollIntoViewOfARandomTreeLandsAsALayoutDoes(t *testing.T) {
	forEachRandomTree(t, false, func(t *testing.T, random *randomTree, _ []landing) {
		for index := range random.elements {
			if index%5 == int(random.number%5) {
				random.tree.ScrollIntoView(gameID(index))
			}
		}
		placedTrees{{Tree: random.tree}}.SettleScrollPositions(&random.positions)
		landings := random.findLandings()
		random.layOut()
		expectLandings(t, "laid out after what was scrolled into view", landings, random.findLandings())
	})
}
