package mux

import (
	"time"

	"github.com/dvoyni/cog/kernel"
)

// step is the body of Tasks.Step: it advances the timeline's time by delta
// times its speed, unless it is paused, samples every path's overrides at the
// new time, and then calls each callback that came due, in time order, given
// the model. Once it ends, the cues raised before the Step before it ended
// are no longer read.
func step[M any, D comparable](_ *kernel.Kernel, delta time.Duration, modelHandle kernel.Write[*M], timelineHandle kernel.Write[Timeline[M, D]]) kernel.NoResult {
	state := timelineHandle.Get().state
	if !state.isPaused {
		state.now += time.Duration(float64(delta) * state.speed)
	}
	for _, path := range state.pathStates {
		if path != nil {
			path.takeSample(state.now, state.easings)
		}
	}
	// The callback leaves the schedule and the cache before it is called, so
	// the callbacks it schedules or cancels find both as they stand, and one
	// it schedules at or before now is called in turn.
	model := modelHandle.Get()
	for lastIndex := len(state.callbacks) - 1; lastIndex >= 0 && state.callbacks[lastIndex].start <= state.now; lastIndex = len(state.callbacks) - 1 {
		scheduled := state.callbacks[lastIndex]
		function := state.callbackCache[scheduled.index]
		state.callbacks = state.callbacks[:lastIndex]
		state.callbackCache[scheduled.index] = nil
		state.freeCallbackIndices = append(state.freeCallbackIndices, scheduled.index)
		function(model, WriteTimeline[M, D]{timelineSide: timelineSide[M, D]{state}, isCallback: true, callbackStart: scheduled.start})
	}
	state.stepCount++
	return kernel.NoResult{}
}
