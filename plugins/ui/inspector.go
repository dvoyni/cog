package ui

import (
	"fmt"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/canvas"
)

// Inspector is the task parameter through which a frame is inspected, for an agent's tool
// or a test, declared in a task's signature as kernel.Read is, ID being the game's own, as
// NewPlugin was given it:
//
//	func inspectOnKey(k *kernel.Kernel, event input.KeyEvent, inspector ui.Inspector[GameID]) kernel.NoResult
//
// It locks ui's inspection state and what canvas.Assets does, all for read, so tasks holding
// it run together, and with ui's layout and drawing. It is valid only while the task's job
// runs.
type Inspector[ID comparable] struct {
	state  kernel.Read[*inspectionState[ID]]
	assets canvas.Assets
}

// Declare declares Inspector's locks and answers it bound to what they guard.
func (Inspector[ID]) Declare(access *kernel.Access) Inspector[ID] {
	return Inspector[ID]{
		state:  access.Read[*inspectionState[ID]](),
		assets: canvas.Assets{}.Declare(access),
	}
}

// RequestInspection asks for an inspection of the first frame to begin after the call, and
// asks canvas and render for theirs of the same one, which InspectedEvent delivers. Where
// canvas is asked already, it may be a later one. One is asked for at a time: a request
// while one is pending, not yet delivered, joins it.
//
// The frame shows the trees as they were last laid out when it is drawn, so one asked for
// while an update reacts or declares may begin before that update is laid out, and show the
// one before: InspectedTree.Update tells which it is.
//
// Every frame drawn while the request is pending is written down, and every other pays
// one check, and allocates nothing for it.
func (i Inspector[ID]) RequestInspection() {
	i.request()
}

// ReadInspection answers event's inspection, with canvas's in it. It answers it only
// while the jobs of event's publication run, so a handler of InspectedEvent calls it in a
// task it joins into the out dependency it returns; later, it answers an error.
func (i Inspector[ID]) ReadInspection(event InspectedEvent) (Inspection[ID], error) {
	inspection, ok := i.state.Get().read(event.Beat)
	if !ok {
		return Inspection[ID]{}, fmt.Errorf("ui: reading the inspection of beat %d, which is read only while InspectedEvent's jobs run", event.Beat.Tick)
	}
	return inspection, nil
}

// request asks as RequestInspection does, and answers the tick of the first frame ui may
// write down for it, every frame written down before being of an earlier tick.
func (i Inspector[ID]) request() uint64 {
	// Pending first, so that ui writes down the first frame canvas may inspect for it.
	firstTick := i.state.Get().request.setPending()
	i.assets.RequestInspection()
	return firstTick
}
