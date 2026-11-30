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
func update(ex *kernel.Executor, in kernel.JobHandle, event metronome.UpdateEvent, openTask *kernel.Task[kernel.NoArg, kernel.NoResult], layOutTask *kernel.Task[metronome.Beat, kernel.NoResult]) (metronome.UpdateEvent, kernel.JobHandle) {
	// There is no input to apply yet: the job applying it, after in, is to be this.
	inputApplied := in
	_, reacted := ex.Publish(in, ReactEvent{Beat: event.Beat, Ready: inputApplied})
	opened := ex.Schedule(openTask, kernel.NoArg{}, reacted, inputApplied).Handle()
	_, declared := ex.Publish(reacted, DeclareEvent{Beat: event.Beat, Ready: opened})
	return event, ex.Schedule(layOutTask, event.Beat, declared, opened).Handle()
}

// recordFrame is Handlers.RecordFrame: after canvas's Ready it schedules
// drawTask with the frame's beat, and returns its job joined with in, so canvas
// draws the frame after it.
func recordFrame(ex *kernel.Executor, in kernel.JobHandle, event canvas.FrameEvent, drawTask *kernel.Task[metronome.Beat, kernel.NoResult]) (canvas.FrameEvent, kernel.JobHandle) {
	return event, ex.Join(in, ex.Schedule(drawTask, event.Beat, event.Ready).Handle())
}

// deliverInspection is Handlers.DeliverInspection: after in, it schedules
// matchInspectionTask with event, and returns its job, which canvas's inspection waits for
// before it is dropped.
func deliverInspection(ex *kernel.Executor, in kernel.JobHandle, event canvas.InspectedEvent, matchInspectionTask *kernel.Task[canvas.InspectedEvent, kernel.NoResult]) (canvas.InspectedEvent, kernel.JobHandle) {
	return event, ex.Schedule(matchInspectionTask, event, in).Handle()
}

// publishInspection handles inspectionDeliveryEvent: it publishes InspectedEvent inside
// it, schedules dropInspectionTask for its beat after the nested publication's out
// dependency, and returns that job.
func publishInspection(ex *kernel.Executor, in kernel.JobHandle, event inspectionDeliveryEvent, dropInspectionTask *kernel.Task[metronome.Beat, kernel.NoResult]) (inspectionDeliveryEvent, kernel.JobHandle) {
	_, out := ex.Publish(in, InspectedEvent{Beat: event.beat})
	return event, ex.Schedule(dropInspectionTask, event.beat, out).Handle()
}

// openDeclaring empties the trees and opens them for the update's declaring,
// with the main window's pixels for Measure to go by.
func openDeclaring[ID comparable](k *kernel.Kernel, _ kernel.NoArg, declaringHandle kernel.Write[*declaringState[ID]], managerHandle kernel.Read[*platform.WindowManager]) kernel.NoResult {
	declaringHandle.Get().open(managerHandle.Get())
	return kernel.NoResult{}
}

// layOut closes the trees to the update's declaring, lays them out and puts them
// in place of those drawn, under Interactions' write lock. With an inspection asked for, it
// asks canvas, so that the first frame to begin after the update is inspected.
func layOut[ID comparable](k *kernel.Kernel, update metronome.Beat, declaringHandle kernel.Write[*declaringState[ID]], interactionsHandle kernel.Write[Interactions[ID]], managerHandle kernel.Read[*platform.WindowManager], inventory render.Inventory, fontsHandle kernel.Read[canvas.FontLibrary], assets canvas.Assets, inspectorHandle kernel.Read[*Inspector[ID]]) kernel.NoResult {
	if inspectorHandle.Get().request.isPending.Load() {
		assets.RequestInspection()
	}
	declaring := declaringHandle.Get()
	drawing := &interactionsHandle.Get().(*interactions[ID]).drawing
	declaring.layOut(drawing, managerHandle.Get(), inventory, Measurer{fonts: fontsHandle.Get(), assets: assets})
	drawing.update = update
	drawing.settleLayers(declaring.reporter)
	return kernel.NoResult{}
}

// draw sets the cameras of the trees last laid out and records what they show, in the
// frame of beat. With an inspection asked for, it writes the frame down, and asks canvas,
// in each frame, since canvas may be answering an earlier request with an earlier frame.
func draw[ID comparable](k *kernel.Kernel, beat metronome.Beat, list canvas.CommandList, interactionsHandle kernel.Read[Interactions[ID]], fontsHandle kernel.Read[canvas.FontLibrary], assets canvas.Assets, inspectorHandle kernel.Read[*Inspector[ID]]) kernel.NoResult {
	drawing := &interactionsHandle.Get().(*interactions[ID]).drawing
	measurer := Measurer{fonts: fontsHandle.Get(), assets: assets}
	inspector := inspectorHandle.Get()
	if !inspector.request.isPending.Load() {
		drawing.draw(list, measurer, nil)
		return kernel.NoResult{}
	}
	assets.RequestInspection()
	trees := drawing.inspect()
	drawing.draw(list, measurer, trees)
	inspector.record(Inspection[ID]{Beat: beat, Trees: trees})
	return kernel.NoResult{}
}

// matchInspection puts canvas's inspection of event's frame beside ui's, where ui wrote
// that frame down for its pending request, and then publishes inspectionDeliveryEvent for
// it, in a batch of its own. With no request pending, it reads nothing.
func matchInspection[ID comparable](k *kernel.Kernel, event canvas.InspectedEvent, inspectorHandle kernel.Read[*Inspector[ID]], assets canvas.Assets) kernel.NoResult {
	inspector := inspectorHandle.Get()
	if !inspector.request.isPending.Load() {
		return kernel.NoResult{}
	}
	canvasInspection, err := assets.ReadInspection(event)
	if err != nil {
		k.Logger().LogErr(err)
		return kernel.NoResult{}
	}
	if inspector.deliver(event.Beat, canvasInspection) {
		k.Publish(inspectionDeliveryEvent{beat: event.Beat})
	}
	return kernel.NoResult{}
}

// dropInspection drops the inspection of the frame of beat, once InspectedEvent's jobs
// have run.
func dropInspection[ID comparable](k *kernel.Kernel, beat metronome.Beat, inspectorHandle kernel.Read[*Inspector[ID]]) kernel.NoResult {
	inspectorHandle.Get().drop(beat)
	return kernel.NoResult{}
}
