package ui_test

import (
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

// makeInteractionsPlugin answers a plugin that does change to how the pointer's presses are
// read as each update reacts, change being nil where it does nothing.
func makeInteractionsPlugin(change *func(interactions ui.WriteInteractions[gameID])) kernel.Plugin {
	return testPlugin{name: "interactions", init: func(configurator *kernel.Configurator) {
		joinReacting(configurator, configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, handle kernel.Write[interactions]) kernel.NoResult {
			if *change != nil {
				(*change)(ui.ElevateInteractions(handle))
				*change = nil
			}
			return kernel.NoResult{}
		}), kernel.NoArg{})
	}}
}

// expectLongPress fails t unless the hold of the left button, pressed in the next update, is a
// long press six updates later, 100 ms, and its release then is no click.
func expectLongPress(t *testing.T, h *uitest.Harness[gameID], situation string) {
	t.Helper()
	expectKinds(t, h, situation+", pressed", ui.InteractionDown)
	for range 5 {
		expectKinds(t, h, situation+", held")
	}
	expectKinds(t, h, situation+", held for the time", ui.InteractionLongPress)
	expectKinds(t, h, situation+", held on")
	h.Drop()
	expectKinds(t, h, situation+", released", ui.InteractionUp)
}

func TestAHoldKeptStillForTheConfigsLongPressTimeIsALongPressAndNoClick(t *testing.T) {
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, &ui.Config{LongPressTime: 90 * time.Millisecond})
	h.OpenWindow(windowSize)
	h.Declare(declareDragScreen)
	h.Step()
	h.Drag(2, platform.Point{X: 3})
	expectLongPress(t, h, "moved within the threshold")

	expectConfigPanics(t, map[string]ui.Config{"below zero": {LongPressTime: -1}})
}

func TestWithNoLongPressTimeAHoldIsClickedHoweverLongItIs(t *testing.T) {
	h := newHarness(t)
	h.Declare(declareDragScreen)
	h.Step()
	h.Drag(2, platform.Point{})
	for range 60 {
		h.Step()
	}
	h.Drop()
	expectKinds(t, h, "released", ui.InteractionUp, ui.InteractionClick)
}

// The update the change is made in has applied its input already.
func TestTheDragThresholdAndTheLongPressTimeChangedWhileRunningHoldFromTheNextUpdate(t *testing.T) {
	var change func(interactions ui.WriteInteractions[gameID])
	h := newHarness(t, makeInteractionsPlugin(&change))
	h.Declare(declareDragScreen)
	h.Step()

	change = func(interactions ui.WriteInteractions[gameID]) {
		interactions.SetDragThreshold(20)
		interactions.SetLongPressTime(90 * time.Millisecond)
	}
	h.Drag(1, platform.Point{X: 15})
	expectKinds(t, h, "dragged as they change", ui.InteractionDown, ui.InteractionDragStart, ui.InteractionDrag)
	h.Drop()
	expectKinds(t, h, "dropped", ui.InteractionDragEnd, ui.InteractionUp)

	h.Drag(1, platform.Point{X: 15})
	expectLongPress(t, h, "moved within the threshold changed")

	change = func(interactions ui.WriteInteractions[gameID]) {
		interactions.SetDragThreshold(0)
		interactions.SetLongPressTime(0)
	}
	h.Step()
	h.Drag(1, platform.Point{X: 15})
	expectKinds(t, h, "dragged once they are back", ui.InteractionDown, ui.InteractionDragStart, ui.InteractionDrag)
	h.Drop()
	expectKinds(t, h, "dropped", ui.InteractionDragEnd, ui.InteractionUp)

	h.Drag(2, platform.Point{})
	for range 60 {
		h.Step()
	}
	h.Drop()
	expectKinds(t, h, "held long with no long-press time", ui.InteractionUp, ui.InteractionClick)
}
