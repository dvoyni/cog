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

// declareOnEvent is Handlers.Declare: after Ready, it schedules declareTask, and
// returns its job joined with in.
func declareOnEvent(ex *kernel.Executor, in kernel.JobHandle, event ui.DeclareEvent, declareTask *kernel.Task[kernel.NoArg, kernel.NoResult]) (ui.DeclareEvent, kernel.JobHandle) {
	return event, ex.Join(in, ex.Schedule(declareTask, kernel.NoArg{}, event.Ready).Handle())
}

// reactOnEvent is Handlers.React: after Ready, it schedules reactTask, and returns its
// job joined with in.
func reactOnEvent(ex *kernel.Executor, in kernel.JobHandle, event ui.ReactEvent, reactTask *kernel.Task[kernel.NoArg, kernel.NoResult]) (ui.ReactEvent, kernel.JobHandle) {
	return event, ex.Join(in, ex.Schedule(reactTask, kernel.NoArg{}, event.Ready).Handle())
}

// react notes what the player did on the screen shown.
func react(_ *kernel.Kernel, _ kernel.NoArg, interactions kernel.Read[ui.Interactions[ElementID]], shown kernel.Read[*screen], state kernel.Write[*demoState]) kernel.NoResult {
	if react := shown.Get().react; react != nil {
		react(state.Get(), interactions.Get())
	}
	return kernel.NoResult{}
}

// bindKeysOnOpen is Handlers.BindKeys: after in, it schedules bindKeysTask, and returns its
// job.
func bindKeysOnOpen(ex *kernel.Executor, in kernel.JobHandle, event platform.WindowOpenedEvent, bindKeysTask *kernel.Task[kernel.NoArg, kernel.NoResult]) (platform.WindowOpenedEvent, kernel.JobHandle) {
	return event, ex.Schedule(bindKeysTask, kernel.NoArg{}, in).Handle()
}

// bindKeys has the keyboard play as a gamepad, its arrows as the d-pad and W, A, S and D as
// the left stick, and has Tab and Backspace, and the shoulder buttons, move focus to the
// next element and the previous.
func bindKeys(_ *kernel.Kernel, _ kernel.NoArg, focusKeys kernel.Write[ui.FocusKeys], keyboardGamepad kernel.Write[input.KeyboardGamepad]) kernel.NoResult {
	keyboard := input.ElevateKeyboardGamepad(keyboardGamepad)
	keyboard.MapButton(input.KeyUp, input.KeyGamepadDpadUp)
	keyboard.MapButton(input.KeyDown, input.KeyGamepadDpadDown)
	keyboard.MapButton(input.KeyLeft, input.KeyGamepadDpadLeft)
	keyboard.MapButton(input.KeyRight, input.KeyGamepadDpadRight)
	keyboard.MapStick(input.KeyW, input.LeftStickUp)
	keyboard.MapStick(input.KeyS, input.LeftStickDown)
	keyboard.MapStick(input.KeyA, input.LeftStickLeft)
	keyboard.MapStick(input.KeyD, input.LeftStickRight)
	keys := ui.ElevateFocusKeys(focusKeys)
	keys.SetKeys(ui.NavigationNext, input.KeyTab, input.KeyGamepadRightShoulder)
	keys.SetKeys(ui.NavigationPrevious, input.KeyBackspace, input.KeyGamepadLeftShoulder)
	return kernel.NoResult{}
}

// declare declares the screen shown, making the demo's materials the first time.
func declare(_ *kernel.Kernel, _ kernel.NoArg, tree ui.Tree[ElementID], shown kernel.Read[*screen], stateHandle kernel.Write[*demoState], assets canvas.Assets) kernel.NoResult {
	state := stateHandle.Get()
	state.materials.makeOnce(assets)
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

// quit is Handlers.Quit: it quits supervisor, unless there is none.
func quit(in kernel.JobHandle, event platform.WindowClosedEvent, supervisor *kernel.Supervisor) (platform.WindowClosedEvent, kernel.JobHandle) {
	if supervisor != nil {
		supervisor.Quit()
	}
	return event, in
}
