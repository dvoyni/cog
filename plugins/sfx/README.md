# sfx

`github.com/dvoyni/cog/plugins/sfx` is the plugin that gives a game sound:
clips played as voices, grouped on buses, positioned in the world and heard
from one listener, with all of the arithmetic computed in sfx and none of it
below. It is an interface plugin, as [gfx](../gfx) is: a backend binds its
socket and mixes what it is handed, [otosound](../otosound) in a game, or the
headless backend in `sfx/headless` in tests and runs no one hears. It imports
[kernel](../../kernel), [platform](../platform), [libs/m](../../libs/m) and
[mcp's capability contract](../mcp/capability), which carries no protocol,
with [metronome](../metronome) in `sfxtest`. It carries no decoder: the
headless backend reads a clip's headers itself. It knows nothing of rendering,
cameras or the ECS.

## Features

- **A sound is one line.** A play names its clip by path, with no load call
  and no handle to a clip, and answers its voice's handle at once, usable
  before the flush that applies it.
- **Recorded, then flushed.** Every operation is recorded on one queue by the
  game's tasks and applied at once, in the order recorded, by the flush the
  game schedules on its update beat; none is ever lost, and every operation
  on a voice that has ended does nothing.
- **Voices retained, not re-declared.** Volume, pitch, loops over a clip's
  loop region with no gap at the loop point, seeks and stops, each change
  declicked by the backend; a view of every live voice with its playhead,
  its audibility and its distance; and an event for every ending, with why.
- **Buses.** Groups of voices the game declares under `Master`, each one
  volume, readable for a settings screen, and stopped at once.
- **Positional audio.** W3C Web Audio's distance models, cones and
  equal-power panning, transcribed, one model for 3D and for 2D, around one
  listener the game places.
- **A pause** of every voice, each resuming on the sample it stopped on.
- **Paused while the application is suspended.** On platform's
  `ApplicationSuspendedEvent`, as Android sends when the player leaves the
  game, every voice pauses, music included, and the backend lets its device
  rest; on `ApplicationResumedEvent` each resumes on the sample it stopped
  on. The game's own pause outlasts the resume, and `Config.PlayWhileSuspended`
  turns it off. Desktop systems report neither event.
- **Clips by path,** read once and shared, preloaded from a loading screen,
  asked about without loading, released to get memory back; bytes the game
  holds play from a memory mount.
- **A cap with stealing:** the least audible voice loses, ties going to the
  oldest, and a voice put a priority band up survives any crowd.
- **Never stopped by a device.** A device that is missing, late or lost is a
  fact to read, playheads advance whether or not anyone hears them, and a
  game starts with no sound card.
- **Tested without a device.** `sfxtest` runs sfx in a real kernel over the
  headless backend, which reads each clip's length from its headers so its
  voices still end on schedule.
- **Zero allocations per steady flush** once warm, which the tests assert,
  but for a first play or preload of a path, its read, its prepare and its
  reports.
- **An agent's view.** A game that lists [mcp](../mcp) gets `sfx_voices`:
  what is playing and how audibly, the last endings and why, the listener,
  the device and the buses off unity, so an agent that cannot hear learns
  whether the game made a noise.

## Shape

- **`Plugin`**, from `NewPlugin()`, is sfx. **`Config`** is its part of the
  kernel's config: `MaxVoices`, zero meaning 64, `MaxBuses`, zero meaning
  32, `EndingsHeld`, how many endings `sfx_voices` answers, zero meaning
  32, and `PlayWhileSuspended`.
- **`Tasks.Flush`** is the task the game schedules on each update beat, after
  its recorders, given the beat's `Delta + Lost`.
- **`Handlers`** holds sfx's subscriptions to the application's suspend and
  resume, for a plugin to order its own around.
- **`Queue`** is the resource every operation is recorded on: `Play`,
  `SetVoice`, `Seek`, `Stop`, `SetBus`, `StopBus`, `SetListener`,
  `SetPaused`, `Preload`, `Release` and `ReleaseAll`.
- Five read-only **views**, written by the flush alone: **`LiveVoices`** of
  `VoiceEntry`s, **`ClipTable`** answering a clip's `ClipInfo` and
  `ClipState`, **`BusVolumes`**, **`Listener`** and **`DeviceView`**
  answering the `Device`.
- **`Voice`** is a voice's handle, `NoVoice` none. **`VoiceOptions`** and
  **`ListenerOptions`** are how a voice starts or what it becomes and what
  the listener becomes, fields of `m.Maybe`. **`Bus`** is the game's own
  constant, `Master` sfx's. **`Falloff`**, **`DistanceModel`** and **`Cone`**
  are W3C's parameters, `MakeDefaultFalloff()` and `MakeDefaultCone()` their
  defaults.
- **`VoiceEndedEvent`** is every ending, its **`Reason`** why.
- **`ErrClipUnreadable`**, **`ErrClipFailed`**, **`ErrLoopRegionIgnored`**
  and **`ErrClipNotPrepared`** are what sfx logs about a clip, once, under its
  path.
- **`BackendSocket`** is the seam, with `FlushChanges`, `VoiceStart`,
  `VoiceUpdate`, `VoiceParams`, `VoiceSlot`, `PreparedClip`, `Prepared`,
  `LoopRegion` and `ClipID`, which only a backend sees.
- **`headless.NewPlugin()`**, in the `headless` subpackage, is the plugin
  binding the backend that plays nothing, listed in place of otosound, its
  `Config` the rate its device reports and `TakeBackend`, which hands a test
  the backend.
- **`loopregion.Read`**, in the `loopregion` subpackage, reads a clip's loop
  tags into a `LoopRegion`, for every backend to run one arithmetic.
- **`sfxtest.Harness`**, in the `sfxtest` subpackage, runs sfx in a real
  kernel over the headless backend, for tests.

## Kernel surface

- **Resources it installs:** `Tasks` (`Flush`), read in a later plugin's
  `Init`, for the game to schedule; `Handlers` (`PauseVoices`,
  `ResumeVoices`), for a later plugin to order its handlers around; `Queue`, written under
  `kernel.Write[sfx.Queue]` by every recorder; `LiveVoices`, `ClipTable`,
  `BusVolumes`, `Listener` and `DeviceView`, read under `kernel.Read` and
  written by sfx's flush alone; a private flush state, the bound backend and
  the flush's scratch; and a private ring of the last `Config.EndingsHeld`
  endings and the flush count, written by the flush and read by
  `sfx_voices`'s task.
- **Resources it reads from other plugins:** `platform.FS`, for read, in the
  flush, as a clip's bytes are read at the first play or preload of its path.
- **Tasks it offers:** `Tasks.Flush`, which sfx schedules only on the
  suspend and the resume, with a delta of zero.
- **Events it publishes:** `VoiceEndedEvent`, one per ending, from inside the
  flush.
- **Events it subscribes to:** platform's `ApplicationSuspendedEvent` and
  `ApplicationResumedEvent`, each recording the suspend or the resume and
  scheduling a flush that applies it, unless `Config.PlayWhileSuspended` is
  set. `capability.Task` also subscribes the handler that schedules
  `sfx_voices`'s task to a private event of `capability`'s, which no plugin
  orders around.
- **Sockets it declares:** `BackendSocket`, exclusive and not optional, so a
  kernel no backend binds panics in `Spawn`: bound by otosound, or by the
  headless backend's plugin.
- **Sockets it binds:** mcp's `capability.Socket`, its read-only capability
  `voices`, which an agent calls as `sfx_voices`, through
  `AttachSocket`, so a kernel that lists no mcp drops it.

sfx is listed after platform, and a plugin that records into sfx or
schedules its flush is listed after sfx, since its `Init` reads `sfx.Tasks`.
otosound or the headless backend is listed beside sfx, in either order, and
never both: each fills the socket, refusing one bound before.

See [docs/README.md](docs/README.md) for the guide with examples,
[docs/design.md](docs/design.md) for the design and why it is this way, and
[CONTEXT.md](CONTEXT.md) for its words.
