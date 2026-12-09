# metronome

`github.com/dvoyni/cog/plugins/metronome` paces a Cog kernel over time. It
depends on nothing but the standard library, [kernel](../../kernel), mcp's
[capability](../mcp/capability) contract and [platform](../platform)'s
events and pump.

## Features

- **Tracks the application declares.** A track publishes its own event type
  as beats, on its own goroutine, so a slow handler on one track delays no
  other. A server declares an update track, a client an update and a render
  track, or more. metronome knows nothing of rendering, windows or the ECS.
- **Fixed-step and variable pacing.** A fixed-step track beats on deadlines
  computed from the clock's epoch, never summed from sleeps, and catches up
  after a stall within a debt cap, reporting the time it drops. A variable
  track beats as often as its work and its settings allow, which covers
  vsync, an fps limit and uncapped.
- **Backpressure from the kernel.** A beat stays in flight until its
  publication's out dependency finishes, and a track starts a new beat only
  while fewer than its limit are in flight.
- **Interpolation.** A track can interpolate against a fixed-step track,
  each beat carrying the tick whose state it reads and how far past it falls.
- **Pause by name.** A game's debug key, a test or an agent pauses and
  resumes the tracks it names, and only those: the time a track spends
  paused does not exist for it, so it owes nothing when it resumes. A paused
  track is stepped once a number of times, the tracks named publishing what
  falls due in that span deadline by deadline.
- **Paused while the application is suspended.** On platform's
  `ApplicationSuspendedEvent`, as Android sends when the player leaves the
  game, every track pauses, and on `ApplicationResumedEvent` it resumes, as
  a pause by name would, so nothing catches up the time away. A track can
  keep beating instead, with `Settings.RunWhileSuspended`. The game's own
  pause is kept apart: a track it paused stays paused once the application
  comes back. Meanwhile metronome runs platform's pump itself, every
  `Config.SuspendedPumpInterval`, so the resume is read. Desktop systems
  report neither event.
- **An agent tool.** With mcp listed, an agent pauses, resumes and steps once
  the tracks it names through `metronome_time`, and reads each track's kind,
  step, pause and last tick.
- **Replaceable time.** metronome reads time only through its `Clock`. The
  default is wall time; `ManualClock` moves only when told, for tests and
  deterministic runs, and a custom clock can be driven by anything, such as
  an agent. Other plugins read the same time through stopwatches they make
  from the `Clock` resource, which a test lengthens with
  `ManualClock.LengthenNext`.
- **Zero allocations per beat**, which the tests assert.

## Shape

- **`Plugin`** is the kernel plugin, from `NewPlugin()`. It installs its
  `Clock` as a resource, and `PauseControl` beside it.
- **`Config`** is its part of the kernel's config: the `Clock`, the
  `Tracks`, each made by `NewTrack[E](name, settings)`, its name a
  lowercase identifier unique within the metronome, and the
  `SuspendedPumpInterval`.
- **`Beat`** is the header every track event embeds: `Tick`, `Delta`, `Lost`,
  `TimeFromStart`, `Alpha`, `InterpolatedTick`. The rest of the event is the
  application's payload. `UpdateEvent` is the one event metronome ships.
- **`Settings`** paces a track, with the presets `FixedStep(hz)` and
  `Variable()`, and says whether it runs while the application is suspended.
- **`PauseControl`** pauses, resumes and steps once tracks by name:
  `Pause`, `Resume`, `StepOnce`, `Paused`, and `TrackName`, the name of the
  track of an event type.
- **`TimeRequest`** and **`TimeResponse`**, with **`TrackEntry`**, are
  `metronome_time`'s, the capability through which an agent pauses, resumes
  and steps once tracks by name and reads them: each track's name, kind, step
  or least interval, whether it is paused, whether the application's suspend
  holds it, and its last tick, and the beats
  the first track named published during the call.

## Kernel surface

- **Resources it installs:** `Clock`, `Config.Clock` or the `WallClock`
  metronome made, read in a later plugin's `Init` with
  `configurator.Resource[metronome.Clock]()` to make its stopwatches; and
  `PauseControl`, which a task holding `kernel.Write[metronome.PauseControl]`
  pauses, resumes and steps once tracks by name with; and `Handlers`, its
  subscriptions to the suspend and the resume, for a later plugin to order
  its own around.
- **Resources it reads from other plugins:** platform's `Tasks`, in `Init`,
  when platform is listed before it: its pump, which metronome schedules
  while the application is suspended.
- **Events it publishes:** each track's event, a beat at a time, on the
  track's own goroutine: the types declared in `Config.Tracks`, which
  embed `Beat`. `UpdateEvent` is the one it ships.
- **Events it subscribes to:** platform's `ApplicationSuspendedEvent`,
  pausing every track that does not run while suspended, and
  `ApplicationResumedEvent`, resuming them; and an event of its own, which
  schedules platform's pump while the application is suspended.
  `metronome_time` is a `capability.Func`, which subscribes nothing.
- **Sockets it declares:** none.
- **Sockets it binds:** mcp's `capability.Socket`, with `metronome_time`, by
  `AttachSocket`, so a kernel that lists no mcp runs without it.

metronome is listed after platform, when the kernel has it, and before the
plugins handling its beats, so it stops last but for platform. platform
listed after it panics in `Start`, as metronome could not read the resume.

See [docs/README.md](docs/README.md) for the guide with examples, and
[docs/design.md](docs/design.md) for the design and why it is this way.
