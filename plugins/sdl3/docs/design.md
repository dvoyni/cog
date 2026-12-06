# sdl3: design

`github.com/dvoyni/cog/plugins/sdl3` is the plugin that implements
[platform](../../platform/docs/design.md)'s window seam and
[input](../../input/docs/design.md)'s keyboard and mouse seam over
[SDL3](https://libsdl.org), on Windows, Linux (X11 and Wayland) and macOS. It
calls SDL through a purego binding of its own, with no cgo. Its partner on the
GPU side is [wgpunative](../../wgpunative/docs/design.md). Together they replace
[the gogpu plugin](../../gogpu/docs/design.md) on the desktop.

Status: built, every section, by the tickets of the map: the binding loads
SDL3, and windows open and close with their native handles, the user's
close reported ([binding and windows](https://github.com/dvoyni/cog/issues/1237)); their
title, size, fullscreen and visibility change, and their resizes, scale,
focus and monitor are reported
([windows change and report](https://github.com/dvoyni/cog/issues/1238));
each window's cursor takes its shape, visibility and mode, the mode in force
is read, and the cursor moves
([the cursor](https://github.com/dvoyni/cog/issues/1239));
the keys, their labels and the layout's changes, and the mouse are reported
([keys and mouse](https://github.com/dvoyni/cog/issues/1240)); text input is
on only while a text field is edited, with the input method's area by the
field ([text input](https://github.com/dvoyni/cog/issues/1241)); the
gogpu plugin's behaviour tests pass ported, a minimized window reported 0x0
and platform's URL socket bound
([ported tests](https://github.com/dvoyni/cog/issues/1250)); and the
READMEs and guides say how a game lists the plugins and ships them, the
macOS `.app` signed and notarized included
([READMEs and guides](https://github.com/dvoyni/cog/issues/1251)). The
design is the map
[cog on the desktop without gogpu](https://github.com/dvoyni/cog/issues/1175).
Each decision links the ticket that holds its detail.

## Problem

The gogpu plugin runs cog's windows, input and GPU through our fork of gogpu:

- The fork is about 126 commits and 13k lines ahead of upstream.
- Its own per-OS window code, about 37k lines, is ours to keep in step.
- Its documented limits stay with it. Wayland has one window, and committed IME
  text works on Windows only.

A game should get its windows, keys and mouse from a maintained library that
covers every desktop, with no fork of ours in the way.

## Solution

SDL3 opens the windows and reports their events, keys, mouse and text. The
plugin binds platform's and input's seams over it, the way the gogpu plugin
does, so a game swaps one plugin for the other and changes nothing else. SDL3
ships beside the game, and inside every build for development.

## User stories

1. As a game developer, I want to list `sdl3` and `wgpunative` in place of
   `gogpu`, so that my game runs on Windows, Linux and macOS with no other
   change.
2. As a game developer, I want `go run` and `go test` to find SDL3 with no setup
   step, so that I can start working at once.
3. As a game developer, I want my shipped game to carry SDL3 beside its
   executable, or inside its `.app`, so that players need nothing installed.
4. As a game developer, I want one `Config.LibraryDir` that works on every
   system, so that I need no `GOOS` switch to point at my libraries.
5. As a game developer on Linux, I want several windows under Wayland, so that
   my tools and editors work there as on X11.
6. As a player on Linux, I want the game to run under X11 or Wayland, whichever
   my session has, so that I need not choose.
7. As a player who types in Chinese, Japanese or Korean, I want my IME to commit
   text into a text field on every system, so that I can name my character.
8. As a player using an IME, I want gameplay keys not to go into the IME while
   I play, so that WASD moves my unit and does not start a composition.
9. As a player using an IME, I want the candidate window beside the field I am
   typing in, so that I can see what I pick.
10. As a player, I want dead keys and Compose to work on Linux, so that I can
    type accented letters.
11. As a player, I want key hints to show the labels of my layout, so that
    "press A" names the key I actually press.
12. As a player, I want the game's hints to change when I switch layout, so
    that they stay right.
13. As a game developer, I want every cursor shape on every system, macOS's
    included, so that my UI looks the same everywhere.
14. As a game developer, I want to lock and hide the cursor and move it, so
    that my camera controls work.
15. As a game developer, I want each window's scale and its changes reported,
    so that my UI stays sharp when a window moves to another monitor.
16. As a game developer, I want sizes and positions in window space on every
    system, so that my layout code needs no per-system conversion.
17. As a game developer, I want gfx to know whether a Linux window is X11 or
    Wayland, so that it builds the right surface.
18. As a game developer on macOS, I want a development run started from a
    terminal to come forward, so that I see my game draw.
19. As a game developer, I want a missing or wrong SDL3 to be an error naming
    the file and the places looked in, so that I know what to fix.
20. As a game developer, I want the plugin's limits written down, so that I
    know what freezes and what is an estimate.
21. As a maintainer, I want the plugin tested in CI on Windows, Linux under X11
    and Wayland, and macOS, so that a change cannot break one system unseen.

## Constraints

- **purego, no cgo** on the desktop: builds at `CGO_ENABLED=0`. cgo would buy
  about 30 ns a call on Linux and nothing on Windows
  ([the map's Notes](https://github.com/dvoyni/cog/issues/1175)).
- **SDL 3.4.22**, the version the binding is written against. At `Load`, SDL's
  version is checked as major 3 and at least that version.
- **Every SDL call on the main thread.** SDL requires it on every system
  ([SDL3 research](https://github.com/dvoyni/cog/issues/1177)), and every SDL
  call is inside a task pinned there.
- **Gamepads stay out of SDL.** The gamepad plugin stays as it is.

## Shape

([the desktop plugins](https://github.com/dvoyni/cog/issues/1221))

- `NewPlugin()`, configured by a `*Config`:
  - `LibraryDir string`: a folder, to which the plugin joins its own file name
    for the system (`SDL3.dll`, `libSDL3.so.0`, `SDL3.framework/SDL3`). Empty
    means the shipped place; see [Loading SDL3](#loading-sdl3).
  - `MainWindow platform.WindowEntry`: the window opened at start through
    platform's `WindowManager`, as in the gogpu plugin. The zero entry opens none.
- It binds `platform.WindowsSocket` and `input.KeyboardMouseSocket`, each
  through a private type of its own with a back reference to the plugin, as
  `AGENT-RULES.md` asks, and `platform.URLSocket` over `libs/desktop`, as the
  gogpu plugin does, so a game swapping one for the other keeps opening URLs
  ([ported tests](https://github.com/dvoyni/cog/issues/1250)).
- The binding is in `internal/sdl`. It moves under `libs/` only if a second
  plugin ever calls SDL.

## The binding

([SDL3 binding](https://github.com/dvoyni/cog/issues/1184))

- **A subset of our own,** about 50 functions:
  - start and pump: init, quit, hints, errors, `SDL_PollEvent`, event watches,
    the current video driver;
  - windows and their properties: create, destroy, ID, flags, title, size,
    fullscreen, show and hide, raise;
  - scale and monitors: display scale, pixel density, the display and its mode
    and content scale;
  - native handles: window properties, `SDL_Metal_CreateView`,
    `SDL_Metal_GetLayer` and `SDL_Metal_DestroyView`;
  - the cursor: system cursors, show and hide, mouse grab, relative mode,
    warp, mouse state;
  - the keyboard: key from scancode, text input start and stop, the text input
    area, the modifier state.

  Beside them it has the `SDL_Event` union with its window, display, keyboard,
  text, motion, button and wheel views, `SDL_DisplayMode`, `SDL_Rect`, and the
  constants:
  event types, window flags, key modifiers, system cursors, property names and
  hints. It is written against SDL 3.4's headers and checked against
  Zyko0/go-sdl3's generated layouts. The headers at release-3.4.22 that it
  includes are kept byte for byte in `internal/sdl/headers`, and its structs
  and constants are tested against a table of what they compile to, which
  clang checks for every target from stand-ins for the system headers SDL's
  headers include, so that any clang on any host gives one answer.
- **Calls go through `purego.SyscallN`** with argument slices reused, so a
  pump allocates nothing per event. No caller's Go address is passed: escape
  analysis keeps such an address on a stack that may move
  ([wgpu-native spike](https://github.com/dvoyni/cog/issues/1180)). Every
  pointer a call passes is into the binding's own memory, converted where the
  call writes its words: a variable of the package, which never moves, such
  as the `SDL_Event` `SDL_PollEvent` fills and the binding copies out, or its
  buffer of C strings, pinned, which SDL copies what it keeps from. SDL is
  called on the main thread alone, so that memory needs no lock. A C `bool`
  is read from its low byte. The code passes `go vet`.
- **`RegisterFunc`** serves the four calls with float arguments or results:
  `SDL_GetWindowDisplayScale`, `SDL_GetWindowPixelDensity`,
  `SDL_GetDisplayContentScale` and `SDL_WarpMouseInWindow`, and the two
  answering a C string, `SDL_GetError`, `SDL_GetCurrentVideoDriver` and
  `SDL_GetWindowTitle`, which purego copies, and `SDL_GetDesktopDisplayMode`,
  answering SDL's own `SDL_DisplayMode`, which the binding copies at once, so
  Go never turns a `uintptr` back into a pointer. They run rarely: at an
  open, a resize, a change of scale or display, or a warp.
- **`Load(path) error`** opens the library and resolves every symbol once. A
  missing symbol, or a version below the binding's, is an error naming it.
  There is no panic, and nothing happens in `init`. The plugin's `Init` finds
  the path and loads it, once for the process, failing the spawn with the
  error. A later `Load` of another path is an error naming both: a process
  holds one SDL.

## Loading SDL3

([shipping SDL3 and wgpu-native](https://github.com/dvoyni/cog/issues/1222),
[shipping research](https://github.com/dvoyni/cog/issues/1219))

`Load` looks in this order:

1. `Config.LibraryDir`, if set;
2. beside the executable, symlinks resolved, or `Contents/Frameworks` when the
   executable is in a `.app`;
3. the copy embedded in the build, written once to
   `os.UserCacheDir()/cog/<library>-<version>-<hash>/` and loaded from there.
   The hash, the first 12 hex digits of the SHA-256 of the embedded files,
   keeps apart copies for two architectures and two builds of one version.

So `go run`, tests and CI need nothing. The `nolibraries` build tag leaves the
embedded copy out of a shipped executable. A missing library is then an error
naming the file and every place looked in. The plugins always load our SDL by
absolute path, never the Steam Runtime's or the system's by name.

The embedded copies live in a nested module; see
[The redist module](#the-redist-module).

## The main thread

([the desktop plugins](https://github.com/dvoyni/cog/issues/1221))

- `Start` runs on `Spawn`'s goroutine, so it schedules SDL's init as a pinned
  job, with SDL's signal handlers off, which would take Go's, and its quit at
  the last window's close off. A `ProcessEvents` run a beat scheduled before
  that job may open a window first, so `Open` starts SDL's video too, unless
  it is started, and so does the input source's `Label`, since SDL reads the
  system's layout as its video starts.
- `SDL_Quit` is scheduled the same way, on `platform.StopWindowSystemEvent`,
  which platform's `Stop` publishes once the jobs of
  `platform.ReleaseNativeHandlesEvent` have finished, gfx's release of the
  surfaces among them: `SDL_Quit` closes the display, and a Vulkan swapchain
  released after it sends its last requests on the connection's freed
  memory, which glibc's checks abort on X11. That job first closes every
  window platform left open, each Metal view before its window.
- Every other SDL call is in platform's `ProcessEvents` and input's
  `ProcessInput`, which their plugins already pin. The plugin pins nothing
  else.

## Windows

([SDL3 research](https://github.com/dvoyni/cog/issues/1177),
[NativeHandle](https://github.com/dvoyni/cog/issues/1195))

- **Every behaviour of `WindowsSocket`** is served on all four systems:
  opening and closing, title, size, fullscreen and visibility, resizes, scale,
  focus, the monitor's metrics, the cursor's shape, its hidden and locked modes
  and the mode in force, and moving it.
- **Coordinates.** Window space is SDL's window coordinates times
  `SDL_GetWindowPixelDensity`, divided by `SDL_GetWindowDisplayScale`. That is
  an identity on macOS and Wayland, and a division by the scale on Windows and
  X11. Sizes asked for go the other way. It applies to sizes, positions and
  relative motion. The mouse's are converted at the window's factor as last
  read: at its open, and again at each resize, pixel size change, move to
  another display and display scale change.
- **Changing a window** goes in the gogpu plugin's order: it is shown first,
  titled, taken out of fullscreen before it is resized and into it after, and
  hidden last. A size asked while it is fullscreen waits until it leaves
  fullscreen. SDL applies a size or fullscreen later on some systems, macOS's
  animated fullscreen among them, and the resize is reported once it does. On
  Wayland a window leaves fullscreen only at the next frame drawn in it, so
  one that draws none stays fullscreen at the screen's size: the plugin's own
  test of leaving fullscreen skips there, and wgpunative's, whose window draws
  every beat, covers it.
- **Resizes** are read at `SDL_EVENT_WINDOW_RESIZED`,
  `SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED` and
  `SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED`, and reported only when the size,
  the framebuffer's or the scale differs from what was last reported, so one
  resize is one `ResizeEvent`. The scale is `SDL_GetWindowDisplayScale`.
- **A minimized window is 0x0,** its size and its framebuffer's, from
  `SDL_EVENT_WINDOW_MINIMIZED` until `SDL_EVENT_WINDOW_RESTORED` or
  `SDL_EVENT_WINDOW_MAXIMIZED`, as the gogpu plugin reports it on Windows,
  so gfx configures and acquires nothing of it: SDL keeps telling its last
  size, and a zero-extent surface configured every beat failed and kept a
  core busy
  ([gfx: a minimized window on Windows still counts as drawable](https://github.com/dvoyni/cog/issues/1139),
  [ported tests](https://github.com/dvoyni/cog/issues/1250)).
- **The monitor** is the display holding the window's centre, on Wayland the
  output it entered last. Its size is its desktop mode's times its pixel
  density, and its scale its content scale times that density. It is read as
  the window opens and again at `SDL_EVENT_WINDOW_DISPLAY_CHANGED`, at the
  window's display scale change, and at a display's change of mode or content
  scale, and kept for `MonitorMetrics`.
- **Focus** is `SDL_EVENT_WINDOW_FOCUS_GAINED` and `SDL_EVENT_WINDOW_FOCUS_LOST`.
- **The cursor is per window.** SDL's cursor shape and visibility are
  process-wide, so the plugin keeps each window's request and sets the shape
  and visibility of the window the pointer enters
  ([the cursor](https://github.com/dvoyni/cog/issues/1239)). Every shape is
  one of SDL's system cursors on every system, the default shape SDL's
  default cursor; on macOS that gives the diagonal resizes and wait that the
  gogpu plugin drew as the arrow.
- **The cursor modes:** Confined grabs the mouse
  (`SDL_SetWindowMouseGrab`), and Locked puts it in relative mode
  (`SDL_SetWindowRelativeMouseMode`), which hides the cursor. SDL applies
  each while the window has the focus, and again as it returns.
- **The cursor mode in force** is normal while the window lacks the input
  focus or SDL refused the mode, and otherwise the mode requested, read from
  SDL's window flags and its mouse grab. On Wayland it is an estimate, since
  SDL hides whether the compositor's lock holds. SDL tells a refusal of
  relative mode only as it is asked, so a lock asked while the window lacks
  the focus, which SDL refuses as the focus returns, reads Locked.
- **Warping** clears SDL's error, warps, reads the error, and drops the motion
  SDL queues for the warp.
- **The native handle** is `platform.NativeHandle{System, Display, Window}`:

  | System | `Display` | `Window` |
  |---|---|---|
  | `WindowSystemWindows` | HINSTANCE | HWND |
  | `WindowSystemX11` | `Display*` | the window's XID |
  | `WindowSystemWayland` | `wl_display*` | `wl_surface*` |
  | `WindowSystemMacOS` | 0 | the `CAMetalLayer` of the window's Metal view |

  `System` comes from `SDL_GetCurrentVideoDriver()`, since SDL picks X11 or
  Wayland at run time. On WSLg it picks X11, because WSLg's compositor lacks
  `fifo-v1`.
- **macOS's Metal view** is the plugin's. It is created at `Open`, its layer
  reported as the native handle, and destroyed at `Close`, before
  `SDL_DestroyWindow`.
- **Closing.** gfx releases a window's surface on `WindowClosedEvent`, after
  `Close` has destroyed the window. That order is safe on every system, provided
  nothing presents in between, so gfx never presents a window platform has
  closed ([NativeHandle](https://github.com/dvoyni/cog/issues/1195)).
- **Each window is raised as it opens** (`SDL_RaiseWindow`), unless it opens
  hidden. A bare binary
  started from a macOS terminal may still open behind other windows, under
  macOS's cooperative activation, and draws once uncovered
  ([pacing](https://github.com/dvoyni/cog/issues/1199)).

## The pump

([modal loops](https://github.com/dvoyni/cog/issues/1194))

- `Pump` drains SDL with `SDL_PollEvent` from platform's pinned
  `ProcessEvents`. It never waits, as `TickMainThread` requires.
- **A Windows modal loop, or a macOS live resize or move, freezes the frame**
  while a window is dragged or resized, as with the gogpu plugin. Nothing draws
  from SDL's event watch, and the kernel's beats stop inside `SDL_PollEvent`
  until the drag ends. SDL resets the keyboard as such a loop starts, so held
  keys are released. Drawing through it is
  [its own task](https://github.com/dvoyni/cog/issues/1218).

## Input

([SDL3 research](https://github.com/dvoyni/cog/issues/1177),
[text fields](https://github.com/dvoyni/cog/issues/1191))

- **Keys and modifiers** come from SDL's scancodes, mapped to input's `Key`
  by position. A repeat is input's, from the keys it holds. Each gain and
  loss of a window's focus is reported to input too, in order with the keys,
  so a loss releases the keys held.
- **Labels** are `SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false)`, or
  0 for a control character or a keycode with `SDLK_SCANCODE_MASK`. A layout
  change is reported as input's layout change. macOS reports it only at the
  next key press. SDL's first keymap is reported as a change too: on Wayland
  the keyboard delivers it once a window opens, after input may have read the
  labels, so a game sees one layout change at start, as with the gogpu
  plugin on Linux, and labels the system's layout from then.
- **The mouse:** motion, enter and leave, buttons, and scroll.
  - The position on entering is read with `SDL_GetMouseState` at
    `SDL_EVENT_WINDOW_MOUSE_ENTER`.
  - Scrolls are in lines, a touchpad's as fractions of a line, since SDL does
    not say which device scrolled. They are as the system reports them,
    natural scrolling applied: SDL's flipped direction is not undone, and its
    Y, positive away from the user, is negated into input's, positive down.
  - SDL's mouse events carry no modifiers, so the plugin keeps those of the
    last key event it passed on.
- **Touch and pen.** SDL's mouse events made up from touch or a pen are
  reported as the mouse. The pointer's kind is decided on the
  [Android map](https://github.com/dvoyni/cog/issues/1215).
- **Text input is on only while a text field is edited,** on every system
  ([text input](https://github.com/dvoyni/cog/issues/1241)).
  - The socket's `SetEdited` calls `SDL_StartTextInput` or
    `SDL_StopTextInput` for the window. SDL keeps a window's text input to
    its keyboard focus, and sends text only while it is on. An IME then never
    catches gameplay keys.
  - `SetEditedArea` calls `SDL_SetTextInputArea`, so the IME's candidate
    window sits by the field. The area is converted from window space as
    positions are: the least rect of whole SDL window coordinates covering
    it, the cursor's offset rounded. It is set anew when the window's factor
    changes, and cleared as editing stops.
  - Each `SDL_EVENT_TEXT_INPUT` is split into characters, decoded where SDL
    holds the text, which it frees at the next poll. The IME draws its own
    composition and candidates, SDL's default, so no
    `SDL_EVENT_TEXT_EDITING` is read. Dead keys, Compose and IME commits work
    on every system.
- **The on-screen keyboard is the
  [Android map](https://github.com/dvoyni/cog/issues/1215)'s question.** On a
  phone, `SDL_StartTextInput` also raises the on-screen keyboard, and ui
  announces editing twice: through platform's `OnScreenKeyboard.Show` and
  through input's `SetEdited`. That map decides which of the two opens the
  keyboard. On the desktop SDL shows none, and text input follows
  `SetEdited` alone.

## Changes beside the plugin

- **platform** ([NativeHandle](https://github.com/dvoyni/cog/issues/1195)):
  - `NativeHandle` gains `System WindowSystem`. `WindowSystem` is a plain enum
    with `WindowSystemWindows`, `WindowSystemX11`, `WindowSystemWayland` and
    `WindowSystemMacOS`, and its zero value means none. The Android, iOS and
    browser maps add theirs. The field comments say what each system puts in
    `Display` and `Window`.
- **input** ([text fields](https://github.com/dvoyni/cog/issues/1191)):
  - `KeyboardMouseSocket` gains `SetEdited(window platform.Window, edited bool)`,
    and a sibling call for the edited field's area in window space with the
    cursor's offset. `ProcessInput` calls them on the main thread whenever a
    window enters or leaves `EditedTextFields`, or its area changes.
  - `EditedTextFields`' writer gains `SetArea(window, area platform.Rect, cursor int)`.
  - The glossary entry **Text** gains "while a text field is edited".
  - The gogpu plugin's input source gets no-op implementations of the new calls.
- **ui:** `editedTextFieldTeller` sets the edited field's area.
- **The redist module and storefrontsteam:** see below.

## The redist module

([shipping SDL3 and wgpu-native](https://github.com/dvoyni/cog/issues/1222))

- **The nested module `github.com/dvoyni/cog/redist`** holds SDL3, wgpu-native
  and Steam's library. They are gzipped in plain git, not LFS: a game gets cog
  through the module proxy, which would hand out LFS files as pointers.
  - It has a package per library, with build-tagged `//go:embed` files per OS
    and architecture, so a build carries only its own platform's files.
  - cog's `go.mod` requires it at a tagged version (`redist/vX.Y.Z`). go.sum
    then pins every file.
  - **The first release:** until `redist/v0.1.0` is tagged and pushed, cog's
    `go.mod` carries `replace github.com/dvoyni/cog/redist => ./redist` beside
    `require github.com/dvoyni/cog/redist v0.1.0`, so the tree builds before
    anything is published. The release step that pushes that first tag
    removes the replace in the same change. After it, a change to the module
    is released by a new tag and the require moved to it.
  - It is the one exception to `AGENTS.md`'s "the repository is one Go
    module", and `AGENTS.md`'s Layout says so.
  - Only games using these plugins download it, about 70 MB per cog version.
- **SDL3's files:**
  - Windows x64 and arm64: `SDL3.dll` from SDL's release zips.
  - macOS: the universal `SDL3.framework` from the `.dmg`'s `SDL3.xcframework`.
  - Linux x64 and arm64: `libSDL3.so.0` built by a workflow in cog's own
    repository, at SDL's release tag, in the Steam sniper SDK container
    (glibc 2.31: Ubuntu 20.04 and later, and Steam's runtime). The result is
    committed to the module. SDL publishes no Linux binary, and distributions
    carry SDL3 too rarely.
- **storefrontsteam** moves to the same scheme: its `redist/` becomes a
  package of the nested module, and its config gains `LibraryDir`, with the
  same order of places looked in.

## Shipping

([shipping research](https://github.com/dvoyni/cog/issues/1219))

- **Windows and Linux:** the libraries go beside the executable.
- **macOS:** the libraries go in the `.app`'s `Contents/Frameworks`, since a
  shipped Mac build cannot use the embedded copy: the hardened runtime refuses
  libraries written at run time without the game's signature. The plugins'
  READMEs summarise it, and [the guide's Shipping a game](README.md#shipping-a-game)
  gives each command:
  - the layout;
  - joining the game's own Go binaries into a universal binary with `lipo`;
  - signing from the inside out with Developer ID, `--timestamp` and the
    hardened runtime;
  - notarizing with `notarytool` and stapling.

  A bundling tool is a later effort.
- **Windows signing:** a game that signs its executable signs the DLLs too,
  for Smart App Control.

## Documented limits

- **A Windows modal loop or a macOS live resize freezes the frame** while a
  window is dragged or resized
  ([its own task](https://github.com/dvoyni/cog/issues/1218)).
- **On Wayland, the cursor mode in force is an estimate,** and a lock SDL
  refuses only as the window's focus returns reads Locked on every system.
- **Wayland tells a window no minimize,** so a minimized window keeps its
  size there.
- **macOS reports a layout change at the next key press.**
- **Scrolls are in lines.**
- **Touch and pen drive the mouse,** with no pointer kind.
- **A bare macOS binary started from a terminal may open behind other
  windows,** and draws once uncovered. A shipped game runs as an `.app`.

## Testing

([testing](https://github.com/dvoyni/cog/issues/1223),
[CI research](https://github.com/dvoyni/cog/issues/1220))

- **The plugin, through platform's and input's public API,** in a kernel with
  gfx, platform, input, `sdl3` and `wgpunative`, on a real display. Tests assert
  only through `WindowManager`, input's `State` and their events, and skip where
  there is no display. The window tests are platform's shared suite,
  [`platformtest`](../../platform/platformtest), which every window plugin
  runs ([the suite](https://github.com/dvoyni/cog/issues/1267)), its input
  tests and allocation gates among them: sdl3's test runs it through a
  `Driver` that pushes what only the system sends onto SDL's own queue and
  reads what the system shows as SDL tells it. The tests of sdl3 itself, its
  library folder, video driver, Metal view, SDL's scancodes and buttons, its
  touch and pen mouse and its keymap change, are its own. The bar for "done" is the gogpu plugin's behaviour tests,
  ported: [the gogpu plugin's tests, ported](gogpu-tests.md) lists each by
  name with its counterpart, or the documented limit in its place and why,
  and which tests need which environment. A good test drives the plugin as a
  game does and checks what platform and input publish, never the plugin's
  own state.
- **The binding's own unit tests:** struct sizes and offsets against SDL's
  headers, and `Load`'s version check.
- **What needs a person at the keyboard:** an IME's composition and
  candidates, dead keys and Compose are the system's, which no test drives
  unattended. The suite's tests check what SDL tells: each window's text
  input on only while a field is edited there, the area it holds for the
  IME, and its text events, pushed onto its queue, reaching input character
  by character.
  That typing through them commits text, and that the candidates show by the
  field, is checked by hand.
- **CI** (`.github/workflows/test.yml`):
  - **Windows:** the runner has an interactive session, so windows open there.
  - **Ubuntu:** the whole suite under `xvfb-run` with `-race`. This plugin's
    package, and wgpunative's, also run under weston's headless backend,
    installed with `weston`, with `XDG_RUNTIME_DIR` and
    `SDL_VIDEO_DRIVER=wayland`, outside `xvfb-run`.
  - **macOS:** `macos-latest`.

  Builds are checked at `CGO_ENABLED=0` and `1`.
- The gogpu plugin's own tests keep running, untouched.

## Out of scope

- **Android, iOS and the browser:** their own maps,
  [Android](https://github.com/dvoyni/cog/issues/1215),
  [iOS](https://github.com/dvoyni/cog/issues/1216) and
  [the browser](https://github.com/dvoyni/cog/issues/1217).
- **Drawing through a modal loop or a live resize:**
  [its own task](https://github.com/dvoyni/cog/issues/1218).
- **Gamepads through SDL.**
- **Kinds of on-screen keyboard** (number, email, password).
- **Retiring the gogpu plugin:** the owner decides after all four maps.
- **A bundling tool** for `.app`s and signing.
- **cgo on the desktop.**
