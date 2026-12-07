package platform_test

import (
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/headless"
)

// spawnWithHeadlessKeyboard spawns the fake, binding no windows, platform,
// the headless plugin, which binds its windows and on-screen keyboard, and
// the harness, and answers the harness and the keyboard.
func spawnWithHeadlessKeyboard(t *testing.T) (*harness, *headless.OnScreenKeyboard) {
	t.Helper()
	f := newFake()
	f.installWindows = false
	var keyboard *headless.OnScreenKeyboard
	configs := map[kernel.PluginName]any{
		headless.PluginName: &headless.Config{TakeOnScreenKeyboard: func(taken *headless.OnScreenKeyboard) { keyboard = taken }},
	}
	h := spawnWith(t, f, configs, headless.NewPlugin())
	return h, keyboard
}

func TestTheResourceShowsAndHidesTheBoundKeyboardAndAnswersTheAreaItCovers(t *testing.T) {
	h, keyboard := spawnWithHeadlessKeyboard(t)
	window := h.open(platform.WindowEntry{Title: "main"})
	field := platform.Rect{X: 40, Y: 600, Width: 300, Height: 32}
	var opened bool
	h.usingKeyboard(func(keyboard platform.WriteOnScreenKeyboard) { opened = keyboard.Show(window, field) })
	if !opened {
		t.Error("Show answered false, want the headless keyboard opened")
	}
	if got, shown := keyboard.ShownField(window); !shown || got != field {
		t.Errorf("ShownField = %v, %v, want %v, true", got, shown, field)
	}
	covered := platform.Rect{Y: 400, Width: 1280, Height: 320}
	keyboard.SetCoveredArea(window, covered)
	if got := h.coveredArea(window); got != covered {
		t.Errorf("CoveredArea = %v, want %v", got, covered)
	}
	h.usingKeyboard(func(keyboard platform.WriteOnScreenKeyboard) { keyboard.Hide(window) })
	if _, shown := keyboard.ShownField(window); shown {
		t.Error("the keyboard is shown after Hide")
	}
	if got := h.coveredArea(window); got != (platform.Rect{}) {
		t.Errorf("CoveredArea = %v after Hide, want it empty", got)
	}
}

func TestTheHeadlessKeyboardCoversNothingInAWindowItIsNotShownIn(t *testing.T) {
	h, keyboard := spawnWithHeadlessKeyboard(t)
	shownIn := h.open(platform.WindowEntry{Title: "shown in"})
	other := h.open(platform.WindowEntry{Title: "other"})
	covered := platform.Rect{Y: 400, Width: 1280, Height: 320}
	keyboard.SetCoveredArea(shownIn, covered)
	keyboard.SetCoveredArea(other, covered)
	if got := h.coveredArea(shownIn); got != (platform.Rect{}) {
		t.Errorf("CoveredArea = %v before Show, want it empty", got)
	}
	h.usingKeyboard(func(keyboard platform.WriteOnScreenKeyboard) { keyboard.Show(shownIn, platform.Rect{}) })
	if got := h.coveredArea(shownIn); got != covered {
		t.Errorf("CoveredArea of the window it is shown in = %v, want %v", got, covered)
	}
	if got := h.coveredArea(other); got != (platform.Rect{}) {
		t.Errorf("CoveredArea of the other window = %v, want it empty", got)
	}
}

func TestWithNoKeyboardBoundShowAnswersFalseAndNothingIsCovered(t *testing.T) {
	h := spawn(t, newFake())
	window := h.open(platform.WindowEntry{Title: "main"})
	opened := true
	h.usingKeyboard(func(keyboard platform.WriteOnScreenKeyboard) {
		opened = keyboard.Show(window, platform.Rect{X: 40, Y: 600, Width: 300, Height: 32})
		keyboard.Hide(window)
	})
	if opened {
		t.Error("Show answered true with no keyboard bound")
	}
	if got := h.coveredArea(window); got != (platform.Rect{}) {
		t.Errorf("CoveredArea = %v with no keyboard bound, want it empty", got)
	}
}
