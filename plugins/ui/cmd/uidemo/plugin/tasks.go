package plugin

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
)

// update is Handlers.Update: after in, it schedules platform's pump and then
// ProcessInput, and returns the latter's job.
func update(ex *kernel.Executor, in kernel.JobHandle, event metronome.UpdateEvent, processEvents, processInput *kernel.Task[kernel.NoArg, kernel.NoResult]) (metronome.UpdateEvent, kernel.JobHandle) {
	pumped := ex.Schedule(processEvents, kernel.NoArg{}, in).Handle()
	return event, ex.Schedule(processInput, kernel.NoArg{}, pumped).Handle()
}

// declareOnEvent is Handlers.Declare and, of declareInspectionTask,
// Handlers.DeclareInspection: after Ready, it schedules declareTask, and returns its job
// joined with in.
func declareOnEvent(ex *kernel.Executor, in kernel.JobHandle, event ui.DeclareEvent, declareTask *kernel.Task[kernel.NoArg, kernel.NoResult]) (ui.DeclareEvent, kernel.JobHandle) {
	return event, ex.Join(in, ex.Schedule(declareTask, kernel.NoArg{}, event.Ready).Handle())
}

// reactOnEvent is Handlers.React: after Ready, it schedules reactTask with the beat, and
// returns its job joined with in.
func reactOnEvent(ex *kernel.Executor, in kernel.JobHandle, event ui.ReactEvent, reactTask *kernel.Task[metronome.Beat, kernel.NoResult]) (ui.ReactEvent, kernel.JobHandle) {
	return event, ex.Join(in, ex.Schedule(reactTask, event.Beat, event.Ready).Handle())
}

// react notes the time passed, which beat tells, and what the player did on the screen shown,
// and has ui read the pointer's presses as a finger's, with long presses and a wider drag
// threshold, from the next update on while the drags screen is played as by touch, and as a
// mouse's otherwise.
func react(_ *kernel.Kernel, beat metronome.Beat, shown kernel.Read[*screen], interactions kernel.Write[ui.Interactions[ElementID]], stateHandle kernel.Write[*demoState]) kernel.NoResult {
	state := stateHandle.Get()
	state.timePassed = beat.Delta + beat.Lost
	if react := shown.Get().react; react != nil {
		react(state, interactions.Get())
	}
	tuned := ui.ElevateInteractions(interactions)
	if state.drags.isTouch {
		tuned.SetDragThreshold(touchDragThreshold)
		tuned.SetLongPressTime(touchLongPressTime)
	} else {
		tuned.SetDragThreshold(0)
		tuned.SetLongPressTime(0)
	}
	return kernel.NoResult{}
}

// bindKeysOnOpen is Handlers.BindKeys: after in, it schedules bindKeysTask, and returns its
// job.
func bindKeysOnOpen(ex *kernel.Executor, in kernel.JobHandle, event platform.WindowOpenedEvent, bindKeysTask *kernel.Task[kernel.NoArg, kernel.NoResult]) (platform.WindowOpenedEvent, kernel.JobHandle) {
	return event, ex.Schedule(bindKeysTask, kernel.NoArg{}, in).Handle()
}

// bindKeys has the keyboard play as a gamepad, its arrows as the d-pad, W, A, S and D as the
// left stick and I, J, K and L as the right one, Page Up and Page Down as the triggers, and
// Enter and Escape as the buttons that mean yes and no. It has Tab and Backspace, and the
// shoulder buttons, move focus to the next element and the previous, and the triggers scroll by
// a page. While a text field is edited the keys bound to cancel or to the next or the previous
// element do so alone, as Escape and Tab here, and Backspace, which edits, deletes.
func bindKeys(_ *kernel.Kernel, _ kernel.NoArg, focusKeys kernel.Write[ui.FocusKeys], keyboardGamepad kernel.Write[input.KeyboardGamepad]) kernel.NoResult {
	keyboard := input.ElevateKeyboardGamepad(keyboardGamepad)
	keys := ui.ElevateFocusKeys(focusKeys)
	keyboard.MapButton(input.KeyUp, input.KeyGamepadDpadUp)
	keyboard.MapButton(input.KeyDown, input.KeyGamepadDpadDown)
	keyboard.MapButton(input.KeyLeft, input.KeyGamepadDpadLeft)
	keyboard.MapButton(input.KeyRight, input.KeyGamepadDpadRight)
	keyboard.MapButton(input.KeyEnter, input.KeyGamepadSouth)
	keyboard.MapButton(input.KeyEscape, input.KeyGamepadEast)
	keyboard.MapStick(input.KeyW, input.LeftStickUp)
	keyboard.MapStick(input.KeyS, input.LeftStickDown)
	keyboard.MapStick(input.KeyA, input.LeftStickLeft)
	keyboard.MapStick(input.KeyD, input.LeftStickRight)
	keyboard.MapStick(input.KeyI, input.RightStickUp)
	keyboard.MapStick(input.KeyK, input.RightStickDown)
	keyboard.MapStick(input.KeyJ, input.RightStickLeft)
	keyboard.MapStick(input.KeyL, input.RightStickRight)
	keyboard.MapButton(input.KeyPageUp, input.KeyGamepadLeftTrigger)
	keyboard.MapButton(input.KeyPageDown, input.KeyGamepadRightTrigger)
	keys.SetKeys(ui.NavigationPageUp, input.KeyGamepadLeftTrigger)
	keys.SetKeys(ui.NavigationPageDown, input.KeyGamepadRightTrigger)
	keys.SetKeys(ui.NavigationNext, input.KeyTab, input.KeyGamepadRightShoulder)
	keys.SetKeys(ui.NavigationPrevious, input.KeyBackspace, input.KeyGamepadLeftShoulder)
	return kernel.NoResult{}
}

// declare declares the screen shown over the demo's background, which covers the whole
// screen while the screen's own roots lie inside the safe area, making the demo's materials
// the first time.
func declare(_ *kernel.Kernel, _ kernel.NoArg, tree ui.Tree[ElementID], shown kernel.Read[*screen], stateHandle kernel.Write[*demoState], assets canvas.Assets) kernel.NoResult {
	state := stateHandle.Get()
	state.materials.makeOnce(assets)
	tree.Add(0, declarePanel(tree, backgroundColor).Fill().CoverScreen().IgnoreHitTest())
	shown.Get().declare(tree, state)
	return kernel.NoResult{}
}

// closeWindowOnRequest is Handlers.CloseWindow: after in, it schedules
// closeWindowTask with the window to close, and returns its job.
func closeWindowOnRequest(ex *kernel.Executor, in kernel.JobHandle, event platform.CloseRequestedEvent, closeWindowTask *kernel.Task[platform.Window, kernel.NoResult]) (platform.CloseRequestedEvent, kernel.JobHandle) {
	return event, ex.Schedule(closeWindowTask, event.Window, in).Handle()
}

// closeWindow closes window.
func closeWindow(_ *kernel.Kernel, window platform.Window, manager kernel.Write[*platform.WindowManager]) kernel.NoResult {
	manager.Get().Close(window)
	return kernel.NoResult{}
}

// quit is Handlers.Quit: it terminates supervisor, unless there is none.
func quit(in kernel.JobHandle, event platform.WindowClosedEvent, supervisor *kernel.Supervisor) (platform.WindowClosedEvent, kernel.JobHandle) {
	if supervisor != nil {
		supervisor.Terminate()
	}
	return event, in
}

// readInspectionOnEvent is Handlers.ReadInspection: after in, it schedules
// readInspectionTask with event, and returns its job.
func readInspectionOnEvent(ex *kernel.Executor, in kernel.JobHandle, event ui.InspectedEvent, readInspectionTask *kernel.Task[ui.InspectedEvent, kernel.NoResult]) (ui.InspectedEvent, kernel.JobHandle) {
	return event, ex.Schedule(readInspectionTask, event, in).Handle()
}

// declareInspection asks for an inspection of the inspection screen, and declares the last
// one's text, in a tree that comes after the screen's. On another screen it does nothing.
func declareInspection(_ *kernel.Kernel, _ kernel.NoArg, tree ui.Tree[ElementID], shown kernel.Read[*screen], stateHandle kernel.Read[*demoState], inspector ui.Inspector[ElementID]) kernel.NoResult {
	if shown.Get().name == inspectionScreenName {
		inspector.RequestInspection()
		declareInspectedText(tree, stateHandle.Get().inspectedText)
	}
	return kernel.NoResult{}
}

// readInspection keeps the text of the inspected frame's first tree that shows anything,
// the screen's.
func readInspection(k *kernel.Kernel, event ui.InspectedEvent, inspector ui.Inspector[ElementID], stateHandle kernel.Write[*demoState]) kernel.NoResult {
	inspection, err := inspector.ReadInspection(event)
	if err != nil {
		k.Logger().LogErr(err)
		return kernel.NoResult{}
	}
	for _, tree := range inspection.Trees {
		if len(tree.Elements) > 0 {
			stateHandle.Get().inspectedText = tree.String()
			break
		}
	}
	return kernel.NoResult{}
}
