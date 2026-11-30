package ui

import (
	"fmt"
	"slices"

	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/metronome"
)

// inspector is the Inspector ui installs: it keeps the inspection RequestInspection asks
// for, from its request to its delivery. While a request is pending, ui writes down each
// frame it draws and asks canvas in it; canvas's InspectedEvent then names the frame
// canvas and render inspected, and the one ui wrote down of it is delivered, canvas's
// in it, until InspectedEvent's jobs have run. Writing down every frame of a pending
// request keeps the accounts of one frame even where canvas's request joins one already
// pending, or lands while a frame begins.
//
// Jobs holding its read lock run together, so it is guarded within, by request's mutex.
type inspector[ID comparable] struct {
	request *inspectionRequest
	// recordedFrames are the frames written down while the request is pending, the
	// oldest first, and deliveredInspections those whose InspectedEvent's jobs run.
	recordedFrames       []Inspection[ID]
	deliveredInspections []Inspection[ID]
}

// RequestInspection asks for an inspection of a frame yet to be drawn, and of canvas's
// and render's of the same one, which InspectedEvent delivers. ui asks canvas as it next
// lays out or draws, and the frame is the first that begins after that: asked for while
// an update reacts or declares, the first to begin once the update has laid out. One is
// asked for at a time: a request while one is pending, not yet delivered, joins it.
//
// Every frame drawn while the request is pending is written down, and every other pays
// one check, and allocates nothing for it.
func (i *inspector[ID]) RequestInspection() {
	i.request.isPending.Store(true)
}

// ReadInspection answers event's inspection, with canvas's in it. It answers it only
// while the jobs of event's publication run, so a handler of InspectedEvent calls it in a
// task it joins into the out dependency it returns; later, it answers an error.
func (i *inspector[ID]) ReadInspection(event InspectedEvent) (Inspection[ID], error) {
	i.request.mutex.Lock()
	defer i.request.mutex.Unlock()
	index := slices.IndexFunc(i.deliveredInspections, func(delivered Inspection[ID]) bool { return delivered.Beat == event.Beat })
	if index < 0 {
		return Inspection[ID]{}, fmt.Errorf("ui: reading the inspection of beat %d, which is read only while InspectedEvent's jobs run", event.Beat.Tick)
	}
	return i.deliveredInspections[index], nil
}

// record writes inspection down, of the frame drawn while a request was pending, with the
// reports logged since it was made, unless that request was delivered since.
func (i *inspector[ID]) record(inspection Inspection[ID]) {
	i.request.mutex.Lock()
	defer i.request.mutex.Unlock()
	if !i.request.isPending.Load() {
		return
	}
	inspection.Reports = slices.Clone(i.request.reports)
	i.recordedFrames = append(i.recordedFrames, inspection)
}

// deliver delivers the frame of beat, which canvas inspected, with canvasInspection
// in it, and answers true, where it was written down: the request is then answered, and
// the other frames written down for it forgotten. Otherwise it forgets the frames up to
// beat, which canvas will not inspect now, and answers false.
func (i *inspector[ID]) deliver(beat metronome.Beat, canvasInspection canvas.Inspection) bool {
	i.request.mutex.Lock()
	defer i.request.mutex.Unlock()
	index := slices.IndexFunc(i.recordedFrames, func(recorded Inspection[ID]) bool { return recorded.Beat == beat })
	if index < 0 {
		i.recordedFrames = slices.DeleteFunc(i.recordedFrames, func(recorded Inspection[ID]) bool { return recorded.Beat.Tick <= beat.Tick })
		return false
	}
	inspection := i.recordedFrames[index]
	inspection.Canvas = canvasInspection
	i.deliveredInspections = append(i.deliveredInspections, inspection)
	i.recordedFrames = nil
	i.request.reports = nil
	i.request.isPending.Store(false)
	return true
}

// drop drops the inspection of the frame of beat, once its InspectedEvent's jobs have
// run.
func (i *inspector[ID]) drop(beat metronome.Beat) {
	i.request.mutex.Lock()
	defer i.request.mutex.Unlock()
	i.deliveredInspections = slices.DeleteFunc(i.deliveredInspections, func(delivered Inspection[ID]) bool { return delivered.Beat == beat })
}
