package plugin

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/canvas"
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

// declare declares the screen shown, making the demo's materials the first time.
func declare(_ *kernel.Kernel, _ kernel.NoArg, tree ui.Tree[ElementID], shown kernel.Read[*screen], materialsHandle kernel.Write[*demoMaterials], assets canvas.Assets) kernel.NoResult {
	materials := materialsHandle.Get()
	materials.makeOnce(assets)
	shown.Get().declare(tree, materials)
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

// readInspectionOnEvent is Handlers.ReadInspection: after in, it schedules
// readInspectionTask with event, and returns its job.
func readInspectionOnEvent(ex *kernel.Executor, in kernel.JobHandle, event ui.InspectedEvent, readInspectionTask *kernel.Task[ui.InspectedEvent, kernel.NoResult]) (ui.InspectedEvent, kernel.JobHandle) {
	return event, ex.Schedule(readInspectionTask, event, in).Handle()
}

// declareInspection asks for an inspection of the inspection screen, and declares the last
// one's text, in a tree that comes after the screen's. On another screen it does nothing.
func declareInspection(_ *kernel.Kernel, _ kernel.NoArg, tree ui.Tree[ElementID], shown kernel.Read[*screen], inspected kernel.Read[*inspectedText], inspector kernel.Read[*ui.Inspector[ElementID]]) kernel.NoResult {
	if shown.Get().name == inspectionScreenName {
		inspector.Get().RequestInspection()
		declareInspectedText(tree, inspected.Get().text)
	}
	return kernel.NoResult{}
}

// readInspection keeps the text of the inspected frame's first tree that shows anything,
// the screen's.
func readInspection(k *kernel.Kernel, event ui.InspectedEvent, inspector kernel.Read[*ui.Inspector[ElementID]], inspectedHandle kernel.Write[*inspectedText]) kernel.NoResult {
	inspection, err := inspector.Get().ReadInspection(event)
	if err != nil {
		k.Logger().LogErr(err)
		return kernel.NoResult{}
	}
	for _, tree := range inspection.Trees {
		if len(tree.Elements) > 0 {
			inspectedHandle.Get().text = tree.String()
			break
		}
	}
	return kernel.NoResult{}
}
