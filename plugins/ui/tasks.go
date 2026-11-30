package ui

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
)

// update is Handlers.Update. After in it schedules applyInputTask, and publishes
// ReactEvent inside event, with that job as its Ready; after what the publication's
// handlers joined into its out dependency it schedules openTask, opening the trees for
// declaring, and publishes DeclareEvent, with that job as its Ready; and after the second
// publication's out dependency it schedules layOutTask and then exchangeTask, whose job
// it returns.
func update(ex *kernel.Executor, in kernel.JobHandle, event metronome.UpdateEvent, applyInputTask, openTask, layOutTask, exchangeTask *kernel.Task[kernel.NoArg, kernel.NoResult]) (metronome.UpdateEvent, kernel.JobHandle) {
	inputApplied := ex.Schedule(applyInputTask, kernel.NoArg{}, in).Handle()
	_, reacted := ex.Publish(in, ReactEvent{Beat: event.Beat, Ready: inputApplied})
	opened := ex.Schedule(openTask, kernel.NoArg{}, reacted, inputApplied).Handle()
	_, declared := ex.Publish(reacted, DeclareEvent{Beat: event.Beat, Ready: opened})
	laidOut := ex.Schedule(layOutTask, kernel.NoArg{}, declared, opened).Handle()
	return event, ex.Schedule(exchangeTask, kernel.NoArg{}, laidOut).Handle()
}

// collectKey is Handlers.CollectKey: it schedules collectTask with a mouse button's press
// or release, and returns its job joined with in.
func collectKey(ex *kernel.Executor, in kernel.JobHandle, event input.KeyEvent, collectTask *kernel.Task[inputEvent, kernel.NoResult]) (input.KeyEvent, kernel.JobHandle) {
	button := findPointerButton(event.Key)
	if button == ButtonNone {
		return event, in
	}
	kind := engine.InputEventRelease
	if event.Pressed {
		kind = engine.InputEventPress
	}
	collected := inputEvent{Kind: kind, Window: event.Window, Position: m.Vec2(event.Position), Button: button}
	return event, scheduleCollecting(ex, in, collected, collectTask)
}

// collectPointerEnter is Handlers.CollectPointerEnter: it schedules collectTask with the
// pointer's coming, and returns its job joined with in.
func collectPointerEnter(ex *kernel.Executor, in kernel.JobHandle, event input.PointerEnterEvent, collectTask *kernel.Task[inputEvent, kernel.NoResult]) (input.PointerEnterEvent, kernel.JobHandle) {
	return event, scheduleCollecting(ex, in, inputEvent{Kind: engine.InputEventPointerEnter, Window: event.Window}, collectTask)
}

// collectPointerLeave is Handlers.CollectPointerLeave: it schedules collectTask with the
// pointer's going, and returns its job joined with in.
func collectPointerLeave(ex *kernel.Executor, in kernel.JobHandle, event input.PointerLeaveEvent, collectTask *kernel.Task[inputEvent, kernel.NoResult]) (input.PointerLeaveEvent, kernel.JobHandle) {
	return event, scheduleCollecting(ex, in, inputEvent{Kind: engine.InputEventPointerLeave, Window: event.Window}, collectTask)
}

// collectWindowClose is Handlers.CollectWindowClose: it schedules collectTask with the
// window's end, and returns its job joined with in.
func collectWindowClose(ex *kernel.Executor, in kernel.JobHandle, event platform.WindowClosedEvent, collectTask *kernel.Task[inputEvent, kernel.NoResult]) (platform.WindowClosedEvent, kernel.JobHandle) {
	return event, scheduleCollecting(ex, in, inputEvent{Kind: engine.InputEventWindowClose, Window: event.Window}, collectTask)
}

// scheduleCollecting schedules collectTask with event, and returns its job joined with
// in. The job waits for its lock alone, not for the jobs of in: the kernel grants the
// lock to the oldest first, so what is collected lies in the order it was published.
func scheduleCollecting(ex *kernel.Executor, in kernel.JobHandle, event inputEvent, collectTask *kernel.Task[inputEvent, kernel.NoResult]) kernel.JobHandle {
	return ex.Join(in, ex.Schedule(collectTask, event).Handle())
}

// recordFrame is Handlers.RecordFrame: after canvas's Ready it schedules
// drawTask, and returns its job joined with in, so canvas draws the frame after
// it.
func recordFrame(ex *kernel.Executor, in kernel.JobHandle, event canvas.FrameEvent, drawTask *kernel.Task[kernel.NoArg, kernel.NoResult]) (canvas.FrameEvent, kernel.JobHandle) {
	return event, ex.Join(in, ex.Schedule(drawTask, kernel.NoArg{}, event.Ready).Handle())
}

// collectInput puts event behind those collected since the last update.
func collectInput(_ *kernel.Kernel, event inputEvent, queueHandle kernel.Write[*inputQueue]) kernel.NoResult {
	queue := queueHandle.Get()
	queue.events = append(queue.events, event)
	return kernel.NoResult{}
}

// applyInput applies what was collected since the last update to the trees it laid out,
// and puts what that did into Interactions in place of what the last one's did.
func applyInput[ID comparable](_ *kernel.Kernel, _ kernel.NoArg, queueHandle kernel.Write[*inputQueue], stateHandle kernel.Write[*interfaceState[ID]], interactionsHandle kernel.Write[Interactions[ID]], inputHandle kernel.Read[*input.State], managerHandle kernel.Read[*platform.WindowManager]) kernel.NoResult {
	manager := managerHandle.Get()
	input := queueHandle.Get().takeInput(inputHandle.Get(), manager)
	interactionsHandle.Get().(*interactions[ID]).applyInput(stateHandle.Get(), input, findWindow(platform.Window{}, manager))
	return kernel.NoResult{}
}

// openDeclaring empties the trees and opens them for the update's declaring,
// with the main window's pixels for Measure to go by.
func openDeclaring[ID comparable](k *kernel.Kernel, _ kernel.NoArg, declaringHandle kernel.Write[*declaringState[ID]], managerHandle kernel.Read[*platform.WindowManager]) kernel.NoResult {
	declaringHandle.Get().open(managerHandle.Get())
	return kernel.NoResult{}
}

// layOut closes the trees to the update's declaring and lays them out. It leaves
// Interactions alone, so a frame is drawn, and the game reads, while it runs.
func layOut[ID comparable](k *kernel.Kernel, _ kernel.NoArg, declaringHandle kernel.Write[*declaringState[ID]], stateHandle kernel.Write[*interfaceState[ID]], managerHandle kernel.Read[*platform.WindowManager], inventory render.Inventory, fontsHandle kernel.Read[canvas.FontLibrary], assets canvas.Assets) kernel.NoResult {
	declaringHandle.Get().layOut(stateHandle.Get(), managerHandle.Get(), inventory, Measurer{fonts: fontsHandle.Get(), assets: assets})
	return kernel.NoResult{}
}

// exchange puts the trees laid out in place of those drawn, all that Interactions' write
// lock is held for.
func exchange[ID comparable](k *kernel.Kernel, _ kernel.NoArg, declaringHandle kernel.Write[*declaringState[ID]], interactionsHandle kernel.Write[Interactions[ID]]) kernel.NoResult {
	declaringHandle.Get().exchange(&interactionsHandle.Get().(*interactions[ID]).drawing)
	return kernel.NoResult{}
}

// draw sets the cameras of the trees last laid out and records what they show.
func draw[ID comparable](k *kernel.Kernel, _ kernel.NoArg, list canvas.CommandList, interactionsHandle kernel.Read[Interactions[ID]], fontsHandle kernel.Read[canvas.FontLibrary], assets canvas.Assets) kernel.NoResult {
	interactionsHandle.Get().(*interactions[ID]).drawing.draw(list, Measurer{fonts: fontsHandle.Get(), assets: assets})
	return kernel.NoResult{}
}
