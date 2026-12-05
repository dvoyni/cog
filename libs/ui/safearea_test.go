package ui_test

import (
	"math"
	"strings"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// notchedScreen is a screen whose safe area leaves a cutout of 30 at the left and bars of
// 20 at the top and of 10 at the bottom, on a screen that does not start at zero.
var (
	notchedScreen   = m.Rect{X: 100, Y: 50, Width: 400, Height: 300}
	notchedSafeArea = m.Rect{X: 130, Y: 70, Width: 370, Height: 270}
)

func TestARootPinnedToAnEdgeSitsAtTheSafeAreasEdge(t *testing.T) {
	tree := newTree()
	tree.SetSafeArea(notchedSafeArea)
	tree.Add(0, tree.NewElement().ID(1).Width(40).Height(20))
	tree.Add(0, tree.NewElement().ID(2).Width(40).Height(20).Right(0).Bottom(0))
	tree.Add(0, tree.NewElement().ID(3).Width(40).Height(20).AlignX(ui.AlignCenter).AlignY(ui.AlignEnd))
	tree.Add(0, tree.NewElement().ID(4).Fill())
	tree.Add(0, tree.NewElement().ID(5).WidthRel(0.5).HeightRel(1))
	tree.LayOut(notchedScreen, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 130, Y: 70, Width: 40, Height: 20})
	expectRect(t, tree, 2, m.Rect{X: 460, Y: 320, Width: 40, Height: 20})
	expectRect(t, tree, 3, m.Rect{X: 295, Y: 320, Width: 40, Height: 20})
	expectRect(t, tree, 4, notchedSafeArea)
	expectRect(t, tree, 5, m.Rect{X: 130, Y: 70, Width: 185, Height: 270})
}

func TestARootThatCoversTheScreenIsLaidOutAgainstTheWholeScreen(t *testing.T) {
	tree := newTree()
	tree.SetSafeArea(notchedSafeArea)
	tree.Add(0, tree.NewElement().ID(1).Fill().CoverScreen())
	tree.Add(0, tree.NewElement().ID(2).Width(40).Height(20).CoverScreen())
	tree.Add(0, tree.Overlay(tree.NewElement().ID(4).Width(10).Height(10).Right(0)).ID(3).Fill())
	tree.LayOut(notchedScreen, measurer{})

	expectRect(t, tree, 1, notchedScreen)
	expectRect(t, tree, 2, m.Rect{X: 100, Y: 50, Width: 40, Height: 20})
	expectRect(t, tree, 3, notchedSafeArea)
	expectRect(t, tree, 4, m.Rect{X: 490, Y: 70, Width: 10, Height: 10})
}

// What is placed inside a root that covers the screen is placed by its parents alone, so
// CoverScreen on a child does nothing.
func TestCoverScreenOnAChildDoesNothing(t *testing.T) {
	tree := newTree()
	tree.SetSafeArea(notchedSafeArea)
	tree.Add(0, tree.Overlay(tree.NewElement().ID(2).Fill().CoverScreen()).ID(1).Width(40).Height(20))
	tree.LayOut(notchedScreen, measurer{})

	expectRect(t, tree, 2, m.Rect{X: 130, Y: 70, Width: 40, Height: 20})
}

// At 150% the safe area's sides are rounded inward to whole pixels counted from the
// screen's top left, so that what lies inside it never reaches what it leaves out.
func TestTheSafeAreaIsCutInwardToWholePixels(t *testing.T) {
	tree := newTreeAt(1.5)
	// From 10.4 to 99.9 units: 15.6 to 149.85 pixels, so 16 to 149.
	tree.SetSafeArea(m.Rect{X: 10.4, Y: 10.4, Width: 89.5, Height: 89.5})
	tree.Add(0, tree.NewElement().ID(1).Fill())
	tree.LayOut(m.Rect{Width: 200, Height: 200}, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 16 / 1.5, Y: 16 / 1.5, Width: 133 / 1.5, Height: 133 / 1.5})
}

// A safe area is what of it lies on the screen, and one that lies wholly off it leaves the
// roots no room, at the screen's nearest edge.
func TestTheSafeAreaIsCutToTheScreen(t *testing.T) {
	for _, test := range []struct {
		name     string
		safeArea m.Rect
		want     m.Rect
	}{
		{"past the screen", m.Rect{X: -50, Y: 20, Width: 1000, Height: 1000}, m.Rect{Y: 20, Width: 400, Height: 280}},
		{"off the screen", m.Rect{X: 500, Y: 400, Width: 10, Height: 10}, m.Rect{X: 400, Y: 300}},
		{"turned inside out", m.Rect{X: 100, Y: 100, Width: -50, Height: -50}, m.Rect{X: 50, Y: 50, Width: 50, Height: 50}},
	} {
		t.Run(test.name, func(t *testing.T) {
			tree := newTree()
			tree.SetSafeArea(test.safeArea)
			tree.Add(0, tree.NewElement().ID(1).Fill())
			tree.LayOut(m.Rect{Width: 400, Height: 300}, measurer{})

			expectRect(t, tree, 1, test.want)
		})
	}
}

// A safe area holds from one LayOut to the next, after a Reset too, until another is set.
func TestTheSafeAreaHoldsUntilAnotherIsSet(t *testing.T) {
	tree := newTree()
	tree.SetSafeArea(notchedSafeArea)
	tree.LayOut(notchedScreen, measurer{})
	tree.Reset()
	tree.Add(0, tree.NewElement().ID(1).Fill())
	tree.LayOut(notchedScreen, measurer{})
	expectRect(t, tree, 1, notchedSafeArea)

	tree.Reset()
	tree.SetSafeArea(notchedScreen)
	tree.Add(0, tree.NewElement().ID(1).Fill())
	tree.LayOut(notchedScreen, measurer{})
	expectRect(t, tree, 1, notchedScreen)
}

// An element that stays on screen stays inside the room its root was laid out in: the safe
// area, unless the root covers the screen.
func TestAnElementStaysInsideTheSafeAreaUnlessItsRootCoversTheScreen(t *testing.T) {
	tree := newTree()
	tree.SetSafeArea(notchedSafeArea)
	tree.Add(0, tree.Overlay(
		tree.NewElement().ID(1).Width(40).Height(20).Left(-100).Top(-100).StayOnScreen(),
	).Fill())
	tree.Add(0, tree.Overlay(
		tree.NewElement().ID(2).Width(40).Height(20).Left(-100).Top(-100).StayOnScreen(),
	).Fill().CoverScreen())
	tree.LayOut(notchedScreen, measurer{})

	expectRect(t, tree, 1, m.Rect{X: 130, Y: 70, Width: 40, Height: 20})
	expectRect(t, tree, 2, m.Rect{X: 100, Y: 50, Width: 40, Height: 20})
}

func TestASafeAreaWithANumberThatIsNotFinitePanics(t *testing.T) {
	notANumber := float32(math.NaN())
	infinity := float32(math.Inf(1))
	for _, area := range []m.Rect{{X: notANumber}, {Y: -infinity}, {Width: infinity}, {Height: notANumber}} {
		expectPanic(t, "ui: SetSafeArea was given a number that is infinite or NaN", func() { newTree().SetSafeArea(area) })
	}
}

func TestAnInspectedTreeSaysWhatSafeAreaItWasLaidOutInside(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.NewElement().CoverScreen())
	tree.LayOut(notchedScreen, measurer{})
	inspected := tree.Inspect(nil)
	if inspected.SafeArea != notchedScreen {
		t.Errorf("a tree given no safe area was laid out inside %v, want the whole screen", inspected.SafeArea)
	}
	if text := inspected.String(); strings.Contains(text, "safe area") {
		t.Errorf("a tree whose safe area is the whole screen writes one:\n%s", text)
	}
	if !inspected.Elements[0].Declaration.CoverScreen || !strings.Contains(inspected.String(), "CoverScreen()") {
		t.Errorf("the root's CoverScreen is not written down:\n%s", inspected.String())
	}

	tree.Reset()
	tree.SetSafeArea(notchedSafeArea)
	tree.LayOut(notchedScreen, measurer{})
	inspected = tree.Inspect(nil)
	if inspected.SafeArea != notchedSafeArea {
		t.Errorf("the safe area is %v, want %v", inspected.SafeArea, notchedSafeArea)
	}
	if want := "safe area (130, 70) 370×270"; !strings.Contains(inspected.String(), want) {
		t.Errorf("the tree is written as\n%s\nwithout %q", inspected.String(), want)
	}
}
