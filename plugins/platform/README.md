# platform

`github.com/dvoyni/cog/plugins/platform` is what the operating system provides
to a Cog kernel: windows, filesystems, opening URLs and which system the game
runs on. It depends on nothing but the
standard library and [kernel](../../kernel). It holds no platform code: it
declares interfaces that implementing plugins fill, and owns the logic that is
the same for every implementation. Its [`filesystems`](filesystems) package
holds the writable filesystems an application binds and the memory mount, and
its [`headless`](headless) package the plugin `platform/headless`, which a
test lists, binding windows without an operating system, which take the focus
as they open and as the test says, and an on-screen keyboard whose covered
area the test sets. Its
[`platformtest`](platformtest) package is the suite every window plugin
passes, run from the plugin's own test through a `Driver` it implements; it
alone imports input, whose keyboard and mouse seam the plugin binds too. Its
[coverage](platformtest/docs/coverage.md) lists what covers each behaviour
test of the gogpu plugin, cog's window plugin before host, since
removed.

## Shape

- **`WindowsSocket`** is the window seam, which the implementing plugin binds,
  host's among them, or `platform/headless` in a test. It takes at most one
  binding; a kernel without it applies no window request. **`WindowChange`** is what it reports.
- **`Window`** is an opaque, pointer-free handle from a counter that is never
  reused. A handle kept past its window's close names nothing.
- **`NativeHandle`** is what the operating system names an open window by,
  which gfx makes its surface from: its **`WindowSystem`**,
  `WindowSystemWindows`, `WindowSystemX11`, `WindowSystemWayland`,
  `WindowSystemMacOS` or `WindowSystemAndroid`, the zero one naming none, and the `Display` and
  `Window` that system puts there; **empty**, its system named and its
  `Window` 0, while the system has taken it back, as `IsEmpty` tells.
- **`*WindowManager`** holds every window: what the application wants it to
  be, set whole with `Change` or a field at a time with `SetTitle`,
  `SetSize`, `SetFullscreen`, `SetHidden` and `SetOrientations`, its cursor, a field at a time
  with `SetCursorShape`, `SetCursorHidden` and `SetCursorMode`, and what it
  currently is, the effective cursor mode, `EffectiveCursorMode`, the
  monitor it is on, `MonitorMetrics`, its safe area, `SafeArea`, and which
  way its display faces, `Orientation`, among it.
  `RequestedCursorShape` answers the shape last set, the default shape before
  any. `SetCursorPosition` moves the cursor on the next pump run, and
  `AppliedCursorPosition` answers where it was last moved, with a count of the
  moves. `AppendWindows` answers every window it knows, and
  `FirstOpenWindow` the first opened of those open, allocating nothing.
- **`MonitorMetrics`** is what the monitor a window is on measures: its
  size in pixels, the area fullscreen covers, and its scale. It is unknown
  where the window implementation cannot tell.
- **The safe area** is the part of a window the system leaves uncovered, a
  **`Rect`** in window space: the window less its display cutout and its
  visible system bars, as the window implementation reports it with a
  `WindowChangeSafeArea`, and the whole window, following its size, until it
  reports one, as on desktop.
- **`OrientationFlags`** are a window's orientations,
  `OrientationFlagLandscape` and `OrientationFlagPortrait`, each both sides of
  its axis: those it allows, and, one flag and whether it is reversed, the
  one it faces.
- **`CursorRequest`** is a window's cursor: a **`CursorShape`**, whether it
  is hidden, and a **`CursorMode`**, Normal, Confined or Locked.
- **`Tasks`** holds **`ProcessEvents`**, the pump, a task pinned to the main
  thread.
- **`Handlers`** holds the `kernel.Sub` of every handler platform
  subscribes, `FlushValues`, so a plugin listed after platform orders its
  own around it.
- **`WindowOpenedEvent`**, **`WindowClosedEvent`**,
  **`CloseRequestedEvent`**, **`FocusEvent`**, **`ResizeEvent`**,
  **`SafeAreaEvent`**, when the implementation reports a safe area other than
  the one the window had, **`OrientationEvent`**, before the resize and the
  safe area of a turn,
  **`ApplicationSuspendedEvent`**, **`ApplicationResumedEvent`** and
  **`LowMemoryEvent`** are what the pump publishes, in the order the changes
  happened, and **`MonitorMetricsEvent`** after them, when a window's monitor
  is first known or changes. The application's suspend and resume, and low
  memory, name no window: Android reports them as the application goes to the
  background and comes back, and as it runs short of memory, and desktop
  systems never. Keys, text, the pointer and scroll are [input](../input)'s.
- **`OnScreenKeyboardSocket`** is the on-screen keyboard, taking at most
  one binding, such as steamworkshop's, Steam's keyboard, or
  `platform/headless`'s in a test; host binds none, a desktop having none.
  Every plugin reaches it through the **`OnScreenKeyboard`** resource, whose
  `CoveredArea(window)` answers the **`Rect`** it covers in window space,
  empty while it is closed. Under its write lock, **`ElevateOnScreenKeyboard`** gives the
  **`WriteOnScreenKeyboard`**: `Show(window, field)` opens it beside the
  field being edited and answers whether it opened, and `Hide(window)`
  closes it. Its calls reach the binding on the spot. With none bound,
  `Show` answers false and nothing is covered.
- **`WriteFSSocket`** is the storage seam, taking at most one binding: a
  writable filesystem from [`filesystems`](filesystems),
  `NewWriteFS(folder)` on every system, a folder on disk on the desktop and
  a folder under the app's data path on Android, and the `localStorage` key
  in a browser. Without one,
  every write fails with **`ErrNoWriteFS`**. Any plugin binds read-only
  **`ReadMountSocket`**s, each any `fs.FS` at a priority, such as a
  resource filesystem, `filesystems.NewResourceFS(p)`, which reads the
  resource files plugin `p` carries in its redist tree, an `embed.FS` or an
  `os.Root`'s `FS`, and optionally under a prefix, a folder its files appear in alone: render's built-in
  assets are bound under `cog.render`. A memory mount,
  `filesystems.NewMemoryFS()`, is one held in memory, for bytes that are not
  files: its owner keeps it as a resource of its own, and puts files in and
  removes them at run time under the mount's own lock, with no `FS` write
  lock.
- **`FS`**, an alias of `fs.FS`, is the overlay resource: the writable
  filesystem first, then the read mounts by priority, listings merged. It
  only reads; under its write lock, **`ElevateFileAccess`** gives the
  **`WriteFS`** that writes, into the writable filesystem.
- **`*Values`** keeps the values, a JSON file in `FS`, `config.json`
  unless `Config` names another. Its `Get` takes the `FS`; `Set`, `Delete`
  and `Flush` take the `WriteFS`. The file is read once and kept; changes
  are written by `Flush`, and by platform when a window closes, through a
  temporary file renamed over it, so a write cut off midway leaves the old
  file.
- **`URLSocket`** is the seam that opens URLs, exclusive: host fills it,
  opening a URL with the system's own command on Windows, macOS and Linux.
  An adapter, such as steamworkshop's, listed after host, binds it too,
  handing what it does not open to the binding it replaces. **`URLOpener`**
  is the resource every plugin opens URLs through, from any job under its
  read lock: its `Open(url)` hands the URL to the binding and answers its
  error, or **`ErrNoURLOpener`** when nothing is bound.
- **`OperatingSystemSocket`** is the seam that tells the system the game runs
  on, exclusive: host fills it with the system it is built for, and the
  headless plugin with the one its `Config` names. A plugin listed after
  host, such as a storefront that tells a Steam Deck from a Linux desktop,
  binds it too, handed the binding it replaces. **`OperatingSystem`** is the
  resource every plugin reads it through, from any job under its read lock:
  `Name()`, the player's name for the system, one of the `OperatingSystem…`
  constants, `"windows"`, `"macos"`, `"linux"`, `"android"`, `"ios"` and
  `"web"`, or a binding's own; `Version()`, as the system tells it;
  `DeviceModel()` and `DeviceManufacturer()`, the phone's, `""` on a
  desktop. With nothing bound every answer is empty, the name
  **`OperatingSystemUnknown`**.
- **`DeviceSleepSocket`** is the seam that keeps the device awake while the
  game runs, its display from sleeping and its screensaver from starting,
  exclusive: host fills it. The pump tells it at its first run whether the
  device may sleep, as **`Config.AllowDeviceSleep`** says, `false`, keeping
  it awake, by default. With nothing bound the system's idle timeout
  applies.

## Kernel surface

- **Resources it installs:**
  - `Tasks`: `ProcessEvents`, the pump, for the application to schedule.
  - `Handlers`: `FlushValues`, to order handlers around.
  - `FS`: the files, read under its read lock and written through
    `ElevateFileAccess` under its write lock.
  - `*Values`: the key-value store kept in a file in `FS`.
  - `*WindowManager`: the window request and the window state.
  - `OnScreenKeyboard`: the on-screen keyboard, its covered area read under
    its read lock, and shown and hidden through `ElevateOnScreenKeyboard`
    under its write lock.
  - `URLOpener`: opens URLs through the `URLSocket` bound.
  - `OperatingSystem`: the system the game runs on, its version and device,
    through the `OperatingSystemSocket` bound.
- **Resources it reads from other plugins:** none.
- **Events it publishes**, from `ProcessEvents`: `WindowOpenedEvent`,
  `WindowClosedEvent`, `CloseRequestedEvent`, `FocusEvent`, `ResizeEvent`,
  `SafeAreaEvent`, `OrientationEvent`, `NativeHandleEvent`,
  `ApplicationSuspendedEvent`, `ApplicationResumedEvent`, `LowMemoryEvent`
  and `MonitorMetricsEvent`, reading `CloseRequestedEvent` back from its last
  handler to close the window unless one set `Cancel`, calling
  `Kernel.Terminate` as the last window's entry goes, and calling the
  `WindowsSocket`'s `ReleaseNativeHandle` once an empty handle's event's jobs
  finish; and from `Stop`, `ReleaseNativeHandlesEvent`, for what plugins made
  over windows' native handles to be released, and
  then, after its handlers' jobs, `StopWindowSystemEvent`, for the window
  system's plugin to stop.
- **Events it subscribes to:** `WindowClosedEvent`, `Handlers.FlushValues`,
  which flushes the values after the handlers before it; and an event of its
  own, which `Stop` publishes, to publish those two in order.
- **Sockets it declares:** `WindowsSocket`, optional and exclusive, for the
  window implementation; `OnScreenKeyboardSocket`, optional and exclusive,
  for the on-screen keyboard; `WriteFSSocket`, optional and exclusive, for the writable filesystem;
  `ReadMountSocket`, optional, for the read mounts; `URLSocket`, optional
  and exclusive, for opening URLs; `OperatingSystemSocket`, optional and
  exclusive, for the system the game runs on; `DeviceSleepSocket`, optional
  and exclusive, for the device kept awake, which `ProcessEvents` tells at its
  first run.
- **Sockets it binds:** none.

A plugin that reads `Tasks` or `Handlers` in its `Init` is listed after
platform. Plugins binding its sockets go anywhere.

## Wiring

Implementing plugins bind to platform's sockets, so they go anywhere in
`Spawn`. The filesystems are adapters, not plugins: the game's own plugin
binds them. A plugin that reads `platform.Tasks` in its `Init` comes after
platform:

```go
supervisor.Spawn(config, workerCount,
	platform.NewPlugin(),
	input.NewPlugin(),          // host binds its keyboard and mouse too
	gfx.NewPlugin(),
	host.NewPlugin(), // binds the window implementation
	wgpunative.NewPlugin(),
	game.NewPlugin(),           // the game's own: binds its filesystems, reads platform.Tasks
)
```

platform schedules `ProcessEvents` nowhere. A handler that schedules it, on
whichever tracks the application chooses, **returns it in its out
dependency**, so the track's in-flight limit sees it; otherwise each beat
queues another pump behind a blocked main thread:

```go
tasks, _ := configurator.Resource[platform.Tasks]()
configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
	return event, ex.Join(in, ex.Schedule(tasks.ProcessEvents, kernel.NoArg{}).Handle())
})
```

`main` keeps ticking the main thread, where the pump runs.

The game's plugin makes its writable filesystem in `Init`, binds it with its
read mounts, and closes it in `Destroy`:

```go
func (p *game) Init(c *kernel.Configurator, _ any) error {
	writable, err := filesystems.NewWriteFS(userDirectory)
	if err != nil {
		return err
	}
	p.writable = writable
	c.BindSocket(kernel.Fill[platform.WriteFSSocket](writable))
	c.AttachSocket(platform.ReadMountSocket{FS: assets}) // its embed.FS
	// ...
}

func (p *game) Destroy() error { return p.writable.Close() }
```

A job opens a URL under `kernel.Read[platform.URLOpener]`, and tells the
player when nothing could open it:

```go
open := configurator.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, opener kernel.Read[platform.URLOpener]) kernel.NoResult {
	if err := opener.Get().Open("https://example.com/news"); err != nil {
		// ...
	}
	return kernel.NoResult{}
})
```

A job asks which system the game runs on under
`kernel.Read[platform.OperatingSystem]`, to show a Quit button on the
desktop alone:

```go
choose := configurator.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, system kernel.Read[platform.OperatingSystem]) kernel.NoResult {
	showQuit := system.Get().Name() != platform.OperatingSystemAndroid
	// ...
	return kernel.NoResult{}
})
```

To open a window, a job calls `Open` under the manager's write lock and
gets its `Window` at once; the next pump run opens it and publishes
`WindowOpenedEvent`. `Close` closes it. A `CloseRequestedEvent` no handler
cancels closes its window too, and the last window's close terminates the
application, so a game that handles nothing quits from its close box.

A job reads files under `kernel.Read[platform.FS]` with the `fs` helpers,
and writes them under `kernel.Write[platform.FS]` through
`platform.ElevateFileAccess`:

```go
load := configurator.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, filesystem kernel.Read[platform.FS]) kernel.NoResult {
	data, err := fs.ReadFile(filesystem.Get(), "levels/1.json")
	// ...
	return kernel.NoResult{}
})
save := configurator.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, filesystem kernel.Write[platform.FS]) kernel.NoResult {
	err := platform.ElevateFileAccess(filesystem).WriteFile("saves/slot1", data, 0o644)
	// ...
	return kernel.NoResult{}
})
```

See [docs/README.md](docs/README.md) for the guide with examples, and
[docs/design.md](docs/design.md) for the design and why it is this way.
