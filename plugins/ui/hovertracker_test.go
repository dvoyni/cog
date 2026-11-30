package ui_test

import (
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

// trackedDwell is the dwell the tests of a HoverTracker wait out, trackedUpdateTime the time
// they tell it has passed in each update, and trackedDwellUpdateCount how many updates the
// dwell takes after the one that finds the pointer somewhere.
const (
	trackedDwell            = 400 * time.Millisecond
	trackedUpdateTime       = 100 * time.Millisecond
	trackedDwellUpdateCount = 4
)

// trackedPanelCount is how many panels a trackedScreen's row has, with IDs from 0.
const trackedPanelCount gameID = 5

// sceneID is the ID of a trackedScreen's scene.
const sceneID gameID = 20

// hoverTracking is a tracker that is told of every update.
type hoverTracking struct {
	t       *testing.T
	tracker ui.HoverTracker[gameID]
	// fallback and fallbackPosition are what the tracker is given before each update.
	fallback         string
	fallbackPosition m.Vec2
}

// makePlugin answers the plugin that tells the tracker.
func (h *hoverTracking) makePlugin() kernel.Plugin {
	return makeReadingPlugin(func(interactions interactions) {
		h.tracker.SetFallbackTooltip(h.fallback, h.fallbackPosition)
		h.tracker.Update(interactions, trackedUpdateTime)
	})
}

// expectHovered fails the test unless the elements hovered are those with the IDs want.
func (h *hoverTracking) expectHovered(situation string, want ...gameID) {
	h.t.Helper()
	var hovered []gameID
	for id := range sceneID + 1 {
		if h.tracker.Hovered(id) {
			hovered = append(hovered, id)
		}
	}
	if !slices.Equal(hovered, want) {
		h.t.Errorf("%s: %v are hovered, want %v", situation, hovered, want)
	}
}

// expectFallback fails the test unless the fallback's tooltip shown is want, where it was
// set last, or none for an empty want.
func (h *hoverTracking) expectFallback(situation, want string) {
	h.t.Helper()
	wantPosition := h.fallbackPosition
	if want == "" {
		wantPosition = m.Vec2{}
	}
	if text, position := h.tracker.FallbackTooltip(); text != want || position != wantPosition {
		h.t.Errorf("%s: the fallback's tooltip is %q at %v, want %q at %v", situation, text, position, want, wantPosition)
	}
}

// trackedScreen is a screen of a row of panels that touch each other and, apart from them, a
// scene, with a tracker.
type trackedScreen struct {
	*uitest.Harness[gameID]
	hoverTracking
	window platform.Window
}

// newTrackedScreen answers a trackedScreen laid out, the pointer on nothing and its tracker's
// dwell set.
func newTrackedScreen(t *testing.T, dwell time.Duration) *trackedScreen {
	t.Helper()
	s := &trackedScreen{hoverTracking: hoverTracking{t: t, tracker: ui.HoverTracker[gameID]{Dwell: dwell}}}
	s.Harness, s.window = newWindowHarness(t, s.makePlugin())
	s.Declare(func(tree tree) {
		row := tree.Horizontal()
		for id := range trackedPanelCount {
			row.Children(declarePanel(tree, red, 20, 20).ID(id))
		}
		tree.Add(0, row, declarePanel(tree, green, 100, 100).ID(sceneID).Top(100))
	})
	s.Step()
	return s
}

// rest has the pointer rest on id for updateCount updates.
func (s *trackedScreen) rest(id gameID, updateCount int) {
	s.t.Helper()
	s.Hover(id)
	s.stay(updateCount)
}

// leave has the pointer leave everything, for an update.
func (s *trackedScreen) leave() {
	s.t.Helper()
	s.KeyboardMouse().MovePointer(s.window, platform.Point{X: 300, Y: 50})
	s.Step()
}

// stay has updateCount updates pass.
func (s *trackedScreen) stay(updateCount int) {
	s.t.Helper()
	for range updateCount {
		s.Step()
	}
}

// v1's TestHoverTrackerReportsImmediatelyWithoutDwell. v1's tracker trailed the pointer by a
// frame.
func TestATrackerWithNoDwellAnswersInTheUpdateThePointerComesIn(t *testing.T) {
	s := newTrackedScreen(t, 0)
	s.expectHovered("at first")
	s.rest(3, 1)
	s.expectHovered("on it", 3)
	// The zero ID is one like any other.
	s.rest(0, 1)
	s.expectHovered("on another", 0)
	s.leave()
	s.expectHovered("off it")
}

// v1's TestHoverTrackerWaitsOutDwell.
func TestATrackerWaitsOutItsDwell(t *testing.T) {
	s := newTrackedScreen(t, trackedDwell)
	s.rest(1, trackedDwellUpdateCount)
	s.expectHovered("before the dwell is over")
	s.stay(1)
	s.expectHovered("once it is", 1)
	s.stay(1)
	s.expectHovered("staying", 1)
}

// v1's TestHoverTrackerSwitchesInstantlyOnceShown.
func TestATrackerThatShowsAnElementShowsTheNextAtOnce(t *testing.T) {
	s := newTrackedScreen(t, trackedDwell)
	s.rest(1, trackedDwellUpdateCount+1)
	s.rest(2, 1)
	s.expectHovered("on the next", 2)
}

// v1's TestHoverTrackerRestartsDwellAfterLeavingEverything.
func TestATrackerWaitsAgainOnceThePointerHasLeftEverything(t *testing.T) {
	s := newTrackedScreen(t, trackedDwell)
	s.rest(1, trackedDwellUpdateCount+1)
	s.leave()
	s.expectHovered("off it")
	s.rest(1, trackedDwellUpdateCount)
	s.expectHovered("on it again")
	s.stay(1)
	s.expectHovered("once the dwell is over", 1)
}

// v1's TestHoverTrackerDoesNotAccumulateAcrossASweep.
func TestASweepAddsUpToNoDwell(t *testing.T) {
	s := newTrackedScreen(t, trackedDwell)
	for id := range trackedPanelCount {
		s.rest(id, 2)
		s.expectHovered("in the sweep")
	}
}

// v1's TestHoverTrackerElementDwellIgnoresPointerMovement.
func TestAnElementsDwellCountsWhileThePointerMovesOnIt(t *testing.T) {
	s := newTrackedScreen(t, trackedDwell)
	for count := range trackedDwellUpdateCount + 1 {
		at := platform.Point{X: 10 + float32(count), Y: 150}
		s.KeyboardMouse().MovePointer(s.window, at)
		s.fallbackPosition = m.Vec2(at)
		s.Step()
	}
	s.expectHovered("moved on it", sceneID)
}

// v1's TestHoverTrackerWaitsOutDwellOnAFallback.
func TestATrackerWaitsOutItsDwellOnAFallback(t *testing.T) {
	s := newTrackedScreen(t, trackedDwell)
	s.fallback = "pikeman"
	s.fallbackPosition = m.Vec2{X: 12, Y: 34}
	s.stay(trackedDwellUpdateCount)
	s.expectFallback("before the dwell is over", "")
	s.stay(1)
	s.expectFallback("once it is", "pikeman")
}

// v1's TestHoverTrackerFallbackOutranksAnElement and
// TestHoverTrackerClearsTheFallbackOnAnEmptyText.
func TestAFallbackGoesBeforeTheElementUnderThePointer(t *testing.T) {
	s := newTrackedScreen(t, 0)
	s.fallback = "pikeman"
	s.fallbackPosition = m.Vec2{X: 12, Y: 34}
	s.rest(sceneID, 1)
	s.expectHovered("with a fallback")
	s.expectFallback("with a fallback", "pikeman")

	s.fallback = ""
	s.stay(1)
	s.expectHovered("with none", sceneID)
	s.expectFallback("with none", "")
}

// v1's TestHoverTrackerFallbackFollowsThePointer.
func TestAFallbackShownIsWhereItWasSetLast(t *testing.T) {
	s := newTrackedScreen(t, trackedDwell)
	s.fallback = "pikeman"
	s.stay(trackedDwellUpdateCount + 1)
	s.expectFallback("at rest", "pikeman")

	s.fallbackPosition = m.Vec2{X: 3, Y: 4}
	s.tracker.SetFallbackTooltip(s.fallback, s.fallbackPosition)
	s.expectFallback("moved since the update", "pikeman")
	s.stay(1)
	s.expectFallback("in the update after", "pikeman")
}

// v1's TestHoverTrackerSwitchesFallbacksInstantlyOnceShown.
func TestATrackerThatShowsAFallbackShowsTheNextAtOnce(t *testing.T) {
	s := newTrackedScreen(t, trackedDwell)
	s.fallback = "pikeman"
	s.stay(trackedDwellUpdateCount + 1)
	s.fallback = "voivode"
	s.fallbackPosition = m.Vec2{X: 3, Y: 4}
	s.stay(1)
	s.expectFallback("on the next", "voivode")
}

func TestFallbacksOneAfterAnotherAddUpToNoDwell(t *testing.T) {
	s := newTrackedScreen(t, trackedDwell)
	for _, fallback := range []string{"pikeman", "voivode", "pikeman", "voivode"} {
		s.fallback = fallback
		s.stay(2)
		s.expectFallback("in the sweep", "")
	}
}

// v1's TestHoverTrackerFallbackDwellsAfterAnElement.
func TestTheTimeOnAnElementSparesAFallbackNoDwell(t *testing.T) {
	s := newTrackedScreen(t, trackedDwell)
	s.rest(sceneID, 10)
	s.fallback = "pikeman"
	s.stay(1)
	s.expectHovered("as it comes")
	s.expectFallback("as it comes", "")
	s.stay(trackedDwellUpdateCount - 1)
	s.expectFallback("before the dwell is over", "")
	s.stay(1)
	s.expectFallback("once it is", "pikeman")
}

// v1's TestHoverTrackerElementDwellsAfterAFallback.
func TestTheTimeOnAFallbackSparesAnElementNoDwell(t *testing.T) {
	s := newTrackedScreen(t, trackedDwell)
	s.fallback = "pikeman"
	s.rest(sceneID, trackedDwellUpdateCount+1)
	s.expectFallback("once the dwell is over", "pikeman")
	s.fallback = ""
	s.rest(1, trackedDwellUpdateCount)
	s.expectHovered("on an element")
	s.expectFallback("on an element", "")
	s.stay(1)
	s.expectHovered("once the dwell is over again", 1)
}

// v1's TestHoverTrackerFallbackDwellNeedsAStillPointer.
func TestAFallbacksDwellCountsOnlyWhileItsPositionStays(t *testing.T) {
	s := newTrackedScreen(t, trackedDwell)
	s.fallback = "pikeman"
	for x := range 10 {
		s.fallbackPosition.X = float32(x)
		s.Step()
	}
	s.expectFallback("moving", "")
	s.stay(trackedDwellUpdateCount - 1)
	s.expectFallback("at rest, before the dwell is over", "")
	s.stay(1)
	s.expectFallback("once it is", "pikeman")
}

// unusedFocus are interactions of focus not in use.
type unusedFocus struct{ ui.Interactions[string] }

func (unusedFocus) FocusInUse() (string, bool) { return "", false }

func TestAFallbackIsNotTheElementItsTextNames(t *testing.T) {
	var tracker ui.HoverTracker[string]
	tracker.SetFallbackTooltip("button", m.Vec2{})
	tracker.Update(unusedFocus{}, 0)

	text, _ := tracker.FallbackTooltip()
	if isHovered := tracker.Hovered("button"); text != "button" || isHovered {
		t.Errorf("the fallback's tooltip is %q, and the element is hovered: %v", text, isHovered)
	}
}

// trackedNavigator is a navigator with a tracker.
type trackedNavigator struct {
	*navigator
	hoverTracking
}

// newTrackedNavigator answers a trackedNavigator whose tracker's dwell is set.
func newTrackedNavigator(t *testing.T, uiConfig *ui.Config) *trackedNavigator {
	t.Helper()
	n := &trackedNavigator{hoverTracking: hoverTracking{t: t, tracker: ui.HoverTracker[gameID]{Dwell: trackedDwell}}}
	n.navigator = newNavigator(t, uiConfig, n.makePlugin())
	return n
}

// tapRight taps the d-pad's right, and an update passes.
func (n *trackedNavigator) tapRight() {
	n.tap(n.slot, input.KeyGamepadDpadRight)
	n.Step()
}

// stay has updateCount updates pass.
func (n *trackedNavigator) stay(updateCount int) {
	for range updateCount {
		n.Step()
	}
}

// What has focus is another element than the one the pointer is on, all along.
func TestATrackerCountsOnWhatHasFocusWhileItsLookShowsAndOnThePointersElementOtherwise(t *testing.T) {
	const pointedID gameID = 6
	n := newTrackedNavigator(t, nil)
	n.Hover(pointedID)
	n.stay(trackedDwellUpdateCount)
	n.expectHovered("before the dwell is over")
	n.stay(1)
	n.expectHovered("on the pointer's", pointedID)

	// The first press only shows the look. Straight from one to the other, the other shows at
	// once.
	n.tapRight()
	n.expectFocused(1)
	n.expectHovered("as the look shows", 1)
	n.stay(3)
	n.expectHovered("the pointer staying", 1)
	n.tapRight()
	n.expectHovered("as focus moves", 2)

	n.KeyboardMouse().MovePointer(n.window, platform.Point{X: 10*float32(pointedID) - 4, Y: 5})
	n.Step()
	n.expectHovered("as the pointer moves on its element", pointedID)
	if shown := n.findShown(); len(shown) != 0 {
		t.Errorf("focus shows on %v, want it hidden", shown)
	}
}

// Though the look always shows.
func TestWhereTheLookAlwaysShowsATrackerCountsOnWhicheverWasUsedLast(t *testing.T) {
	const pointedID gameID = 6
	n := newTrackedNavigator(t, &ui.Config{AlwaysShowFocus: true})
	n.stay(2 * trackedDwellUpdateCount)
	n.expectHovered("with neither used")
	n.Hover(pointedID)
	n.stay(trackedDwellUpdateCount + 1)
	n.expectHovered("with the pointer used", pointedID)
	n.tapRight()
	n.expectHovered("with navigation used", 2)
	n.Hover(pointedID + 1)
	n.Step()
	n.expectHovered("with the pointer used again", pointedID+1)
}

func TestATrackerWaitsOutItsDwellOnWhatHasFocus(t *testing.T) {
	n := newTrackedNavigator(t, &ui.Config{AlwaysShowFocus: true})
	for range 4 {
		n.tapRight()
		n.stay(1)
		n.expectHovered("in a sweep")
	}
	n.stay(trackedDwellUpdateCount - 2)
	n.expectHovered("before the dwell is over")
	n.stay(1)
	n.expectHovered("once it is", 5)

	// Nothing focused is nothing rested on.
	n.focusing = append(n.focusing, func(tree tree) { tree.ClearFocus() })
	n.stay(2)
	n.expectHovered("once nothing has focus")
}

// A fallback is the pointer's, which is left on it.
func TestWhatHasFocusGoesBeforeAFallbackWhileItsLookShows(t *testing.T) {
	n := newTrackedNavigator(t, nil)
	n.fallback = "pikeman"
	n.KeyboardMouse().MovePointer(n.window, platform.Point{X: 100, Y: 100})
	n.stay(trackedDwellUpdateCount + 1)
	n.expectFallback("with the look hidden", n.fallback)

	n.tapRight()
	n.stay(trackedDwellUpdateCount - 1)
	n.expectHovered("before the dwell is over again")
	n.stay(1)
	n.expectHovered("once it is", 1)
	n.expectFallback("once the dwell is over", "")

	n.KeyboardMouse().MovePointer(n.window, platform.Point{X: 101, Y: 100})
	n.stay(trackedDwellUpdateCount + 1)
	n.expectHovered("once the pointer moves")
	n.expectFallback("once the pointer moves", n.fallback)
}

// An anchor beside a panel, in a box as large as both, has its tooltip lie over the panel
// below.
func TestATooltipShownAfterTheDwellResizesNothingAndTakesNoPointer(t *testing.T) {
	const anchorID, besideID, rowID, belowID, tooltipID gameID = 1, 2, 3, 4, 5
	tracker := ui.HoverTracker[gameID]{Dwell: trackedDwell}
	h, _ := newWindowHarness(t, makeReadingPlugin(func(interactions interactions) {
		tracker.Update(interactions, trackedUpdateTime)
	}))
	h.Declare(func(tree tree) {
		anchor := tree.Button(anchorID, tree.Label(ui.TextParams{Text: "anchor"}))
		if tracker.Hovered(anchorID) {
			ui.WithFloating(anchor, tree.Vertical(
				tree.Label(ui.TextParams{Text: sentence, WordWrapping: true}),
			).ID(tooltipID).IgnoreHitTest().MaxWidth(120).TopRel(1).AlignX(ui.AlignCenter).StayOnScreen().Layer(1))
		}
		tree.Add(0, tree.Vertical(
			tree.Horizontal(anchor, declarePanel(tree, red, 20, 20).ID(besideID)).ID(rowID),
			declarePanel(tree, red, 100, 40).ID(belowID),
		))
	})
	h.Step()
	rects := make(map[gameID]m.Rect)
	for _, id := range []gameID{anchorID, rowID, besideID, belowID} {
		rects[id], _ = h.Rect(id)
	}
	h.Hover(anchorID)
	for range trackedDwellUpdateCount {
		h.Step()
	}
	if _, found := h.Rect(tooltipID); found {
		t.Error("the tooltip shows before the dwell is over")
	}

	h.Step()

	tooltip, _ := h.Rect(tooltipID)
	if below := rects[belowID]; tooltip.Width != 120 || tooltip.Y != rects[anchorID].Max().Y || !tooltip.Contains(below.Center()) {
		t.Errorf("the tooltip lies at %+v, want it 120 wide under %+v, over the middle of %+v", tooltip, rects[anchorID], below)
	}
	for id, rect := range rects {
		expectRect(t, h, id, rect)
	}
	// Hover fails the test where the tooltip would get it.
	h.Hover(belowID)
	h.Step()
	if !tracker.Hovered(belowID) {
		t.Error("the panel under the tooltip is not hovered")
	}
}
