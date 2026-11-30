package ui_test

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

// expectTold fails t unless the next update tells of the kinds want, of the element with ID
// 1, and its frame draws color alone, as the situation is.
func expectTold(t *testing.T, h *uitest.Harness[gameID], situation string, color m.Color, want ...ui.InteractionKind) {
	t.Helper()
	h.Step()
	updates := h.Interactions()
	told := updates[len(updates)-1]
	if !slices.Equal(findKinds(told), want) || slices.ContainsFunc(told, func(told interaction) bool { return told.ID != 1 }) {
		t.Errorf("%s: told of %+v, want %v", situation, told, want)
	}
	if colors := frameColors(lastFrame(t, h)); !slices.Equal(colors, []m.Color{color}) {
		t.Errorf("%s: drew %v, want %v", situation, colors, color)
	}
}

// declareHoverScreen declares the state panel, with ID 1.
func declareHoverScreen(tree tree) { tree.Add(0, declareStatePanel(tree).ID(1)) }

// v1's TestPluginProcessesAndClearsEveryUpdate among them.
func TestHoveringIsToldOfAndShownInTheUpdateThePointerMovesIn(t *testing.T) {
	var hasHover, hasLeftHover bool
	h, window := newWindowHarness(t, makeReadingPlugin(func(interactions interactions) {
		_, hasHover = interactions.Has(1, ui.InteractionHover, ui.ButtonNone)
		_, hasLeftHover = interactions.Has(1, ui.InteractionHover, ui.ButtonLeft)
	}))
	h.Declare(declareHoverScreen)
	expectTold(t, h, "at first", red)
	h.Hover(1)
	expectTold(t, h, "on it", green, ui.InteractionIn, ui.InteractionHover)
	if !hasHover || hasLeftHover {
		t.Errorf("on it, Has answers %v for no button and %v for the left one", hasHover, hasLeftHover)
	}
	expectTold(t, h, "staying", green, ui.InteractionHover)
	h.KeyboardMouse().MovePointer(window, platform.Point{X: 200, Y: 200})
	expectTold(t, h, "off it", red, ui.InteractionOut)
	expectTold(t, h, "after it", red)
	if hasHover {
		t.Error("off it, Has answers it is hovered")
	}
}

// The pointer does not move: what is under it changes. It is shown in the update that lays it
// out, and told of by the next.
func TestWhatIsLaidOutUnderAStillPointerLooksHoveredAtOnceAndIsToldOfNext(t *testing.T) {
	left := float32(100)
	isDisabled := false
	h, window := newWindowHarness(t)
	h.Declare(func(tree tree) {
		panel := declareStatePanel(tree).ID(1).Left(left)
		if isDisabled {
			panel.State(ui.VisualStateFlagDisabled, 0)
		}
		tree.Add(0, panel)
	})
	h.KeyboardMouse().MovePointer(window, platform.Point{X: 5, Y: 5})
	expectTold(t, h, "beside it", red)

	left = 0
	expectTold(t, h, "as it moves under the pointer", green)
	expectTold(t, h, "the update after", green, ui.InteractionIn, ui.InteractionHover)

	isDisabled = true
	expectTold(t, h, "as it is disabled", red, ui.InteractionHover)
	expectTold(t, h, "once disabled", red, ui.InteractionOut)
	expectTold(t, h, "after it", red)

	isDisabled = false
	expectTold(t, h, "as it is enabled", green)
	expectTold(t, h, "once enabled", green, ui.InteractionIn, ui.InteractionHover)

	left = 100
	expectTold(t, h, "as it moves away", red, ui.InteractionHover)
	expectTold(t, h, "once away", red, ui.InteractionOut)
}

// A pointer the game hides, one whose cursor is locked and one out of the window are over
// nothing.
func TestAPointerTheInterfaceDoesNotHaveHoversNothing(t *testing.T) {
	var window platform.Window
	isHidden := false
	isLocked := false
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, nil,
		makeLockingPlugin(&isLocked),
		makeHidingPlugin(&window, &isHidden),
	)
	window = h.OpenWindow(windowSize)
	h.Declare(declareHoverScreen)
	h.Step()
	arrive := []ui.InteractionKind{ui.InteractionIn, ui.InteractionHover}
	h.Hover(1)
	expectTold(t, h, "on it", green, arrive...)

	isHidden = true
	h.Step()
	expectTold(t, h, "hidden", red, ui.InteractionOut)
	isHidden = false
	h.Step()
	h.Hover(1)
	expectTold(t, h, "shown again", green, arrive...)

	isLocked = true
	expectTold(t, h, "locked", red, ui.InteractionOut)
	isLocked = false
	expectTold(t, h, "unlocked", green, arrive...)

	h.KeyboardMouse().MovePointerOut()
	expectTold(t, h, "out of the window", red, ui.InteractionOut)
	h.Hover(1)
	expectTold(t, h, "back in it", green, arrive...)
}

func TestTheLastOfAClosedWindowsPointerIsThatItLeavesWhatItIsOn(t *testing.T) {
	var window platform.Window
	isClosing := false
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, nil, makeClosingPlugin(&window, &isClosing))
	h.OpenWindow(windowSize)
	window = h.OpenWindow(windowSize)
	h.Declare(func(tree tree) {
		tree.SetCamera(canvas.Camera{Window: window, Pivot: topLeft})
		declareHoverScreen(tree)
	})
	h.Step()
	h.Hover(1)
	h.Step()

	isClosing = true
	h.Step()
	isClosing = false
	for range 3 {
		h.Step()
	}
	kinds := slices.Compact(findKinds(slices.Concat(h.Interactions()...)))
	if !slices.Equal(kinds, []ui.InteractionKind{ui.InteractionIn, ui.InteractionHover, ui.InteractionOut}) {
		t.Errorf("told of %v, want it left once", kinds)
	}
}

func TestATreeOnATextureIsNeverHovered(t *testing.T) {
	var texture render.Texture
	h, window := newWindowHarness(t, makeTextureMaker(&texture))
	h.Declare(func(tree tree) {
		tree.SetCamera(canvas.Camera{Texture: texture, Pivot: topLeft})
		declareHoverScreen(tree)
	})
	h.Step()
	h.Step()
	h.KeyboardMouse().MovePointer(window, platform.Point{X: 5, Y: 5})

	expectTold(t, h, "over where it would be in the window", red)
}
