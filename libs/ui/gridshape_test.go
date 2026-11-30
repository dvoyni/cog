package ui_test

import (
	"cmp"
	"fmt"
	"slices"
	"strconv"
	"strings"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// describeGrid writes out where the elements with the IDs 1 to count lie among each
// other, from their top left corners: each row's IDs from left to right, and the
// rows from the top, so five filled row by row into three columns are
// "1 2 3 / 4 5".
func describeGrid(t *testing.T, tree *tree, count int) string {
	t.Helper()
	type placedElement struct {
		id   gameID
		x, y float32
	}
	elements := make([]placedElement, 0, count)
	for id := gameID(1); id <= gameID(count); id++ {
		rect, ok := tree.Rect(id)
		if !ok {
			t.Fatalf("element %d was not laid out", id)
		}
		elements = append(elements, placedElement{id: id, x: rect.X, y: rect.Y})
	}
	slices.SortFunc(elements, func(first, second placedElement) int {
		return cmp.Or(cmp.Compare(first.y, second.y), cmp.Compare(first.x, second.x))
	})
	var description strings.Builder
	for index, element := range elements {
		switch {
		case index == 0:
		case element.y != elements[index-1].y:
			description.WriteString(" / ")
		default:
			description.WriteString(" ")
		}
		description.WriteString(strconv.Itoa(int(element.id)))
	}
	return description.String()
}

// expectGrid fails t unless the elements with the IDs 1 to count lie as want,
// in describeGrid's writing, says.
func expectGrid(t *testing.T, tree *tree, count int, want string) {
	t.Helper()
	if got := describeGrid(t, tree, count); got != want {
		t.Errorf("the grid lies %q, want %q", got, want)
	}
}

// v1's TestProcessInfersSquareGridAndDropsFixedOverflow, its square grid.
func TestAGridWithNothingSetOnItIsNearSquare(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Grid(declareBoxes(tree, 5, 10, 10)...).ID(9))
	tree.LayOut(m.Rect{Width: 100, Height: 100}, measurer{})

	expectRect(t, tree, 9, m.Rect{Width: 30, Height: 20})
	expectRect(t, tree, 1, m.Rect{Width: 10, Height: 10})
	expectRect(t, tree, 2, m.Rect{X: 10, Width: 10, Height: 10})
	expectRect(t, tree, 3, m.Rect{X: 20, Width: 10, Height: 10})
	expectRect(t, tree, 4, m.Rect{Y: 10, Width: 10, Height: 10})
	expectRect(t, tree, 5, m.Rect{X: 10, Y: 10, Width: 10, Height: 10})
}

func TestANearSquareGridHasTheSquareRootOfItsChildrenInColumnsRoundedUp(t *testing.T) {
	cases := []struct {
		count int
		want  string
	}{
		{1, "1"},
		{2, "1 2"},
		{4, "1 2 / 3 4"},
		{9, "1 2 3 / 4 5 6 / 7 8 9"},
		{10, "1 2 3 4 / 5 6 7 8 / 9 10"},
	}
	for _, test := range cases {
		t.Run(strconv.Itoa(test.count), func(t *testing.T) {
			tree := newTree()
			tree.Add(0, tree.Grid(declareBoxes(tree, test.count, 10, 10)...))
			tree.LayOut(screen, measurer{})

			expectGrid(t, tree, test.count, test.want)
		})
	}
}

// gridScales are the pixels to a unit the shapes are checked at: a length left
// in units is as long as one in pixels at 1 alone.
var gridScales = []float32{1, 1.5}

// shapeCase is a grid declared by declare, whose count elements with the IDs 1
// up lie as want says.
type shapeCase struct {
	name    string
	count   int
	declare func(tree *tree) element
	want    string
}

// expectShapes lays each case's grid out as a root, at each of gridScales.
func expectShapes(t *testing.T, cases []shapeCase) {
	t.Helper()
	for _, test := range cases {
		for _, scale := range gridScales {
			t.Run(fmt.Sprintf("%s at %v", test.name, scale), func(t *testing.T) {
				tree := newTreeAt(scale)
				tree.Add(0, test.declare(tree))
				tree.LayOut(screen, measurer{})

				expectGrid(t, tree, test.count, test.want)
			})
		}
	}
}

// declareSixBoxGrid declares a grid of six boxes of 20 by 10 with nothing set.
func declareSixBoxGrid(tree *tree) element {
	return tree.Grid(declareBoxes(tree, 6, 20, 10)...)
}

// Each row of the design's shape table, over the same six children.
func TestAGridChoosesItsShapeByWhatIsSetOnIt(t *testing.T) {
	makeCase := func(name string, set func(grid element) element, want string) shapeCase {
		return shapeCase{name, 6, func(tree *tree) element { return set(declareSixBoxGrid(tree)) }, want}
	}
	expectShapes(t, []shapeCase{
		makeCase("neither", func(grid element) element { return grid }, "1 2 3 / 4 5 6"),
		// As many columns of 20 as fit.
		makeCase("a width", func(grid element) element { return grid.Width(70) }, "1 2 3 / 4 5 6"),
		makeCase("a wider width", func(grid element) element { return grid.Width(120) }, "1 2 3 4 5 6"),
		makeCase("a maximum width", func(grid element) element { return grid.MaxWidth(50) }, "1 2 / 3 4 / 5 6"),
		makeCase("a width over its maximum", func(grid element) element { return grid.Width(120).MaxWidth(50) },
			"1 2 / 3 4 / 5 6"),
		makeCase("a maximum width under its minimum", func(grid element) element { return grid.MaxWidth(20).MinWidth(80) },
			"1 2 3 4 / 5 6"),
		// As many rows of 10 as fit, filled column by column.
		makeCase("a height", func(grid element) element { return grid.Height(25) }, "1 3 5 / 2 4 6"),
		makeCase("a taller height", func(grid element) element { return grid.Height(30) }, "1 4 / 2 5 / 3 6"),
		// The screen's size is set, so a share of it is: 120 of 800 and 30 of
		// 600.
		makeCase("a share of a set width", func(grid element) element { return grid.WidthRel(0.15) }, "1 2 3 4 5 6"),
		makeCase("a share of a set height", func(grid element) element { return grid.HeightRel(0.05) },
			"1 4 / 2 5 / 3 6"),
		makeCase("a share of a set maximum width", func(grid element) element { return grid.MaxWidthRel(0.0625) },
			"1 2 / 3 4 / 5 6"),
		makeCase("a maximum height", func(grid element) element { return grid.MaxHeight(25) }, "1 2 3 / 4 5 6"),
		// Cells as near 2 to 1, as the children are, as a count of columns
		// gets them: four columns of 30 by two rows of 15.
		makeCase("both", func(grid element) element { return grid.Width(120).Height(30) }, "1 2 3 4 / 5 6"),
		makeCase("a maximum width and a height", func(grid element) element { return grid.MaxWidth(120).Height(30) },
			"1 2 3 4 / 5 6"),
		// A cell of 40 by 15 is nearer 2 to 1 than one of 20 by 30.
		makeCase("a narrow box", func(grid element) element { return grid.Width(40).Height(90) },
			"1 / 2 / 3 / 4 / 5 / 6"),
	})
}

// What fits is in the content box, with the gaps, in pixels.
func TestAGridCountsItsGapsAndPaddingInWhatFits(t *testing.T) {
	expectShapes(t, []shapeCase{
		{"a gap along a width", 6, func(tree *tree) element {
			return declareSixBoxGrid(tree).Width(70).GapX(6)
		}, "1 2 / 3 4 / 5 6"},
		{"padding along a width", 6, func(tree *tree) element {
			return declareSixBoxGrid(tree).Width(70).Padding(0, 6)
		}, "1 2 / 3 4 / 5 6"},
		{"padding along a maximum width", 6, func(tree *tree) element {
			return declareSixBoxGrid(tree).MaxWidth(70).Padding(0, 6)
		}, "1 2 / 3 4 / 5 6"},
		{"a gap along a height", 6, func(tree *tree) element {
			return declareSixBoxGrid(tree).Height(34).GapY(3)
		}, "1 3 5 / 2 4 6"},
		{"padding along a height", 6, func(tree *tree) element {
			return declareSixBoxGrid(tree).Height(34).Padding(3, 0)
		}, "1 3 5 / 2 4 6"},
		{"a gap below zero that leaves nothing of a child's width", 6, func(tree *tree) element {
			return declareSixBoxGrid(tree).Width(70).GapX(-20)
		}, "1 2 3 4 5 6"},
		{"a gap below zero that leaves less than nothing of a child's height", 6, func(tree *tree) element {
			return declareSixBoxGrid(tree).Height(34).GapY(-15)
		}, "1 / 2 / 3 / 4 / 5 / 6"},
		{"padding in a best fit", 6, func(tree *tree) element {
			return declareSixBoxGrid(tree).Width(160).Height(70).Padding(20)
		}, "1 2 3 4 / 5 6"},
	})
}

// The widest child's width and the tallest's height, which may be two children.
func TestAGridChoosesByItsLargestChild(t *testing.T) {
	expectShapes(t, []shapeCase{
		{"the widest", 5, func(tree *tree) element {
			return tree.Grid(
				declareBox(tree, 1, 10, 10), declareBox(tree, 2, 40, 10), declareBox(tree, 3, 10, 10),
				declareBox(tree, 4, 10, 10), declareBox(tree, 5, 10, 10),
			).Width(90)
		}, "1 2 / 3 4 / 5"},
		{"the tallest", 5, func(tree *tree) element {
			return tree.Grid(
				declareBox(tree, 1, 10, 5), declareBox(tree, 2, 10, 20), declareBox(tree, 3, 10, 5),
				declareBox(tree, 4, 10, 5), declareBox(tree, 5, 10, 5),
			).Height(45)
		}, "1 3 5 / 2 4"},
		{"both, of two children", 6, func(tree *tree) element {
			return tree.Grid(
				declareBox(tree, 1, 20, 1), declareBox(tree, 2, 1, 10), declareBox(tree, 3, 1, 1),
				declareBox(tree, 4, 1, 1), declareBox(tree, 5, 1, 1), declareBox(tree, 6, 1, 1),
			).Width(120).Height(30)
		}, "1 2 3 4 / 5 6"},
		{"no child out of its layout", 4, func(tree *tree) element {
			return tree.Grid(
				declareBox(tree, 1, 10, 10), declareBox(tree, 2, 10, 10),
				declareBox(tree, 3, 10, 10), declareBox(tree, 4, 10, 10),
				declareBox(tree, 9, 100, 100).IgnoreLayout(),
			).Width(40)
		}, "1 2 3 4"},
	})
}

// Children with no width, or no height, give a length set on the grid nothing
// to count by, as in v1.
func TestAGridOfChildrenWithNoSizeToCountByIsNearSquare(t *testing.T) {
	declareFourBoxGrid := func(tree *tree, width, height float32) element {
		return tree.Grid(declareBoxes(tree, 4, width, height)...)
	}
	// What has no size is told apart by the gaps between its cells.
	expectShapes(t, []shapeCase{
		{"no width, a width set", 4, func(tree *tree) element {
			return declareFourBoxGrid(tree, 0, 10).Width(100).GapX(1)
		}, "1 2 / 3 4"},
		{"no height, a height set", 4, func(tree *tree) element {
			return declareFourBoxGrid(tree, 10, 0).Height(100).GapY(1)
		}, "1 2 / 3 4"},
		{"no width, both set", 4, func(tree *tree) element {
			return declareFourBoxGrid(tree, 0, 10).Width(100).Height(100).GapX(1)
		}, "1 2 / 3 4"},
	})
}

// A set grid has the columns set on it even where no child reaches them, and one
// that chooses has none to spare, which would take room for its gaps.
func TestAGridChoosesNoColumnOrRowThatNoChildReaches(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Grid(declareBoxes(tree, 2, 20, 10)...).ID(9).MaxWidth(500).GapX(10))
	tree.Add(0, tree.Grid(
		declareBox(tree, 3, 20, 10), declareBox(tree, 4, 20, 10),
	).ID(10).Height(500).GapY(10))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 9, m.Rect{Width: 50, Height: 10})
	expectRect(t, tree, 2, m.Rect{X: 30, Width: 20, Height: 10})
	// Two rows of 10 with their gap, in 500: the room to spare is theirs.
	expectRect(t, tree, 4, m.Rect{Y: 255, Width: 20, Height: 10})
}

// A grid with a height set goes by the height each child has with nothing in it
// wrapped: every child here is 22 tall, two rows of which fit in 45.
func TestAGridChoosingByAHeightCountsWhatEachChildHolds(t *testing.T) {
	cases := []struct {
		name         string
		declareChild func(tree *tree, id gameID) element
	}{
		{"children one under another, and their gap", func(tree *tree, id gameID) element {
			return tree.Vertical(tree.NewElement().Height(10), tree.NewElement().Height(10)).ID(id).Width(10).GapY(2)
		}},
		{"the tallest of a horizontal's", func(tree *tree, id gameID) element {
			return tree.Horizontal(tree.NewElement().Height(5), tree.NewElement().Height(22)).ID(id).Width(10)
		}},
		{"an overlay's child and its edge", func(tree *tree, id gameID) element {
			return tree.Overlay(tree.NewElement().Height(10).Top(12)).ID(id).Width(10)
		}},
		{"padding", func(tree *tree, id gameID) element {
			return tree.NewElement().ID(id).Width(10).Padding(11, 0)
		}},
		{"the rows of a grid inside", func(tree *tree, id gameID) element {
			boxes := []element{}
			for range 4 {
				boxes = append(boxes, tree.NewElement().Width(5).Height(10))
			}
			return tree.Grid(boxes...).ID(id).GapY(2)
		}},
		{"a visual", func(tree *tree, id gameID) element {
			return declarePicture(tree, id, 10, 22)
		}},
		{"a ratio of the width", func(tree *tree, id gameID) element {
			return declareImage(tree, id, 40, 88).Width(10)
		}},
		{"a maximum height", func(tree *tree, id gameID) element {
			return declarePicture(tree, id, 10, 90).MaxHeight(22)
		}},
		// Two lines of 22 at that width, and one with nothing wrapped.
		{"a wrapping horizontal as one line", func(tree *tree, id gameID) element {
			return tree.Horizontal(
				tree.NewElement().Width(8).Height(22), tree.NewElement().Width(8).Height(22),
			).ID(id).Wrap().Width(10)
		}},
		// Three lines of 20 at that width, and one before it has any.
		{"text not yet wrapped", func(tree *tree, id gameID) element {
			return declareWrapped(tree, id, makeWords(14)).Width(40)
		}},
		// A cell is not known while the grid is sized.
		{"no share of a cell", func(tree *tree, id gameID) element {
			return declareBox(tree, id, 10, 22).HeightRel(0.1)
		}},
	}
	shapes := make([]shapeCase, 0, len(cases))
	for _, test := range cases {
		shapes = append(shapes, shapeCase{test.name, 4, func(tree *tree) element {
			children := make([]element, 4)
			for index := range children {
				children[index] = test.declareChild(tree, gameID(index+1))
			}
			return tree.Grid(children...).Height(45)
		}, "1 3 / 2 4"})
	}
	expectShapes(t, shapes)
}

// declareStretchingVertical declares a vertical element of a set width, which
// stretches child to it.
func declareStretchingVertical(tree *tree, width float32, child element) element {
	return tree.Vertical(child).Width(width).ChildrenAlignmentX(ui.AlignStretch)
}

// A grid its parent gives another width than the one it asked for chooses again
// for the width it got: as many columns as fit, or, with a height set, the best
// fit.
func TestAGridPicksItsShapeAgainAtADifferentWidth(t *testing.T) {
	expectShapes(t, []shapeCase{
		{"narrower than near square", 6, func(tree *tree) element {
			return declareStretchingVertical(tree, 50, declareSixBoxGrid(tree))
		}, "1 2 / 3 4 / 5 6"},
		{"wider than near square", 6, func(tree *tree) element {
			return declareStretchingVertical(tree, 130, declareSixBoxGrid(tree))
		}, "1 2 3 4 5 6"},
		{"stretched as a root", 6, func(tree *tree) element {
			return declareSixBoxGrid(tree).StretchX(1)
		}, "1 2 3 4 5 6"},
		{"shrunk and not stretched", 6, func(tree *tree) element {
			return tree.Overlay(declareSixBoxGrid(tree)).Width(50)
		}, "1 2 / 3 4 / 5 6"},
		{"narrowed by a wrapping horizontal's line", 6, func(tree *tree) element {
			return tree.Horizontal(declareSixBoxGrid(tree)).Wrap().Width(50)
		}, "1 2 / 3 4 / 5 6"},
		{"narrower than the width set on it", 6, func(tree *tree) element {
			return tree.Overlay(declareSixBoxGrid(tree).Width(120)).Width(50)
		}, "1 2 / 3 4 / 5 6"},
		{"a share of a width its siblings give", 6, func(tree *tree) element {
			return tree.Vertical(declareSixBoxGrid(tree).WidthRel(1), tree.NewElement().Width(120))
		}, "1 2 3 4 5 6"},
		// It first took three rows of its set height, filled column by column.
		{"with a height set", 6, func(tree *tree) element {
			return declareStretchingVertical(tree, 120, declareSixBoxGrid(tree).Height(30))
		}, "1 2 3 4 / 5 6"},
		{"by its content box", 6, func(tree *tree) element {
			return declareStretchingVertical(tree, 100, declareSixBoxGrid(tree).Padding(0, 10))
		}, "1 2 3 4 / 5 6"},
		{"by the gap it has at that width", 4, func(tree *tree) element {
			return declareStretchingVertical(tree, 100, tree.Grid(declareBoxes(tree, 4, 30, 10)...).GapXRel(0.1))
		}, "1 2 / 3 4"},
	})
}

// The width it asked for is no different one, though choosing for it anew would
// give another shape.
func TestAGridKeepsItsShapeAtTheWidthItAskedFor(t *testing.T) {
	expectShapes(t, []shapeCase{
		{"stretched to it", 6, func(tree *tree) element {
			return tree.Vertical(declareSixBoxGrid(tree).Height(30)).ChildrenAlignmentX(ui.AlignStretch)
		}, "1 4 / 2 5 / 3 6"},
		{"given it along a line", 6, func(tree *tree) element {
			return tree.Horizontal(declareSixBoxGrid(tree).Height(30))
		}, "1 4 / 2 5 / 3 6"},
	})
}

// Summing a row's width can leave a hair to spare, which a grid that stretches
// takes. It is then no other width than it asked for.
func TestAGridAHairWiderThanItAskedForKeepsItsShape(t *testing.T) {
	for step := range 50 {
		tree := newTree()
		tree.SetFloatingPointPosition(true)
		tree.Add(0, tree.Horizontal(
			declareSixBoxGrid(tree).Height(30).StretchX(1),
			tree.NewElement().Width(100+float32(step)*0.1),
		))
		tree.LayOut(screen, measurer{})

		expectGrid(t, tree, 6, "1 4 / 2 5 / 3 6")
	}
}

func TestMeasureAnswersTheShapeAGridPicksAtTheSizeAvailable(t *testing.T) {
	tree := newTree()

	expectMeasure(t, tree, declareSixBoxGrid(tree), screen.Size(), m.Vec2{X: 60, Y: 20})
	expectMeasure(t, tree, declareSixBoxGrid(tree), m.Vec2{X: 50, Y: 600}, m.Vec2{X: 50, Y: 30})
}

// A grid a pixel too small for another column or row does not have it, however
// large those are.
func TestAGridCountsWhatFitsByPixels(t *testing.T) {
	declareLarge := func(tree *tree) element {
		return tree.Grid(
			declareBox(tree, 1, 1000, 1000).ShrinkX(0).ShrinkY(0),
			declareBox(tree, 2, 1000, 1000).ShrinkX(0).ShrinkY(0),
		).ShrinkX(0).ShrinkY(0)
	}
	expectShapes(t, []shapeCase{
		{"a pixel short of two columns", 2, func(tree *tree) element { return declareLarge(tree).Width(1999) }, "1 / 2"},
		{"room for two columns", 2, func(tree *tree) element { return declareLarge(tree).Width(2000) }, "1 2"},
		{"a pixel short of two rows", 2, func(tree *tree) element { return declareLarge(tree).Height(1999) }, "1 2"},
		{"room for two rows", 2, func(tree *tree) element { return declareLarge(tree).Height(2000) }, "1 / 2"},
	})
}

// What arithmetic leaves past the room, up to a hundredth of a pixel, still fits.
func TestWhatIsAHairTooLongForAGridStillFits(t *testing.T) {
	declareThirds := func(tree *tree) element {
		tree.SetFloatingPointPosition(true)
		return tree.Grid(declareBoxes(tree, 6, 33.335, 33.335)...)
	}
	expectShapes(t, []shapeCase{
		{"columns", 6, func(tree *tree) element { return declareThirds(tree).Width(100) }, "1 2 3 / 4 5 6"},
		{"rows", 6, func(tree *tree) element { return declareThirds(tree).Height(100) }, "1 4 / 2 5 / 3 6"},
	})
}

// The maximum it goes by is the whole pixels it can be wide, 34 of 100 here.
func TestAGridChoosesByARelativeMaximumRoundedUp(t *testing.T) {
	tree := newTree()
	grid := tree.Grid(declareBox(tree, 1, 17, 10), declareBox(tree, 2, 17, 10))
	tree.Add(0, tree.Overlay(grid.MaxWidthRel(1.0/3)).Width(100))
	tree.LayOut(screen, measurer{})

	expectGrid(t, tree, 2, "1 2")
}

// A grid that chooses its shape can be left with one column, so its minimum
// width is its widest child's and not the sum of its columns'.
func TestTheMinimumWidthOfAGridChoosingItsShapeIsItsWidestChilds(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(tree.Grid(
		declareShrinkableBox(tree, 1, m.Vec2{X: 100, Y: 10}, m.Vec2{X: 20}),
		declareShrinkableBox(tree, 2, m.Vec2{X: 100, Y: 10}, m.Vec2{X: 60}),
		declareShrinkableBox(tree, 3, m.Vec2{X: 50, Y: 10}, m.Vec2{X: 50}),
	).ID(9).GapX(5).Padding(0, 2)).Width(10))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 9, m.Rect{Width: 64, Height: 30})
}

// declareUnshrinkableBoxes declares six elements of 20 by 10 that cannot be
// narrower.
func declareUnshrinkableBoxes(tree *tree) []element {
	boxes := make([]element, 6)
	for index := range boxes {
		size := m.Vec2{X: 20, Y: 10}
		boxes[index] = declareShrinkableBox(tree, gameID(index+1), size, size)
	}
	return boxes
}

func TestALineNarrowsAGridIntoFewerColumns(t *testing.T) {
	expectShapes(t, []shapeCase{
		{"choosing its shape", 6, func(tree *tree) element {
			return tree.Horizontal(tree.Grid(declareUnshrinkableBoxes(tree)...)).Width(50)
		}, "1 2 / 3 4 / 5 6"},
		// With either set it has the columns it has, and sticks out.
		{"with rows set", 6, func(tree *tree) element {
			return tree.Horizontal(tree.Grid(declareUnshrinkableBoxes(tree)...).Rows(2)).Width(50)
		}, "1 3 5 / 2 4 6"},
	})
}
