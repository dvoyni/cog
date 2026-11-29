package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/libs/m"
)

// 7 is 11 pixels at 150% and 35 is 53, so two boxes and their gaps fit a line
// and the third does not, where in units all three would.
func TestAWrappingHorizontalBreaksByWholePixels(t *testing.T) {
	const seven = 11 / 1.5
	tree := newTreeAt(1.5)
	row := tree.Horizontal(
		declareBox(tree, 1, 7, 7),
		declareBox(tree, 2, 7, 7),
		declareBox(tree, 3, 7, 7),
	).ID(4).Wrap().Width(35).GapX(7).GapY(7)
	expectMeasure(t, tree, row, screen.Size(), m.Vec2{X: 53 / 1.5, Y: 22})
	tree.Add(0, row)
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{X: 22 / 1.5, Width: seven, Height: seven})
	expectRect(t, tree, 3, m.Rect{Y: 22 / 1.5, Width: seven, Height: seven})
	expectRect(t, tree, 4, m.Rect{Width: 53 / 1.5, Height: 22})
}

// Each case's three pictures of 7 would stay in one column in units, and take
// two in pixels, where each is 11 tall.
func TestAWrappingVerticalBreaksIntoColumnsByWholePixels(t *testing.T) {
	const seven = 11 / 1.5
	cases := []struct {
		name string
		set  func(vertical element)
		top  float32
		gapY float32
	}{
		// 32 pixels hold two of the three.
		{"a height", func(vertical element) { vertical.Height(21) }, 0, 0},
		// 42 less 11 of padding hold two.
		{"padding", func(vertical element) { vertical.Height(28).PaddingTop(7) }, seven, 0},
		// 54 hold two and a gap of 11, not a third and another.
		{"a gap", func(vertical element) { vertical.Height(36).GapY(7) }, 0, seven},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTreeAt(1.5)
			vertical := tree.Vertical(
				declarePicture(tree, 1, 7, 7),
				declarePicture(tree, 2, 7, 7),
				declarePicture(tree, 3, 7, 7),
			).ID(4).Wrap().GapX(7)
			test.set(vertical)
			tree.Add(0, vertical)
			tree.LayOut(screen, measurer{})

			expectRect(t, tree, 2, m.Rect{Y: test.top + seven + test.gapY, Width: seven, Height: seven})
			expectRect(t, tree, 3, m.Rect{X: 22 / 1.5, Y: test.top, Width: seven, Height: seven})
		})
	}
}

// Columns of 60 pixels each narrow into 101, 51 and 50, and into 100.5 as the
// arithmetic leaves them with floating point positions.
func TestNarrowedColumnsAreWholePixels(t *testing.T) {
	declareColumns := func(tree *tree) element {
		return tree.Vertical(
			declareWithMinimum(tree, 1, 0, 0).Width(40).Height(30),
			declareWithMinimum(tree, 2, 0, 0).Width(40).Height(30),
		).Wrap().Height(40).Width(67)
	}
	tree := newTreeAt(1.5)
	tree.Add(0, declareColumns(tree))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 34, Height: 30})
	expectRect(t, tree, 2, m.Rect{X: 34, Width: 50 / 1.5, Height: 30})

	tree.Reset()
	tree.SetFloatingPointPosition(true)
	tree.Add(0, declareColumns(tree))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 33.5, Height: 30})
	expectRect(t, tree, 2, m.Rect{X: 33.5, Width: 33.5, Height: 30})
}

// What would not count as sticking out, up to a hundredth of a pixel, does not
// break a line: the two are shrunk into it.
func TestALineHoldsWhatArithmeticsHairPutsPastIt(t *testing.T) {
	tree := newTree()
	tree.SetFloatingPointPosition(true)
	tree.Add(0, tree.Horizontal(
		declareBox(tree, 1, 50.004, 10),
		declareBox(tree, 2, 50.004, 10),
	).Wrap().Width(100))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 2, m.Rect{X: 50, Width: 50, Height: 10})
}

// A row sized to its own content stays one line, whatever arithmetic leaves of
// a long sum of lengths with floating point positions.
func TestARowSizedToItsContentIsNotBrokenByArithmetic(t *testing.T) {
	cases := []struct {
		count      int
		width, gap float32
	}{
		{52, 31.1, 0.3},
		{155, 31.1, 2.7},
		{290, 0.9, 0.3},
	}
	for _, test := range cases {
		tree := newTreeAt(1.1)
		tree.SetFloatingPointPosition(true)
		row := tree.Horizontal().ID(1).Wrap().GapX(test.gap)
		for range test.count {
			row.Children(tree.NewElement().Width(test.width).Height(10))
		}
		tree.Add(0, row)
		tree.LayOut(m.Rect{Width: 10000, Height: 100}, measurer{})

		if rect, _ := tree.Rect(1); rect.Height > 10.01 {
			t.Errorf("%d children of %v with gaps of %v are %+v, want one line", test.count, test.width, test.gap, rect)
		}
	}
}
