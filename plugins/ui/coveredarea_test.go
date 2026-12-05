package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

// coveredPageID is the ID of the scroll area a test of what the on-screen keyboard covers declares.
const coveredPageID gameID = 10

// newCoveredHarness answers a harness of the screen declare declares, its window open with what
// lies below 140 covered while the on-screen keyboard is shown there, which scrolls at once.
func newCoveredHarness(t *testing.T, declare func(tree tree)) (*uitest.Harness[gameID], platform.Window) {
	t.Helper()
	plugin, keyboard := makeKeyboardPlugin()
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, &ui.Config{InstantScroll: true}, plugin)
	window := h.OpenWindow(windowSize)
	keyboard.SetCoveredArea(window, platform.Rect{Y: 140, Width: 320, Height: 100})
	h.Declare(declare)
	h.Step()
	return h, window
}

// startEditingCovered clicks the field with ID 1, which shows the on-screen keyboard, and steps
// again, so that the field is laid out with it shown.
func startEditingCovered(h *uitest.Harness[gameID]) {
	h.Click(1)
	h.Step()
	h.Step()
}

// The page shows 80 more of its content when scrolled.
func TestAnEditedFieldIsScrolledAboveTheOnScreenKeyboard(t *testing.T) {
	h, _ := newCoveredHarness(t, func(tree tree) {
		tree.Add(0, tree.Vertical(
			tree.NewElement().Height(160),
			tree.TextField(1, ui.TextParams{}).Width(100).Height(20),
			tree.NewElement().Height(100),
		).ID(coveredPageID).ScrollY().Height(200))
	})
	startEditingCovered(h)
	expectRect(t, h, 1, m.Rect{Y: 120, Width: 100, Height: 20})
	expectRect(t, h, coveredPageID, m.Rect{Width: 100, Height: 200})
}

func TestTheRootOfAnEditedFieldIsShiftedAboveTheOnScreenKeyboardUntilEditingEnds(t *testing.T) {
	h, window := newCoveredHarness(t, func(tree tree) {
		tree.Add(0, tree.Vertical(
			tree.Button(2).Width(100).Height(20),
			tree.TextField(1, ui.TextParams{}).Width(100).Height(20),
		).Top(180))
	})
	startEditingCovered(h)
	expectRect(t, h, 2, m.Rect{Y: 100, Width: 100, Height: 20})
	expectRect(t, h, 1, m.Rect{Y: 120, Width: 100, Height: 20})
	h.KeyboardMouse().PressKey(window, input.KeyEscape)
	h.KeyboardMouse().ReleaseKey(window, input.KeyEscape)
	h.Step()
	if id, isEditing := h.Editing(window); isEditing {
		t.Fatalf("%d is edited still", id)
	}
	expectRect(t, h, 2, m.Rect{Y: 180, Width: 100, Height: 20})
	expectRect(t, h, 1, m.Rect{Y: 200, Width: 100, Height: 20})
}

func TestARootThatCoversTheScreenIsNotShiftedAboveTheOnScreenKeyboard(t *testing.T) {
	h, _ := newCoveredHarness(t, func(tree tree) {
		tree.Add(0, tree.TextField(1, ui.TextParams{}).Width(100).Height(20).Top(200).CoverScreen())
	})
	startEditingCovered(h)
	expectRect(t, h, 1, m.Rect{Y: 200, Width: 100, Height: 20})
}

func TestAnEditedFieldClearOfTheOnScreenKeyboardMovesNothing(t *testing.T) {
	h, window := newCoveredHarness(t, func(tree tree) {
		tree.Add(0, tree.TextField(1, ui.TextParams{}).Width(100).Height(20).Top(100))
	})
	startEditingCovered(h)
	if _, isEditing := h.Editing(window); !isEditing {
		t.Fatal("the field clicked is not edited")
	}
	expectRect(t, h, 1, m.Rect{Y: 100, Width: 100, Height: 20})
}
