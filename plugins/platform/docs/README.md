# platform guide

How to use `github.com/dvoyni/cog/plugins/platform`, with examples. For the reasons
behind each choice, see [design.md](design.md). It assumes the
[kernel guide](../../../kernel/docs/README.md), and its examples pace the pump
with [metronome](../../metronome/docs/README.md).

- [Concepts](#concepts)
- [Quick start](#quick-start)
- [Windows](#windows)
- [The pump](#the-pump)
- [The cursor](#the-cursor)
- [The on-screen keyboard](#the-on-screen-keyboard)
- [Files](#files)
- [The filesystems package](#the-filesystems-package)
- [Values](#values)
- [Opening a URL](#opening-a-url)
- [The operating system](#the-operating-system)
- [Implementing the window seam](#implementing-the-window-seam)
- [Rules](#rules)

## Concepts

```
window implementation ──┐  WindowsSocket       (host)
writable filesystem ────┤  WriteFSSocket       (filesystems.NewWriteFS)
read mounts ────────────┤  ReadMountSocket     (a resource filesystem, an embed.FS, an os.Root's FS, a memory mount)
URL opener ─────────────┤  URLSocket           (host)
operating system ───────┤  OperatingSystemSocket (host, headless)
device sleep ───────────┘  DeviceSleepSocket   (host)
                              │
                         platform
          ┌───────────────────┼──────────────────────┐
   *WindowManager    URLOpener, OperatingSystem    FS, *Values
   request + state   opens URLs, tells the system  the overlay + the values
          └─ ProcessEvents, the pump: applies the request, folds what
             changed, publishes WindowOpenedEvent, FocusEvent, ResizeEvent, …
```

| Type | What it is |
|---|---|
| `Plugin` | The kernel plugin, from `NewPlugin()`. |
| `Config` | platform's part of the kernel's config: `ValuesFile`, `config.json` when empty, and `AllowDeviceSleep`. |
| `WindowsSocket` | The window seam an implementing plugin binds. Optional. |
| `WriteFSSocket`, `ReadMountSocket` | The writable filesystem and the read mounts the application binds. Optional. |
| `OnScreenKeyboardSocket` | The on-screen keyboard an implementing plugin binds. Optional. |
| `URLSocket` | The seam that opens URLs, which host binds. Optional. |
| `OperatingSystemSocket` | The seam that tells the system the game runs on, which host binds. Optional. |
| `DeviceSleepSocket` | The seam that keeps the device awake while the game runs, which host binds. Optional. |
| `Window` | An opaque, pointer-free handle naming one window, never reused. |
| `*WindowManager` | Every window: what the application wants it to be, and what it currently is. |
| `Tasks` | `ProcessEvents`, the pump, a task pinned to the main thread. |
| `Handlers` | `FlushValues`, platform's one handler, for others to order theirs around. |
| `FS`, `WriteFS` | The files: `FS` reads the overlay, and `ElevateFileAccess` gives the `WriteFS` that writes. |
| `*Values` | A key-value store of JSON values, kept in a file in `FS`. |
| `OnScreenKeyboard`, `WriteOnScreenKeyboard` | The on-screen keyboard: `OnScreenKeyboard` answers the area it covers, and `ElevateOnScreenKeyboard` gives the `WriteOnScreenKeyboard` that shows and hides it. |
| `URLOpener` | Opens a URL through the `URLSocket` bound, answering `ErrNoURLOpener` when none is. |
| `OperatingSystem` | Answers the system the game runs on, its version and the device, through the `OperatingSystemSocket` bound, `OperatingSystemUnknown` when none is. |
| `filesystems` | The writable filesystem, `NewWriteFS`, the resource filesystem, `NewResourceFS`, and the memory mount, `NewMemoryFS`. |
| `headless` | The plugin `platform/headless`, for tests: it binds `Windows`, without an operating system, resized with `Resize`, given a safe area with `SetSafeArea`, moved to another monitor with `SetMonitorMetrics`, and focused as they open or with `SetFocused`; and an `OnScreenKeyboard`, read with `ShownField` and given a covered area with `SetCoveredArea`. Its `Config` hands both to the test, through `TakeWindows` and `TakeOnScreenKeyboard`, and names the operating system it tells, through `OperatingSystem`, `OperatingSystemVersion`, `DeviceModel` and `DeviceManufacturer`. |

platform holds no platform code. The window implementation is another plugin,
[host](../../host/docs/README.md) on the desktop, and the
keyboard and mouse are [input](../../input/docs/README.md)'s. The filesystems
are adapters the application's own plugin binds.

## Quick start

A game plugin binds its files, its own carried in its `redist/all/res` and read
through the resource filesystem, schedules the pump and input's `ProcessInput`
after it on every update beat, opens its window on the first, moves a player
while W or S is held, and quits once its window closes. host, the
window implementation and the keyboard and mouse, and wgpunative, the GPU,
are listed after platform and gfx.

```go
package main

import (
	"os"
	"path/filepath"
	"runtime"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/host"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/filesystems"
	"github.com/dvoyni/cog/plugins/wgpunative"
)

const gameName kernel.PluginName = "game"

// Player is the state the update track moves.
type Player struct{ X, Y float32 }

// game binds its files, opens its window and moves its player on the update
// track. It handles no close request: platform closes the window at its
// close box, and terminates the application as the last window closes.
type game struct {
	writable *filesystems.WriteFS
	update   *kernel.Task[metronome.UpdateEvent, kernel.NoResult]
}

func (p *game) Name() kernel.PluginName { return gameName }

// Dependencies names platform and input: Init reads their Tasks.
func (p *game) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName, input.PluginName}
}

func (p *game) Init(c *kernel.Configurator, _ any) error {
	configDirectory, err := os.UserConfigDir()
	if err != nil {
		return err
	}
	p.writable, err = filesystems.NewWriteFS(filepath.Join(configDirectory, "mygame"))
	if err != nil {
		return err
	}
	resources, err := filesystems.NewResourceFS(p)
	if err != nil {
		return err
	}
	c.BindSocket(kernel.Fill[platform.WriteFSSocket](p.writable))
	c.AttachSocket(platform.ReadMountSocket{FS: resources})

	platformTasks, _ := c.Resource[platform.Tasks]()
	inputTasks, _ := c.Resource[input.Tasks]()
	c.InitResource(Player{})
	p.update = c.RegisterTask3(update)
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, beat metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
		pump := ex.Schedule(platformTasks.ProcessEvents, kernel.NoArg{}, in)
		input := ex.Schedule(inputTasks.ProcessInput, kernel.NoArg{}, pump.Handle())
		return beat, ex.Schedule(p.update, beat, input.Handle()).Handle()
	})
	return nil
}

func (p *game) Start(*kernel.Kernel) error { return nil }
func (p *game) Stop(*kernel.Kernel) error  { return nil }
func (p *game) Destroy() error             { return p.writable.Close() }

// update opens the window on the first beat and moves the player while W or
// S is held.
func update(k *kernel.Kernel, beat metronome.UpdateEvent, manager kernel.Write[*platform.WindowManager], state kernel.Read[*input.State], player kernel.Write[Player]) kernel.NoResult {
	if beat.Tick == 1 {
		manager.Get().Open(platform.WindowEntry{Title: "My game", Size: platform.Size{Width: 1280, Height: 720}})
	}
	moved := player.Get()
	if state.Get().IsHeld(input.KeyW) {
		moved.Y -= float32(beat.Delta.Seconds()) * 100
	}
	if state.Get().IsHeld(input.KeyS) {
		moved.Y += float32(beat.Delta.Seconds()) * 100
	}
	player.Set(moved)
	return kernel.NoResult{}
}

func init() { runtime.LockOSThread() }

func main() {
	s := kernel.NewSupervisor(nil)
	config := map[kernel.PluginName]any{
		metronome.PluginName: &metronome.Config{
			Tracks: []metronome.Track{metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(60))},
		},
	}
	game := &game{}
	if _, err := s.Spawn(config, runtime.GOMAXPROCS(0),
		platform.NewPlugin(),
		metronome.NewPlugin(),
		input.NewPlugin(),
		gfx.NewPlugin(),
		host.NewPlugin(), // the window implementation, and the keyboard and mouse
		wgpunative.NewPlugin(),     // the GPU
		game,
	); err != nil {
		panic(err)
	}
	for s.WaitMainThread() {
		s.TickMainThread()
	}
}
```

## Windows

A job opens, changes and closes windows on the `*WindowManager` under its
write lock. Nothing reaches the operating system until the next pump run,
which applies what changed since its last, so several changes in one frame
cost one call.

```go
window := manager.Open(platform.WindowEntry{Title: "My game", Size: platform.Size{Width: 1280, Height: 720}})
manager.SetTitle(window, "My game: level 2")
manager.SetFullscreen(window, true)
manager.Change(window, platform.WindowEntry{Title: "Map", Size: platform.Size{Width: 640, Height: 480}}) // the whole entry
manager.Close(window)
```

- **`Open` answers the `Window` at once.** The window opens on the next run,
  which publishes `WindowOpenedEvent`; from then its `Native` handle is valid,
  for gfx to make a surface from, unless it is empty.
- **The native handle names its window system.** `NativeHandle.System` says
  what its `Display` and `Window` hold:

  | `System` | `Display` | `Window` |
  |---|---|---|
  | `WindowSystemWindows` | HINSTANCE | HWND |
  | `WindowSystemX11` | `Display*` | the window's XID |
  | `WindowSystemWayland` | `wl_display*` | `wl_surface*` |
  | `WindowSystemMacOS` | 0 | the `CAMetalLayer` of the window's Metal view |
  | `WindowSystemAndroid` | 0 | the activity's `ANativeWindow*` |

  The zero `WindowSystem` names none, as for the headless plugin's windows.
- **The native handle goes and comes.** On Android the system takes a
  window's handle back while the application is in the background, and
  gives another when it returns, while the window stays open, the same
  `Window`. Each change publishes `NativeHandleEvent{Window, Native}`,
  `Native` **empty** while the system has it, its `System` named and its
  `Window` 0, as `NativeHandle.IsEmpty` tells; `WindowManager.Native`
  answers the current handle, valid until the next `NativeHandleEvent`. A
  window may even open with an empty handle and a zero size. gfx releases
  the window's surface on an empty handle, after the frame in flight is
  presented, and makes another on the new handle, so a game drawing through
  render or canvas needs nothing. A plugin holding something else of its own
  over a handle releases it in a job its handler of an empty
  `NativeHandleEvent` schedules: platform lets the system take the handle
  only once every job of the event has finished. Desktop systems never
  empty a handle.
- **The setters** (`SetTitle`, `SetSize`, `SetFullscreen`, `SetHidden`,
  `SetOrientations`) and `Change` answer false for a window that names no
  entry.
- **A close request nobody cancels closes its window.** The user or the
  system asked, and platform publishes `CloseRequestedEvent`, reading it
  back from the last handler: unless one set `Cancel`, it removes the
  window's entry, and when that leaves none it calls `Kernel.Terminate`, so
  a game that handles nothing quits from its close box, and the close box of
  one of several windows closes that one alone. The window closes on the
  next run, which publishes `WindowClosedEvent`. A window the operating
  system closes by itself publishes it too. Its `Window` names nothing from
  then on.
- **A plugin that cancels takes the close over.** Asking "save before
  quitting?", it sets `Cancel` in its handler, and later, in a job, since a
  handler reads no resource, calls `Close` or `Kernel.Terminate`.
- **A forced request cannot be refused.** `Forced` marks a quit the system
  carries out whatever the application does, such as the end of the user's
  session: a cancel only delays it, until the application terminates or the
  window system's deadline passes, so a game saves at once rather than
  asking. macOS's ⌘Q is unforced, and a cancel refuses it.
- **The window state** is what a window currently is, written only by the
  pump and read by any job under the read lock: `IsOpen`, `IsFocused`,
  `Size`, `FramebufferSize`, `Scale`, `Native`, `SafeArea`, `Orientation`, `MonitorMetrics`,
  `EffectiveCursorMode`, `AppliedCursorPosition`, `AppendWindows`, every window it knows, and
  `FirstOpenWindow`, the first opened of those open, the zero `Window` when
  none is, allocating nothing however many are open.
- **The zero `Window`** reads the only window in the window state's getters,
  and in input's pointer getters, so a game of one window needs no
  handle. They panic unless exactly one window is known. Everything that
  changes a window takes its real handle.

## The pump

`ProcessEvents` is a task pinned to the main thread, which platform
schedules nowhere. The application schedules it from the tracks it chooses,
from `platform.Tasks`, and **returns it in its out dependency**, so the
track's in-flight limit sees it; otherwise each beat queues another pump
behind a blocked main thread:

```go
tasks, _ := configurator.Resource[platform.Tasks]()
configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, beat metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
	return beat, ex.Join(in, ex.Schedule(tasks.ProcessEvents, kernel.NoArg{}).Handle())
})
```

`main` keeps ticking the main thread, where the pump runs. Each run:

1. lets go, through the `WindowsSocket`, of every empty native handle whose
   `NativeHandleEvent`'s jobs have finished;
2. applies what changed in the window request through the `WindowsSocket`:
   opens, changes and closes windows, sets cursors, moves the cursor;
3. pumps the operating system's events;
4. folds the window changes they made into the window state, under its write
   lock;
5. asks the `WindowsSocket` for the monitor of every window open, and keeps
   in the window state each one first known or changed;
6. publishes `WindowOpenedEvent`, `WindowClosedEvent`, `CloseRequestedEvent`,
   `FocusEvent`, `ResizeEvent`, `SafeAreaEvent`, `OrientationEvent`,
   `NativeHandleEvent`, `ApplicationSuspendedEvent`, `ApplicationResumedEvent`
   and `LowMemoryEvent`, in the order the changes happened, then a
   `MonitorMetricsEvent` for each monitor kept, in the order the windows
   opened.

A kernel without a window implementation pumps nothing, so one spawned only to
read files needs none. A game that reads the keyboard and mouse schedules
[input](../../input/docs/README.md)'s `ProcessInput` after the pump, in the same
handler.

The framebuffer is in pixels, while sizes and positions are in window space, a
window's logical points from its top left, whatever the screen's scale:
`FramebufferSize` is `Size` times `Scale`, and `ResizeEvent` carries all three.

## Suspend and resume

On Android the application goes to the background when the user leaves it or
locks the screen, and comes back when they return. The pump publishes
`ApplicationSuspendedEvent` as it goes, after the window's resize to zero, and
`ApplicationResumedEvent` as it comes back, before the window's size returns,
each once. [metronome](../../metronome/docs/README.md#suspend-and-resume)
pauses its tracks and [sfx](../../sfx/docs/README.md#the-applications-suspend)
its voices on the first, by default, and resume them on the second; pause
whatever else the user would miss, and save what would be lost: Android may
end a backgrounded application without telling it. metronome runs the pump
while its tracks are paused, so the resume is read. Desktop systems report
neither.

## Low memory

When the system is short of memory and may end the application, as Android
warns, the pump publishes `LowMemoryEvent`, once for each warning, naming no
window and carrying no level. Free what you can rebuild, such as caches.
Desktop systems report none.

## The monitor

`MonitorMetrics(window)` answers what the monitor a window is on measures: its
`Size` in pixels, the area fullscreen covers, and its `Scale`. A game that
chooses between a window and fullscreen by the display, fullscreen on a small
one, subscribes to `MonitorMetricsEvent`, published in the run that opens the
window, after its `WindowOpenedEvent`, and again whenever the window moves to
another monitor or the monitor's size or scale changes.

- **Unknown is no guess.** Where the window implementation cannot tell,
  `MonitorMetrics` answers false and nothing is published, so a game keeps
  its own default. Once known, it stays what the implementation last told.
- **Which monitor is the implementation's.** host's
  [design](../../host/docs/design.md) says which it finds on each
  system: on X11 the RandR monitor holding the window's centre, the screen
  being the one monitor without RandR 1.5, and on Wayland the output the
  window entered last, or before it entered any, the one it took its scale
  from.

## The safe area

`SafeArea(window)` answers the part of a window the system leaves uncovered,
a `Rect` in window space: the window less its display cutout and its visible
system bars. A game keeps its controls inside it, so none sits under a notch
or the navigation bar, while backgrounds still cover the whole window.

- **Until the window implementation reports one, it is the whole window**,
  following its size, as on desktop.
- **`SafeAreaEvent`** is published when the window implementation reports a
  safe area other than the one the window had, such as on a turn or when the
  system bars show, in order with the run's other changes. A window whose safe
  area was never reported publishes none: its whole window changes with
  `ResizeEvent`.
- **Gesture zones and a hidden status bar don't count**: they cover nothing.

## Orientation

A window allows the orientations its package gives it at launch, and
`SetOrientations` changes them at run time, as a portrait menu before a
landscape match:

```go
manager.Get().SetOrientations(window, platform.OrientationFlagLandscape)
```

`OrientationFlagLandscape` and `OrientationFlagPortrait` each allow both sides
of their axis, and both together any, within the player's rotation lock. Zero
asks nothing, and desktop systems ignore the request.

`OrientationEvent` says which way the display faces: once after the window
opens, and on each turn, before the turn's `ResizeEvent` and `SafeAreaEvent`,
so a resize handler already knows it. `Orientation` holds one flag, and
`Reversed` turns it to its other side: landscape is the device turned a
quarter counterclockwise from upright portrait, its top edge on the player's
left, and reversed landscape a quarter clockwise, its top on the right;
reversed portrait is upside down. `Orientation(window)` answers the current
one, and zero flags where none is known, as always on desktop systems.

## The cursor

Each window's cursor is requested beside its entry, a field at a time:

```go
manager.SetCursorShape(window, platform.CursorShapePointer)
manager.SetCursorHidden(window, true)
manager.SetCursorMode(window, platform.CursorModeLocked) // or Confined, Normal
manager.SetCursorPosition(window, platform.Point{X: 640, Y: 360})
```

- **The requested shape** is read back with `RequestedCursorShape(window)`:
  the one last given to `SetCursorShape`, by any caller,
  `CursorShapeDefault` before any, and false for a window that names no
  entry. A plugin showing a shape of its own for a while reads it before
  setting that one, then puts it back with `SetCursorShape`. Nothing else of
  the cursor request is read back.
- **The effective mode** is the one in force, `EffectiveCursorMode(window)`.
  It reads Normal while the window lacks focus, or where the platform lacks
  the mode. The pump applies the requested mode again when the focus returns.
- **While locked**, input's pointer position stays put and its
  `PointerMoveEvent`'s `Delta` carries the motion, for a mouse-look camera.
- **A cursor position** moves the cursor on the next run without a pointer
  move in input: the user did not move it. `AppliedCursorPosition` answers the
  last one applied, and how many were. It is dropped while the requested mode is
  Locked, and one the platform cannot set is logged.

## The on-screen keyboard

A player with no physical keyboard types on the one the system or the
storefront shows over the game. A job shows it as a text field starts being
edited, beside the field's rect in window space, and hides it as editing
ends, under the `OnScreenKeyboard` resource's write lock:

```go
showKeyboard := configurator.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, keyboard kernel.Write[platform.OnScreenKeyboard]) kernel.NoResult {
	field := platform.Rect{X: 40, Y: 600, Width: 300, Height: 32}
	if !platform.ElevateOnScreenKeyboard(keyboard).Show(window, field) {
		// No keyboard opened: offer the game's own, or rely on a physical one.
	}
	return kernel.NoResult{}
})
```

- **`Show` answers whether a keyboard opened.** It answers false with none
  bound, as on a desktop, where host binds none; on Android host binds the
  phone's, as [its guide](../../host/docs/README.md#on-android) says.
- **What is typed arrives as ordinary input,** input's `TextEvent`s and
  key presses: the keyboard only shows and hides.
- **`CoveredArea(window)`**, under the read lock, answers the `Rect` the
  keyboard covers in the window, empty while it is closed and where the
  keyboard does not tell, so a game keeps the field it edits clear of it.
- **Its calls reach the binding on the spot,** not through the pump.

A test lists `platform/headless`, whose keyboard always opens and which
hands it to `Config.TakeOnScreenKeyboard`: its `ShownField(window)` answers
the field it was last shown beside, and `SetCoveredArea(window, area)` sets
what it covers while shown.

## Files

Files are layers the application binds to platform's sockets in a plugin's
`Init`, like any binding: **at most one writable filesystem**, searched first,
and any number of **read mounts**, each at a priority. The filesystems are
adapters, not plugins, so one application mixes them freely:

```go
// a folder, created when missing; in a browser, the localStorage key
writable, err := filesystems.NewWriteFS("saves")

resources, err := filesystems.NewResourceFS(p) // p's redist/…/res, in Init

c.BindSocket(kernel.Fill[platform.WriteFSSocket](writable))
c.AttachSocket(platform.ReadMountSocket{FS: resources, Priority: 0})
c.AttachSocket(platform.ReadMountSocket{FS: assets, Priority: 1}) // an embed.FS
c.AttachSocket(platform.ReadMountSocket{FS: mods.FS(), Priority: 2}) // an *os.Root
```

The writable filesystem and an `os.Root` hold their folder open: the plugin
that made them closes them in its `Destroy`. [The filesystems
package](#the-filesystems-package) has what each adapter does.

platform stacks the layers into the **`FS` resource**, an alias of `fs.FS`:
the writable filesystem first, then the read mounts by priority, equal
priorities in plugin order. A listing merges every layer, a name in several
showing the highest layer's entry, so `fs.Glob` and `fs.WalkDir` work over
the overlay.

A job reads under `kernel.Read[platform.FS]`, with the `fs` helpers, and
writes under `kernel.Write[platform.FS]` through `ElevateFileAccess`. The
writes land in the writable filesystem; a reader never sees a file
mid-write:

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

- **Without a writable filesystem**, reads search the read mounts alone and
  every write returns `platform.ErrNoWriteFS`.
- **With no layer at all**, every name is missing.
- **Removing a name** removes it from the writable filesystem only; a read
  mount's file of that name is what it reads from then on.
- **Reading blocks the job's worker.** Asynchronous loading belongs to a
  later asset plugin.

## The filesystems package

`github.com/dvoyni/cog/plugins/platform/filesystems` holds the writable
filesystem, the `platform.WriteFSSocket` the application's own plugin makes
in its `Init`, binds, and closes in its `Destroy`, the resource filesystem, a
read mount of a plugin's resource files, and the memory mount, a read mount
whose files are put in at run time. Other read mounts need no
adapter: any `fs.FS` binds as it is.

`NewWriteFS(folder) (*WriteFS, error)` is one call for every system, so a
game makes its writable filesystem with the same code on each, as
[the quick start](#quick-start) does, and closes it in its `Destroy`; every call
after `Close` fails. What `folder` names is the system's:

| System | Where the files are |
|---|---|
| Desktop | A folder on disk: a relative one against the working directory, an absolute one as it is. |
| Android | A folder on disk in the app's private data: a relative one against the app's data path, an absolute one refused. |
| Browser (`js`) | The page's `localStorage`, under the key `folder`. |

### WriteFS on the desktop

- **The folder is created** with its parents when missing. A relative
  folder resolves against the working directory, once, when it is made; an
  absolute one is allowed. A folder that cannot be created or opened is the
  constructor's error.
- **Every name stays inside the folder**, symbolic links included: it is
  an `os.Root`. A name that climbs out, `../saves`, or a link pointing
  outside fails.
- **A name `fs.ValidPath` rejects is refused** with `fs.ErrInvalid`, such as
  `./slot`, `saves//log` or `/saves`, so nothing is written that the overlay
  could not read back.
- **It reads as fast as the disk**: `ReadFile`, `ReadDir` and `Stat` take the
  short path through the `os.Root`.
- **It holds the folder open** until `Close`; every call after it fails.
- **A directory read mount** is an `os.Root`'s `FS`, opened with
  `os.OpenRoot(directory)` and closed the same way, by the plugin that bound
  it.

### WriteFS in a browser

- **The folder is the `localStorage` key** the files are kept under.
- **One JSON document under one key**, as v1 kept it: every call reads it
  whole and every change writes it whole, so what one page wrote survives a
  reload. Two filesystems on one key see each other's files.
- **It follows the disk's rules**, as path errors:
  - a file goes in a directory that exists (`fs.ErrNotExist`), never over a
    directory (`fs.ErrExist`);
  - `MkdirAll` stops at a file in the way (`fs.ErrExist`);
  - `Remove` removes a file or an empty directory (`fs.ErrExist` when it is
    not empty);
  - `Rename` moves a file, or a directory with everything in it, into a
    directory that exists, replacing a file but not a directory, and never
    into itself (`fs.ErrInvalid`);
  - an invalid name is `fs.ErrInvalid`.
- **Modes are kept**, times are not: `ModTime` is the zero time.
- **`localStorage` keeps a few megabytes per origin**, so it suits values
  and saves, not assets, which ship as an `embed.FS` read mount. A write
  over the quota fails and leaves the files as they were.
- **A key holding what is not a document** fails every call, and is never
  overwritten.
- **The constructor fails** for an empty folder, or a page without
  `localStorage`.
- **`Close` releases nothing**, as nothing is open, but every call after it
  fails all the same, with `fs.ErrClosed`; the files stay under the key.

### ResourceFS

A **resource filesystem** reads a plugin's **resource files**, the files it
carries in the `res` folders of its redist tree, at their paths under `res`.
A game carries its own files there, in its plugin's folder, beside its
`plugin.go`:

```
mygame/plugin/redist/all/res/pictures/arrow.png
mygame/plugin/redist/windows/res/keys.json
```

Its plugin makes the filesystem in `Init`, with itself, and binds it as a
read mount; an `embed.FS` still binds beside it:

```go
func (p *game) Init(c *kernel.Configurator, _ any) error {
	resources, err := filesystems.NewResourceFS(p)
	if err != nil {
		return err
	}
	c.AttachSocket(platform.ReadMountSocket{FS: resources})
	// ...
}
```

and every plugin reads `pictures/arrow.png` through the `FS` resource.

- **Run from source,** by `go run`, `go test` or the debugger, it reads the
  plugin's own `redist/<GOOS>_<GOARCH>/res`, `redist/<GOOS>/res` and
  `redist/all/res`, in the folder of its source, merged, with no step. A
  folder in several lists what each holds; a path held by two of them is an
  error when opened, as cogship refuses it.
- **In a game shipped by cogship,** it reads the folder cogship merged every
  plugin's resource files into, beside the executable, or an `.app`'s
  `Contents/Resources`: the plugin given names no folder there.
- **On Android,** it reads the APK's assets, into which cogship merged every
  plugin's resource files, as [On Android](#on-android) says.
- **Where it cannot read,** the constructor answers an error saying why and
  never panics: a build from source made with `-trimpath`, an executable run
  where its source is not, and a browser, until
  [cog in the browser](https://github.com/dvoyni/cog/issues/1217) builds one.
- **Nothing needs closing.** It reads the disk as each file is opened, so
  editing a file in the tree shows at the next read.

### MemoryFS

A **memory mount** holds files in memory, for bytes that are not files, such
as a model's embedded images, so that they load by path like any other. Its
owner makes it in `Init`, binds it as a read mount at a priority, and keeps
it as a resource of its own:

```go
memory := filesystems.NewMemoryFS()
c.AttachSocket(platform.ReadMountSocket{FS: memory, Priority: 2})
c.InitResource(memory)
```

- **Its owner puts files in and removes them**, `Put(name, data)` and
  `Remove(name)`, from any job, under the mount's own lock: filling it takes
  no `FS` write lock, which would shut out every job reading files. Every
  plugin reads the files through the `FS` resource, at the mount's priority.
- **A put keeps a copy** of the bytes, and replaces the file there; a read
  answers bytes of the reader's own.
- **`Stat` answers** a file's size, and the time it was put as its
  modification time, strictly later at every put, even within one tick of
  the clock, so a reload that compares times sees each put.
- **A directory is there while a file is beneath it**, and goes with its
  last file. A put fails for a name `fs.ValidPath` rejects, over a
  directory or beneath a file; a remove fails for a name that is no file
  put.
- **Nothing in it is persisted**, and nothing needs closing.

### On Android

The same two calls serve an Android game, built into an APK by
[cogship](../../../libs/plugin/cmd/cogship/README.md#building-an-android-apk),
through host's Android subpackage, `plugins/host/android`:

- **`NewWriteFS(folder)`** keeps the files in a folder on disk under the
  app's internal data path, `/data/user/0/<id>/files`, private to the app
  and kept across its restarts and updates: `"saves"` there is what it is on
  the desktop and in a browser. An absolute folder is refused. Everything
  else is as [on the desktop](#writefs-on-the-desktop).
- **`NewResourceFS(p)`** reads the APK's `assets/`, into which cogship
  merged every plugin's resource files: the plugin given names no folder
  there. Its names, sizes and listings come from the APK's zip directory,
  read once, and a file's bytes through Android's asset manager as it is
  read; folders list and walk as on disk.
- **Where no activity started the program**, as when the game's library is
  loaded otherwise than by the APK's activity, both constructors answer an
  error saying so.

### Testing with them

Bind them as a game does, from a test plugin in a kernel of platform, and
assert through the `FS` resource and the files themselves: the disk one
against `t.TempDir()`, the `localStorage` one under Node, which keeps
`localStorage` in a file given on its command line:

```
GOOS=js GOARCH=wasm NODE_OPTIONS=--localstorage-file=/tmp/localstorage \
	go test -exec="$(go env GOROOT)/lib/wasm/go_js_wasm_exec" ./filesystems/
```

## Values

`*Values` keeps a key-value store of JSON values in a file in `FS`,
`config.json` unless `Config.ValuesFile` names another. `Get` takes the `FS`,
under its read lock; `Set`, `Delete` and `Flush` take the `WriteFS`, under its
write lock:

```go
read := configurator.RegisterTask2(func(k *kernel.Kernel, _ kernel.NoArg, filesystem kernel.Read[platform.FS], values kernel.Read[*platform.Values]) kernel.NoResult {
	volume, found, err := values.Get().Get(filesystem.Get(), "volume")
	// ...
	return kernel.NoResult{}
})
write := configurator.RegisterTask2(func(k *kernel.Kernel, _ kernel.NoArg, filesystem kernel.Write[platform.FS], values kernel.Write[*platform.Values]) kernel.NoResult {
	err := values.Get().Set(platform.ElevateFileAccess(filesystem), "volume", json.RawMessage(`0.5`))
	// ...
	return kernel.NoResult{}
})
```

- **Read once, through the overlay.** The first call reads the file, so a
  read mount may ship the defaults, and keeps it. A missing file holds no
  values; a corrupt one is an error from every call. A value that is not JSON
  is refused.
- **Written on a flush.** A change stays in the cache until `Flush`, which
  writes the file to the writable filesystem when something changed.
  platform flushes on every `WindowClosedEvent` too. A plugin listed after
  platform orders its own `WindowClosedEvent` handler around that flush
  with `OrderSubscriptions(mine, handlers.FlushValues)`, `handlers` read
  with `configurator.Resource[platform.Handlers]()`, so a value it sets on
  the close is flushed with it.
- **Config before `Spawn`.** A kernel's config cannot change once spawned, so
  config kept in the values is read first. `main` spawns a throwaway kernel
  of platform and a plugin binding the filesystems, with no window
  implementation, reads the values in a job, destroys it, and spawns the real
  kernel with that config.

## Opening a URL

A job opens a URL, a link in a menu, under `kernel.Read[platform.URLOpener]`,
and learns at once whether it could be handed on:

```go
open := configurator.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, opener kernel.Read[platform.URLOpener]) kernel.NoResult {
	if err := opener.Get().Open("https://example.com/news"); err != nil {
		// tell the player the link could not be opened
	}
	return kernel.NoResult{}
})
```

- **The binding opens it.** host's, on Windows, macOS and Linux,
  asks the system to open the URL with what it has registered for the
  scheme, the default browser for `https://`, with the system's own
  command: `rundll32`, `open` or `xdg-open`. Its error says only that the
  command could not start: a URL the system then fails to open is not
  told.
- **Nothing bound is an error.** A kernel with no `URLSocket` bound, such as
  a test's or a headless server's, answers `ErrNoURLOpener`.
- **Any job, at once.** It needs no window and no pump: `Open` reaches the
  binding on the spot, under the read lock, so several jobs may open URLs
  at the same time.

## The operating system

A job asks which system the game runs on under
`kernel.Read[platform.OperatingSystem]`, to choose by it, such as a Quit
button on the desktop alone, or to report it:

```go
choose := configurator.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, system kernel.Read[platform.OperatingSystem]) kernel.NoResult {
	switch system.Get().Name() {
	case platform.OperatingSystemAndroid, platform.OperatingSystemIOS:
		// no Quit button: the system ends the game
	default:
		// a Quit button
	}
	return kernel.NoResult{}
})
```

- **The player's names.** `Name()` answers one of the `OperatingSystem…`
  constants, `"windows"`, `"macos"`, `"linux"`, `"android"`, `"ios"` or
  `"web"`, not Go's `darwin` or `js`, or a name of the binding's own, since
  they are plain strings.
- **The version and the device as the system tells them.** `Version()` is
  Windows's `10.0.26100`, macOS's `14.5`, the Linux kernel's
  `6.8.0-45-generic`, Android's `15`; `DeviceModel()` and
  `DeviceManufacturer()` are a phone's, `moto g06` and `motorola`, and
  `""` on a desktop. platform reads none of them itself.
- **The same for the whole run.** A binding answers the same at every read,
  from any job, under the read lock, several at once.
- **Nothing bound answers empty.** A kernel with no `OperatingSystemSocket`
  bound, with no window plugin, answers `OperatingSystemUnknown`, `""`, and
  every other answer `""`.
- **A test pretends to be another system** with the headless plugin's
  `Config.OperatingSystem`, `OperatingSystemVersion`, `DeviceModel` and
  `DeviceManufacturer`, as Android on the desktop to see a phone's layout.
- **A plugin that knows better overrides it,** listed after host, with a
  `BindSocket[platform.OperatingSystemSocket]` handed host's binding, as a
  storefront overrides the URL opener: one telling a Steam Deck from a
  Linux desktop answers a name of its own and hands the rest on.

## The device kept awake

The device stays awake while the game runs: its display does not sleep and
its screensaver does not start after the system's idle timeout, nor does a
phone suspend the game, as a player reads or watches an AI's turn without
touching anything. A game needs no code for it. One that would rather leave
the system's idle timeout as for any app, such as a tool, sets
`Config.AllowDeviceSleep`:

```go
supervisor.Spawn(map[kernel.PluginName]any{
	platform.PluginName: &platform.Config{AllowDeviceSleep: true},
}, threads, plugins...)
```

- **From the first pump.** `ProcessEvents` tells the `DeviceSleepSocket`
  bound at its first run, so a kernel that pumps no windows, such as a
  test's or a server's, keeps nothing awake.
- **The window system's plugin keeps it awake** in its system's own way,
  as [host's guide](../../host/docs/README.md#the-device-kept-awake)
  says: on some systems while the game runs, on others while one of its
  windows is shown. It lets the device sleep again as it stops.
- **Nothing bound keeps nothing awake.** With no `DeviceSleepSocket`, as
  with the headless plugin, the system's idle timeout applies.

## Implementing the window seam

A plugin implementing windows binds a `WindowsSocket` in its `Init`, anywhere in
`Spawn`. Only the pump calls it, on the main thread:

- **`Open`, `Change`, `Close`** apply the window request. `Open` reports the
  window open with a `WindowChangeOpened` from a later `Pump`, carrying its
  sizes, scale and `NativeHandle`, its `System` set to the window system the
  window is in, or an empty handle and zero sizes when the system has given
  the window none yet. `Change` gets the entry as last applied and
  as requested.
- **`ReleaseNativeHandle`** lets the system take back a handle the
  implementation reported empty with a `WindowChangeNativeHandle`: the pump
  calls it once nothing uses the old handle, after every job of its
  `NativeHandleEvent`, and never for a window closed first. A window's
  handles alternate, empty and not, and a new one comes only after the
  empty one is released; the pump panics on any other. An implementation
  that never empties a handle, as every desktop one, does nothing in it.
- **`SetCursor`, `EffectiveCursorMode`, `SetCursorPosition`** apply the
  cursor request and answer the mode in force, which the pump asks after
  every `Pump`.
- **`MonitorMetrics`** answers the monitor a window is on, or false where
  the system cannot tell. The pump asks it of every window open after every
  `Pump` and publishes only what changed, so an implementation answers what
  it finds, or what it keeps, at each call, and needs to tell no change
  itself.
- **`Pump`** handles the operating system's events and appends the window
  changes they make, the focus changes, safe areas and native handles among
  them, the application's suspends and resumes, and the system's warnings of
  low memory, as `WindowChange`s. An implementation that knows no safe area,
  as on desktop, reports none, and the window's whole area is its safe area;
  one that does reports it with a `WindowChangeSafeArea` whenever the system
  tells it, and platform publishes only what changed.

A `WindowChange` is pointer-free and, but for the application's suspend and
resume and low memory, which name none, names a window the window
implementation was asked to open and has not reported closed; any other
panics. platform folds the changes into the state and the events, so an implementation reports raw
changes and owns no logic of its own. A test binds a fake and feeds the changes
for each run, asserting only through the `WindowManager` and the events, as
platform's own tests do. The keyboard and mouse are reported through
[input's seam](../../input/docs/README.md#implementing-the-keyboard-and-mouse-seam).

## Rules

- **The application schedules the pump**, and returns it in the out
  dependency.
- **Nothing of the windows reaches the operating system but in the pump.** A
  job changes the window request; the next run applies it. The on-screen
  keyboard is shown and hidden, and a URL opened, at once.
- **A close request nobody cancels closes its window,** and the last close
  terminates the application. An implementation reports `Forced` for a
  quit the system carries out whatever the application does.
- **Filesystems are adapters.** The application's plugin makes them, binds
  them and closes them; platform's `Config` names no path.
- **Writes take the write lock.** Only `ElevateFileAccess` gives a `WriteFS`,
  from `kernel.Write[platform.FS]`.
- **Opening a URL with nothing bound is an error,** `ErrNoURLOpener`.
- **Composition errors panic** at `Spawn`: two bindings of an exclusive
  socket, a read mount without an `FS`, a config of another type than
  `Config`.
