package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// The design's acceptance case: a list with a maximum width, its items
// stretched across it, is widened by its longest item and limited by its
// maximum, where that item wraps and its row and the list grow taller.
func TestACappedListIsAsWideAsItsLongestItemAndWrapsWhatIsWider(t *testing.T) {
	cases := []struct {
		name          string
		longest       int
		width, height float32
	}{
		{"a longest item of 200", 20, 200, 20},
		{"of 500", 50, 300, 40},
		{"of 900", 90, 300, 60},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			tree.Add(0, tree.Vertical(
				declareWrapped(tree, 2, "Sword"),
				declareWrapped(tree, 3, "Healing potion"),
				declareWrapped(tree, 4, makeWords(test.longest)),
			).ID(1).MaxWidth(300).ChildrenAlignmentX(ui.AlignStretch))
			tree.LayOut(screen, measurer{})

			expectRect(t, tree, 1, m.Rect{Width: test.width, Height: 40 + test.height})
			expectRect(t, tree, 2, m.Rect{Width: test.width, Height: 20})
			expectRect(t, tree, 3, m.Rect{Y: 20, Width: test.width, Height: 20})
			expectRect(t, tree, 4, m.Rect{Y: 40, Width: test.width, Height: test.height})
		})
	}
}

// A tooltip sizes itself from a maximum width alone, with no wrap width and no
// minimum width set.
func TestAWrappedTooltipSizesItselfFromAMaximumWidthAlone(t *testing.T) {
	cases := []struct {
		name       string
		characters int
		want, text m.Rect
	}{
		{"a short text", 9, m.Rect{Width: 102, Height: 32}, m.Rect{X: 6, Y: 6, Width: 90, Height: 20}},
		{"a long one", 60, m.Rect{Width: 220, Height: 72}, m.Rect{X: 6, Y: 6, Width: 208, Height: 60}},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			tree.Add(0, tree.Vertical(declareWrapped(tree, 2, makeWords(test.characters))).
				ID(1).Padding(6).MaxWidth(220))
			tree.LayOut(screen, measurer{})

			expectRect(t, tree, 1, test.want)
			expectRect(t, tree, 2, test.text)
		})
	}
}

func TestARelativeCapWrapsTextAndTheElementAroundItGrows(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(declareWrapped(tree, 2, makeWords(50))).ID(1).MaxWidthRel(0.5))
	// The column is sized from its text's whole line, and the cap applies
	// afterwards.
	tree.Add(0, tree.Vertical(declareWrapped(tree, 4, makeWords(50)).MaxWidthRel(0.5)).ID(3))
	tree.LayOut(m.Rect{Width: 640, Height: 360}, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 320, Height: 40})
	expectRect(t, tree, 2, m.Rect{Width: 320, Height: 40})
	expectRect(t, tree, 3, m.Rect{Width: 500, Height: 40})
	expectRect(t, tree, 4, m.Rect{Width: 250, Height: 40})
}

func TestTextsShrunkInARowGrowTaller(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Horizontal(
		declareWrapped(tree, 2, makeWords(50)),
		declareWrapped(tree, 3, makeWords(30)),
	).ID(1).Width(400))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 400, Height: 60})
	expectRect(t, tree, 2, m.Rect{Width: 200, Height: 60})
	expectRect(t, tree, 3, m.Rect{X: 200, Width: 200, Height: 40})
}

func TestAHeightForWidthIsAskedOfTheContentBoxAtItsFinalWidth(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		declareWrapped(tree, 1, makeWords(40)).Width(120).Padding(5, 10),
		declareWrapped(tree, 2, makeWords(40)).Width(200).PaddingRel(0, 0.25),
	))
	tree.LayOut(screen, measurer{})

	// Content boxes 100 wide, two words a line.
	expectRect(t, tree, 1, m.Rect{Width: 120, Height: 90})
	expectRect(t, tree, 2, m.Rect{Y: 90, Width: 200, Height: 80})
}

// A text cannot be shrunk below the height it gives, so a taller sibling gives
// way, and a height set on it beats that minimum.
func TestATextIsNotShrunkBelowTheHeightItGivesButASizeSetBeatsIt(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		declareWrapped(tree, 1, makeWords(20)),
		declareBox(tree, 2, 10, 100),
	).Width(100).Height(60))
	tree.Add(0, declareWrapped(tree, 3, makeWords(20)).Width(100).Height(10))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 100, Height: 40})
	expectRect(t, tree, 2, m.Rect{Y: 40, Width: 10, Height: 20})
	expectRect(t, tree, 3, m.Rect{Width: 100, Height: 10})
}
