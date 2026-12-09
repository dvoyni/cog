package metronome

import "github.com/dvoyni/cog/kernel"

// scheduleSuspend is Handlers.PauseTracks, with suspended true, and
// Handlers.ResumeTracks, with false: it schedules setSuspendedTask to pause
// every track that does not run while suspended, or to resume them, after
// in.
func scheduleSuspend[E any](ex *kernel.Executor, in kernel.JobHandle, event E, suspended bool, setSuspendedTask *kernel.Task[bool, kernel.NoResult]) (E, kernel.JobHandle) {
	return event, ex.Schedule(setSuspendedTask, suspended, in).Handle()
}

// setSuspended pauses every track that does not run while suspended, or
// resumes them, as the application is suspended or comes back, on the pause
// state PauseControl acts on, from the job holding its lock.
func setSuspended(_ *kernel.Kernel, suspended bool, control kernel.Write[PauseControl]) kernel.NoResult {
	control.Get().state.setSuspended(suspended)
	return kernel.NoResult{}
}

// pumpWhileSuspended handles the suspended pump's own event: it schedules
// platform's pump, processEventsTask, after in, so the resume is read while
// the tracks that run it are paused.
func pumpWhileSuspended(ex *kernel.Executor, in kernel.JobHandle, event suspendedPumpEvent, processEventsTask *kernel.Task[kernel.NoArg, kernel.NoResult]) (suspendedPumpEvent, kernel.JobHandle) {
	return event, ex.Schedule(processEventsTask, kernel.NoArg{}, in).Handle()
}
