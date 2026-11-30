package ui

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
)

// update is Handlers.Update. It publishes ReactEvent inside event; after what
// that publication's handlers joined into its out dependency, it schedules
// openTask, opening the trees for declaring, and publishes DeclareEvent, with
// that job as its Ready; and after the second publication's out dependency it
// schedules layOutTask, whose job it returns.
func update(ex *kernel.Executor, in kernel.JobHandle, event metronome.UpdateEvent, openTask, layOutTask *kernel.Task[kernel.NoArg, kernel.NoResult]) (metronome.UpdateEvent, kernel.JobHandle) {
	// There is no input to apply yet: the job applying it, after in, is to be this.
	inputApplied := in
	_, reacted := ex.Publish(in, ReactEvent{Beat: event.Beat, Ready: inputApplied})
	opened := ex.Schedule(openTask, kernel.NoArg{}, reacted, inputApplied).Handle()
	_, declared := ex.Publish(reacted, DeclareEvent{Beat: event.Beat, Ready: opened})
	return event, ex.Schedule(layOutTask, kernel.NoArg{}, declared, opened).Handle()
}

// recordFrame is Handlers.RecordFrame: after canvas's Ready it schedules
// drawTask, and returns its job joined with in, so canvas draws the frame after
// it.
func recordFrame(ex *kernel.Executor, in kernel.JobHandle, event canvas.FrameEvent, drawTask *kernel.Task[kernel.NoArg, kernel.NoResult]) (canvas.FrameEvent, kernel.JobHandle) {
	return event, ex.Join(in, ex.Schedule(drawTask, kernel.NoArg{}, event.Ready).Handle())
}

// openDeclaring empties the trees and opens them for the update's declaring,
// with the main window's pixels for Measure to go by.
func openDeclaring[ID comparable](k *kernel.Kernel, _ kernel.NoArg, declaringHandle kernel.Write[*declaringState[ID]], managerHandle kernel.Read[*platform.WindowManager]) kernel.NoResult {
	declaringHandle.Get().open(managerHandle.Get())
	return kernel.NoResult{}
}

// layOut closes the trees to the update's declaring, lays them out and puts them
// in place of those drawn, under Interactions' write lock.
func layOut[ID comparable](k *kernel.Kernel, _ kernel.NoArg, declaringHandle kernel.Write[*declaringState[ID]], interactionsHandle kernel.Write[Interactions[ID]], managerHandle kernel.Read[*platform.WindowManager], inventory render.Inventory, fontsHandle kernel.Read[canvas.FontLibrary], assets canvas.Assets) kernel.NoResult {
	declaring := declaringHandle.Get()
	drawing := &interactionsHandle.Get().(*interactions[ID]).drawing
	declaring.layOut(drawing, managerHandle.Get(), inventory, Measurer{fonts: fontsHandle.Get(), assets: assets})
	drawing.settleLayers(declaring.reporter)
	return kernel.NoResult{}
}

// draw sets the cameras of the trees last laid out and records what they show.
func draw[ID comparable](k *kernel.Kernel, _ kernel.NoArg, list canvas.CommandList, interactionsHandle kernel.Read[Interactions[ID]], fontsHandle kernel.Read[canvas.FontLibrary], assets canvas.Assets) kernel.NoResult {
	interactionsHandle.Get().(*interactions[ID]).drawing.draw(list, Measurer{fonts: fontsHandle.Get(), assets: assets})
	return kernel.NoResult{}
}
