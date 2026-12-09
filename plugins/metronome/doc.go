// Package metronome paces the work a kernel does over time.
//
// An application declares tracks in metronome's Config, given as a *Config
// under PluginName in the kernel's config. NewTrack gives a track its name, a
// lowercase identifier unique within the metronome by which people, tests and
// agents refer to it, its event type, which embeds Beat, and its Settings.
// Each track runs on its own goroutine from metronome's Start to its Stop and
// publishes its event as beats, so its handlers run there and a slow handler
// delays no other track.
//
//	&metronome.Config{Tracks: []metronome.Track{
//		metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(60)),
//	}}
//
// A fixed-step track's deadlines are computed from the clock's epoch, one
// step apart, never summed from sleeps. Being past the next deadline is debt:
// the steps owed and not yet published, capped by Settings.MaxDebt. Owed steps
// publish back-to-back; a step owed past the cap is dropped, gets no tick, and
// its time is the next beat's Lost, so TimeFromStart is always the sum of
// Delta + Lost over the track's beats.
//
// A variable track, from Variable, has no step: each beat's Delta is the time
// since the previous beat, clamped to Settings.MaxDelta after a stall, the
// time clamped away being its Lost. Settings.MinInterval is the least time
// between two beats; with none, the track's timer is reset to now and the
// track beats as soon as its in-flight limit allows.
//
// A beat is in flight until its publication's out dependency finishes: the
// job the last handler hands back. A track starts a new beat only while fewer
// than Settings.MaxInFlight of its beats are in flight; FixedStep keeps one,
// so a handler holding its out dependency open stalls the track, which
// catches up within its debt cap once released.
//
// The draw modes of a render track are combinations of a variable track's
// settings, not modes of their own:
//
//   - vsync: MaxInFlight 1 and a 1/240 s MinInterval, Variable plus the
//     floor. A FIFO acquire blocks on the display, holding the beat in
//     flight, and the display paces the track. One beat in flight takes about
//     a frame off the gap between a beat's time and the display, since a
//     second would only queue behind the present; the floor keeps a minimized
//     application, whose acquire does not block, from spinning. Acquiring
//     late, after the frame is recorded, would bring two beats in flight back.
//   - limit(fps): MinInterval 1/fps, plus a MaxInFlight.
//   - uncapped: a MaxInFlight alone.
//
// A handler that schedules a pinned job returns it in its out dependency,
// ex.Join(in, job), so the in-flight limit sees it. Otherwise each beat
// schedules another such job, and they pile up behind a blocked main thread.
//
// A track interpolates against a fixed-step reference track named by
// Settings.InterpolateAgainst, its event type:
//
//	settings := metronome.Variable()
//	settings.InterpolateAgainst = reflect.TypeFor[metronome.UpdateEvent]()
//	metronome.NewTrack[RenderEvent]("render", settings)
//
// Each beat's InterpolatedTick is the reference track's last tick published
// before it, whose state its tasks read, and Alpha is how far past that
// tick's deadline it falls, in the reference track's steps, in [0,1). While
// the reference track is in debt, Alpha is the largest float32 below 1, so
// the beat shows the newest state.
//
// A task holding kernel.Write[metronome.PauseControl] pauses and resumes
// tracks by name, and only the tracks it names stop: pausing the update track
// and leaving the render track beating freezes the game while it still draws.
// The time a track spends paused does not exist for it: once resumed, it owes
// nothing for that time, and its TimeFromStart leaves it out. A track
// interpolating against a paused track shows its last tick, at the largest
// Alpha below 1. PauseControl.StepOnce steps paused tracks once a number of
// times, counted in steps of the first track named: the tracks named publish
// what falls due in that span deadline by deadline, as ManualClock.Advance
// walks a clock, and stay paused.
//
// metronome pauses every track on platform's ApplicationSuspendedEvent, as
// Android sends when the player leaves the game, and resumes them on
// ApplicationResumedEvent, as Pause and Resume would, so the time away does
// not exist for them. A track whose Settings.RunWhileSuspended is set keeps
// beating. The suspend is kept apart from PauseControl: a track the game
// paused stays paused once the application comes back, and one it paused or
// resumed meanwhile is as it left it. While suspended, metronome schedules
// platform's pump itself every Config.SuspendedPumpInterval, since a game
// runs it on a track the suspend pauses, and the resume would otherwise never
// be read; so platform is listed before metronome. Desktop systems report
// neither event.
//
// An agent pauses, resumes and steps once tracks by name through
// metronome_time, a capability metronome binds to mcp's socket when a plugin
// declares it, answering a TimeResponse: each track's kind, step, pause and
// last tick. A step once waits until its beats have settled.
//
// metronome reads time only through its Clock. The default, a WallClock,
// reads monotonic time with the epoch at Start; Config.Clock gives another. A
// ManualClock moves only when told: Advance walks every track deadline by
// deadline, letting each beat due publish and settle, and Jump moves time at
// once, as a stall would, so debt builds. A variable track beats at most once
// per Advance or Jump, at its target time, and both skip a paused track.
// metronome hands its clock a wait callback, through which ManualClock.Wait
// returns once every track has settled: no beat in flight and no debt, or
// paused.
//
// metronome knows nothing of rendering, windows, input or the ECS.
//
// See docs/design.md.
package metronome
