package ui

import (
	"time"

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
// publication's out dependency it schedules layOutTask, exchangeTask and then
// showCursorsTask and tellEditedTextFieldsTask, whose jobs it returns joined. applyInputTask is
// given the time passed.
func update(ex *kernel.Executor, in kernel.JobHandle, event metronome.UpdateEvent, applyInputTask *kernel.Task[time.Duration, kernel.NoResult], openTask *kernel.Task[kernel.NoArg, kernel.NoResult], layOutTask *kernel.Task[metronome.Beat, kernel.NoResult], exchangeTask, showCursorsTask, tellEditedTextFieldsTask *kernel.Task[kernel.NoArg, kernel.NoResult]) (metronome.UpdateEvent, kernel.JobHandle) {
	inputApplied := ex.Schedule(applyInputTask, event.Delta+event.Lost, in).Handle()
	_, reacted := ex.Publish(in, ReactEvent{Beat: event.Beat, Ready: inputApplied})
	opened := ex.Schedule(openTask, kernel.NoArg{}, reacted, inputApplied).Handle()
	_, declared := ex.Publish(reacted, DeclareEvent{Beat: event.Beat, Ready: opened})
	laidOut := ex.Schedule(layOutTask, event.Beat, declared, opened).Handle()
	exchanged := ex.Schedule(exchangeTask, kernel.NoArg{}, laidOut).Handle()
	cursorsShown := ex.Schedule(showCursorsTask, kernel.NoArg{}, exchanged).Handle()
	return event, ex.Join(cursorsShown, ex.Schedule(tellEditedTextFieldsTask, kernel.NoArg{}, exchanged).Handle())
}

// collectKey is Handlers.CollectKey: it schedules collectTask with a mouse button's press
// or release, or with another key's as it is, and returns its job joined with in.
func collectKey(ex *kernel.Executor, in kernel.JobHandle, event input.KeyEvent, collectTask *kernel.Task[collectedEvent, kernel.NoResult]) (input.KeyEvent, kernel.JobHandle) {
	button := findPointerButton(event.Key)
	if event.Key == input.KeyUnknown {
		return event, in
	}
	if button == ButtonNone {
		return event, scheduleCollecting(ex, in, collectedEvent{key: event}, collectTask)
	}
	kind := engine.InputEventRelease
	if event.Pressed {
		kind = engine.InputEventPress
	}
	collected := inputEvent{
		Kind:        kind,
		Window:      event.Window,
		Position:    m.Vec2(event.Position),
		Button:      button,
		IsMadeUp:    event.MadeUp,
		IsShiftHeld: event.Modifiers&input.ModifierShift != 0,
	}
	return event, scheduleCollecting(ex, in, collectedEvent{inputEvent: collected}, collectTask)
}

// collectWindowEvent is Handlers.CollectPointerEnter, CollectPointerLeave and
// CollectWindowClose: it schedules collectTask with what event told of window, which kind
// says, and returns its job joined with in.
func collectWindowEvent[E any](ex *kernel.Executor, in kernel.JobHandle, event E, kind engine.InputEventKind, window platform.Window, collectTask *kernel.Task[collectedEvent, kernel.NoResult]) (E, kernel.JobHandle) {
	return event, scheduleCollecting(ex, in, collectedEvent{inputEvent: inputEvent{Kind: kind, Window: window}}, collectTask)
}

// collectText is Handlers.CollectText: it schedules collectTask with a character typed, and
// returns its job joined with in.
func collectText(ex *kernel.Executor, in kernel.JobHandle, event input.TextEvent, collectTask *kernel.Task[collectedEvent, kernel.NoResult]) (input.TextEvent, kernel.JobHandle) {
	collected := inputEvent{Kind: engine.InputEventText, Window: event.Window, Character: event.Char}
	return event, scheduleCollecting(ex, in, collectedEvent{inputEvent: collected}, collectTask)
}

// collectScroll is Handlers.CollectScroll: it schedules collectTask with a scroll, sideways
// where Shift was held, and returns its job joined with in.
func collectScroll(ex *kernel.Executor, in kernel.JobHandle, event input.ScrollEvent, collectTask *kernel.Task[collectedEvent, kernel.NoResult]) (input.ScrollEvent, kernel.JobHandle) {
	collected := inputEvent{
		Kind:        engine.InputEventScroll,
		Window:      event.Window,
		Position:    m.Vec2(event.Position),
		ScrollDelta: m.Vec2(event.Delta),
		InNotches:   event.Lines,
	}
	if event.Modifiers&input.ModifierShift != 0 {
		collected.ScrollDelta = m.Vec2{X: event.Delta.X + event.Delta.Y}
	}
	return event, scheduleCollecting(ex, in, collectedEvent{inputEvent: collected}, collectTask)
}

// scheduleCollecting schedules collectTask with event, and returns its job joined with
// in. The job waits for its lock alone, not for the jobs of in: the kernel grants the
// lock to the oldest first, so what is collected lies in the order it was published.
func scheduleCollecting(ex *kernel.Executor, in kernel.JobHandle, event collectedEvent, collectTask *kernel.Task[collectedEvent, kernel.NoResult]) kernel.JobHandle {
	return ex.Join(in, ex.Schedule(collectTask, event).Handle())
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
// it, schedules answerInspectionCallsTask beside the nested publication's jobs, and
// dropInspectionTask for its beat after both, and returns that job.
func publishInspection(ex *kernel.Executor, in kernel.JobHandle, event inspectionDeliveryEvent, answerInspectionCallsTask *kernel.Task[InspectedEvent, kernel.NoResult], dropInspectionTask *kernel.Task[metronome.Beat, kernel.NoResult]) (inspectionDeliveryEvent, kernel.JobHandle) {
	inspected := InspectedEvent{Beat: event.beat}
	_, out := ex.Publish(in, inspected)
	answered := ex.Schedule(answerInspectionCallsTask, inspected, in).Handle()
	return event, ex.Schedule(dropInspectionTask, event.beat, out, answered).Handle()
}

// armInspectionCallOnEvent handles inspectionCallEvent: after in, it schedules
// armInspectionCallTask with the call's slot, and returns its job.
func armInspectionCallOnEvent(ex *kernel.Executor, in kernel.JobHandle, event inspectionCallEvent, armInspectionCallTask *kernel.Task[inspectionSlot, kernel.NoResult]) (inspectionCallEvent, kernel.JobHandle) {
	return event, ex.Schedule(armInspectionCallTask, event.slot, in).Handle()
}

// collectInput puts event behind those collected since the last update.
func collectInput(_ *kernel.Kernel, event collectedEvent, queueHandle kernel.Write[*inputQueue]) kernel.NoResult {
	queue := queueHandle.Get()
	queue.events = append(queue.events, event)
	return kernel.NoResult{}
}

// applyInput applies what was collected since the last update, timePassed ago, to the trees
// it laid out, and puts what that did into Interactions in place of what the last one's did.
func applyInput[ID comparable](_ *kernel.Kernel, timePassed time.Duration, queueHandle kernel.Write[*inputQueue], interactionsHandle kernel.Write[Interactions[ID]], inputHandle kernel.Read[*input.State], managerHandle kernel.Read[*platform.WindowManager], focusKeysHandle kernel.Read[FocusKeys], fontsHandle kernel.Read[canvas.FontLibrary]) kernel.NoResult {
	manager := managerHandle.Get()
	input := queueHandle.Get().takeInput(inputHandle.Get(), manager, focusKeysHandle.Get().(*focusKeys), timePassed)
	// Text fields measure text alone, so nothing holds the update up for an image.
	measurer := Measurer{fonts: fontsHandle.Get()}
	interactionsHandle.Get().(*interactions[ID]).applyInput(input, measurer, defaultCamera.FindWindow(manager))
	return kernel.NoResult{}
}

// openDeclaring empties the trees and opens them for the update's declaring,
// with the main window's pixels for Measure to go by.
func openDeclaring[ID comparable](k *kernel.Kernel, _ kernel.NoArg, declaringHandle kernel.Write[*declaringState[ID]], managerHandle kernel.Read[*platform.WindowManager]) kernel.NoResult {
	declaringHandle.Get().open(managerHandle.Get())
	return kernel.NoResult{}
}

// layOut closes the trees to the update's declaring and lays them out, each edited field clear of
// what the on-screen keyboard covers. It only reads Interactions, so a frame is drawn, and the game
// reads, while it runs.
func layOut[ID comparable](k *kernel.Kernel, update metronome.Beat, declaringHandle kernel.Write[*declaringState[ID]], interactionsHandle kernel.Read[Interactions[ID]], managerHandle kernel.Read[*platform.WindowManager], keyboardHandle kernel.Read[platform.OnScreenKeyboard], inventory render.Inventory, fontsHandle kernel.Read[canvas.FontLibrary], assets canvas.Assets) kernel.NoResult {
	declaringHandle.Get().layOut(update, &interactionsHandle.Get().(*interactions[ID]).state, managerHandle.Get(), keyboardHandle.Get(), inventory, Measurer{fonts: fontsHandle.Get(), assets: assets})
	return kernel.NoResult{}
}

// exchange puts the trees laid out in place of those drawn, with where their scroll areas are,
// and focus where that layout settled it, all that Interactions' write lock is held for.
func exchange[ID comparable](k *kernel.Kernel, _ kernel.NoArg, declaringHandle kernel.Write[*declaringState[ID]], interactionsHandle kernel.Write[Interactions[ID]]) kernel.NoResult {
	interactions := interactionsHandle.Get().(*interactions[ID])
	declaringHandle.Get().exchange(&interactions.drawing, &interactions.state)
	return kernel.NoResult{}
}

// showCursors shows the cursor shapes the elements last laid out give the windows, and puts
// back those asked for by others where they give none.
func showCursors[ID comparable](_ *kernel.Kernel, _ kernel.NoArg, interactionsHandle kernel.Read[Interactions[ID]], showerHandle kernel.Write[*cursorShower], managerHandle kernel.Write[*platform.WindowManager]) kernel.NoResult {
	showerHandle.Get().show(interactionsHandle.Get().(*interactions[ID]).drawing.cursorShapes, managerHandle.Get())
	return kernel.NoResult{}
}

// tellEditedTextFields tells input in which windows a text field is edited, so that typing holds
// the keyboard gamepad off there, but for the buttons bound to what acts while typing, and shows
// platform's on-screen keyboard while one is.
func tellEditedTextFields[ID comparable](_ *kernel.Kernel, _ kernel.NoArg, interactionsHandle kernel.Read[Interactions[ID]], tellerHandle kernel.Write[*editedTextFieldTeller], editedTextFieldsHandle kernel.Write[input.EditedTextFields], focusKeysHandle kernel.Read[FocusKeys], inputHandle kernel.Read[*input.State], keyboardHandle kernel.Write[platform.OnScreenKeyboard]) kernel.NoResult {
	tellerHandle.Get().tell(interactionsHandle.Get().(*interactions[ID]), focusKeysHandle.Get().(*focusKeys), inputHandle.Get(), input.ElevateEditedTextFields(editedTextFieldsHandle), platform.ElevateOnScreenKeyboard(keyboardHandle))
	return kernel.NoResult{}
}

// draw sets the cameras of the trees last laid out and records what they show, in the
// frame of beat. With an inspection asked for, it writes the frame down.
func draw[ID comparable](k *kernel.Kernel, beat metronome.Beat, list canvas.CommandList, interactionsHandle kernel.Read[Interactions[ID]], fontsHandle kernel.Read[canvas.FontLibrary], assets canvas.Assets, inspectionHandle kernel.Read[*inspectionState[ID]]) kernel.NoResult {
	drawing := &interactionsHandle.Get().(*interactions[ID]).drawing
	measurer := Measurer{fonts: fontsHandle.Get(), assets: assets}
	state := inspectionHandle.Get()
	if !state.request.isPending.Load() {
		drawing.draw(list, measurer, nil)
		return kernel.NoResult{}
	}
	trees := drawing.inspect()
	drawing.draw(list, measurer, trees)
	state.record(Inspection[ID]{Beat: beat, Trees: trees})
	return kernel.NoResult{}
}

// matchInspection puts canvas's inspection of event's frame beside ui's, where ui wrote
// that frame down for its pending request, and then publishes inspectionDeliveryEvent for
// it, in a batch of its own. Where ui did not, the request joined one canvas answered with
// an earlier frame, so it asks canvas again. With no request pending, it reads nothing.
func matchInspection[ID comparable](k *kernel.Kernel, event canvas.InspectedEvent, inspectionHandle kernel.Read[*inspectionState[ID]], assets canvas.Assets) kernel.NoResult {
	state := inspectionHandle.Get()
	if !state.request.isPending.Load() {
		return kernel.NoResult{}
	}
	canvasInspection, err := assets.ReadInspection(event)
	if err != nil {
		k.Logger().LogErr(err)
		return kernel.NoResult{}
	}
	if state.deliver(event.Beat, canvasInspection) {
		k.Publish(inspectionDeliveryEvent{beat: event.Beat})
	} else {
		assets.RequestInspection()
	}
	return kernel.NoResult{}
}

// armInspectionCall keeps slot's call of ui_inspection, unless it has given up, and asks
// for the next frame's inspection, as Inspector.RequestInspection does, the call waiting
// for the inspection of a frame ui writes down from now on, never one written down before
// it armed, even when the request it joins was asked for before.
func armInspectionCall[ID comparable](k *kernel.Kernel, slot inspectionSlot, calls kernel.Write[*pendingInspectionCalls], inspector Inspector[ID]) kernel.NoResult {
	if _, waiting := slot.Request(); waiting {
		calls.Get().add(slot, inspector.request())
	}
	return kernel.NoResult{}
}

// answerInspectionCalls answers, with the inspection event delivers, each call of
// ui_inspection its frame serves, and asks for another inspection while a call still
// waits for a later frame, the request it joined having been served by an earlier one. It
// reads nothing while no call waits.
func answerInspectionCalls[ID comparable](k *kernel.Kernel, event InspectedEvent, calls kernel.Write[*pendingInspectionCalls], inspector Inspector[ID]) kernel.NoResult {
	if len(calls.Get().entries) == 0 {
		return kernel.NoResult{}
	}
	inspection, err := inspector.ReadInspection(event)
	if err != nil {
		k.Logger().LogErr(err)
		return kernel.NoResult{}
	}
	if calls.Get().answer(inspection) {
		inspector.RequestInspection()
	}
	return kernel.NoResult{}
}

// dropInspection drops the inspection of the frame of beat, once InspectedEvent's jobs
// have run.
func dropInspection[ID comparable](k *kernel.Kernel, beat metronome.Beat, inspectionHandle kernel.Read[*inspectionState[ID]]) kernel.NoResult {
	inspectionHandle.Get().drop(beat)
	return kernel.NoResult{}
}
