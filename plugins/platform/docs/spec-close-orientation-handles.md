# Spec: close requests that close, kernels that quit, native handles that come and go, orientations, low memory and one pair of filesystems

Status: a spec, nothing built. Once built, what it decides moves into
platform's, the kernel's, gfx's and host's designs and guides, and this file
goes. It is the part of [cog on Android](https://github.com/dvoyni/cog/issues/1348)
that changes every system; Android itself is host's
[spec-android.md](../../host/docs/spec-android.md), which builds on it.

## Problem Statement

- **A close request closes nothing.** A game that does not remove its window
  on `CloseRequestedEvent` never closes, and it cannot tell a quit it may
  refuse (⌘Q) from one it may only delay (a session's end). Android ends an
  app by finishing its activity, which cannot be refused at all.
- **A plugin cannot quit.** Ending a kernel or the application is the
  supervisor's, which only the game's `main` holds.
- **A window's native handle is fixed at open.** On Android the window stays
  while its `ANativeWindow` goes in the background and comes back as another,
  and gfx has no way to hear of either.
- **Nothing speaks of orientation.** A game cannot choose which way a phone
  may turn, nor hear that it turned.
- **Nothing tells a game that memory is short.**
- **The filesystems differ by system.** A game picks `NewDiskWriteFS` on the
  desktop and `NewLocalStorageWriteFS` in a browser, and reads its own assets
  from an `embed.FS` or a folder of its own choosing, while every plugin
  already carries its files in its redist tree.

## Solution

- A close request nobody cancels closes its window, and the last close
  terminates the application. A plugin that cancels takes the close over; a
  forced request, one the system carries out anyway, a cancel only delays.
- A kernel can quit itself, or terminate the application.
- A window's native handle is reported again whenever it changes, empty while
  the system has taken it back; gfx releases and makes surfaces on it, and
  platform tells the window system once the old one is let go.
- A window allows a set of orientations, from the package at launch and
  changed at run time, and an event tells which way the display faces.
- A low-memory event.
- One writable filesystem constructor, `NewWriteFS(folder)`, for every
  system, and a resource filesystem, `NewResourceFS(p)`, over a plugin's
  resource files wherever the build put them.

## User Stories

1. As a game developer, I want a window to close when the player clicks its close box and nothing of mine handles it, so that a minimal game quits correctly with no code.
2. As a game developer, I want the last window's close to end the application, so that I need not call the supervisor from my plugin.
3. As a game developer, I want to cancel a close request from a handler, so that I can ask "save before quitting?".
4. As a game developer, I want to know whether a close request is forced, so that I save at once instead of asking when the session ends or Android ends the app.
5. As a game developer, I want a forced request I cancel to wait for me up to a deadline, so that a quick save can finish.
6. As a game developer, I want ⌘Q and the Dock's Quit to stay refusable, so that a player's accidental quit can be stopped.
7. As a game developer, I want the close box of one of several windows to close only that window, so that tool windows do not end the game.
8. As a plugin author, I want to terminate the application from a task, so that a plugin that took a close over can finish it.
9. As a plugin author, I want to quit only my kernel and leave the supervisor and its other kernels running, so that a sub-kernel such as a level or a server can end alone.
10. As a game developer, I want the supervisor's names to match the kernel's, so that "quit" always means one kernel and "terminate" always the application.
11. As a renderer author, I want to hear when a window's native handle goes and comes, so that I release and remake its surface without crashing.
12. As a renderer author, I want a frame in flight to be presented before the surface is released, so that nothing references a destroyed texture.
13. As a window-system implementer, I want to be told once nothing uses a native handle any more, so that I can let the system take it.
14. As a window-system implementer, I want to open a window before the system has given it a handle, so that the game's window exists from its start.
15. As a game developer, I want the window I hold to stay the same across the application going to the background, so that my elements and state need no rebuilding.
16. As a game developer, I want to choose landscape, portrait or both for a window at run time, so that a menu can be portrait and a match landscape.
17. As a game developer, I want the player's rotation lock respected, so that my game does not fight the phone's settings.
18. As a game developer, I want an event saying which way the display faces, including reverse landscape, so that I can lay out around a cutout or flip a control.
19. As a game developer, I want that event before the resize of the same turn, so that a resize handler already knows the orientation.
20. As a game developer, I want to read the current orientation at any time, so that a screen built later matches it.
21. As a game developer, I want desktop systems to ignore orientation requests, so that one game builds everywhere.
22. As a plugin author, I want a low-memory event, so that I can free caches I can rebuild before the system ends the app.
23. As a game developer, I want one writable filesystem call that works on every system, so that `"saves"` means my saves everywhere.
24. As a game developer, I want my game's files carried in my plugin's redist tree and read through one read mount, so that they ship beside the game like every plugin's files.
25. As a game developer, I want that read mount to read the plugin's own tree when run from source, so that `go run` needs no step.
26. As a game developer, I want it to read the merged resource files in a shipped game, so that cogship's layout is the one truth.
27. As a game developer, I want an error saying why when the resource filesystem cannot read, so that a `-trimpath` build or a browser fails clearly.
28. As a game developer, I want an `embed.FS` to still bind as a read mount beside it, so that small games keep embedding.

## Implementation Decisions

### The kernel

- `Kernel.Quit()` stops that kernel alone, as the supervisor's
  `QuitKernel(id)` does; the supervisor and its other kernels run on.
  `Kernel.Terminate()` ends the application, as `Supervisor.Terminate()`
  does. Both return at once, so a kernel's own job may call them.
- The supervisor's `Destroy(id)` is renamed `QuitKernel(id)` and its `Quit()`
  `Terminate()`, every caller with them. The kernel's design describes the
  four beside each other; no ADR, as the kernel's two forward to what the
  supervisor already does. Glossary: **Quit** and **Terminate** (done).

### The close request

- `CloseRequestedEvent{Window, Cancel bool, Forced bool}`, carried by
  `WindowChangeCloseRequested`, whose change gains `Forced`.
- platform reads the event back from `Publish`. With no handler, or `Cancel`
  still false after the last, it removes the window's entry from the window
  request (`WindowClosedEvent` follows), and when no open window is left it
  calls `Kernel.Terminate`. A handler that sets `Cancel` takes the close
  over: nothing closes, and its plugin closes or terminates later, deciding
  in a job, since a handler reads no resource.
- `Forced` marks a quit the system carries out whatever the application does.
  On it `Cancel` only delays: host holds the system until the application
  terminates or host's deadline (its `Config` field, zero 5 s) passes.
  `Cancel`'s doc says so. Unforced, `Cancel` cancels.
- A quit the system asks for stays a close request on every open window. On
  macOS, ⌘Q and the Dock's Quit are unforced (`NSTerminateCancel`, then the
  requests); a logout, restart or shutdown, and Windows' session end, are
  forced, held as host holds them now.
- [Platform ADR 0001](adr/0001-a-close-request-nobody-cancels-closes-and-the-last-close-terminates.md)
  records why; the glossary's **Close request** says it (done). Every place
  that says a close request closes nothing, in platform's and host's designs
  and guides and `CloseRequestedEvent`'s doc, changes with it.

### The native handle

- `WindowChangeNativeHandle` reports a window's new native handle in
  `Native`, empty (the system named, `Window` 0) when the system has taken it
  back. platform publishes it as `NativeHandleEvent{Window, Native}`.
  `WindowChange.Native`'s doc widens from Opened alone, and
  `WindowManager.Native` answers the current handle, valid until the next
  `NativeHandleEvent`.
- A window may open with an empty handle and a zero size, its first handle
  coming through the change.
- gfx answers an empty handle by releasing the window's surface after the
  last present, as it already orders a close's release, so a frame in flight
  is presented first; a new handle by making a new surface, also on open. An
  empty handle at open makes no surface and logs nothing.
- platform waits for the jobs of an empty handle's `NativeHandleEvent`, as
  `StopWindowSystemEvent` waits for `ReleaseNativeHandlesEvent`'s, and then
  calls the new `WindowsSocket.ReleaseNativeHandle(window)` from its pump, so
  every window call stays in the pump. With no jobs (no surface, no gfx) it
  calls it at the next pump. Desktop systems and headless never empty a
  handle; theirs is a no-op.
- gfx's discard of a window hidden by present time stays as it is.
- Glossary: **Native handle** (done).

### Orientation

- `OrientationFlags`: `OrientationFlagLandscape` and
  `OrientationFlagPortrait`, each both sides of its axis, both together any.
- The window's entry gains `Orientations OrientationFlags`, set by
  `SetOrientations` beside `SetFullscreen` and `SetHidden`. Zero is as the
  package set them, and the window system is not asked. A window system
  applies it from the pump; desktop systems ignore it; headless keeps it.
- `OrientationEvent{Window, Orientation OrientationFlags, Reversed bool}`,
  carried by `WindowChangeOrientation`: `Orientation` holds exactly one flag,
  `Reversed` is reverse landscape or upside-down portrait. Their docs say
  which side is which: landscape is the device turned a quarter
  counterclockwise from upright portrait, its top edge on the player's left;
  reversed landscape a quarter clockwise, its top on the right; reversed
  portrait upside down.
- In a turn it comes before the resize and the safe area, from one pump; once
  after the window opens, with its first value. `WindowManager.Orientation`
  answers the current one; zero flags is not known, which desktop systems and
  headless always answer, never publishing the event.
- Glossary: **Orientation** and **Orientations** (done).

### Low memory

- `LowMemoryEvent{}`, no level, carried by a window change that names no
  window, as the suspend's. Desktop systems never report it. Which plugins
  free their caches on it is later work. Glossary: **Low memory** (done).

### The filesystems

- `filesystems.NewWriteFS(folder)` replaces `NewDiskWriteFS` and
  `NewLocalStorageWriteFS`, which go. On the desktop it is today's disk
  filesystem: a relative folder resolves against the working directory, an
  absolute one is allowed. In a browser the folder is the `localStorage` key,
  with today's localStorage rules. Android's resolution is host's spec's.
- `filesystems.NewResourceFS(p kernel.Plugin)` is a read mount of `p`'s
  resource files: run from source, `p`'s own `redist/{all,GOOS,GOOS_GOARCH}/res`
  merged as `plugin.Resource` looks; in a shipped game, the merged resource
  folder of every plugin. Where it cannot read (a `-trimpath` build from
  source, a browser until [cog in the browser](https://github.com/dvoyni/cog/issues/1217)
  builds one) it answers an error saying why, never a panic. It is an adapter
  like the others: the plugin is a constructor argument, the game binds it.
- No Android code goes into `libs/plugin`.
- A game's own files move into its plugin's `redist/…/res`: uidemo's pictures
  first, and the guide shows it. Glossaries: **Resource file**, **Carried
  file**, **Resource filesystem**, **Writable filesystem** (done).

## Testing Decisions

- A good test drives the public seam and checks what a game or plugin sees:
  events published, entries removed, a terminated supervisor, a surface
  released after a present. None reaches into a plugin's private state.
- **The kernel:** the supervisor's own tests for `Kernel.Quit` (one kernel
  gone, the others and the supervisor running) and `Kernel.Terminate`, as
  `Destroy` and `Quit` are tested now.
- **platform:** its tests over the headless plugin, fed window changes: a
  close request with no handler closes and, last, terminates; a cancelling
  handler keeps it; `Forced` reaches the handler; the native handle's change,
  its event, and `ReleaseNativeHandle` called once the event's jobs finish;
  orientation's order before the resize; the low-memory event.
- **gfx:** on the recording adapter, as its surface tests run: an empty
  handle mid-frame releases after the present; a new handle makes a surface;
  an empty handle at open makes none.
- **host on the desktop:** platformtest's suite still passes; the quit tests
  of macOS and Windows check ⌘Q unforced and the session's end forced.
- **filesystems:** `NewWriteFS` over a temporary folder and, under Node, the
  localStorage tests renamed; `NewResourceFS` over libs/plugin's test plugin
  and its tree, from source and under the `cogship` tag.

## Out of Scope

- Android's own work: host's Android files, the APK, the device tests (host's spec).
- Plugins freeing caches on `LowMemoryEvent`.
- One-side orientation locks, and sensors.
- `-icon` and `-version` on macOS, Windows and Linux ([#1357](https://github.com/dvoyni/cog/issues/1357), [#1358](https://github.com/dvoyni/cog/issues/1358), [#1359](https://github.com/dvoyni/cog/issues/1359)).

## Further Notes

- Decided in the map's tickets: [Android's asset mount and data path](https://github.com/dvoyni/cog/issues/1351), [Android's surface](https://github.com/dvoyni/cog/issues/1350), [Orientation on Android](https://github.com/dvoyni/cog/issues/1356), [low memory, the activity finishing, and the game's end](https://github.com/dvoyni/cog/issues/1362).
- The rename of the supervisor's two calls is a wide refactor: callers move with it in one change, or expand–contract if the blast radius asks.
