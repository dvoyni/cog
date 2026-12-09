package sfx

import (
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
)

// Tasks is the resource holding every task sfx offers others to schedule,
// read in a later plugin's Init with configurator.Resource[sfx.Tasks]().
type Tasks struct {
	// Flush applies every operation recorded on the Queue since the last
	// flush, at once and in the order they were recorded, advances every
	// playhead by the delta it is given, hands the backend the flush's
	// changes in one Emit, and then publishes a VoiceEndedEvent for each
	// voice that ended, in order. A clip's bytes are read inside it,
	// synchronously, at the flush that first names the clip's path: it is the
	// one place sfx can stall. A prepare the backend finishes later is installed
	// at the top of a later flush, the voices waiting on it starting there from
	// their offsets. It polls the backend's device once, into DeviceView.
	//
	// sfx schedules it only on platform's ApplicationSuspendedEvent and
	// ApplicationResumedEvent, with a delta of zero, to apply them at once,
	// as Handlers says. A game schedules it on each update beat,
	// after its recorders, passing the beat's Delta plus its Lost, so the
	// playheads stay in step with what the device has played even after a
	// stall, and joins it into the handler's out dependency:
	//
	//	recorded := ex.Schedule(recordSounds, kernel.NoArg{})
	//	flushed := ex.Schedule(tasks.Flush, beat.Delta+beat.Lost, recorded.Handle())
	//	return beat, ex.Join(in, flushed.Handle())
	//
	// An operation recorded by a job not ordered before it lands in the next
	// flush, never lost.
	Flush *kernel.Task[time.Duration, kernel.NoResult]
}

// Handlers is the resource holding every event handler sfx subscribes, so a
// plugin listed after sfx orders its own around them with
// configurator.OrderSubscriptions:
//
//	handlers, _ := configurator.Resource[sfx.Handlers]()
//	configurator.OrderSubscriptions(mine, handlers.PauseVoices)
type Handlers struct {
	// PauseVoices handles platform.ApplicationSuspendedEvent: it records the
	// suspend and schedules a flush applying it, after the jobs of the
	// handlers before it, unless Config.PlayWhileSuspended is set.
	PauseVoices kernel.Sub[platform.ApplicationSuspendedEvent]
	// ResumeVoices handles platform.ApplicationResumedEvent: it records the
	// resume and schedules a flush applying it, after the jobs of the
	// handlers before it, unless Config.PlayWhileSuspended is set.
	ResumeVoices kernel.Sub[platform.ApplicationResumedEvent]
}

// Queue is the resource every operation is recorded on, under
// kernel.Write[sfx.Queue], by every recorder, and which each flush drains at
// once. It is not latest-wins: an operation is a delta and is never dropped.
// A recorder holds its write lock and nothing else.
type Queue = queue

// LiveVoices is the resource of the live voices, as of the last flush: read
// it under kernel.Read[sfx.LiveVoices]. It has no mutators, and the flush
// alone writes it. Every voice that ever existed is observable exactly once:
// it is in LiveVoices now, or its VoiceEndedEvent has fired.
type LiveVoices = liveVoices

// ClipTable is the resource of what sfx knows of each clip, by path, as of
// the last flush: read it under kernel.Read[sfx.ClipTable]. It has no
// mutators, and the flush alone writes it. A path is read once, at the flush
// that first names it, and the clip shared by every voice that plays it until
// a release forgets it. Info asks about a clip and never starts a load.
type ClipTable = clipTable

// BusVolumes is the resource of each bus's volume, as of the last flush: read
// it under kernel.Read[sfx.BusVolumes], as a settings screen draws its
// sliders. It has no mutators, and the flush alone writes it, from the
// volumes SetBus recorded, every bus at unity before any. sfx folds each
// voice's bus volume into its gains before the flush's changes leave, so a
// backend never learns a bus exists.
type BusVolumes = busVolumes

// Listener is the resource of where the game is heard from, as of the last
// flush: read it under kernel.Read[sfx.Listener]. It has no mutators: the
// game moves it by recording SetListener on the Queue, and the flush alone
// writes it. There is one, at the origin with no rotation before any call.
//
// sfx never reads a camera. A game copies a camera's transform across, its
// Position and Rotation, so the listener follows one only because the game
// says so.
type Listener = listener

// DeviceView is the resource of the sound device, as of the last flush: read
// it under kernel.Read[sfx.DeviceView], as a game drawing a prompt to enable
// sound or a rhythm game reading the latency does. It has no mutators: the
// flush alone writes it, from the backend's Device, polled once per flush. A
// device that is absent, not ready yet or lost reads not ready, and is a fact
// to read rather than an error: a voice's playhead advances whether or not
// anyone can hear it, and when the device turns ready every live voice is
// restarted where the world is now. A pause does not change it.
type DeviceView = deviceView
