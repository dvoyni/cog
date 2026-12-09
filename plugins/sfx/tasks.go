package sfx

import (
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/platform"
)

// makeFlushBody requests the nine handles of Tasks.Flush, sfx's every
// resource and platform.FS, and answers its body, which runs flush over them.
// The kernel's RegisterTaskN helpers end at eight handles, so the flush is
// registered with RegisterTask and this constructor.
func makeFlushBody(access *kernel.Access) kernel.TaskBody[time.Duration, kernel.NoResult] {
	queueHandle := access.Write[Queue]()
	voicesHandle := access.Write[LiveVoices]()
	clipsHandle := access.Write[ClipTable]()
	busesHandle := access.Write[BusVolumes]()
	listenerHandle := access.Write[Listener]()
	deviceHandle := access.Write[DeviceView]()
	stateHandle := access.Write[*flushState]()
	ringHandle := access.Write[*endingRing]()
	filesHandle := access.Read[platform.FS]()
	return func(k *kernel.Kernel, delta time.Duration) kernel.NoResult {
		return flush(k, delta, queueHandle, voicesHandle, clipsHandle, busesHandle, listenerHandle, deviceHandle, stateHandle, ringHandle, filesHandle)
	}
}

// flush is the body of Tasks.Flush. It holds every resource of sfx's at once,
// which is what applying a flush atomically means in lock terms: no recorder
// is mid-append while the queue is drained, and no reader sees half a flush's
// voices. In order, it counts itself in the ring of endings; installs the
// prepares the backend finished since the last flush; applies the operations
// recorded, a clip named for the first time read and prepared there, and a
// release ending the voices on its clip before destroying it, and then the
// bus volumes, the listener, the pause and the application's suspend they
// coalesced to; binds the voices
// waiting on a clip that is now ready, those just played among them, ending
// each one-shot that is past its clip's end, and ends those whose clip
// failed; advances every playhead by delta; computes every live voice's
// params, the W3C equations against the listener, its bus's volume, the
// pause and the suspend; polls the backend's device into DeviceView; hands
// the backend the flush's changes, restating a voice only when its params
// differ from those the backend holds, and every voice it holds restarted at
// its playhead, with those params, when the device has just turned ready;
// tells the backend's device to rest or wake when the suspend changed; frees
// the slots whose
// voices ended, only now that their stops are handed over, for the next
// flush's plays; and publishes each ending, writing it beside its event into
// the ring of endings, stamped with the flush's count.
func flush(k *kernel.Kernel, delta time.Duration, queueHandle kernel.Write[Queue], voicesHandle kernel.Write[LiveVoices], clipsHandle kernel.Write[ClipTable], busesHandle kernel.Write[BusVolumes], listenerHandle kernel.Write[Listener], deviceHandle kernel.Write[DeviceView], stateHandle kernel.Write[*flushState], ringHandle kernel.Write[*endingRing], filesHandle kernel.Read[platform.FS]) kernel.NoResult {
	queue := queueHandle.Get()
	voices := voicesHandle.Get()
	clips := clipsHandle.Get()
	buses := busesHandle.Get()
	heardFrom := listenerHandle.Get()
	state := stateHandle.Get()
	lastEndings := ringHandle.Get()
	backend := state.backend.Get()
	lastEndings.flushCount++
	state.changes.reset()
	state.endings = state.endings[:0]
	clips.drain(k, backend)
	for _, recorded := range queue.state.operations {
		switch recorded.kind {
		case operationPlay:
			clips.load(k, filesHandle.Get(), backend, recorded.path)
			voices.start(recorded, &state.endings, &state.changes.Stops)
		case operationStop:
			voices.stop(recorded.voice, &state.endings)
		case operationSetVoice:
			voices.set(recorded)
		case operationSeek:
			voices.seek(recorded.voice, recorded.offset, &state.endings)
		case operationStopBus:
			voices.stopBus(recorded.bus, &state.endings)
		case operationPreload:
			clips.load(k, filesHandle.Get(), backend, recorded.path)
		case operationRelease:
			voices.release(recorded.path, &state.endings)
			clips.release(k, recorded.path, &state.changes.Destroys)
		case operationReleaseAll:
			voices.releaseAll(&state.endings)
			clips.releaseAll(k, &state.changes.Destroys)
		}
	}
	queue.state.operations = queue.state.operations[:0]
	buses.apply(queue.state.busVolumeSets)
	clear(queue.state.busVolumeSets)
	heardFrom.apply(queue.state.listener)
	listenerHandle.Set(heardFrom)
	queue.state.listener = ListenerOptions{}
	if paused, recorded := queue.state.paused.Get(); recorded {
		voices.table.paused = paused
		queue.state.paused = m.Maybe[bool]{}
	}
	suspended, suspendRecorded := queue.state.applicationSuspended.Get()
	suspendChanged := suspendRecorded && suspended != voices.table.applicationSuspended
	if suspendRecorded {
		voices.table.applicationSuspended = suspended
		queue.state.applicationSuspended = m.Maybe[bool]{}
	}
	voices.resolve(clips, &state.endings)
	voices.advance(delta, &state.endings)
	voices.computeParams(heardFrom, buses)
	wasReady := deviceHandle.Get().device.Ready
	device := backend.Device()
	deviceHandle.Set(deviceView{device: device})
	if device.Ready && !wasReady {
		voices.restate()
	}
	voices.collect(&state.changes)
	backend.Emit(&state.changes)
	if suspendChanged {
		backend.Suspend(suspended)
	}
	queue.rankSlots(voices, buses, heardFrom)
	for _, ending := range state.endings {
		lastEndings.write(ending.path, ending.event.Reason)
		k.Publish(ending.event)
	}
	return kernel.NoResult{}
}

// listVoices is the constructor of sfx_voices's task: it requests read
// handles of the views the answer is made from and of the ring of endings,
// and answers the body, which makes the answer from what the last flush left
// and so costs no flush.
func listVoices(access *kernel.Access) func(k *kernel.Kernel, request voicesRequest) (voicesResponse, error) {
	voicesHandle := access.Read[LiveVoices]()
	listenerHandle := access.Read[Listener]()
	deviceHandle := access.Read[DeviceView]()
	busesHandle := access.Read[BusVolumes]()
	ringHandle := access.Read[*endingRing]()
	return func(*kernel.Kernel, voicesRequest) (voicesResponse, error) {
		return makeVoicesResponse(voicesHandle.Get(), listenerHandle.Get(), deviceHandle.Get(), busesHandle.Get(), ringHandle.Get()), nil
	}
}

// scheduleSuspend is Handlers.PauseVoices, with suspended true, and
// Handlers.ResumeVoices, with false: unless playWhileSuspended, it schedules
// recordSuspendTask to record the application's suspend or its resume, after
// in, and flushTask after it, with a delta of zero, applying it at once,
// advancing no playhead, since the suspend pauses the track a game flushes
// on.
func scheduleSuspend[E any](ex *kernel.Executor, in kernel.JobHandle, event E, suspended, playWhileSuspended bool, recordSuspendTask *kernel.Task[bool, kernel.NoResult], flushTask *kernel.Task[time.Duration, kernel.NoResult]) (E, kernel.JobHandle) {
	if playWhileSuspended {
		return event, in
	}
	recorded := ex.Schedule(recordSuspendTask, suspended, in)
	return event, ex.Schedule(flushTask, 0, recorded.Handle()).Handle()
}

// recordSuspend records on the queue the application's suspend, or its
// resume, with false, for the next flush to apply, the last recorded
// winning, as SetPaused's pause does.
func recordSuspend(_ *kernel.Kernel, suspended bool, queueHandle kernel.Write[Queue]) kernel.NoResult {
	queueHandle.Get().state.applicationSuspended = m.Some(suspended)
	return kernel.NoResult{}
}
