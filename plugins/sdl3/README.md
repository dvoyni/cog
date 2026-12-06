# sdl3

`github.com/dvoyni/cog/plugins/sdl3` is the plugin that implements
[platform](../platform)'s window seam and [input](../input)'s keyboard and
mouse seam over [SDL3](https://libsdl.org), on Windows, Linux (X11 and
Wayland) and macOS, in place of [the gogpu plugin](../gogpu), beside
[wgpunative](../wgpunative). It calls SDL through a binding of its own over
`ebitengine/purego` v0.11.0, with no cgo, and loads the library the nested
[`redist`](../../redist) module's `sdl3` package finds. It imports
[kernel](../../kernel), platform, input, purego, that package and
[`libs/desktop`](../../libs/desktop).

Status: built. SDL3 3.4.22 loads, its version checked; windows open,
change and close through platform, each with its native handle, and their
resizes, scale, focus and monitor and the user's close are reported; each
window's cursor takes its shape, visibility and mode, the mode in force is
read, and the cursor moves; the keys, by their place, and their labels and
the layout's changes, the mouse's motion, crossings, buttons and scrolls,
and the focus are reported to input; text is reported while a text field is
edited, SDL's text input on only meanwhile, with the input method's area by
the field; a minimized window is 0x0 until restored, and URLs open through
platform. Every behaviour test of the gogpu plugin has its counterpart here or
in wgpunative, or a documented limit, in
[`docs/gogpu-tests.md`](docs/gogpu-tests.md). The guide in
[`docs/README.md`](docs/README.md) says how a game lists it and ships it on
each system, the macOS `.app` signed and notarized included. The design is in
[`docs/design.md`](docs/design.md), and the build on the map
[cog on the desktop without gogpu](https://github.com/dvoyni/cog/issues/1175).

## Shape

- **`sdl3.NewPlugin()`**, named **`PluginName`**, `"sdl3"`, listed after
  platform, with input listed too. Its `Init` loads SDL3, failing the spawn with an error naming the
  file when it finds none, when the file is an SDL other than 3 or older than
  3.4.22, or when another file is already loaded: a process holds one SDL.
- **`sdl3.Config`:** `LibraryDir`, the folder SDL3 is loaded from before the
  shipped place and the embedded copy, and `MainWindow`, the window platform
  opens at start.
- **`internal/sdl`**, the binding: the functions the plugin calls, the
  `SDL_Event` union with its window, keyboard, text and mouse views,
  `SDL_DisplayMode`, `SDL_Rect`, and the constants, scancodes, system cursors, property
  names and hints, written by hand against SDL's headers, with `Load`, which
  opens and checks the library.

## Kernel surface

- **Resources it installs:** `Handlers`: `QuitSDL`, to order handlers
  around.
- **Resources it reads from other plugins:** `*platform.WindowManager`, in
  its `Init`, to open `Config.MainWindow`.
- **Tasks it offers:** none, so it has no `Tasks` resource. It registers two
  of its own, pinned to the main thread: one starting SDL's video, which its
  `Start` schedules, and one destroying the windows still open and stopping
  SDL, which `Handlers.QuitSDL` schedules.
- **Events it publishes:** none others see; its `Start` publishes an event
  of its own, which schedules the first task.
- **Events it subscribes to:** its own; and `platform.StopWindowSystemEvent`
  (`QuitSDL`), which schedules the second task once what other plugins
  made over the windows' native handles is released, as gfx's surfaces,
  since `SDL_Quit` closes the display they were made on.
- **Sockets it declares:** none.
- **Sockets it binds:** `platform.WindowsSocket`, with a window system of its
  own over the plugin, never the plugin itself: its `Open` opens and raises
  an SDL window and reports it opened with its sizes, scale and native
  handle, its `Change` sets its title, size, fullscreen and visibility, its
  `Close` destroys it, its `MonitorMetrics` answers the monitor it is on,
  and its `Pump` drains SDL's events, reports each window's resizes, scale
  and focus, a minimized window as 0x0 until it is restored, and the user's
  close of it, which keeps it open, and shows each
  window's cursor as the pointer enters it. Its `SetCursor` applies a
  window's cursor mode and keeps its shape and visibility, SDL's being
  process-wide, every shape a system cursor of SDL's, macOS's included; its
  `EffectiveCursorMode` reads the mode SDL has in force, Normal while the
  window lacks the focus or SDL refused the mode, an estimate on Wayland; and
  its `SetCursorPosition` warps the cursor and drops the motion SDL queues
  for it.
  `input.KeyboardMouseSocket`, with an input source of its own over the
  plugin: its `AppendChanges` reports the keys, the text, character by
  character, the focus, the layout's changes and the mouse's events `Pump`
  polled, in window space at the window's current scale, the mouse's
  buttons and scrolls with the modifiers of the last key, and its `Label`
  reads SDL's layout. Its `SetEdited` turns SDL's text input on in a window
  while a text field is edited there, and off otherwise, so an input method
  never catches gameplay keys, and its `SetEditedArea` sets SDL's text input
  area, where the input method places its candidates.
  `platform.URLSocket`, with a URL opener over `libs/desktop`, the system's
  own command, as the gogpu plugin's.

It names platform as its dependency, and needs input listed, whose socket it
binds. It pins its own two tasks to the main thread; every other SDL call is
in platform's `ProcessEvents` and input's `ProcessInput`, which their plugins
pin.

## Shipping

`go run` and `go test` load the copy of SDL3 the build embeds, written once to
the user's cache folder. A shipped game is built with `-tags nolibraries`,
which leaves the copy out, and carries SDL3 where the plugin looks before it:

- **Windows:** `SDL3.dll` beside the executable.
- **Linux:** `libSDL3.so.0` beside the executable, built in the Steam sniper
  SDK, needing glibc 2.31.
- **macOS:** the whole `SDL3.framework`, from SDL's release `.dmg`, in the
  `.app`'s `Contents/Frameworks`, the game's two architectures joined with
  `lipo`, signed from the inside out and notarized.

[The guide's Shipping a game](docs/README.md#shipping-a-game) gives each
command, with where in the `redist` module each file is.

## Limits

- **A Windows modal loop or a macOS live resize freezes the frame** while a
  window is dragged or resized ([cog#1218](https://github.com/dvoyni/cog/issues/1218)).
- **A bare macOS binary started from a terminal may open behind other
  windows;** a shipped game is an `.app`.
- **Wayland** gives some windows no focus, and tells no minimize.
- **Android, iOS and the browser are their own maps.**

[The guide's Limits](docs/README.md#limits) lists every one.

## Runs on

Windows, Linux and macOS, on amd64 and arm64, at `CGO_ENABLED=0` and `1`. Its
files build for those alone.

See [docs/README.md](docs/README.md) for the guide, and
[docs/design.md](docs/design.md) for the design and why it is this way.
