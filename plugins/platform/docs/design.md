# platform: design

`github.com/dvoyni/cog/plugins/platform` is what the operating system provides to a
kernel: **windows**, **filesystems**, **opening URLs** and **the operating
system** the game runs on. It declares them as
interfaces, and implementing plugins fill them: the host plugin
implements windows, opens URLs and tells the system, and the application's own plugin binds the filesystems,
through the adapters of `plugins/platform/filesystems`. platform itself holds no
platform code. It owns the logic that is the same
for every implementation: the window request and window state, folding window
changes into state and events, the overlay of filesystems, and the values kept
in it.

Status: windows, the pump, the filesystems, focus, resize, the application's
suspend and resume, low memory, the cursor, the filesystem adapters, the memory mount,
the headless plugin, the on-screen keyboard's socket, opening URLs, the operating system, the device's sleep and the shared window suite's window tests are built. The decisions come from the
[platform map](https://github.com/dvoyni/cog/issues/610); each section links
the ticket that holds its detail. The vocabulary is in
[`CONTEXT.md`](../CONTEXT.md).

## Input is its own plugin

Keys, text, the pointer and scroll, and their events, are
[`plugins/input`](../../input/docs/design.md)'s, which gamepads join. They were
built here first and moved, as decided in
[platform: gamepads](https://github.com/dvoyni/cog/issues/979). platform keeps
windows, their focus and `FocusEvent`, the cursor and the filesystems. input
reads the window state, never the reverse: which windows it knows, which has the
focus, the effective cursor mode, and the cursor position the pump last applied.

## Constraints

- **No platform code.** platform imports the kernel and the standard library
  only. It has no build tags, no cgo, and does no file or OS I/O of its own;
  its `filesystems` subpackage holds the adapters that do.
- **Pointer-free work.** Events, task args and results carry no pointers or
  strings, as the kernel requires. Titles, paths and text live in resources.
- **Main thread for the OS.** Every window, cursor and event call reaches the
  operating system from one pinned task, on every platform
  ([What must run on the main thread on each platform](https://github.com/dvoyni/cog/issues/645)).
  Only file I/O and opening a URL are free of that, and the on-screen
  keyboard's calls, whose binding reaches the thread its system needs itself.
- **No ECS import, no metronome import.** platform subscribes only to its own
  `WindowClosedEvent`, to flush the values; the application wires its pump
  into whichever tracks it wants.

## Shape

| Type | Kind | What it is |
|---|---|---|
| `WindowsSocket` | optional exclusive socket | The window seam: opens, changes and closes OS windows and pumps their events. Bound by host, or in a test by `platform/headless`. |
| `Window` | handle | An opaque, pointer-free handle naming one window, from a counter that is never reused. |
| `WindowManager` | resource | Every window: its entry in the window request, what the application wants it to be, and its window state, what it currently is. |
| `Tasks` | resource | Every task platform offers others to schedule: `ProcessEvents`. |
| `Handlers` | resource | Every handler platform subscribes, `FlushValues`, for others to order theirs around with `OrderSubscriptions`. |
| `ProcessEvents` | pinned task | The pump. |
| `FS` | alias of `fs.FS`, resource | Read access to files: the overlay, which only reads. |
| `WriteFS`, `ElevateFileAccess` | interface, function | Write access to files: the overlay that writes, which `ElevateFileAccess` gives from the write handle on `FS` alone. |
| `WriteFSSocket` | optional exclusive socket | The writable filesystem the application binds: `filesystems.NewWriteFS`. |
| `ReadMountSocket` | optional socket | A read mount the application binds: any `fs.FS` at a priority, optionally under a prefix, `filesystems.NewMemoryFS` among them. |
| `Values` | resource | The values, a JSON file in `FS`: `Get` takes the `FS`; `Set`, `Delete` and `Flush` take the `WriteFS`. |
| `OnScreenKeyboardSocket` | optional exclusive socket | The on-screen keyboard: `Show`, `Hide` and `CoveredArea`. Bound by steamworkshop's Steam keyboard, or in a test by `platform/headless`; host binds none. |
| `OnScreenKeyboard` | resource | Every plugin's way to the on-screen keyboard: `CoveredArea` reads; `ElevateOnScreenKeyboard` gives the `WriteOnScreenKeyboard` that shows and hides it, from the write handle alone. |
| `URLSocket` | optional exclusive socket | The seam that opens URLs: bound by host. |
| `URLOpener` | resource | Opens a URL through the `URLSocket` bound, from any job under its read lock, answering `ErrNoURLOpener` when none is. |
| `OperatingSystemSocket` | optional exclusive socket | The seam that tells the operating system, its version and the device: bound by host, or in a test by `platform/headless`. |
| `DeviceSleepSocket` | optional exclusive socket | The seam that keeps the device awake while the game runs, its display from sleeping and its screensaver from starting, or lets it sleep, as `Config.AllowDeviceSleep` says: bound by host. |
| `OperatingSystem` | resource | Answers the system the game runs on through the `OperatingSystemSocket` bound, from any job under its read lock: its `Name`, one of the `OperatingSystem…` constants or a binding's own, its `Version`, and the `DeviceModel` and `DeviceManufacturer`, every answer empty, `OperatingSystemUnknown` for the name, when none is. |

**A seam bound wrongly panics** as a composition error, which the kernel
reports at `Spawn`: two bindings of an exclusive seam. Every seam is
optional: a kernel without the window seam, such as one spawned only to read
the values, applies no window request, and one without filesystems finds no
file and writes none. A window change naming a window the window implementation
was not asked to open panics too
([Scripted input for tests and agents](https://github.com/dvoyni/cog/issues/644)).

Every seam is a socket, so implementing plugins are listed anywhere in
`Spawn`.

## Windows

From [Several windows, and which window an event belongs to](https://github.com/dvoyni/cog/issues/643).

- **Several windows from the start.** `Window` is an opaque handle from a
  counter that is never reused, as `KernelID` is: zero means none, and a
  handle kept past its window's close names nothing rather than a later
  window.
- **The zero `Window` reads the only window.** The getters of the window
  state, and of input's `State`, given the zero `Window`, answer for the one
  window the window state knows, and panic unless it knows exactly one. A
  game of one window reads them without a handle. Edits and changes still
  name their window.
- **The main window** is the one the implementing plugin opens at start, from
  its own `Config`.
- **One resource, the `WindowManager`,** holds both the window request and
  the window state. A job writes it under the write lock; the window state
  in it is written only by the pump, and read by any job under the read lock.
- **The window request** holds, per desired window, its entry, title, size,
  fullscreen, visibility and orientations, and beside it the window's cursor
  request.
  - **open:** `Open` adds an entry and answers its `Window` at once; the OS
    window is created on the next pump run;
  - **change:** `Change` replaces the whole entry, and `SetTitle`, `SetSize`,
    `SetFullscreen`, `SetHidden` and `SetOrientations` set one field;
  - **close:** `Close` removes the entry.

  The pump applies only what changed, so repeated writes in one frame cost
  one OS call. Titles live in the resource.
- **The window state**, per window: open or not yet, window size, framebuffer
  size, scale, focus, safe area, orientation, effective cursor mode, the cursor position
  last applied with a count of those applied, and the native handle gfx
  creates its `Surface` from. `AppendWindows` answers every window it knows,
  and `FirstOpenWindow` the first opened of those open, allocating nothing
  however many are open, for a plugin drawing into one window unless told
  another, as canvas's camera naming no target does.
- **The native handle names its window system**
  ([NativeHandle](https://github.com/dvoyni/cog/issues/1195)):
  `NativeHandle{System, Display, Window}`, `System` a plain `WindowSystem`
  enum, since a window plugin picks X11 or Wayland at run time, as
  host does, and gfx cannot tell from the build which surface to
  make. What each system puts in `Display` and
  `Window` is written on those fields. A handle is **empty**, its system
  named and its `Window` 0, while the system has taken it back
  (`NativeHandle.IsEmpty`). The zero `WindowSystem` names none, for tests
  and the headless plugin, whose zero handle is not empty. The Android, iOS
  and browser maps add theirs without changing the design.
- **The native handle goes and comes**
  ([cog on Android](https://github.com/dvoyni/cog/issues/1348)). On Android
  the window stays while its `ANativeWindow` goes in the background and comes
  back as another, so the window system reports `WindowChangeNativeHandle`,
  empty when the system takes the handle back, and platform publishes it as
  `NativeHandleEvent{Window, Native}`, `WindowManager.Native` answering the
  current one. A window may open with an empty handle and a zero size, its
  first handle coming through the change. The system may take the handle
  only once nothing uses it, so platform waits for the jobs of an empty
  handle's event, as gfx's surface release after the last present, as its
  stop waits for `ReleaseNativeHandlesEvent`'s, and then calls
  `WindowsSocket.ReleaseNativeHandle(window)` from its pump, at the start of
  the first run after they finish, so every window call stays in the pump;
  with no jobs, at the next run. A window closed meanwhile is not released:
  its `Close` lets go of everything. A window's handles alternate, an empty
  one after one that is not, and another only once the empty one is
  released, which is what keeps gfx's release before the next creation;
  a window system that breaks it panics the pump. Desktop systems and
  headless never empty a handle, and their `ReleaseNativeHandle` does
  nothing.
- **Lifecycle events:** `WindowOpenedEvent` once the OS window exists and its
  native handle is valid, or empty, `WindowClosedEvent` once it is gone,
  including a window the OS closed by itself. gfx creates and releases
  surfaces on them, and on `NativeHandleEvent`.
- **A close request nobody cancels closes its window, and the last close
  terminates the application**
  ([ADR 0001](adr/0001-a-close-request-nobody-cancels-closes-and-the-last-close-terminates.md)).
  platform reads `CloseRequestedEvent` back from `Publish`: with no handler,
  or `Cancel` still false after the last, it removes the window's entry, so
  the window closes on the next run with a `WindowClosedEvent`, and when no
  entry is left it calls `Kernel.Terminate`. A minimal game quits from its
  close box with no code, and the close box of one of several windows closes
  that one alone. A handler that sets `Cancel` takes the close over: nothing
  closes, and its plugin closes or terminates later, deciding in a job,
  since a handler reads no resource. A quit the system asks for, such as
  macOS's ⌘Q or the end of the user's session, is a close request on every
  open window ([quit](https://github.com/dvoyni/cog/issues/1271)).
  `Forced` marks one the system carries out whatever the application does,
  such as a session's end: on it `Cancel` only delays, the window system
  holding the system until the application terminates or its deadline
  passes. ⌘Q and the Dock's Quit are unforced, and `Cancel` cancels them.

## The pump

From [The os pump and the tracks](https://github.com/dvoyni/cog/issues/632).

- **platform registers `ProcessEvents`, pinned to the main thread, and
  schedules it nowhere.** The application schedules it from the track handlers
  it chooses: an update track, a render track, or both.
- **A plain task function over a private resource.** What the pump keeps
  between runs, the windows as last applied and the batch's buffer, is a
  resource of an unexported type, so no job but `ProcessEvents` locks it.
- **A handler that schedules it returns it in the out dependency**
  (`ex.Join(in, processEvents)`), so the track's in-flight limit sees it.
  Otherwise each beat queues another pump behind a blocked main thread.
- **One run:**
  1. let go, through the `WindowsSocket`, of every empty native handle whose
     event's jobs have finished;
  2. apply the window request's changes through the `WindowsSocket`;
  3. let it pump the OS's pending events, and collect the window changes they
     made, the focus and native handle changes among them, the application's
     suspends and resumes, and the system's warnings of low memory;
  4. fold them into the `WindowManager` under its write lock;
  5. publish the events, in the order the changes arrived.

  Without a window implementation a run does nothing.

  Handlers only schedule jobs, and those jobs run after the locks are
  released, so they see the state as of the end of the run.
- **A Windows modal drag holds the pump**, and so the beat whose out
  dependency includes it: the track owes steps and catches up after the drag.
  No special case.
- **A beat that ran no pump** sees no change: the state is unchanged.
- **input's `ProcessInput` follows it** in the same handler, where the
  application wants input, and reads the window state it left.

## Events

Every event names its `Window`, but the application's suspend and resume,
and low memory, which are no window's.

| Event | Carries |
|---|---|
| `WindowOpenedEvent`, `WindowClosedEvent` | see Windows |
| `CloseRequestedEvent` | the user or the system asked to close the window: `Cancel`, which a handler sets to keep it, and `Forced`, a quit the system carries out whatever the application does |
| `FocusEvent` | gained or lost |
| `ResizeEvent` | window size, framebuffer size, scale; the window state holds them before it is published. A window system may report a zero size, such as for a minimized window; nothing is drawn into a zero framebuffer |
| `ApplicationSuspendedEvent`, `ApplicationResumedEvent` | the application went to the background, where none of its windows is seen, or came back ([the application's suspend and resume](https://github.com/dvoyni/cog/issues/1152)); Android reports them, in order with the window changes, and desktop systems never |
| `LowMemoryEvent` | nothing, no level: the system is short of memory and may end the application, for plugins to free what they can rebuild ([low memory](https://github.com/dvoyni/cog/issues/1362)); Android reports it, in order with the window changes, and desktop systems never. Which plugins free their caches on it is later work |
| `NativeHandleEvent` | the window's new native handle, empty while the system has taken it back; the window state holds it before it is published. See Windows |
| `SafeAreaEvent` | the window's safe area, when the window implementation reports one other than the window had; the window state holds it before it is published. A window whose safe area was never reported publishes none: its whole window changes with `ResizeEvent` |
| `OrientationEvent` | which way the window's display faces, once after the window opens and on each turn, before the turn's resize and safe area; the window state holds it before it is published. Desktop systems and headless never publish it |
| `MonitorMetricsEvent` | the size and scale of the monitor the window is on, when first known and on each change, after the run's other events; the window state holds them before it is published |
| `ReleaseNativeHandlesEvent`, `StopWindowSystemEvent` | nothing; see below |

- **The stop is in two steps.** A plugin holding what it made over a window's native handle, as gfx's
  surfaces, must release it before the window system's plugin closes the
  display it was made on: Mesa's Vulkan swapchain sends its last requests on
  that display's connection, and once that display is closed, on freed
  memory. Their own `Stop`s are unordered jobs, whatever order the
  plugins are listed in. So platform's `Stop`, which runs after theirs, as
  both list platform first, publishes `ReleaseNativeHandlesEvent`, for them
  to schedule those releases, and then `StopWindowSystemEvent` after its
  handlers' jobs, for the window system's plugin to close the windows left
  open and stop. These two are the only events platform publishes outside
  `ProcessEvents`.

## Coordinates

- **Window space.** Every pointer position is in a window's logical points,
  as `float32`.
- **Framebuffer space** is window space times the window's scale; the window
  state holds both sizes and the scale. Picking against a render target
  converts at that one point.

## Safe area

From [Safe area](https://github.com/dvoyni/cog/issues/1197#issuecomment-7439738507),
on the [Android map](https://github.com/dvoyni/cog/issues/1158): apps
targeting SDK 35 draw under the display cutout and the system bars, and
Android 15 gives no way out, so a game must be told what they cover.

- **The safe area** is the part of a window the system leaves uncovered: the
  window less its display cutout and its visible system bars, a `Rect` in
  window space. Gesture zones don't count, since they take only an edge swipe
  and cover nothing; nor does a hidden status bar.
- **The window state holds it**, `SafeArea(window)`. Until the window
  implementation reports one, it is the whole window, following its size, so
  desktop, which reports none, needs nothing.
- **The implementation reports it** with a `WindowChangeSafeArea` among its
  window changes, whenever the system tells it, and the pump folds it in
  order with the rest. Once reported, it is what was reported: the
  implementation reports it again when a turn or a resize moves it.
- **`SafeAreaEvent{Window, Area}`** is published when a report differs from
  the safe area the window had. It is no field of `ResizeEvent`, since it
  changes without the size changing, as when the bars show; a window whose
  safe area was never reported publishes none, its whole window changing
  with `ResizeEvent`.
- **The on-screen keyboard is no part of it**, so the whole layout does not
  jump when typing starts.
- **headless** reports the safe area a test gives with `SetSafeArea`.

## Orientation

From [Orientation on Android](https://github.com/dvoyni/cog/issues/1356), on
the [Android map](https://github.com/dvoyni/cog/issues/1348): a game chooses
which way a phone may turn, and hears that it turned.

- **`OrientationFlags`** holds `OrientationFlagLandscape` and
  `OrientationFlagPortrait`, each both sides of its axis, both together any,
  so the player's rotation lock is respected. One side alone is not offered.
- **The request is the window's**, `WindowEntry.Orientations`, set by
  `SetOrientations` beside `SetFullscreen` and `SetHidden`: Android's activity
  has one, and iOS orients per scene. The package gives the orientations at
  launch, so a game never turns as it opens; a request changes them later, as
  a portrait menu before a landscape match. Zero asks nothing: the window
  system is not asked. A window system applies it from the pump; desktop
  systems ignore it; headless keeps it as the rest of the entry.
- **`OrientationEvent{Window, Orientation, Reversed}`**, carried by
  `WindowChangeOrientation`, says which way the display faces: `Orientation`
  holds exactly one flag, a change holding any other panicking the pump, and
  `Reversed` is reverse landscape or upside-down portrait, so a half turn
  publishes it too and the values do not hang on the device's natural
  orientation. Landscape is the device turned a quarter counterclockwise from
  upright portrait, its top edge on the player's left; reversed landscape a
  quarter clockwise, its top on the right; reversed portrait upside down.
- **The implementation orders it.** It reports the orientation once after the
  window opens, with its first value, and on a turn before the turn's resize,
  sizes swapped on a quarter turn, and its safe area, from one `Pump`; the
  pump publishes them in that order, so a resize handler already knows the
  orientation.
- **The window state holds it**, `Orientation(window)`; zero flags is not
  known, which desktop systems and headless always answer.

## Monitor

From [platform and gogpu: the size of the monitor a window is on](https://github.com/dvoyni/cog/issues/1122),
v1's `app.MonitorSizeChangeEvent`, which a game reads to choose between a
window and fullscreen by the display: fullscreen on Full HD or smaller.

- **`MonitorMetrics{Size, Scale}`** is what the monitor measures: `Size` in
  pixels, the area fullscreen covers, and `Scale`, as the window
  implementation tells it. It is a value, not a handle to a monitor.
- **The window state holds it**, `MonitorMetrics(window)`, false before the
  window opens and while the implementation cannot tell; once known it stays
  what the implementation last told.
- **The seam asks, the pump compares.** `WindowsSocket.MonitorMetrics(window)`
  answers what the implementation finds, or false; the pump asks it of every
  window open after each `Pump`, as it asks `EffectiveCursorMode`, and
  publishes `MonitorMetricsEvent` for each monitor first known or changed,
  after the run's other events and in the order the windows opened, so the
  first follows `WindowOpenedEvent` in the run that opens the window. An
  implementation needs to keep nothing to tell a change, though its answer
  should be cheap, since it is asked at every pump.
- **Unknown is no guess:** nothing is published, and a game keeps its own
  default, a window for one that goes fullscreen on small displays.
- **host** answers what each system tells, as
  [its design](../../host/docs/design.md) says: on macOS the
  window's `screen`; on X11 the RandR monitor holding the window's centre,
  the screen being the one monitor without RandR 1.5; and on Wayland the
  output the window's surface entered last, or before it entered any, the
  one it took its scale from.
- **headless** puts every window on the monitor its `WindowsOptions` names,
  Full HD at scale 1 by default, and a test moves one with
  `SetMonitorMetrics`.

## Cursor

From [Cursor control: show, hide, lock and shape](https://github.com/dvoyni/cog/issues/642).

- **The cursor request is its own, beside each window's entry** in the
  window request: shape, visibility, mode, and a pending cursor position.
  `SetCursorShape`, `SetCursorHidden`, `SetCursorMode` and
  `SetCursorPosition` set one each, and `Entry` and `Change` do not carry it.
  The pump applies what changed.
- **Only the shape is read back,** by `RequestedCursorShape(window)`: the
  shape last given to `SetCursorShape`, by any caller, the default shape
  before any, and false for a window that names no entry. A plugin that shows
  a shape of its own for a while, as ui does over a text field, sets it with
  `SetCursorShape` too, so it reads the one asked for first and puts it back
  after. Decided in
  [ui: pointer input](https://github.com/dvoyni/cog/issues/985).
- **Visibility is a flag of its own,** so hiding does not forget the shape.
- **Shapes:** default, pointer, text, crosshair, move, the four resizes,
  not-allowed, wait.
- **Modes:** Normal; Confined (visible, kept in the window); Locked (hidden
  and confined). While locked, input's pointer position stays frozen and its
  pointer moves carry the relative motion.
- **Focus.** The OS drops a lock or confine on focus loss; the pump re-applies
  the requested mode when focus returns. The window state holds the
  **effective mode**, so a game sees when the lock is not in force, on focus
  loss or where a platform lacks the mode.
- **Cursor position.** `SetCursorPosition(position)` sets a pending cursor
  position in window space; the pump moves the OS cursor there on its next
  run and clears it, and several set before one run collapse to the last.
  Setting it produces no pointer move in input, whose pointer position becomes
  it: the window state keeps the position last applied and counts those
  applied, `AppliedCursorPosition`, so input sees each one, even to the same
  position. Setting it while locked is ignored: the run drops it when the
  requested mode is Locked as it applies the request.
- **The seam.** The `WindowsSocket` applies the cursor request with
  `SetCursor(window, CursorRequest)`, apart from `Open` and `Change`: after
  `Open` when it is not the zero request, when it changes, and on focus
  return. The pump asks
  `EffectiveCursorMode(window)` of every window after each `Pump`, and
  re-applies the cursor on focus return only when the effective mode is not
  the requested one. `SetCursorPosition(window, position)` moves the cursor;
  an error is logged and counts no position applied.

## The on-screen keyboard

From [Text input and URLs](https://github.com/dvoyni/cog/issues/1188#issuecomment-7438873635)
and [Safe area](https://github.com/dvoyni/cog/issues/1197#issuecomment-7439738507),
built in [platform: the on-screen keyboard as platform's socket](https://github.com/dvoyni/cog/issues/1205).

- **platform owns it,** so one seam serves the system's keyboard and a
  storefront's. `OnScreenKeyboardSocket` is optional and exclusive:
  `Show(window, field Rect) bool` opens it beside `field`, the rect being
  edited in window space, so a keyboard that floats opens beside it, and
  answers whether it opened, so a game offers its own when none did.
  `Hide(window)` closes it. `CoveredArea(window) Rect` answers the part of
  the window it covers, empty while it is closed and for a keyboard that does
  not tell, as Steam's does not.
- **A resource reaches it,** since only the declaring plugin reaches a
  binding. `OnScreenKeyboard` holds the reads, `CoveredArea`; showing and
  hiding are writes, which `ElevateOnScreenKeyboard` gives from
  `kernel.Write[OnScreenKeyboard]` alone, as `ElevateFileAccess` gives the
  files'. With nothing bound, `Show` answers false and `CoveredArea` empty,
  so a headless server or a test needs nothing.
- **Its calls reach the binding on the spot,** from the job holding the
  resource, not through the pump: `Show` answers at once. Which thread the
  system's keyboard needs is the binding's to reach.
- **The covered area is not the safe area,** so the whole layout does not
  jump when typing starts: what moves clear of the keyboard is the field
  being edited.
- **Who calls it:** a game editing text calls it itself, as it writes
  input's `EditedTextFields`; ui is to show and hide it as a text field
  starts and ends being edited.
- **Who binds it:** no plugin on Windows, macOS and Linux, where
  host binds none; Android's keyboard waits on
  [the Android map](https://github.com/dvoyni/cog/issues/1215).
  On Steam, the steamworkshop plugin, which a game lists, binds it with
  Steam's floating keyboard
  ([#1206](https://github.com/dvoyni/cog/issues/1206)).

## Filesystems

From [Filesystems before Spawn and as a resource](https://github.com/dvoyni/cog/issues/639).

### Interfaces

- **`FS` ← `WriteFS`.** platform declares only the writing interface.
  - The resource is `FS`, an alias of the standard `fs.FS`, read with `fs.ReadFile`,
    `fs.ReadDir`, `fs.Stat`, `fs.Glob` and `fs.WalkDir`. The overlay
    implements `ReadDirFS`, `StatFS` and `ReadFileFS`, so the helpers take
    the short path.
  - A read mount is any `fs.FS`: an `embed.FS` or `os.DirFS` binds as it
    is, and the overlay reads each layer through the same helpers.
  - `WriteFS` adds `WriteFile`, `MkdirAll`, `Remove`, `Rename` and
    `AppendFile`, all required. `WriteFSSocket`, the writable filesystem's
    socket, is one.

### The overlay

- **The application's plugins give platform's sockets layers in `Init`,**
  listed anywhere in `Spawn`. Filesystems are adapters, not plugins, so one
  application mixes them freely. Any plugin attaches read mounts,
  `AttachSocket(platform.ReadMountSocket{FS, Priority, Prefix})`: a resource
  filesystem, an `embed.FS`, an `os.Root`'s `FS`. At most one binds the writable filesystem,
  `BindSocket(kernel.Fill[platform.WriteFSSocket](writable))`; two is a composition error
  the kernel reports. Without one, the `FS` resource reads the read mounts
  alone and every write fails with `ErrNoWriteFS`; without any layer, every
  name is missing. Sockets are no resources, so no job reaches a
  layer but through the `FS` resource, which holds the socket handles and
  orders the layers on first use. A read mount without an `FS`, or with a
  prefix that is no valid path below the root, panics in platform's `Start`.
- **A prefix puts a mount's files under one folder,** so a plugin's
  built-in assets keep a namespace of their own: render binds its embedded
  shaders under `cog.render`, and its `mipshader.wgsl` is read as
  `cog.render/mipshader.wgsl`. The prefix is a valid path, not a scheme
  such as `cog.render://`: the overlay asks every layer for every name, a
  disk layer on Windows refuses a colon as invalid rather than missing, and
  `fs.WalkDir`, `fs.Glob` and `fs.Sub` expect valid paths. The prefixed
  mount is one layer like any other: a higher layer holding a name under
  the prefix overrides its file, and each folder above the prefix lists the
  next one down, so walks reach it.
- **Where the files are is the binding plugin's choice,** given to the
  adapters it makes. platform's own `Config` names no paths.
- **platform stacks them into the `FS` resource.** The writable
  filesystem is searched first, then the read mounts by priority, equal priorities in plugin
  order.
- **Listings merge.** `ReadDir` returns the union of every layer's names; a
  name in several layers shows the higher layer's entry, file or folder. So
  `Open` and listings agree, and `fs.Glob` and `fs.WalkDir` work over the
  overlay.
- **The `FS` resource is read under a read lock and written under a
  write lock**, the writes landing in the writable layer. The resource only
  reads, and its value cannot be asserted into writing;
  `ElevateFileAccess(kernel.Write[FS])` gives the `WriteFS` that writes,
  so a reader cannot write. No reader sees a file mid-write.
- **Several kernels** each have their own `FS` resource, and nothing is locked
  across kernels. Two kernels writing the same files are kept apart by the
  application (different folders) or by the implementation.
- **Blocking I/O.** A job reading a file blocks its worker. Asynchronous
  loading belongs to a later asset plugin.

### Values

- **The key-value store carries over from v1,** its values JSON, kept in a
  file in `FS`: `Config.ValuesFile`, `config.json` when empty.
- **A resource whose methods take the filesystem.** `*Values` keeps the file
  name and the cache. `Get` takes the `FS`, so it works under the read lock;
  `Set`, `Delete` and `Flush` take the `WriteFS`, so they need the write
  lock. The lock on `FS` guards the values, so no reader sees the file
  mid-write.
- **Read once, in place.** The first call reads the file through the
  overlay, so a read mount may ship the defaults, and keeps it in the `FS`
  resource. A missing file holds no values; a corrupt one is an error from
  every call. A value that is not JSON is refused.
- **Written on a flush.** A change stays in the cache until `Flush`,
  which writes the file to the writable layer when something changed.
- **Replaced whole.** `Flush` writes the values to the file's name with
  `.tmp` added, beside it, then renames that over the file, as v1 did, so a
  game stopped midway leaves the old file, never part of one: a truncated
  file would be corrupt, and every call would fail on it. A write or rename
  that fails removes the temporary file and is answered. `WriteFS` has no
  sync, so a power loss right after a flush may still lose what the
  filesystem has not written to the device. Every
  `WriteFS` renames: a rename on disk replaces the file in one step, and
  localStorage's is one `setItem` of the whole document
  ([platform: Values.Flush writes atomically, through a temporary file and a rename](https://github.com/dvoyni/cog/issues/1125)).
  platform flushes on every `WindowClosedEvent`, from a task holding the
  `FS` write lock, after the handlers before it. Its subscription is
  `Handlers.FlushValues`, so a plugin listed after platform orders its own
  close handler before or after the flush.
- **Before `Spawn`.** A kernel's config is given to `Spawn` and plugins
  cannot change it, so config kept in the values file is read first: `main`
  spawns a throwaway kernel of platform and a plugin binding the filesystems,
  starts it, reads the values with `Values.Get`, and destroys it, then spawns
  the real kernel with that config. platform spawns without a window
  implementation for this.

## The filesystem adapters

From [disk: read-mount directories and the writable directory](https://github.com/dvoyni/cog/issues/654).
`github.com/dvoyni/cog/plugins/platform/filesystems` holds the writable
filesystem, the resource filesystem and the memory mount, each a
constructor the binding plugin calls in its `Init`. Other read mounts need none: any `fs.FS` binds as it
is.

- **`NewWriteFS(folder)`** is the writable filesystem, one call for every
  system, so a game makes it with the same code on each: a `*WriteFS`, its
  type declared once per system, which the binding plugin closes in its
  `Destroy`. What `folder` names is the system's:
  - **On the desktop** it keeps the files in a folder on disk, created with
    its parents when missing; a relative folder resolves against the working
    directory, once, and an absolute one is allowed. Every name stays inside
    it, symbolic links included: it is an `os.Root`, open until `Close`. A
    write refuses a name `fs.ValidPath` rejects, so nothing is written that
    the overlay could not read back. A directory read mount is an
    `os.Root`'s `FS`, opened and closed the same way.
  - **On Android** the folder is one on disk as on the desktop, a relative
    one resolved against the app's internal data path, which host's
    Android subpackage answers, private to the app and kept across its
    restarts and updates, and an absolute one refused
    ([Android's assets and data path](https://github.com/dvoyni/cog/issues/1382)).
  - **In a browser** (`js`) the folder is the key of the page's
    `localStorage` the files are kept under, as v1 did: one JSON document
    under the key, read whole by every call and written whole by every
    change, so it survives a reload; `Close` releases nothing, yet every call
    after it fails as on the desktop. It follows the disk's rules: a file's
    directory must exist, nothing is written over a directory, and a
    directory is removed only empty.
    `localStorage` keeps a few megabytes per origin, so it suits values and
    saves; a write over the quota fails and leaves the files as they were.
- **`NewResourceFS(p)`**, a **resource filesystem**, is a read mount of
  plugin `p`'s resource files
  ([filesystems: NewResourceFS over a plugin's resource files](https://github.com/dvoyni/cog/issues/1371)),
  so a game carries its own files in its plugin's redist tree, as every
  plugin carries its own, and an `embed.FS` still binds beside it.
  - It is an adapter like the others: the plugin is a constructor argument,
    not a `Config`, and the game's plugin binds it, with itself.
  - It is `libs/plugin`'s `ResourceFS`, which reads as `plugin.Resource`
    looks: run from source, `p`'s own `redist/{<GOOS>_<GOARCH>,<GOOS>,all}/res`
    merged, a folder in several listing what each holds and a path held by
    two an error when opened; in a game shipped by cogship, the folder
    cogship merged every plugin's res files into beside the executable,
    `Contents/Resources` in an `.app`. On Android it is host's Android
    subpackage's `AssetFS`, the APK's `assets/`, into which cogship merged
    every plugin's res files: names, sizes and listings from the APK's zip
    directory, read once, and a file's bytes through the asset manager.
  - Where it cannot read, the constructor answers an error saying why, never
    a panic: a `-trimpath` build from source, an executable run where its
    source is not, and a browser (`js`), until
    [cog in the browser](https://github.com/dvoyni/cog/issues/1217) builds
    one.
  - It holds nothing open, and reads the disk as each file is opened.
- **`NewMemoryFS()`**, a **memory mount**, keeps files in memory, for bytes
  that are not files, such as a glTF's embedded images, which render then
  loads by path ([render: what render loads, how a second load shares the first, and when an asset is freed](https://github.com/dvoyni/cog/issues/806)).
  Built from [platform: the memory mount](https://github.com/dvoyni/cog/issues/825).
  - It is a read mount: its owner attaches it with a priority and keeps it as a
    resource of its own. It is not a layer inside the overlay, so filling it
    takes no `FS` write lock that would shut out every job reading files.
  - Its owner puts files in and removes them through the adapter,
    `Put(name, data)` and `Remove(name)`, under the adapter's own lock.
    Every plugin reads them through the `FS` resource.
  - A put keeps a copy of the bytes, and a read answers one. A directory is
    there while a file is beneath it, and goes with its last file. A put
    fails over a directory or beneath a file, and a remove fails for a name
    that is no file put.
  - Its `Stat` answers a file's size and a modification time stamped when
    the owner put it, strictly later at every put, even within one clock
    tick, so a reload of a changed file notices
    ([render: hot reload of shaders and loaded assets](https://github.com/dvoyni/cog/issues/821)).
  - Nothing in it is persisted. The overlay and the `FS` API stay as they
    are.
- **On Android** both constructors call host's public Android-only
  subpackage, `plugins/host/android`, from their `_android.go` files, which
  holds the activity's state, as
  [Assets and data](https://github.com/dvoyni/cog/issues/1351) decided:
  no Android code is in `libs/plugin`, and Android gains no constructors of
  its own. Where no activity started the program, both answer an error.

## URLs

From [Text input and URLs](https://github.com/dvoyni/cog/issues/1188#issuecomment-7438873635),
built in [platform and the gogpu plugin: a game opens a URL on desktop](https://github.com/dvoyni/cog/issues/1203)
and [the gogpu plugin: a game opens a URL on Android](https://github.com/dvoyni/cog/issues/1204).

- **A socket, offered through a resource.** `URLSocket`, exclusive and
  optional, is `Open(url) error`. A socket's binding reaches only the plugin
  that declares it, so platform offers it to every plugin as the `URLOpener`
  resource, whose `Open` hands the URL on.
- **Nothing bound is an error,** `ErrNoURLOpener`, so a game can tell the
  player a link did not open, and a kernel with none, a test's or a headless
  server's, still composes.
- **Under the read lock, at once.** Opening a URL changes nothing platform
  keeps and needs no window, so it does not wait for the pump: several jobs
  holding the read lock may open URLs together, and a binding takes calls
  from any goroutine.
- **Who binds it:** the host plugin on Windows, macOS and Linux,
  which asks the system to open the URL with its own command, `rundll32
  url.dll,FileProtocolHandler`, `open` or `xdg-open`. Its error says only
  that the command did not start. On Android host hands the URL to
  `Intent.ACTION_VIEW`, and its error says when no app takes it. platform
  keeps holding no OS code.
- **An adapter binds it after the system's** and is handed the binding it
  replaces. A URL the adapter does not open goes to that binding, never to
  `URLOpener`, which answers the adapter itself. On Steam, the
  steamworkshop plugin, which a game lists after host, binds it with Steam's
  overlay, falling back to host's opener
  ([#1206](https://github.com/dvoyni/cog/issues/1206),
  [#1255](https://github.com/dvoyni/cog/issues/1255)).

## The operating system

From [platform: an OperatingSystem resource answers which system the game runs on](https://github.com/dvoyni/cog/issues/1355),
with the version and the device asked for feuds' analytics in
[What analytics reports on Android](https://github.com/dvoyni/feuds-26/issues/213).

- **Why not `runtime.GOOS`.** A game or a plugin such as ui chooses by the
  system it runs on: a Quit button on the desktop and none on Android,
  controls labelled for touch or a mouse. `runtime.GOOS` is fixed at build
  time, so a test cannot pretend to be a phone; it is Go's name, `darwin`
  and `js`, not the player's; and it is closed, so a plugin that knows
  better, a storefront telling a Steam Deck from a Linux desktop, cannot
  answer for it. What the player's system is belongs to the plugin that
  implements it.
- **A socket, offered through a resource,** as URLs are.
  `OperatingSystemSocket`, exclusive and optional, answers `Name`,
  `Version`, `DeviceModel` and `DeviceManufacturer`; platform offers them to
  every plugin as the `OperatingSystem` resource, which asks the binding at
  each read. A binding answers the same for as long as the kernel runs, and
  takes calls from any goroutine, since any number of jobs read the resource
  at once.
- **The player's names, as plain strings.** `OperatingSystemWindows`
  `"windows"`, `OperatingSystemMacOS` `"macos"`, `OperatingSystemLinux`
  `"linux"`, `OperatingSystemAndroid` `"android"`, `OperatingSystemIOS`
  `"ios"` and `OperatingSystemWeb` `"web"`, not `darwin` and `js`. They are
  strings, not an enum, so a binding may answer a name platform does not
  define. Nothing bound answers `OperatingSystemUnknown`, `""`, as in a
  kernel with no window plugin.
- **The version as the system tells it,** for a game to report, such as to
  analytics: Windows's version and build, `10.0.26100`; macOS's product
  version, `14.5`; the kernel's release on Linux, `6.8.0-45-generic`, since
  distributions share no version of their own; Android's release, `15`. ""
  where it is not known. platform does not parse it.
- **The device where the system has one.** `DeviceModel` and
  `DeviceManufacturer` are the phone's model and maker as its system tells
  them, `moto g06` and `motorola`, which GameAnalytics' own SDKs send too,
  and `""` on a desktop.
- **Who binds it:** host, with the system it is built for, chosen by build
  tags, one file per system ([host's design](../../host/docs/design.md#the-operating-system)),
  and the headless plugin with what its `Config` names, so a test pretends
  to be Android on the desktop.
- **An override binds it after** and is handed the binding it replaces, as
  a storefront's URL opener is: one telling a Steam Deck from a Linux
  desktop would answer a name of its own and hand the version on. None is
  built.
- **`runtime.GOOS` stays where it picks code.** host, gamepad and the test
  harnesses choose code by the build, not by what the game is told.

## The device's sleep

From [host on Android: keep the screen on while the game's activity is shown](https://github.com/dvoyni/cog/issues/1404).

- **Kept awake by default.** A game is often watched untouched, a player
  reading or an AI taking its turn, and on a phone the screen's sleep
  stops the activity and suspends the game. So the device is kept awake
  while the game runs, as games usually keep it and as SDL does by
  default, and a game needs no code of its own for it.
- **Allowed by the game's config.** `Config.AllowDeviceSleep`, named for
  what `true` gives, lets the device sleep after the system's idle timeout
  as for any app: a choice for the whole game, which no event changes.
- **A socket the window system's plugin binds.** `DeviceSleepSocket`,
  exclusive and optional, is `SetDeviceSleepAllowed(allowed)`. Every
  system's way of keeping a device awake is the window system's, some tied
  to a window, so the plugin that binds `WindowsSocket` binds it too:
  host, in its system's own way
  ([host's design](../../host/docs/design.md#the-device-kept-awake)).
  Nothing bound keeps nothing awake.
- **Told at the first pump, on the main thread.** `ProcessEvents` calls it
  once, at its first run, before it applies the window request, so a
  system whose calls must run on the main thread makes them there, and a
  kernel that pumps no windows keeps nothing awake. The binding lets the
  device sleep again as its plugin stops.

## The headless plugin

From [The headless recording adapter](https://github.com/dvoyni/cog/issues/670),
built on the [gfx map](https://github.com/dvoyni/cog/issues/608), and made a
plugin by [every implementation a plugin that binds itself](https://github.com/dvoyni/cog/issues/1330).
`github.com/dvoyni/cog/plugins/platform/headless` is the plugin
**`platform/headless`**, which binds windows and an on-screen keyboard without
an operating system, for tests and a game with no window. Its `Init` fills
`WindowsSocket` with its **`Windows`**, made with `Config.Windows`, a
`WindowsOptions`, `OnScreenKeyboardSocket` with its **`OnScreenKeyboard`**,
and `OperatingSystemSocket` with the system **`Config.OperatingSystem`**
names, each through `kernel.Fill`, so listed beside host it fails the spawn,
naming both. The system's version and device are
`Config.OperatingSystemVersion`, `Config.DeviceModel` and
`Config.DeviceManufacturer`, so a test pretends to be Android or iOS on the
desktop; left empty, the name is `OperatingSystemUnknown`. It hands the
windows and the keyboard to **`Config.TakeWindows`** and
**`Config.TakeOnScreenKeyboard`**, for the test to play them; nothing outside
the package makes either. It names no dependency, filling platform's sockets
wherever platform is listed. A window opens from the
next pump at its requested size, at scale 1, with the zero native handle, from
which gfx's recording adapter makes its surface, on the monitor the options
name, a zero size being 1920×1080 and a zero scale 1; closing it reports it
gone. **`SetSafeArea(window, area)`**, the test's call, reports an open
window's safe area from the next pump, so platform publishes `SafeAreaEvent`
when it differs from the one the window had.
**`SetMonitorMetrics(window, metrics)`**, the test's call, moves an open
window to another monitor, which platform publishes from the next pump.
**`Resize(window, size, framebufferSize, scale)`**, the test's call, reports
the window resized from the next pump, so platform publishes `ResizeEvent`; a
window closed before that pump takes no resize. The rest of the request, the
size included, is kept as applied and changes nothing:
**`IsHidden(window)`** answers whether the pump applied `Hidden`. A window takes
the focus as it opens, from the one that had it, hidden or not, and
**`SetFocused(window, focused)`**, the test's call, gives it to a window or takes
it away, reported from the next pump; when the one that has it closes, none has.
platform calls the windows on the main thread and a test from any goroutine, so
they hold a mutex. They have no cursor.

The **`OnScreenKeyboard`**, beside them, always opens: its `Show` answers true, and
**`ShownField(window)`**, the test's call, answers the field it was last shown
beside there and whether it is still shown. **`SetCoveredArea(window, area)`**,
the test's call, sets what `CoveredArea` answers while it is shown in that
window; hidden, it covers nothing. platform calls it from any job and a test
from any goroutine, so it holds a mutex too.

## The shared window suite

From [the suite](https://github.com/dvoyni/cog/issues/1267), built in
[platformtest: the window suite and its Driver](https://github.com/dvoyni/cog/issues/1280)
and [platformtest: input tests and allocation gates](https://github.com/dvoyni/cog/issues/1281).
`github.com/dvoyni/cog/plugins/platform/platformtest` is the suite every
window plugin passes, the one that binds `WindowsSocket` and `URLSocket` and
input's keyboard and mouse socket over an operating system: host.
sdl3 ran it as the reference until
[its removal](https://github.com/dvoyni/cog/issues/1279). A plugin's own test package calls
**`platformtest.Run(t, driver)`** with a **`Driver`** it implements, and its
`TestMain` calls **`platformtest.RunMain(m)`**, which keeps the process's
main thread for the suite: each test spawns a kernel of platform, input, the
plugin and the suite's own plugin there, and calls the plugin and the driver
there alone, as macOS requires. **`RunOnMainThread`** runs the plugin's own
tests' work there too. Each test drives the plugin as a game does and asserts
only through the `WindowManager`, input's `State` and their events, never the
plugin's state, so every window plugin passes the same assertions.
[Its coverage](../platformtest/docs/coverage.md) lists each behaviour
test of the gogpu plugin, cog's window plugin before host, since
removed, with the test of the suite, host or wgpunative that
covers it, or the documented limit in its place.

The `Driver` speaks cog's types, `Window`, `input.Key` and points in window
space, and maps them to its system's. It has three parts:

- **Start:** `Plugin(mainWindow)` answers a new instance of the plugin and its
  config, opening `mainWindow` at start unless it is nil. The suite calls the
  other methods for the plugin it last answered, one test at a time.
- **Making what the system sends,** for the plugin's next pump to report: the
  user's close (`RequestClose`), the focus (`Focus`), minimize and restore
  (`Minimize`), a key's press, release and repeat with its modifiers (`Key`),
  the pointer's crossing (`Cross`), the mouse's motion (`Motion`), its
  buttons (`Button`) and its wheel in lines (`Wheel`), text committed
  (`Text`), and the user's switch of the layout to German and back
  (`SwitchLayout`). A driver makes a real event of the system where the
  system makes one unattended, and otherwise an event shaped as the system's
  fed to the plugin's own decoding. A make method allocates nothing, building
  its event into storage prepared beforehand; `SwitchLayout` alone may,
  since the switch is the system's own work, which no gate makes.
- **Reading what the system shows:** a window's title (`Title`), whether it is
  shown (`Shown`), the cursor shown, its shape and visibility
  (`ShownCursor`), the window system the plugin started on
  (`WindowSystem`), whether the system's text input is on in a window,
  with the area it holds there for an input method (`TextInput`), and
  whether the system keeps the device awake for the plugin
  (`DeviceKeptAwake`). A spawn sets platform's own `Config` too, as the
  test of the device's sleep does.

Any method may answer an error of **`Unsupported(reason)`**, and the suite
then skips the test, saying why; any other error fails it. A test also skips
where there is no display, and where the system refuses what it needs, as the
focus a test process in the background is refused, or the fullscreen no
window manager applies.

A plugin built in stages, a system's behaviours one after another, has
tests that would fail before they call a method that could answer
`Unsupported`, as a resize or the monitor known at open. Its driver is then a
**`StagedDriver`**: its **`Unbuilt(test)`** answers a reason for each test
whose behaviours the plugin has yet to build on the system, saying what
builds them, and `Run` skips that test with it before it starts. host's macOS driver names its tests so until each is built.

**The allocation gates** are `testing.AllocsPerRun` tests of the suite, run
by `Run` with the rest, that fail where a pump allocates at all once warm:
`TheIdlePumpAllocatesNothing`, platform's `ProcessEvents` and input's
`ProcessInput` with nothing made, and `APumpThroughABurstOfInputAllocatesNothing`,
the driver's keys, pointer events and text made, then both over them. A gate
pumps from the main thread itself, its recorders counting input's events
instead of keeping them, so that it measures the driver's makes and the
plugin's path alone. The driver's **`MeetsGate(gate)`** answers an error of
`Unsupported` where the plugin cannot yet meet a gate, and the gate skips
saying why, as Wayland's input path will until purego#562 is released.
Under `-race`, whose runtime allocates on its own, the gates pump and count
nothing. **`platformtest.Benchmark(b, driver)`**, from the plugin's own
benchmark, reports ns/op and allocs/op for each gate's path.

## Testing

Three seams, each through the interfaces an implementation installs:

- **Windows.** A kernel spawned with platform and a fake that binds
  `WindowsSocket` and feeds window changes per pump run. Tests assert only
  through the `WindowManager` and the published events: window open and close,
  focus, resizes, the cursor and its positions; a close request nobody
  cancels closing its window and, the last, terminating, one of two closing
  that one alone, a cancelled one keeping both, and `Forced` reaching the
  handler; a native handle's change published and answered, an empty one
  released only once its event's jobs finish, a window opening with an
  empty handle and a zero size, and handles that do not alternate
  panicking; the orientations asked, and the orientation published before
  the resize and the safe area of its turn; and low memory, once, in order
  with the window changes. A window plugin over an
  operating system passes `platformtest`, the shared suite, through its
  `Driver`
  ([the shared window suite](#the-shared-window-suite)).
- **Filesystems.** The overlay over in-memory read mounts and an in-memory
  writable filesystem, checked with `fstest.TestFS` and with tests of merged
  listings, priority and writes; values read once through the overlay,
  flushed to the writable layer, and on a window's close, with the missing
  and corrupt cases, and with no layer bound. Each adapter passes them
  bound by a test plugin in a kernel of platform: `NewWriteFS` against
  temporary directories, the `localStorage` one under Node
  (`GOOS=js GOARCH=wasm`, `NODE_OPTIONS=--localstorage-file=...`), and
  `NewResourceFS` over libs/plugin's test plugin and its tree, from source
  and under the `cogship` tag.
- **URLs.** A kernel of platform and a game's plugin over `platform/headless`
  opens a URL through `URLOpener`: a binding of the test's records
  it and its error is answered, and with none bound the answer is
  `ErrNoURLOpener`. host's opener is tested on the command it
  chooses for each system, with nothing run.

## Out of scope

- **Input:** [its own plugin](../../input/docs/design.md), IME composition and
  scripted input among what it leaves for later.
- **Custom image cursors:** a game hides the OS cursor and draws its own.
- **The clipboard:** later.
- **Audio, and v1's platform slot** (Steam, achievements). If the storefront
  returns, it needs a name other than platform.
