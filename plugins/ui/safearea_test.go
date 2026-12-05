package ui_test

import (
	"strings"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/headless"
)

// The window of 320 by 240 has a cutout of 30 at its left and bars of 10 at its top and
// bottom.
var windowSafeArea = platform.Rect{X: 30, Y: 10, Width: 290, Height: 220}

func TestRootsLieInsideTheWindowsSafeAreaUnlessTheyCoverTheScreen(t *testing.T) {
	var windows *headless.Windows
	h, window := newWindowHarness(t, headlessWindows(&windows))
	h.Declare(func(tree tree) {
		tree.Add(0, tree.NewElement().ID(1).Fill().CoverScreen())
		tree.Add(0, tree.NewElement().ID(2).Width(40).Height(20))
		tree.Add(0, tree.NewElement().ID(3).Width(40).Height(20).Right(0).Bottom(0))
	})
	h.Step()
	expectRect(t, h, 2, m.Rect{Width: 40, Height: 20})
	expectRect(t, h, 3, m.Rect{X: 280, Y: 220, Width: 40, Height: 20})
	if text := lastInspection(t, h).Trees[0].String(); strings.Contains(text, "safe area") {
		t.Errorf("a tree whose safe area is the whole window writes one:\n%s", text)
	}

	windows.SetSafeArea(window, windowSafeArea)
	h.Step()

	expectRect(t, h, 1, m.Rect{Width: 320, Height: 240})
	expectRect(t, h, 2, m.Rect{X: 30, Y: 10, Width: 40, Height: 20})
	expectRect(t, h, 3, m.Rect{X: 280, Y: 210, Width: 40, Height: 20})
	inspected := lastInspection(t, h).Trees[0]
	if want := (m.Rect{X: 30, Y: 10, Width: 290, Height: 220}); inspected.SafeArea != want {
		t.Errorf("the tree was laid out inside %+v, want %+v", inspected.SafeArea, want)
	}
	if want := "safe area (30, 10) 290×220"; !strings.Contains(inspected.String(), want) {
		t.Errorf("the tree is written as\n%s\nwithout %q", inspected.String(), want)
	}
}

// Each camera's roots lie inside what of the safe area its viewport shows, in its units: the
// left half's are clear of the cutout, and the right half's, two pixels to a unit, of the bars
// alone.
func TestEachViewportsRootsLieInsideTheSafePartOfIt(t *testing.T) {
	var windows *headless.Windows
	left := canvas.Camera{Pivot: topLeft, Viewport: m.Rect{Width: 0.5, Height: 1}, Layers: canvas.MakeLayer(1)}
	right := canvas.Camera{Pivot: topLeft, Zoom: 2, Viewport: m.Rect{X: 0.5, Width: 0.5, Height: 1}, Layers: canvas.MakeLayer(2)}
	h, window := newWindowHarness(t, headlessWindows(&windows), makeDeclaringPlugin(
		func(tree tree) {
			tree.SetCamera(left)
			tree.Add(1, tree.NewElement().ID(1).Fill())
		},
		func(tree tree) {
			tree.SetCamera(right)
			tree.Add(2, tree.NewElement().ID(2).Fill())
			tree.Add(2, tree.NewElement().ID(3).Fill().CoverScreen())
		},
	))
	windows.SetSafeArea(window, windowSafeArea)

	h.Step()

	expectRect(t, h, 1, m.Rect{X: 30, Y: 10, Width: 130, Height: 220})
	expectRect(t, h, 2, m.Rect{Y: 5, Width: 80, Height: 110})
	expectRect(t, h, 3, m.Rect{Width: 80, Height: 120})
}
