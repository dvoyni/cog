package ui_test

import (
	"slices"
	"strings"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

// declareBarredScrollList declares the scroll list, 50 wide, with a scrollbar 10 wide at its right:
// its thumb is 50 long, half the list, and a point of it is 2 of the list.
func declareBarredScrollList(tree tree) element {
	return declareScrollList(tree).Width(50).ScrollbarY(
		tree.ColorPanel(ui.ColorParams{Color: blue}).Width(10),
		tree.ColorPanel(ui.ColorParams{Color: red}).StateParams(ui.VisualStateFlagPressed, ui.ColorParams{Color: green}),
	)
}

// newBarredListHarness answers a harness that shows that list, and the window.
func newBarredListHarness(t *testing.T) (*uitest.Harness[gameID], platform.Window) {
	t.Helper()
	h, window := newWindowHarness(t)
	h.Declare(func(tree tree) { tree.Add(0, declareBarredScrollList(tree)) })
	h.Step()
	return h, window
}

func TestAThumbAndATrackScrollTheirList(t *testing.T) {
	h, window := newBarredListHarness(t)
	pressAt(h, window, 45, 10)
	h.KeyboardMouse().MovePointer(window, platform.Point{X: 45, Y: 11})
	h.Step()
	expectScrolledTo(t, h, scrollListID, m.Vec2{Y: 2})
	h.KeyboardMouse().MovePointer(window, platform.Point{X: 200, Y: 31})
	h.Step()
	expectScrolledTo(t, h, scrollListID, m.Vec2{Y: 42})
	h.KeyboardMouse().ReleaseKey(window, input.KeyMouseLeft)
	h.Step()
	expectScrolledTo(t, h, scrollListID, m.Vec2{Y: 42})

	pressAt(h, window, 45, 80)
	h.Step()
	expectScrolledTo(t, h, scrollListID, m.Vec2{Y: 100})
	h.KeyboardMouse().MovePointer(window, platform.Point{X: 45, Y: 50})
	h.Step()
	expectScrolledTo(t, h, scrollListID, m.Vec2{Y: 50})
}

// What a part holds is told of by its list's ID, and is no click of the list.
func TestWhatHappensToAPartIsNoneOfItsElements(t *testing.T) {
	var isClicked, hasPress, isHovered bool
	h, window := newWindowHarness(t, makeReadingPlugin(func(interactions interactions) {
		_, isPressed := interactions.Has(scrollListID, ui.InteractionDown, ui.ButtonLeft)
		_, isOn := interactions.Has(scrollListID, ui.InteractionHover, ui.ButtonNone)
		isClicked = isClicked || interactions.Clicked(scrollListID)
		hasPress = hasPress || isPressed
		isHovered = isHovered || isOn
	}))
	h.Declare(func(tree tree) { tree.Add(0, declareBarredScrollList(tree)) })
	h.Step()
	clickAt(h, window, 45, 10)
	h.Step()

	wanted := []ui.InteractionKind{ui.InteractionDown, ui.InteractionUp, ui.InteractionClick}
	if told := lastInteractions(h); !slices.Equal(findKinds(told), wanted) || told[2].ID != scrollListID || told[2].Part != ui.PartScrollbarYThumb {
		t.Errorf("told of %+v", told)
	}
	if isClicked || hasPress || isHovered {
		t.Errorf("the list is clicked: %v, pressed: %v, hovered: %v", isClicked, hasPress, isHovered)
	}
}

func TestAPressedThumbIsDrawnAsPressed(t *testing.T) {
	h, window := newBarredListHarness(t)
	pressAt(h, window, 45, 10)
	h.Step()

	inspection := lastInspection(t, h)
	for _, tree := range inspection.Trees {
		for index := range tree.Elements {
			element := &tree.Elements[index]
			if want := ui.VisualStateFlagHovered | ui.VisualStateFlagPressed; element.Part == ui.PartScrollbarYThumb && element.VisualStates != want {
				t.Errorf("the thumb is in %b, want %b", element.VisualStates, want)
			}
		}
	}
	if text := inspection.String(); !strings.Contains(text, "part scrollbar y thumb at (40, 0) 10×50") {
		t.Errorf("the inspection has no thumb:\n%s", text)
	}
}

func TestADragOfAThumbIsLostWithTheFocus(t *testing.T) {
	h, window := newBarredListHarness(t)
	pressAt(h, window, 45, 10)
	h.Step()
	h.SetFocused(window, false)
	expectKinds(t, h, "the focus lost", ui.InteractionCancel)
	h.KeyboardMouse().MovePointer(window, platform.Point{X: 45, Y: 40})
	h.Step()

	expectScrolledTo(t, h, scrollListID, m.Vec2{})
}

// A scrollbar shows no tooltip of its list's.
func TestATrackerCountsOnNoPart(t *testing.T) {
	var tracker ui.HoverTracker[gameID]
	h, window := newWindowHarness(t, makeReadingPlugin(func(interactions interactions) { tracker.Update(interactions, 0) }))
	h.Declare(func(tree tree) { tree.Add(0, declareBarredScrollList(tree).PaddingRight(20)) })
	h.Step()
	for x, want := range map[float32]bool{35: true, 45: false} {
		h.KeyboardMouse().MovePointer(window, platform.Point{X: x, Y: 10})
		h.Step()
		if tracker.Hovered(scrollListID) != want {
			t.Errorf("at %v the list is hovered: %v, want %v", x, !want, want)
		}
	}
}
