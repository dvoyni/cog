package ui_test

import (
	"testing"
	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

// newDraggedListHarness answers a harness, configured by config, that shows a list whose content
// is dragged, long enough never to end, of rows 20 by 20, and the window.
func newDraggedListHarness(t *testing.T, config *ui.Config) (*uitest.Harness[gameID], platform.Window) {
	t.Helper()
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, config)
	window := h.OpenWindow(windowSize)
	h.Declare(func(tree tree) {
		list := tree.Vertical().ID(scrollListID).ScrollY().DragScroll().MaxHeight(100)
		for row := range gameID(100) {
			list.Children(declarePanel(tree, red, 20, 20).ID(firstScrollRowID + row))
		}
		tree.Add(0, list)
	})
	h.Step()
	return h, window
}

func TestADragOfContentCancelsThePressAndCoastsOnItsRelease(t *testing.T) {
	h, window := newDraggedListHarness(t, &ui.Config{ScrollCoast: 100 * time.Millisecond})
	row := firstScrollRowID + 3
	h.Drag(row, platform.Point{Y: -30})
	expectKinds(t, h, "the drag", ui.InteractionDown, ui.InteractionCancel)
	expectScrolledTo(t, h, scrollListID, m.Vec2{Y: 30})
	if told := lastInteractions(h); told[1].ID != row {
		t.Errorf("the drag cancelled the press of %d, want %d", told[1].ID, row)
	}

	// Released, it goes on from the next update on.
	h.Drop()
	h.Step()
	expectScrolledTo(t, h, scrollListID, m.Vec2{Y: 30})
	h.Step()
	if position := findScrollPosition(t, h, scrollListID); position.Y <= 32 {
		t.Errorf("the list is at %v after the release, want it on its way", position)
	}

	// A press stops it and is told of to nobody.
	clickAt(h, window, 10, 50)
	expectKinds(t, h, "the press that stopped the coast")
	stopped := findScrollPosition(t, h, scrollListID)
	stepGlide(h)
	expectScrolledTo(t, h, scrollListID, stopped)
}

func TestAConfigSetsTheCoast(t *testing.T) {
	for _, test := range []struct {
		config *ui.Config
		// stepCount is how many Steps after the release the list moves, and no more.
		stepCount int
	}{
		{&ui.Config{ScrollCoast: 100 * time.Millisecond}, 6},
		{&ui.Config{}, 30},
		{&ui.Config{InstantScroll: true}, 0},
	} {
		h, _ := newDraggedListHarness(t, test.config)
		h.Drag(firstScrollRowID+3, platform.Point{Y: -30})
		h.Step()
		h.Drop()
		h.Step()
		stepCount := 0
		for range 40 {
			earlier := findScrollPosition(t, h, scrollListID)
			h.Step()
			if findScrollPosition(t, h, scrollListID) != earlier {
				stepCount++
			}
		}
		if stepCount != test.stepCount {
			t.Errorf("with %+v the list coasts for %d Steps, want %d", *test.config, stepCount, test.stepCount)
		}
	}
}

func TestDragScrollIsInspected(t *testing.T) {
	h, _ := newDraggedListHarness(t, nil)
	if !requireInspected(t, lastInspection(t, h), scrollListID).Declaration.DragScroll {
		t.Error("the list is inspected as one whose content is not dragged")
	}
}
