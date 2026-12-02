package canvas

import (
	"slices"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
)

// recordFrame is Handlers.RecordFrame: after render's Ready, it schedules
// openFrameTask, opening the frame for entries, and publishes FrameEvent
// inside render.FrameEvent, with render's beat and timing signals and that
// job as its Ready; after the nested publication's out dependency, it
// schedules sortEntriesTask, closing the frame and sorting the entries of its
// command lists, after that drawTask with the frame's beat, and after that
// copyTargetsTask. It returns copyTargetsTask's job joined with in.
func recordFrame(ex *kernel.Executor, in kernel.JobHandle, event render.FrameEvent, openFrameTask, sortEntriesTask, copyTargetsTask *kernel.Task[kernel.NoArg, kernel.NoResult], drawTask *kernel.Task[metronome.Beat, kernel.NoResult]) (render.FrameEvent, kernel.JobHandle) {
	opened := ex.Schedule(openFrameTask, kernel.NoArg{}, event.Ready).Handle()
	_, out := ex.Publish(in, FrameEvent{
		Beat:        event.Beat,
		Ready:       opened,
		AcquireWait: event.AcquireWait,
		GPULatency:  event.GPULatency,
	})
	sorted := ex.Schedule(sortEntriesTask, kernel.NoArg{}, out, opened).Handle()
	drawn := ex.Schedule(drawTask, event.Beat, sorted).Handle()
	copied := ex.Schedule(copyTargetsTask, kernel.NoArg{}, drawn).Handle()
	return event, ex.Join(in, copied)
}

// startAfreshOnRecovery is Handlers.Recover: after in, it schedules
// startAfreshTask, and returns its job.
func startAfreshOnRecovery(ex *kernel.Executor, in kernel.JobHandle, event render.RecoveredEvent, startAfreshTask *kernel.Task[kernel.NoArg, kernel.NoResult]) (render.RecoveredEvent, kernel.JobHandle) {
	return event, ex.Schedule(startAfreshTask, kernel.NoArg{}, in).Handle()
}

// startAfresh drops what a lost device left empty, the atlases' cells, the
// glyphs packed and the mesh files loaded, under the renderer's write lock,
// so each image, glyph and mesh file loads again at its next draw.
func startAfresh(k *kernel.Kernel, _ kernel.NoArg, inventory render.Inventory, rendering kernel.Write[*renderer]) kernel.NoResult {
	rendering.Get().startAfresh(inventory)
	return kernel.NoResult{}
}

// deliverInspection is Handlers.DeliverInspection: after in, it schedules
// matchInspectionTask with event, and returns its job, which render's
// inspection waits for before it is dropped.
func deliverInspection(ex *kernel.Executor, in kernel.JobHandle, event render.InspectedEvent, matchInspectionTask *kernel.Task[render.InspectedEvent, kernel.NoResult]) (render.InspectedEvent, kernel.JobHandle) {
	return event, ex.Schedule(matchInspectionTask, event, in).Handle()
}

// publishInspection handles inspectionDeliveryEvent: it publishes
// InspectedEvent inside it, schedules answerInspectionCallsTask beside the
// nested publication's jobs, and dropInspectionTask for its beat after both,
// and returns that job.
func publishInspection(ex *kernel.Executor, in kernel.JobHandle, event inspectionDeliveryEvent, answerInspectionCallsTask *kernel.Task[InspectedEvent, kernel.NoResult], dropInspectionTask *kernel.Task[metronome.Beat, kernel.NoResult]) (inspectionDeliveryEvent, kernel.JobHandle) {
	inspected := InspectedEvent{Beat: event.beat}
	_, out := ex.Publish(in, inspected)
	answered := ex.Schedule(answerInspectionCallsTask, inspected, in).Handle()
	return event, ex.Schedule(dropInspectionTask, event.beat, out, answered).Handle()
}

// armInspectionCallOnEvent handles inspectionCallEvent: after in, it
// schedules armInspectionCallTask with the call's slot, and returns its job.
func armInspectionCallOnEvent(ex *kernel.Executor, in kernel.JobHandle, event inspectionCallEvent, armInspectionCallTask *kernel.Task[inspectionSlot, kernel.NoResult]) (inspectionCallEvent, kernel.JobHandle) {
	return event, ex.Schedule(armInspectionCallTask, event.slot, in).Handle()
}

// trackOpenedWindow is Handlers.TrackOpenedWindow: after in, it schedules
// addWindowTask with the window just opened, and returns its job.
func trackOpenedWindow(ex *kernel.Executor, in kernel.JobHandle, event platform.WindowOpenedEvent, addWindowTask *kernel.Task[platform.Window, kernel.NoResult]) (platform.WindowOpenedEvent, kernel.JobHandle) {
	return event, ex.Schedule(addWindowTask, event.Window, in).Handle()
}

// forgetClosedWindow is Handlers.ForgetClosedWindow: after in, it schedules
// removeWindowTask with the window just closed, and returns its job.
func forgetClosedWindow(ex *kernel.Executor, in kernel.JobHandle, event platform.WindowClosedEvent, removeWindowTask *kernel.Task[platform.Window, kernel.NoResult]) (platform.WindowClosedEvent, kernel.JobHandle) {
	return event, ex.Schedule(removeWindowTask, event.Window, in).Handle()
}

// makeDefaultFontSetOnStart handles startEvent: after in, it schedules
// makeDefaultFontSetTask, and returns its job.
func makeDefaultFontSetOnStart(ex *kernel.Executor, in kernel.JobHandle, event startEvent, makeDefaultFontSetTask *kernel.Task[kernel.NoArg, kernel.NoResult]) (startEvent, kernel.JobHandle) {
	return event, ex.Schedule(makeDefaultFontSetTask, kernel.NoArg{}, in).Handle()
}

// makeDefaultFontSet makes the default font set of Config.DefaultFontSet,
// its fonts read through files, under FontLibrary's write lock, so no task reads
// the default set while it is made.
func makeDefaultFontSet(k *kernel.Kernel, _ kernel.NoArg, library kernel.Write[FontLibrary], files kernel.Read[platform.FS]) kernel.NoResult {
	makeFontLibraryWriter(library.Get().(*fontLibrary), files.Get()).loadDefaultSet()
	return kernel.NoResult{}
}

// reloadChangedFontsOnRequest handles fontReloadEvent: after in, it
// schedules reloadChangedFontsTask, and returns its job.
func reloadChangedFontsOnRequest(ex *kernel.Executor, in kernel.JobHandle, event fontReloadEvent, reloadChangedFontsTask *kernel.Task[kernel.NoArg, kernel.NoResult]) (fontReloadEvent, kernel.JobHandle) {
	return event, ex.Schedule(reloadChangedFontsTask, kernel.NoArg{}, in).Handle()
}

// reloadChangedFonts makes again each font set naming a font file that
// changed since it was made, its fonts read through files, under
// FontLibrary's write lock, so no task lays text out in a set as it is
// made again.
func reloadChangedFonts(k *kernel.Kernel, _ kernel.NoArg, library kernel.Write[FontLibrary], files kernel.Read[platform.FS]) kernel.NoResult {
	makeFontLibraryWriter(library.Get().(*fontLibrary), files.Get()).reloadChanged()
	return kernel.NoResult{}
}

// openFrame opens the frame for entries.
func openFrame(k *kernel.Kernel, _ kernel.NoArg, state kernel.Read[*drawState]) kernel.NoResult {
	state.Get().recording.Store(true)
	return kernel.NoResult{}
}

// sortEntries closes the frame to entries, merges every task's command list
// into the frame's entries, in registration order, and sorts them.
func sortEntries(k *kernel.Kernel, _ kernel.NoArg, state kernel.Read[*drawState]) kernel.NoResult {
	state.Get().closeAndSort()
	return kernel.NoResult{}
}

// draw draws the frame of beat through its cameras, the default one for a
// frame of entries that set none, each order's cameras in a command list of
// their own, one after another, the main window the target of a camera
// naming none, a converted image read from platform's FS and a glyph's
// field from the FontLibrary resource, then gives back the 2D materials
// released since the frame before was drawn, so the frame recorded as one
// was released still drew it, lets go alike of the glyphs of the font sets
// replaced, and frees the layouts now unused for Config.LayoutIdleFrames
// frames. A reload of the font files Assets.ReloadChanged asked for is
// handed to canvas's own task, under FontLibrary's write lock, by
// publishing fontReloadEvent. A frame inspected is written down for the
// pending request, with how long its sorting and its drawing took, and
// render is asked again for its inspection, so a request render joined to
// an inspection of an earlier frame still gets one.
func draw(k *kernel.Kernel, beat metronome.Beat, frame render.Frame, inventory render.Inventory, files kernel.Read[platform.FS], manager kernel.Read[*platform.WindowManager], windows kernel.Read[*windowList], fonts kernel.Read[FontLibrary], state kernel.Read[*drawState], rendering kernel.Write[*renderer]) kernel.NoResult {
	canvasState := state.Get()
	if canvasState.frameInspected {
		canvasState.drawStopwatch.Start()
	}
	drawing := rendering.Get()
	library := fonts.Get().(*fontLibrary)
	drawing.drawCameras(frame, inventory, files.Get(), manager.Get(), windows.Get().mainWindow(), library, canvasState)
	canvasState.materials.freeReleased(inventory)
	drawing.atlases.freeRetiredGlyphs(&library.glyphs)
	library.layouts.endFrame()
	if canvasState.fontReloadRequested.Load() && canvasState.fontReloadRequested.Swap(false) {
		k.Publish(fontReloadEvent{})
	}
	if canvasState.frameInspected {
		inspection := canvasState.makeInspection(beat, inventory, drawing)
		inspection.SortTime = canvasState.sortTime
		inspection.DrawTime = canvasState.drawStopwatch.Elapsed()
		canvasState.inspector.record(inspection)
		frame.RequestInspection()
	}
	return kernel.NoResult{}
}

// copyTargets copies into Targets each target the frame's cameras drew
// into, as they drew into it, under its write lock, so a reader sees one
// account for its whole run.
func copyTargets(k *kernel.Kernel, _ kernel.NoArg, targets kernel.Write[Targets], rendering kernel.Read[*renderer]) kernel.NoResult {
	drawing := rendering.Get()
	targets.Get().(*drawnTargets).record(drawing.mainWindow, drawing.cameraDraws)
	return kernel.NoResult{}
}

// matchInspection puts render's inspection of event's frame beside canvas's,
// when canvas wrote that frame down for its pending request, and then
// publishes inspectionDeliveryEvent for it, in a batch of its own. With no
// request pending, canvas wrote no frame down, and reads nothing.
func matchInspection(k *kernel.Kernel, event render.InspectedEvent, frame render.Frame, state kernel.Read[*drawState]) kernel.NoResult {
	if !state.Get().inspector.requestPending.Load() {
		return kernel.NoResult{}
	}
	renderInspection, err := frame.ReadInspection(event)
	if err != nil {
		state.Get().reporter.logger.LogErr(err)
		return kernel.NoResult{}
	}
	if state.Get().inspector.deliver(event.Beat, renderInspection) {
		k.Publish(inspectionDeliveryEvent{beat: event.Beat})
	}
	return kernel.NoResult{}
}

// armInspectionCall keeps slot's call of canvas_inspection, unless it has
// given up, and asks for the next frame's inspection, the call waiting for
// the inspection of a frame canvas writes down from now on, never one
// written down before it armed, even when the request it joins was asked
// for before.
func armInspectionCall(k *kernel.Kernel, slot inspectionSlot, calls kernel.Write[*pendingInspectionCalls], assets Assets) kernel.NoResult {
	if _, waiting := slot.Request(); waiting {
		calls.Get().add(slot, assets.state.Get().inspector.request())
		assets.frame.RequestInspection()
	}
	return kernel.NoResult{}
}

// answerInspectionCalls answers, with the inspection event delivers, each
// call of canvas_inspection its frame serves, and asks for another
// inspection while a call still waits for a later frame, the request it
// joined having been served by an earlier one. It reads nothing while no
// call waits.
func answerInspectionCalls(k *kernel.Kernel, event InspectedEvent, calls kernel.Write[*pendingInspectionCalls], assets Assets) kernel.NoResult {
	if len(calls.Get().entries) == 0 {
		return kernel.NoResult{}
	}
	inspection, err := assets.ReadInspection(event)
	if err != nil {
		k.Logger().LogErr(err)
		return kernel.NoResult{}
	}
	if calls.Get().answer(inspection) {
		assets.RequestInspection()
	}
	return kernel.NoResult{}
}

// dropInspection drops the inspection of the frame of beat, once
// InspectedEvent's jobs have run.
func dropInspection(k *kernel.Kernel, beat metronome.Beat, state kernel.Read[*drawState]) kernel.NoResult {
	state.Get().inspector.drop(beat)
	return kernel.NoResult{}
}

// addWindow adds window, just opened, to canvas's windows.
func addWindow(k *kernel.Kernel, window platform.Window, windows kernel.Write[*windowList]) kernel.NoResult {
	opened := windows.Get()
	opened.windows = append(opened.windows, window)
	return kernel.NoResult{}
}

// removeWindow removes window, just closed, from canvas's windows.
func removeWindow(k *kernel.Kernel, window platform.Window, windows kernel.Write[*windowList]) kernel.NoResult {
	opened := windows.Get()
	opened.windows = slices.DeleteFunc(opened.windows, func(open platform.Window) bool { return open == window })
	return kernel.NoResult{}
}
