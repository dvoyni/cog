package ui

import (
	"slices"

	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/metronome"
)

// inspectionState is ui's private state of the inspection Inspector.RequestInspection asks
// for, from its request to its delivery. While a request is pending, ui writes down each
// frame it draws; canvas's InspectedEvent then names the frame canvas and render
// inspected, and the one ui wrote down of it is delivered, canvas's in it, until
// InspectedEvent's jobs have run. Writing down every frame of a pending request keeps the
// accounts of one frame even where canvas's request joins one already pending, or lands
// while a frame begins.
//
// Every task that uses it locks it for read, so those run together, and it is guarded
// within, by request's mutex.
type inspectionState[ID comparable] struct {
	request *requestedInspection
	// recordedFrames are the frames written down while the request is pending, the
	// oldest first, and deliveredInspections those whose InspectedEvent's jobs run.
	recordedFrames       []Inspection[ID]
	deliveredInspections []Inspection[ID]
}

// record writes inspection down, of the frame drawn while a request was pending, with the
// reports logged since it was made, unless that request was delivered since.
func (s *inspectionState[ID]) record(inspection Inspection[ID]) {
	s.request.mutex.Lock()
	defer s.request.mutex.Unlock()
	if !s.request.isPending.Load() {
		return
	}
	inspection.Reports = slices.Clone(s.request.reports)
	s.recordedFrames = append(s.recordedFrames, inspection)
	s.request.lastRecordedTick = inspection.Beat.Tick
}

// deliver delivers the frame of beat, which canvas inspected, with canvasInspection
// in it, and answers true, where it was written down: the request is then answered, and
// the other frames written down for it forgotten. Otherwise it forgets the frames up to
// beat, which canvas will not inspect now, and answers false.
func (s *inspectionState[ID]) deliver(beat metronome.Beat, canvasInspection canvas.Inspection) bool {
	s.request.mutex.Lock()
	defer s.request.mutex.Unlock()
	index := slices.IndexFunc(s.recordedFrames, func(recorded Inspection[ID]) bool { return recorded.Beat == beat })
	if index < 0 {
		s.recordedFrames = slices.DeleteFunc(s.recordedFrames, func(recorded Inspection[ID]) bool { return recorded.Beat.Tick <= beat.Tick })
		return false
	}
	inspection := s.recordedFrames[index]
	inspection.Canvas = canvasInspection
	s.deliveredInspections = append(s.deliveredInspections, inspection)
	s.recordedFrames = nil
	s.request.reports = nil
	s.request.isPending.Store(false)
	return true
}

// read answers the inspection of the frame of beat while it is delivered.
func (s *inspectionState[ID]) read(beat metronome.Beat) (Inspection[ID], bool) {
	s.request.mutex.Lock()
	defer s.request.mutex.Unlock()
	index := slices.IndexFunc(s.deliveredInspections, func(delivered Inspection[ID]) bool { return delivered.Beat == beat })
	if index < 0 {
		return Inspection[ID]{}, false
	}
	return s.deliveredInspections[index], true
}

// drop drops the inspection of the frame of beat, once its InspectedEvent's jobs have
// run.
func (s *inspectionState[ID]) drop(beat metronome.Beat) {
	s.request.mutex.Lock()
	defer s.request.mutex.Unlock()
	s.deliveredInspections = slices.DeleteFunc(s.deliveredInspections, func(delivered Inspection[ID]) bool { return delivered.Beat == beat })
}
