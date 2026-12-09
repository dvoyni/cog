# metronome: design

`github.com/dvoyni/cog/plugins/metronome` paces the work a kernel does over time. An
application declares named **tracks**; each track publishes its own event type
as **beats**, on a fixed or a variable step, with its own settings. metronome
knows nothing about rendering, windows, input or the ECS: a server declares an
update track, a client adds a render track carrying gfx's `RenderEvent`, and
gfx's draw chain hangs off it. Nothing in `main` drives frames (see the
kernel's *The main thread and pacing*); metronome is what keeps the beat.

Status: built, with what the
[mcp map](https://github.com/dvoyni/cog/issues/1082) added: track names,
pausing, resuming, *step once* and the *Agent tool*, and with the pause
across [the application's suspend](https://github.com/dvoyni/cog/issues/1400).
The
decisions come from the
[metronome map](https://github.com/dvoyni/cog/issues/609) and that one; each
section links the ticket that holds its detail.

## Constraints

- **Render-agnostic.** metronome imports the kernel, for its agent tool
  mcp's `capability` contract, and for the application's suspend platform's
  events and its `Tasks`, and nothing else of cog. gfx and the ECS hang off
  its events; it never imports them.
- **Alloc-free per beat.** Once started, publishing a beat, waiting for the
  next one and tracking what is in flight allocate nothing: timers and
  signals are made once per track and reused. Pausing, resuming and
  stepping once allocate nothing either.
- **One clock.** metronome reads time only through its `Clock`, never the
  standard library's clock, so a test or an agent can replace time entirely.
- **No time scale.** A track ticks from `Start` to `Stop`, stopping between
  them only while paused by name (see
  [Pause and step once](#pause-and-step-once)) or while the application is
  suspended (see [The application's suspend](#the-applications-suspend)). A scaled clock is a game
  clock, above metronome.

## Shape

| Type | Role |
|---|---|
| `Plugin` | The kernel plugin, from `NewPlugin()`. Runs one goroutine per track between `Start` and `Stop`. It installs its `Clock` as a resource, for a plugin listed after it, such as gfx, to make stopwatches from, `PauseControl` beside it, and `Handlers`, its subscriptions to the application's suspend and resume. It binds `metronome_time` when mcp is listed. |
| `Config` | metronome's part of the kernel's config, under `PluginName`: its `Clock`, its `Tracks` and the `SuspendedPumpInterval`. |
| `NewTrack[E]` | Declares a track publishing `E`, by its name and its `Settings`, for `Config.Tracks`: `NewTrack[E](name, settings)`. |
| `PauseControl` | The resource that pauses, resumes and steps once the tracks it names: `Pause`, `Resume`, `StepOnce`, `Paused`; and names the track of an event type: `TrackName`. |
| `Beat` | The header every track event embeds: `Tick`, `Delta`, `Lost`, `TimeFromStart`, `Alpha`, `InterpolatedTick`. |
| `Settings` | A track's pacing: step or interval, in-flight limit, debt cap, delta clamp, reference track; and whether it runs while the application is suspended. Presets `FixedStep(hz)` and `Variable()`. |
| `UpdateEvent` | The one event metronome ships: a plain `struct{ Beat }` for an update track. |
| `Clock`, `Timer` | Where time comes from, how a track waits, and how a clock waits for the tracks to settle. `WallClock` is the default. |
| `Stopwatch` | A named measure of the time since its `Start`, by the clock that made it, for a plugin that reads time without keeping the clock. |
| `ManualClock` | A `Clock` driven by hand, for tests and deterministic runs: `Advance`, `Jump`, `Wait`, `LengthenNext`. |

## Tracks

([Update and draw event shapes](https://github.com/dvoyni/cog/issues/627),
[mcp: pause, step and hold, v1's app_time, on metronome's tracks](https://github.com/dvoyni/cog/issues/1086))

- **No built-in tracks.** A track exists only when the application declares
  it in metronome's `Config`, as `NewTrack[E](name, settings)` in `Tracks`.
  A server declares one track, a client two or more.
- **Every track is named.** The name is required, a lowercase identifier,
  unique within the metronome; anything else panics, naming the track:
  `NewTrack` checks its form, and metronome's `Init` that no two tracks
  share it. The
  name is how people, tests and agents refer to a track: every call that
  pauses, resumes or steps names the tracks it means.

  ```go
  metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(60)),
  metronome.NewTrack[gfx.RenderEvent]("render", metronome.Variable()),
  ```
- **Tracks are config.** No plugin reaches metronome to add one: the
  application, which spawns the kernel, decides every track and its
  settings, as it decides everything else in the config.
- **The event is the user's.** `E` embeds `metronome.Beat`, and whatever else
  it holds is the payload:

  ```go
  type HitEvent struct {
  	metronome.Beat
  	Target EntityID
  }
  ```

  gfx's `RenderEvent` is the beat alone, `struct{ metronome.Beat }`: gfx's
  handler publishes its own `DrawEvent` inside it
  ([gfx's shape in today's kernel](https://github.com/dvoyni/cog/issues/659)).

  metronome stamps the header through an unexported method on `*Beat`,
  promoted through the embedding, so `NewTrack` is constrained to
  `[E any, P interface{ *E; beater }]`. A track's event type stays its
  identity in the kernel, beside its name: two tracks of one event type are
  a composition error and panic.
- **Tracks are independent.** Each runs on its own goroutine and publishes on
  it, so its handlers run there and a slow handler delays no other track.
  Locks order the work: a render task that reads the world waits for the
  update's write scheduled before it.
- **gfx ships only `RenderEvent`,** no track and no preset: the application
  declares the render track and picks its settings.

## Beat

([Update and draw event shapes](https://github.com/dvoyni/cog/issues/627),
[Catch-up cap](https://github.com/dvoyni/cog/issues/628),
[Clock source](https://github.com/dvoyni/cog/issues/629))

| Field | Type | Holds |
|---|---|---|
| `Tick` | `uint64` | This beat's number on its own track, from 1, never reset. Dropped steps get no number, so it stays contiguous. |
| `Delta` | `time.Duration` | On a fixed-step track, the step. On a variable track, the clock time since the previous beat, raw and unsmoothed, clamped to `MaxDelta` when set. |
| `Lost` | `time.Duration` | Time thrown away just before this beat, by dropped steps or the `MaxDelta` clamp; 0 when on pace. On a fixed-step track, a whole multiple of the step. |
| `TimeFromStart` | `time.Duration` | On a fixed-step track, the tick's deadline from the epoch; on a variable track, the publish time from the epoch. Either leaves out the time the track spent paused. |
| `Alpha` | `float32` | In [0,1): how far past `InterpolatedTick` this beat falls, for blending its predecessor into it. |
| `InterpolatedTick` | `uint64` | The last tick of the reference track published before this beat. |

- **Every field is zero** on an event published by hand, not by metronome.
- **One invariant on every track:** `TimeFromStart` = Σ (`Delta` + `Lost`)
  over its beats. On a fixed-step track that is `Tick` × step plus the
  `Lost` so far.
- `Delta` shares a word with the ECS **Delta**; they belong to different
  contexts, and the clash is accepted.

## Pacing

### Fixed-step tracks

([Catch-up cap](https://github.com/dvoyni/cog/issues/628),
[Clock source](https://github.com/dvoyni/cog/issues/629))

- **Deadlines are computed:** tick n is due at epoch + n × step, shifted by
  the time the track spent paused, never summed from sleeps, so timer jitter
  never becomes drift.
- **Debt.** Being past the next deadline is debt: steps owed but not yet
  published. `MaxDebt` caps it, 4 by default; a step owed past the cap is
  dropped, and its time shows in the next beat's `Lost`.
- **Owed steps publish back-to-back,** as soon as the in-flight limit allows:
  a track behind has no deadlines left to wait for.
- **`FixedStep(hz)`** sets the step to 1/hz (hz zero is 60) and
  `MaxInFlight: 1`, so a step publishes only once the previous one has
  finished, and time piles up only in the debt, never as queued jobs.
- At stop, debt is discarded: there is no final beat.

### Variable tracks

([Clock source](https://github.com/dvoyni/cog/issues/629),
[The os pump and the tracks](https://github.com/dvoyni/cog/issues/632))

- **`MinInterval`** is the least time between two beats; zero is none.
- **`MaxDelta`** clamps `Delta` after a stall; zero is no clamp. The clamped
  time is that beat's `Lost`.
- `MaxDebt` means nothing here.

### In flight

([Update and draw event shapes](https://github.com/dvoyni/cog/issues/627),
[Clock source](https://github.com/dvoyni/cog/issues/629))

- **A beat is in flight** until its publication's out dependency finishes:
  the job the last handler hands back. metronome arms a reused
  `kernel.Signal` on it with `Kernel.Notify`.
- **`MaxInFlight N`:** a new beat starts only while fewer than N of the
  track's beats are in flight. Zero, the default, is no limit.
- **A track is settled** when no beat of it is in flight and it owes no debt.
  A paused track counts as settled, so the clock's wait callback does not
  wait on it.
- **The draw modes are setting combinations,** documented, not built in:

  | Mode | Settings |
  |---|---|
  | vsync | `MaxInFlight: 1` and a 1/240 s `MinInterval`, `Variable()` plus the floor: a FIFO acquire blocks on the display and holds the beat in flight, so the display paces the track. One beat in flight takes about a frame off the gap between a beat's time and the display, since a second would only queue behind the present; the floor keeps a minimized application, whose acquire does not block, from spinning. Acquiring late, after the frame is recorded, would bring two beats in flight back |
  | limit(fps) | `MinInterval: 1/fps`, plus `MaxInFlight` |
  | uncapped | `MaxInFlight` alone |

- **A handler that schedules a pinned job returns it in its out
  dependency** (`ex.Join(in, job)`), so the in-flight limit sees it.
  Otherwise each beat schedules another such job, and they pile up behind a
  blocked main thread. platform's docs say the same of `ProcessEvents`.

### Waiting

([Clock source](https://github.com/dvoyni/cog/issues/629),
[Manual clock for tests and deterministic replays](https://github.com/dvoyni/cog/issues/631))

- **Every beat waits on its track's timer.** A fixed-step track resets it to
  the next deadline, a variable track to the previous beat plus
  `MinInterval`, or to now when it has none. The clock decides when a
  deadline counts as reached, so any clock can hold back any track.
- The track goroutine `select`s on its timer, on the signal of its oldest
  beat in flight, and on stop. It publishes once the deadline is reached (or
  debt is owed) and a slot is free.

## Interpolation

([Update and draw event shapes](https://github.com/dvoyni/cog/issues/627),
[Clock source](https://github.com/dvoyni/cog/issues/629))

- **`Settings.InterpolateAgainst`** names a fixed-step track by its event
  type, the **reference track**. Unset, `Alpha` and `InterpolatedTick` are
  zero.
- Tracks share only the reference track's last published tick and its
  deadline, through atomics.
- At a beat's publish, `InterpolatedTick` is that tick T, and `Alpha` is
  (now − deadline(T)) / step. While the reference track is in debt, or
  paused (see [Pause and step once](#pause-and-step-once)), `Alpha` is
  clamped to the largest `float32` below 1, so the beat shows T, the newest
  state.
- `InterpolatedTick`'s state is the one the beat's tasks read: locks order
  them after the writes T's publication scheduled. It also lets agents match
  a frame to the tick it shows.

## Pause and step once

([mcp: pause, step and hold, v1's app_time, on metronome's tracks](https://github.com/dvoyni/cog/issues/1086))

- **Pause is per track, by name.** Every call names the tracks it means, and
  only those stop: an agent, a test or a game's debug key pauses, resumes
  and steps the tracks it names, and nothing else moves. v1 stopped the
  tick, not the frame; here that is the caller's choice: pause `update` and
  leave `render` beating, and captures and inspections still have frames.
- **Pause lives in metronome,** as porting v1's `app_time` forces. A paused
  track's goroutine publishes nothing. An agent-driven `Clock`, the seam
  metronome had left, cannot do it: a metronome has one clock, and its
  timers do not know their track, so pausing it stops every track, the
  render track with them.
- **Paused time does not exist for a paused track.** When it resumes, its
  deadlines shift by the span it was paused, so it owes no debt and shows
  nothing in `Lost`. `TimeFromStart` leaves the span out, so `TimeFromStart`
  = Σ (`Delta` + `Lost`) still holds. `Clock.Now` and stopwatches keep
  reading real time, which the tracks still running need.
- **A paused reference.** A running track interpolating against a paused
  reference track keeps `InterpolatedTick` at the reference's last tick,
  with `Alpha` clamped just below 1 as in debt, so every beat shows that
  tick's state.
- **Step once.** A paused track is stepped once a given number of times, at
  most 600:
  - With a fixed-step track first, the count is beats of that track.
  - Every track named moves its own time on by that span, `times` of the
    first track's steps: the time a step once stands for exists for the
    track, as the time it spends paused does not, so a track resumed after
    it owes nothing for it and its next deadline is where the step left it.
  - The other tracks named publish whatever falls due in that span, deadline
    by deadline as `ManualClock.Advance` walks them, each beat settling
    before the walk moves on; a variable track among them beats once per
    call, at the end, after the fixed-step tracks, with `Delta` the whole
    span since its last beat, clamped to `MaxDelta` as any beat's.
    Tracks not named do not move.
  - Stepping a running track pauses it first. A fixed-step track that owed
    beats when paused publishes them first, before its span.
  - The beats publish back to back, ignoring `MaxDebt`, as v1's step ignored
    its cap, and still wait for the in-flight limit.
  - A step is done once its last beat has settled.
  - A step once asked while another still publishes walks after it, as v1
    added up the steps asked: the tracks it names join where the earlier
    span ends, and a track named by both walks on through. Resuming a track
    takes it out of what is left to walk, its own time as far as the walk
    had moved it.
  - *Step* keeps meaning the span a fixed-step track's beats stand for; the
    action is *step once*, so the word has one meaning.
  - With a variable track first, every track named is variable, and each
    beats `times` times where its own time stands, apart from the walk:
    no time moves, so the beat shows the paused state drawn again, and the
    fixed-step tracks hold still. A variable track has no step to count, and
    a span of none would move nothing for a fixed-step track named beside
    it, so one is refused. The first such beat's `Delta` is the time from
    its last beat to the pause, the others' zero, and `MinInterval` holds
    none back. Resuming the track drops the beats it still owes. Such a step
    does not walk: its beats publish at once, beside a walk still under way,
    since a beat that moves no time has no place in it to wait for. A step is
    done once those beats have finished, as the walk's
    ([mcp: render_capture while both tracks are paused](https://github.com/dvoyni/cog/issues/1138)).
- **`PauseControl`** is the Go API, a resource reached with
  `kernel.Write[metronome.PauseControl]`:

  ```go
  Pause(tracks ...string)
  Resume(tracks ...string)
  StepOnce(times int, tracks ...string) // asks and returns: a task never waits
  Paused(track string) bool
  TrackName[E any]() (string, bool)    // the track of event type E
  ```

  `TrackName` lets a plugin step or pause the track its handlers run on
  without being told its name, which the game gives in `Config.Tracks`:
  render steps the track of `gfx.RenderEvent` while an agent's capture
  waits on a paused game. Tracks are of one event type each, so the answer
  is one.

  Misuse panics: in game code it is a programming mistake. That is an
  unknown name, no track named, a fixed-step track after a variable track
  first in `StepOnce`, or `times` outside 1–600.
- **The pause state** is a private value of metronome's own. The
  `PauseControl` resource and `metronome_time`'s body both hold it, and
  the track goroutines read it outside the kernel. Each track's pause is
  one atomic word, its own time while paused; the walk of the steps once
  asked, which crosses tracks, is kept under the plugin's mutex beside the
  tracks' settling state, and `Resume` takes a track out of it under that
  mutex, so a track walking is always paused. The track goroutines walk it,
  each moving it on once every track walking has settled, as
  `ManualClock.Advance` waits. When
  a step's last beat has settled, they signal it on the state, which
  `metronome_time` waits on: `waitSteppedOnce(ctx)` returns once every step
  once asked has settled.
- **No hold and no auto-step.** v1 needed both because a snapshot under
  pause had nothing to read until a tick ran, and its arms raced the frame
  clock. Render tracks beating under pause remove that race, and every
  answer of [`metronome_time`](#agent-tool) carries each track's last
  `Tick`. How an update-beat snapshot is served under pause was left to
  [mcp: canvas and ui snapshots on v2's beats](https://github.com/dvoyni/cog/issues/1088),
  which would reopen the hold if it needed one.

## The application's suspend

([metronome and sfx: pause on the application's suspend and resume on its return, by default](https://github.com/dvoyni/cog/issues/1400))

- **Every track pauses with the application.** On platform's
  `ApplicationSuspendedEvent`, as Android sends when the player goes home or
  locks the screen, metronome pauses every track, and on
  `ApplicationResumedEvent` resumes them, through the pause above, so the
  time away does not exist for them: nothing catches up, and
  `TimeFromStart` leaves it out. Every game wants it, and each would
  otherwise write the same subscriber. Desktop systems report neither
  event.
- **`Settings.RunWhileSuspended`** keeps a track beating, as one keeping a
  connection alive would. It is a track's, since what keeps running is a
  track's work, and it reads true for the behaviour it gives, so its zero
  value is the default.
- **The suspend is kept apart from the game's pause.** Each track keeps
  whether `PauseControl` holds it paused, and the pause state whether the
  application is suspended; the track's atomic word holds the two together,
  paused while either says so. A track the game paused stays paused once
  the application comes back, and one it paused or resumed meanwhile ends
  up as the game left it. `Paused` answers the game's own pause, and
  `metronome_time` tells a track only the suspend holds as `suspended`, so
  neither reads a pause the game did not make as its own.
- **A handler schedules a task,** `setSuspended`, holding
  `kernel.Write[PauseControl]`, so the suspend is ordered with the game's
  own calls on `PauseControl`, as a task's call is. `Handlers` holds both
  subscriptions, so a game saving on the suspend orders its handler before
  the tracks pause.
- **metronome runs platform's pump while suspended.** A game schedules
  `ProcessEvents` on a track's beat, so the suspend pauses the pump with it,
  and the resume, which only the pump reads, would never arrive: the game
  would stay frozen once back, and host's wait for a native window's release
  would time out. So while the application is suspended a goroutine of
  metronome's own, the suspended pump, publishes a private event every
  `Config.SuspendedPumpInterval`, 100 ms unless set, whose handler schedules
  `ProcessEvents`: one at a time, the next once the last has finished. The
  interval is the longest a resume waits, and ten pumps a second in the
  background cost next to nothing. It schedules no `ProcessInput`: input's
  changes wait in its sockets for the next update. Its timer is the clock's,
  so a `ManualClock` walks its deadlines, and the wait callback waits for it
  as for a track.
- **platform is listed before metronome.** metronome reads platform's
  `Tasks` in `Init`, so it can only when platform comes first; it names no
  dependency, since a kernel with no platform, such as a server's or a
  test's, has nothing to suspend it. A kernel listing platform after it
  panics in `Start`, where metronome sees the whole list, rather than
  freezing at its first suspend.

## Clocks

([Clock source](https://github.com/dvoyni/cog/issues/629),
[Manual clock for tests and deterministic replays](https://github.com/dvoyni/cog/issues/631))

```go
type Clock interface {
	Now() time.Duration // since the epoch
	NewTimer() Timer    // one per track
	// a plugin listed after metronome makes its stopwatches in its Init
	NewStopwatch(name string) Stopwatch
	// metronome sets wait at Start and nil at Stop; wait returns once every
	// track has settled
	SetWaitCallback(wait func(ctx context.Context) error)
}

type Timer interface {
	Reset(at time.Duration) // fire once Now has reached at; the clock decides when that is; drops a fire not received
	C() <-chan struct{}
	Stop() // disarm, and drop a fire not received
}

type Stopwatch interface {
	Start()                 // start a measurement, or start it again
	Elapsed() time.Duration // since the last Start; zero before the first
}
```

- **The epoch belongs to the clock:** it is where `Now` reads zero. Every
  track measures from it.
- **`WallClock`,** the default and `NewWallClock()`, reads monotonic time
  with the epoch at the `Start` of the plugin it is given to, backs each
  `Timer` with one reused `time.Timer`, and fires a deadline already past at
  once. No spin-wait.
- **`Config{Clock: c}`** uses `c` instead. A custom clock may fire on time,
  late, on an outside event such as an agent's MCP call, or never; the game
  sees its time and cannot tell.
- **`ManualClock`** starts at 0 and moves only when told:
  - `Advance(d)` walks deadline by deadline across every track, letting each
    due beat publish and settle before moving on. Work takes no manual time,
    so no debt builds and nothing drops.
  - `Jump(d)` moves to the target at once, as a stall would, so debt,
    `MaxDebt` and `Lost` can be tested.
  - A variable track beats at most once per call, at the target time.
  - Both skip paused tracks.
  - `LengthenNext(name, d)` lengthens the next measurement of a stopwatch
    named `name` by `d`, as work that takes time would, without moving the
    clock under a track. Calls queue, one per `Start`.
- **Stopwatches are how other plugins read time.** metronome installs its
  clock as the `Clock` resource; a plugin listed after it makes the
  stopwatches it needs from it in its `Init`, and keeps those, never the
  clock. A `WallClock`'s stopwatch reads monotonic time apart from the
  epoch; a `ManualClock`'s reads the time it is moved by.
- **Waiting belongs to the clock.** metronome hands its clock a wait
  callback at `Start` and takes it back at `Stop`; it returns once every
  track has settled. Only a clock that moves time when told needs it, to see
  the work of a deadline it fired done: `ManualClock` waits on it in
  `Advance` and exposes it as `Wait(ctx)`, a custom clock driven by an agent
  does the same, and `WallClock` ignores it. A clock serves one metronome.
- **Replays need nothing from metronome.** A replay is deterministic through
  fixed-step tracks, whose `Delta` is always the step, plus inputs recorded
  per `Tick` outside metronome. It runs on either clock.

## Lifecycle

([Clock source](https://github.com/dvoyni/cog/issues/629),
[The os pump and the tracks](https://github.com/dvoyni/cog/issues/632),
[Quitting](https://github.com/dvoyni/cog/issues/633))

- **`Start`** starts the clock's epoch, one goroutine per track and the
  suspended pump's, and hands the clock its wait callback; `Stop` takes it
  back first.
- **`Stop`** signals those goroutines and joins them, so no beat nor pump
  is published after it returns. It does not wait on beats in flight: the
  kernel finishes the jobs it has, and blocking on a signal there could
  deadlock when a job quits its kernel.
- **No quit API.** Quitting a kernel and terminating the application are the
  kernel's and the supervisor's: a window close is a platform event, and an
  application's job calls `Kernel.Quit` or `Kernel.Terminate`, or the
  supervisor's `QuitKernel` or `Terminate`.
- **Teardown belongs in `Destroy`.** metronome is listed before the plugins
  that handle its beats, so it stops last but for platform, and up to `MaxInFlight` + 1 beats
  per track may publish while their `Stop`s run. A plugin's `Stop` therefore
  only halts its own activity; gfx and platform release surfaces, the device
  and windows in `Destroy`, after the kernel's last job.
- **A stall holds a track in flight.** During a Windows drag the pinned
  `ProcessEvents` job does not finish, so the beat it was joined into stays
  in flight. A fixed-step track owes steps up to `MaxDebt` and catches up
  back-to-back after the drag; a render track's first beat after it has the
  stall as `Delta`, unless `MaxDelta` clamps it. A long stall has no special
  case.

## Agent tool

([mcp: pause, step and hold, v1's app_time, on metronome's tracks](https://github.com/dvoyni/cog/issues/1086))

- **`metronome_time`** is v1's `app_time`, on the plugin that now owns the
  beats. metronome attaches it with `configurator.AttachSocket`, so a
  game that lists no mcp runs without it, and the broker prefixes it with
  the name of the plugin that bound it.
- **One `capability.Func`,** from `plugins/mcp/capability`, not read-only: it
  pauses, resumes and steps once, and a step waits for its last beat to
  settle, which a task never does. Its body calls the pause state directly,
  not through the `PauseControl` resource, and waits for a step on the
  state's signal (see [Pause and step once](#pause-and-step-once)).

  ```go
  type TimeRequest struct {
  	Action string   // pause | resume | stepOnce | status
  	Tracks []string // for pause, resume and stepOnce; status ignores it
  	Times  int      // for stepOnce: zero is 1, max 600
  }
  type TimeResponse struct {
  	Tracks []TrackEntry // every track, in Config.Tracks' order
  	Beats  int          // beats the first named track published in this call
  }
  type TrackEntry struct {
  	Name        string
  	Kind        string  // fixedStep | variable
  	Step        float64 // a fixed-step track's step, in seconds
  	MinInterval float64 // a variable track's MinInterval, in seconds
  	Paused      bool
  	Tick        uint64 // the track's last tick
  }
  ```

  A variable track's interval is its `MinInterval`. Times cross as seconds,
  which an agent reads as it reads sfx's playheads, not as a
  `time.Duration`'s nanoseconds.

- **Every call answers the state,** `status` included, which is how an
  agent learns the tracks' names.
- **A `pause` answers once the tracks named have stopped:** each track's
  goroutine has followed the pause, so it publishes no beat that was due
  when the pause came, and none of its beats is in flight. An agent's next
  observation, of the counter a paused `update` moves, then holds still
  ([CI flakes](https://github.com/dvoyni/cog/issues/1169)).
  `PauseControl.Pause` stays a request that returns at once, as a task
  calling it must never wait on its own track's beat.
- **Pausing a paused track or resuming a running one** changes nothing and
  is no error.
- **`Unavailable`** answers an unknown action, an unknown name, an empty
  `tracks` for an action that needs one, a fixed-step track after a variable
  track first in a step,
  or `times` outside 1 to 600, naming the tracks there are where it helps. It checks these before it
  calls the pause state, which panics on them as `PauseControl` does.
- **A step that outlives the broker's timeout** keeps publishing what it was
  asked, and the call answers the broker's `Unavailable` naming why it gave
  up; the next `status` shows where it got to.
- v1's `step` is `stepOnce`; its `hold` and `release` are gone (see
  [Pause and step once](#pause-and-step-once)).

## Testing

- **One seam: the public API in a real kernel.** A test spawns a kernel
  with metronome on a `ManualClock` and a test plugin that declares tracks
  and records the beats its handlers see. It drives time with `Advance` and
  `Jump`, waits with `Wait`, and asserts on the recorded beats: ticks, the
  `Delta`/`Lost`/`TimeFromStart` invariant, debt and `MaxDebt`,
  `MaxInFlight` (with handlers that hold their out dependency open),
  `MinInterval`, `MaxDelta`, `Alpha` and `InterpolatedTick`, and that
  nothing publishes after `Stop`. Pausing, resuming and stepping once are
  tested the same way, through `PauseControl` on a `ManualClock`, and
  `metronome_time` through `capability.Caller`, a test's plugin declaring
  mcp's socket in the broker's place.
- **No tests of internals,** such as the deadline arithmetic or the signal
  ring: they are reached through the seam.
- **`WallClock`** gets a few thin tests against real time with loose
  tolerances.
- **Concurrency** runs under `go test -race`, checked by breaking the code
  it guards and seeing it fail.
- **Alloc-free:** `testing.AllocsPerRun` is zero for a beat's publish and
  wait, and for pausing, resuming and stepping once, as the kernel asserts
  for its own paths.
- Prior art: the kernel's and the ECS's tests, which drive a spawned kernel
  through its public API.

## Out of scope

- Animation timelines, a time scale, and any game clock above ticks.
- Recording or replaying input.
- Overriding track settings from the config part; it can be added later
  without breaking anything.
- v1's hold for agent snapshots and its `QuitEvent`, `PauseChangeEvent` and
  `Last` flag.
