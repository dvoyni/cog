package plugin

import (
	"fmt"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/ecs"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/sfx"
	"github.com/dvoyni/cog/plugins/ui"
)

// The colours of the window: its background, and the button's, held and not.
var (
	backgroundColor    = m.NewColorSrgb8(28, 32, 40, 255)
	buttonColor        = m.NewColorSrgb8(72, 122, 220, 255)
	pressedButtonColor = m.NewColorSrgb8(48, 84, 156, 255)
)

// update is Handlers.Update: after in, it schedules platform's pump and then
// ProcessInput, and beside them countUpTask, and returns their jobs joined.
func update(ex *kernel.Executor, in kernel.JobHandle, event metronome.UpdateEvent, processEvents, processInput, countUpTask *kernel.Task[kernel.NoArg, kernel.NoResult]) (metronome.UpdateEvent, kernel.JobHandle) {
	pumped := ex.Schedule(processEvents, kernel.NoArg{}, in).Handle()
	processed := ex.Schedule(processInput, kernel.NoArg{}, pumped).Handle()
	return event, ex.Join(processed, ex.Schedule(countUpTask, kernel.NoArg{}, in).Handle())
}

// countUp counts every counter up by one.
func countUp(_ *kernel.Kernel, _ kernel.NoArg, counters ecs.Query1[Game, *Counter]) kernel.NoResult {
	for _, row := range counters.All() {
		row.Get().Value++
	}
	return kernel.NoResult{}
}

// reactOnEvent is Handlers.React: after Ready, it schedules reactTask, then sfx's flush
// with the beat's Delta and Lost, and returns the flush's job joined with in.
func reactOnEvent(ex *kernel.Executor, in kernel.JobHandle, event ui.ReactEvent, reactTask *kernel.Task[kernel.NoArg, kernel.NoResult], flush *kernel.Task[time.Duration, kernel.NoResult]) (ui.ReactEvent, kernel.JobHandle) {
	reacted := ex.Schedule(reactTask, kernel.NoArg{}, event.Ready).Handle()
	return event, ex.Join(in, ex.Schedule(flush, event.Delta+event.Lost, reacted).Handle())
}

// react plays the sound or stops it where the button was clicked.
func react(_ *kernel.Kernel, _ kernel.NoArg, interactions kernel.Read[ui.Interactions[ElementID]], sound kernel.Write[*soundState], queue kernel.Write[sfx.Queue]) kernel.NoResult {
	if interactions.Get().Clicked(SoundButtonID) {
		sound.Get().toggle(queue.Get())
	}
	return kernel.NoResult{}
}

// declareOnEvent is Handlers.Declare: after Ready, it schedules declareTask, and
// returns its job joined with in.
func declareOnEvent(ex *kernel.Executor, in kernel.JobHandle, event ui.DeclareEvent, declareTask *kernel.Task[kernel.NoArg, kernel.NoResult]) (ui.DeclareEvent, kernel.JobHandle) {
	return event, ex.Join(in, ex.Schedule(declareTask, kernel.NoArg{}, event.Ready).Handle())
}

// declare declares, over the whole window, a line for each counter, saying its
// value, and under them the button that plays the sound or stops it.
func declare(_ *kernel.Kernel, _ kernel.NoArg, tree ui.Tree[ElementID], counters ecs.Query1[Game, Counter], sound kernel.Read[*soundState]) kernel.NoResult {
	lines := []ui.Element[ElementID]{tree.Label(ui.TextParams{Text: "mcpcheck: each update counts every counter up by one"})}
	for _, row := range counters.All() {
		lines = append(lines, tree.Label(ui.TextParams{Text: fmt.Sprintf("counter: %d", row.Get().Value)}))
	}
	buttonText := "play the sound"
	if sound.Get().voice != sfx.NoVoice {
		buttonText = "stop the sound"
	}
	lines = append(lines, tree.Button(SoundButtonID, tree.Label(ui.TextParams{Text: buttonText})).Padding(8).
		Visual(ui.Color(ui.ColorParams{Color: buttonColor})).
		StateParams(ui.VisualStateFlagPressed, ui.ColorParams{Color: pressedButtonColor}))
	tree.Add(0, tree.Vertical(lines...).Fill().Padding(16).GapY(8).Visual(ui.Color(ui.ColorParams{Color: backgroundColor})))
	return kernel.NoResult{}
}

// toggleSoundOnNorth is Handlers.ToggleSound: for a press of any gamepad's North
// button, not repeated, it schedules toggleSoundTask after in, and returns its job;
// for another key, in.
func toggleSoundOnNorth(ex *kernel.Executor, in kernel.JobHandle, event input.KeyEvent, toggleSoundTask *kernel.Task[kernel.NoArg, kernel.NoResult]) (input.KeyEvent, kernel.JobHandle) {
	if event.Key != input.KeyGamepadNorth || !event.Pressed || event.Repeat {
		return event, in
	}
	return event, ex.Schedule(toggleSoundTask, kernel.NoArg{}, in).Handle()
}

// toggleSound plays the sound or stops it.
func toggleSound(_ *kernel.Kernel, _ kernel.NoArg, sound kernel.Write[*soundState], queue kernel.Write[sfx.Queue]) kernel.NoResult {
	sound.Get().toggle(queue.Get())
	return kernel.NoResult{}
}

// begin is Handlers.Begin: after in, it schedules spawnCounterTask and mapKeysTask,
// and returns their jobs joined.
func begin(ex *kernel.Executor, in kernel.JobHandle, event platform.WindowOpenedEvent, spawnCounterTask, mapKeysTask *kernel.Task[kernel.NoArg, kernel.NoResult]) (platform.WindowOpenedEvent, kernel.JobHandle) {
	spawned := ex.Schedule(spawnCounterTask, kernel.NoArg{}, in).Handle()
	return event, ex.Join(spawned, ex.Schedule(mapKeysTask, kernel.NoArg{}, in).Handle())
}

// spawnCounter spawns a counter at zero.
func spawnCounter(_ *kernel.Kernel, _ kernel.NoArg, world ecs.World[Game]) kernel.NoResult {
	world.Add(world.Spawn(), Counter{})
	return kernel.NoResult{}
}

// mapKeys has Space press the keyboard gamepad's North button.
func mapKeys(_ *kernel.Kernel, _ kernel.NoArg, keyboardGamepad kernel.Write[input.KeyboardGamepad]) kernel.NoResult {
	input.ElevateKeyboardGamepad(keyboardGamepad).MapButton(input.KeySpace, input.KeyGamepadNorth)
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
