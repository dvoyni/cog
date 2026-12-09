# host: design

`github.com/dvoyni/cog/plugins/host` is the plugin that implements
[platform](../../platform/docs/design.md)'s window, URL and operating
system seams and
[input](../../input/docs/design.md)'s keyboard and mouse seam on Windows, Linux
(X11 and Wayland), macOS and Android. It is written in Go against each system's own API
and ships nothing beside the game but, on Android, its Java class. Its
partner on the GPU side is
[wgpunative](../../wgpunative/docs/design.md). It replaced sdl3, the plugin
over SDL3, removed once this plugin passed the shared suite
([removing sdl3](https://github.com/dvoyni/cog/issues/1279)).

Status: built on Windows, macOS, X11 and Wayland, passing the shared suite,
`platformtest`, in CI on every system, and sdl3 removed. Every ticket of the
map [cog on the desktop without SDL](https://github.com/dvoyni/cog/issues/1258)
is closed. Built on Android over NativeActivity and a Java subclass of its
own, on arm64 from API 29, drawing through Vulkan, by the map
[cog on Android](https://github.com/dvoyni/cog/issues/1348): its suite and
its real-event checks run on a phone by hand. Left out on purpose or still
open:
- **The composition drawn in the field:** the improvement plans,
  [cog#872](https://github.com/dvoyni/cog/issues/872).
- **The candidates' place under GNOME on Wayland, checked by hand:**
  [cog#1327](https://github.com/dvoyni/cog/issues/1327).
- **A rare macOS layout-switch flake on CI:**
  [cog#1326](https://github.com/dvoyni/cog/issues/1326).
- **A Wayland window hidden and shown between two frames:**
  [cog#1324](https://github.com/dvoyni/cog/issues/1324).

Each decision below links the ticket that holds its detail, and each system's
calls are in its research findings, listed under [Research](#research).

## Problem

sdl3, the plugin this one replaced, ran cog's windows, keys and mouse on the
desktop through SDL3:

- **SDL shipped beside every game:** `SDL3.dll`, `libSDL3.so.0` or
  `SDL3.framework`, embedded for development. On Linux cog built it itself
  in the Steam Runtime's SDK.
- **cog took about 55 of SDL's functions,** a narrow window and input
  surface, behind a library tens of thousands of lines wide.
- **SDL did things cog could not change:**
  - It allocated and copied per event behind cog's back.
  - Its quit event was never read, so ⌘Q did nothing in a cog game and a
    logout waited on it.
  - It reported a macOS layout change only at the next key press.
  - It estimated the Wayland cursor mode.

## Solution

One plugin, `host`, binds platform's and input's seams directly
over each system's API:

| System | API | Reached through |
|---|---|---|
| Windows | Win32 | `syscall.SyscallN` |
| macOS | AppKit | the Objective-C runtime, through purego |
| Linux, X11 | the X11 wire protocol | Go, over its socket, with one Xlib `Display*` for the surface |
| Linux, Wayland | `libwayland-client` | purego, with the protocols in Go |
| Android | NativeActivity, and a Java subclass for what it does not tell | cgo, with the JNI calls in C |

A game lists it in place of sdl3 and changes nothing else. Nothing is
shipped but, on Android, the Java class's dex: every library it loads is
the system's own.

## User stories

1. As a game developer, I want to list `host` in place of `sdl3`, so that my game runs on Windows, Linux and macOS with no other change.
2. As a game developer, I want my shipped game to carry no window library, so that only wgpu-native ships beside it.
3. As a game developer, I want `go run` and `go test` to work with no library to find, so that I can start at once.
4. As a player on Linux, I want the game to run under X11 or Wayland, whichever suits my session, so that I need not choose.
5. As a player on GNOME under Wayland, I want my game window to have a title bar, borders and a close button in the desktop's own style, so that I can move, resize and close it with the mouse.
6. As a game developer, I want to force X11 or Wayland through `Config`, so that I can test either and work around a broken compositor.
7. As a player on Linux with an IME, I want IBus or Fcitx 5 to commit text into a text field on X11 and Wayland, so that I can type Chinese, Japanese or Korean.
8. As a player with an IME, I want the letters I am composing drawn by the IME, so that I see what I type before I pick a candidate.
9. As a player with an IME, I want gameplay keys never to reach the IME while I play, so that WASD moves my unit.
10. As a player on macOS with a Japanese IME, I want the candidates beside the field, so that I can see what I pick.
11. As a player on macOS, I want press-and-hold to offer accented letters in a text field, so that I can type them as in any app.
12. As a player on Linux, I want dead keys and Compose to work without an IME, so that I can type accented letters.
13. As a player, I want key hints to show my layout's labels, and to change as soon as I switch layout on every system, macOS included, so that they stay right.
14. As a player, I want a held key to repeat on every system, Wayland included, so that a held Backspace deletes and held arrows move the focus.
15. As a player on macOS, I want ⌘Q to quit the game, so that it behaves as every Mac app.
16. As a player, I want logging out or shutting down never to be blocked by the game, while it still gets a moment to save, so that my session ends cleanly.
17. As a game developer, I want a quit the system asks for to arrive as a close request on each window, so that the code I wrote for the close box handles it.
18. As a game developer, I want every cursor shape on every system, so that my UI looks the same everywhere.
19. As a game developer, I want Confined and Locked cursor modes, and the mode in force read exactly, so that my camera controls work.
20. As a game developer, I want each window's size, framebuffer, scale and monitor reported in window space, so that my layout needs no per-system code.
21. As a game developer, I want several windows on every system, Wayland included, so that my tools and editors work.
22. As a game developer, I want gfx to get each window's native handle and window system, so that wgpunative builds the right surface.
23. As a game developer, I want a hidden window never to be drawn into, and a shown one always drawable, so that hiding and showing never breaks the window.
24. As a game developer, I want the pump and the input path to allocate nothing, so that a game holds its frame time.
25. As a game developer on macOS, I want a development run started from a terminal to come forward, so that I see my game draw.
26. As a game developer, I want every limit of the plugin written down, so that I know what freezes, what allocates and where the IME's candidates are misplaced.
27. As a maintainer, I want one shared suite that every window plugin runs, so that host meets exactly sdl3's bar.
28. As a maintainer, I want CI to run the plugin on Windows, macOS, X11 with a window manager, weston, and GNOME, on amd64 and arm64, so that no system breaks unseen.
29. As a maintainer, I want sdl3 and SDL's Linux build removed once the plugin passes the suite, so that nothing of SDL remains to keep in step.

On Android ([cog on Android](https://github.com/dvoyni/cog/issues/1348)):

30. As a player, I want the game drawn full screen through Vulkan, so that it looks as it does on the desktop.
31. As a player, I want the game to survive going home, locking and coming back, so that I never lose a session to the launcher.
32. As a game developer, I want suspend and resume in order with the window's size and its native handle, so that I pause and save at the right moment.
33. As a player, I want my first finger to drive the pointer, so that taps and drags work on buttons made for a mouse.
34. As a player, I want back to reach the game as a key, so that it closes a menu instead of leaving the app.
35. As a player, I want the volume keys to stay the phone's, so that I can turn the sound down.
36. As a player, I want to type into a field with the on-screen keyboard, so that I can name my save.
37. As a player with a hardware keyboard, I want its keys and typed text, dead keys included, in my layout, so that a keyboard works as on the desktop.
38. As a game developer, I want key labels from the keyboard's layout, so that shortcut hints show the right letters.
39. As a game developer, I want to open a URL in the browser, so that I can link to my store page.
40. As a game developer, I want the safe area to keep my interface clear of the cutout and the bars, so that nothing is hidden.
41. As a game developer, I want the keyboard's covered area, so that the edited field stays visible.
42. As a game developer, I want the phone's turns reported as orientation events, resizes and safe areas, so that my layout follows.
43. As a game developer, I want to lock the orientation at run time, so that a match stays landscape.
44. As a game developer, I want my logs in logcat, so that I can read them with `adb logcat`.
45. As a game developer, I want launch arguments through the intent, so that my debug flags work from `am start`.
46. As a game developer, I want a swipe-away to reach me as a forced close request, so that I save before the app ends.
47. As a game developer, I want low memory reported, so that I can free caches.
48. As a game developer, I want the app to end when my game ends, so that the next launch starts it afresh.
49. As a player, I want an activity the system recreates to carry on where it was, so that a settings change never restarts my game.
50. As a cog maintainer, I want platformtest's suite and its allocation gates to run on the device, so that host on Android meets the desktop's bar.
51. As a cog maintainer, I want real taps, keys, text, turns and lifecycle changes checked over adb, so that the C and Java paths are tested too.
52. As a cog maintainer, I want CI to build and vet Android and check host's Java class, so that a desktop change cannot break Android unnoticed.
53. As a game developer, I want to know which system my game runs on, its version and the phone's model and maker, so that I can show a Quit button on the desktop alone and report them to analytics.
54. As a player, I want the device kept awake while the game runs, so that the display does not sleep, the screensaver does not start and a phone does not suspend the game while I read or watch an AI's turn.

## Constraints

From the map's Notes, as the owner set them on 2026-12-06:

- **Everything in Go** where a system's API is reached without a C library.
- **Nothing of ours is shipped for windows and input.** The system's own
  libraries are used through purego wherever they give the proper behaviour,
  with a fallback where some systems lack one. Android alone takes a file of
  ours, the Java class's dex, which its redist tree carries
  ([Android: the Java class](#android-the-java-class)).
- **No cgo on the desktop:** every build works at `CGO_ENABLED=0` for
  windows, linux and darwin on amd64 and arm64.
- **Android on arm64, with cgo:** its files are `_android`, and cgo is on
  for Android builds alone. Go builds `_linux` files for Android too, so the
  X11 and Wayland files, the Linux input method's and the Linux system's
  take `!android`, and only the evdev key table's builds for both.
- **No allocations per event:**
  - The pump in steady state, and the input path, allocate nothing. Buffers
    and argument arrays are reused.
  - The exceptions are written down under
    [Documented limits](#documented-limits). Each is temporary or happens off
    the input path.
- **The seams stay as they are.** Every behaviour of sdl3's is kept, or
  written down as a limit with its reason.
- **Every window and input call is on the main thread,** in platform's
  `ProcessEvents` and input's `ProcessInput`, and in the plugin's own start
  and stop tasks.

## Shape

([shape](https://github.com/dvoyni/cog/issues/1264))

- **One plugin,** `NewPlugin()`, named `PluginName`, `"host"`,
  listed after platform, with input listed too. Its files are split by OS.
  On Linux it picks X11 or Wayland at start
  ([the start order](#linux-wayland-or-x11-at-start)).
- **It binds** `platform.WindowsSocket`, `platform.URLSocket`,
  `platform.OperatingSystemSocket` and
  `input.KeyboardMouseSocket`, each through a private type of its own with a
  back reference to the plugin, as `AGENT-RULES.md` asks. `URLSocket` is
  served by the system's own command on every desktop system, and on Android
  by the Java class's `openURL`
  ([Android: the Java class](#android-the-java-class)).
  `OperatingSystemSocket` answers the system the plugin is built for
  ([The operating system](#the-operating-system)). Neither shares anything
  with the plugin, so neither holds a reference to it.
- **Its bindings** are subpackages of its own `internal/`:

  | Package | Holds |
  |---|---|
  | `win32` | the Win32 calls |
  | `appkit` | the Objective-C runtime, the reused `NSInvocation`s and AppKit |
  | `x11` | the Go wire client, and the Xlib `Display*` for the surface |
  | `wayland` | the libwayland binding, the protocol tables in Go, and libdecor |
  | `xkb` | the keymap readers of X11 and Wayland, and Compose |
  | `dbus` | the D-Bus client, its IBus layer and the session's screensaver inhibited |

  Each stays internal while this plugin alone uses it. The D-Bus client
  moves under `libs/` the day a second plugin needs it.
- **`Config`:**

  ```go
  // LinuxWindowSystem is the window system the plugin runs over on Linux.
  type LinuxWindowSystem uint8

  const (
      LinuxWindowSystemAuto    LinuxWindowSystem = iota // zero: the start order
      LinuxWindowSystemX11
      LinuxWindowSystemWayland
  )

  type Config struct {
      MainWindow            platform.WindowEntry // the window opened at start; the zero entry opens none
      LinuxWindowSystem     LinuxWindowSystem    // ignored on Windows and macOS
      PlainLinuxDecorations bool                 // libdecor's Cairo plugin, GTK kept out
      InputMethodTimeout    time.Duration        // zero: 200 ms, the wait for an IME's answer
      SessionEndTimeout     time.Duration        // zero: 5 s, the hold on a session end or Android's forced finish
  }
  ```

  - `LinuxWindowSystem` is the plugin's own type, not `platform.WindowSystem`.
    That type names a native handle's kind, which gfx reads, while this
    choice means something only in this plugin, on Linux.
  - A forced window system that is not available fails the spawn, naming it.
  - No environment variable overrides any of it. Overriding config from the
    command line is
    [its own feature](https://github.com/dvoyni/cog/issues/1276).

## The main thread and the pump

([shape](https://github.com/dvoyni/cog/issues/1264),
[modal loops](https://github.com/dvoyni/cog/issues/1268))

- **The thread is the system's to require.** AppKit wants the main thread,
  and a Win32 window the thread that made it; host meets that by making its
  desktop calls on the pinned tasks below, and needs no lock on its
  bindings' memory. Android requires no thread of the kernel: its callbacks
  come on Java's main thread, host reads the input queue on a thread of its
  own, and both hand the pump records through a queue
  ([Android: the window](#android-the-window),
  [touch, back and keys](#android-touch-back-and-keys)).
- **What is pinned.** The plugin pins its own start and stop tasks, which make
  and close the window class on Windows, the application on macOS and the
  connection on Linux. The stop is scheduled on platform's
  `StopWindowSystemEvent`, through `Handlers.StopSystem`, so it follows the
  release of gfx's surfaces on `ReleaseNativeHandlesEvent`: a surface
  released after the display closed writes to a freed connection. Every
  other call is in platform's `ProcessEvents` and
  input's `ProcessInput`, which their plugins already pin.
- **Callbacks only buffer.** What the system calls back with, the `WndProc`,
  AppKit's delegates and libwayland's dispatchers, writes into the plugin's
  own buffers, and `Pump` drains them. This keeps the pump allocation-free,
  and lets [drawing through a modal loop](https://github.com/dvoyni/cog/issues/1218)
  be added later without changing how the plugin decodes. libdecor's
  configure callback is the one that also acts: it acknowledges the
  configure it buffered, which libdecor frees as it returns
  ([Wayland](#linux-wayland)).
- **The pump never waits while idle.** It reads what is pending and returns.
  The exceptions are an open or a show on Wayland, which waits for the
  first configure ([hidden windows](#hidden-and-shown-windows)), and an open
  on X11, which waits one round trip ([X11](#linux-x11)).
- **A Windows modal loop or a macOS live resize freezes the frame.** On
  Windows that is a move, a size, or the window menu's loop. The kernel's
  beats stop until the drag ends, and keys held as the loop begins are
  released, as SDL does.
  - A title-bar drag does not block the pump on macOS 26
    ([measured](https://github.com/dvoyni/cog/issues/1269)).
  - Linux has no such loop.

## Windows

The behaviours are the same on every system. Each system's section below
gives how.

- **Every behaviour of `WindowsSocket`:**
  - opening and closing, title, size, fullscreen and visibility;
  - resizes, scale, focus and the monitor's metrics;
  - the cursor's shape, its hidden, Confined and Locked modes, the mode in
    force, and moving it.
- **Coordinates are in window space,** platform's logical points. Each
  system's pixels are converted at the window's scale as last reported.
- **Changing a window** goes in this order on every system:
  1. shown first;
  2. titled;
  3. taken out of fullscreen before a resize, and put into it after;
  4. hidden last.

  A size asked while a window is fullscreen is kept, and applied once it
  leaves fullscreen. The plugin applies it itself, since macOS applies such
  a size at once and loses it on exit
  ([measured](https://github.com/dvoyni/cog/issues/1269)). A fullscreen
  toggle asked during macOS's animation is kept until the animation ends.
- **Resizes** are reported only when the size, the framebuffer's or the scale
  differs from what was last reported.
- **A minimized window is 0x0,** its size and its framebuffer's, until it is
  restored, on every system that reports a minimize. Wayland reports none.
- **The cursor is per window:** each window keeps its request, and the shape
  and visibility of the window under the pointer apply.
- **The mode in force** is Normal while the window lacks the focus or the
  system refused the mode, and the mode asked otherwise.
- **The native handle** is platform's `NativeHandle`, on each system:

  | System | `Display` | `Window` |
  |---|---|---|
  | `WindowSystemWindows` | HINSTANCE | HWND |
  | `WindowSystemX11` | the one Xlib `Display*` | the window's XID |
  | `WindowSystemWayland` | `wl_display*` | `wl_surface*` |
  | `WindowSystemMacOS` | 0 | the `CAMetalLayer` the plugin owns |

- **Each window is raised as it opens,** unless it opens hidden.

### Hidden and shown windows

([hidden windows](https://github.com/dvoyni/cog/issues/1277))

- **gfx never presents into a hidden window:** a framebuffer whose window is
  hidden by present time is discarded, not presented. See
  [Changes beside the plugin](#changes-beside-the-plugin).
- **On Wayland, hiding** attaches a null buffer and commits, then destroys the
  `xdg_toplevel` and `xdg_surface`.
- **On Wayland, an open or a show:**
  1. makes the role and commits with no buffer;
  2. waits inside the apply, dispatching, until the first `configure` arrives;
  3. acknowledges it.

  That is one round trip, about 1 ms. No buffer is committed before the first
  configure, and a shown window is always drawable.

### A quit the system asks for

([quit](https://github.com/dvoyni/cog/issues/1271))

- **A quit the system asks for is a close request on every open window:**
  platform's `CloseRequestedEvent`, each one, which closes its window unless
  a handler cancels it, the last close terminating the application
  ([platform's ADR 0001](../../platform/docs/adr/0001-a-close-request-nobody-cancels-closes-and-the-last-close-terminates.md)).
- **A user's quit can be refused.** On ⌘Q or the Dock's Quit, the plugin
  answers `applicationShouldTerminate:` with `NSTerminateCancel` and
  reports the close requests unforced. The game quits as its windows close,
  or refuses by cancelling the requests.
- **A session end cannot be refused.** That is a logout, restart or shutdown:
  on macOS told apart by the quit Apple event's `kAEQuitReason`, on Windows
  `WM_QUERYENDSESSION`. The plugin reports the close requests `Forced`, and
  holds the system until every window has closed, as they do when the game
  terminates, or `SessionEndTimeout` passes, so a cancel only delays it, then
  lets the session proceed:
  - **macOS:** `applicationShouldTerminate:` suspends the quit Apple event
    with `suspendCurrentAppleEvent` and answers `NSTerminateCancel`, and the
    system waits on the event's reply. Once every window has closed or the
    timeout has passed, the pump resumes the event, which replies, and calls
    `terminate:`, which the delegate answers `NSTerminateNow`, ending the
    process. `NSTerminateLater` cannot hold it: it runs AppKit's own modal
    loop inside `terminate:`, inside the pump, until
    `replyToApplicationShouldTerminate:`, so the pump freezes and the game
    can close no window (measured, a logout sent from another process).
  - **Windows:** `WM_QUERYENDSESSION` is answered FALSE, with a reason through
    `ShutdownBlockReasonCreate` on every window open, until the windows are
    gone, each window's reason going with it. Where the timeout passes first,
    the pump calls `ShutdownBlockReasonDestroy` on the windows still open.
    Windows asks each top-level window in turn: the close requests are
    published once for each session end held.
- **X11 and Wayland send no quit:** a session end there closes each window,
  and those closes are already close requests.
- **Signals are left to Go and the game.**

## Input

- **Keys** are reported by their place, mapped to input's `Key` from each
  system's scancode or keycode. Focus gains and losses are reported in order
  with the keys.
- **Repeats** ([repeats](https://github.com/dvoyni/cog/issues/1273)) are the
  system's, reported as presses, and input marks them `Repeat`:

  | System | Where a repeat comes from |
  |---|---|
  | Windows | `WM_KEYDOWN` with the previous-state bit |
  | macOS | `isARepeat` |
  | X11 | XKB's detectable autorepeat, set on the Go wire connection. Where a server lacks it, a release and a press of the same key with the same timestamp fold into one press |
  | Wayland | counted at each pump from `repeat_info` (see below) |

  On Wayland:
  - The pump counts how many repeats fell due since the last one, by
    `repeat_info`'s delay and rate, and reports each as a press.
  - A repeat stops on the release, on the focus leaving, or on another key's
    press, after which the newest key repeats.
  - A rate of 0 means none, and only keys the keymap marks as repeating
    repeat.
  - A `wl_keyboard` at v10 that sends `repeated` takes the counting's place.
- **Labels** are each layout's unshifted character for the key.
  - **The layout change** is reported as it happens on every system: Windows'
    `WM_INPUTLANGCHANGE`, macOS's
    `com.apple.Carbon.TISNotifySelectedKeyboardInputSourceChanged` while
    polling ([measured](https://github.com/dvoyni/cog/issues/1269)), XKB's
    notifies on X11, and Wayland's `wl_keyboard.keymap`.
  - A layout change is reported only when the labels change.
- **The mouse:** motion, crossings, buttons and scrolls.
  - Scrolls are in lines, as the system reports them, natural scrolling
    applied.
  - Mouse events carry the modifiers in force.
  - Touch and pen drive the mouse.
- **Text** ([Linux IME](https://github.com/dvoyni/cog/issues/1266),
  [the Linux keyboard](https://github.com/dvoyni/cog/issues/1259)) is
  reported a character at a time.
  - **Text input is on only while a text field is edited**, by `SetEdited`.
    `SetEditedArea` places the input method's candidates beside the field.
  - **Windows:** `TranslateMessage`'s `WM_CHAR`, the IME's commits arriving
    the same way. The IME context is associated only while a field is edited,
    and placed with `ImmSetCompositionWindow` and `ImmSetCandidateWindow`.
  - **macOS:** keys go to the window's view through `interpretKeyEvents:`
    only while a field is edited, the view made the window's first responder
    meanwhile. The view is an `NSTextInputClient` implemented in Go, its
    `firstRectForCharacterRange:` answering the field from its cursor to its
    right edge on the screen. Press-and-hold is registered on, as SDL does.
    Text that replaces text committed before, as press-and-hold's accent
    replaces the letter held, is reported after a Backspace pressed and
    released for each character it takes back, as SDL reports it. As editing
    stops, what an input method marks is discarded only where it marks any:
    `discardMarkedText` in a window not key activates and deactivates the
    text input system's document, which held the main thread for seconds on
    a freshly started macOS runner
    ([cog#1325](https://github.com/dvoyni/cog/issues/1325)).
    A key going down is the text input system's, and reported as no key
    ([cog#1298](https://github.com/dvoyni/cog/issues/1298)), where:
    - the field had text marked as it came, a composition going on;
    - an input method marked text while it typed it, a composition begun;
    - it committed text in place of text committed before, as
      press-and-hold's accent picked;
    - or the text system called neither `insertText:` nor
      `doCommandBySelector:`, as an input method calls neither for a key it
      consumes, as press-and-hold's menu takes Escape.

    So the Return committing a composition is not taken for a submit before
    the text it commits, nor Escape closing press-and-hold's menu for a
    cancel. A key the layout types calls `insertText:`, and every other the
    text system binds to a command, `noop:` for one bound to none: probed
    with posted events, letters, digits, Space, the keypad, Option's
    characters, Return, Escape, Tab, Backspace, Delete, the arrows, Home,
    End, Page Up, F1, F2, F13, Help and Clear, with Shift, Control and
    Option, each call one of the two. That press-and-hold's menu calls
    neither for a key it takes is read from a hand check, whose E held
    repeated typing nothing while the menu was open: posted events open no
    menu, nor reach an input method, so no test drives either. Its release
    is reported, and input drops it, holding no such key, as on Windows.
    SDL withholds the key while `interpretKeyEvents:` runs and drops it at
    `setMarkedText:`, `unmarkText` or an `insertText:` ending a
    composition, as host does; it still reports a key replacing
    text committed, one the input method consumes calling nothing, and one
    typed during a composition that the input method passes through, which
    host drops.
  - **Linux:** see [The Linux keyboard and the IME](#the-linux-keyboard-and-the-ime).

### The Linux keyboard and the IME

([the Linux keyboard](https://github.com/dvoyni/cog/issues/1259),
[Linux IME](https://github.com/dvoyni/cog/issues/1266))

- **Keymaps are read in Go,** with no libxkbcommon.
  - On X11: `XkbGetMap` over the wire. A probe matched libxkbcommon on all
    248 keycodes.
  - On Wayland: a reader of the compositor's text keymap. It matched
    libxkbcommon on 120,000 lookups across six keymaps, using libxkbcommon's
    case tables.
- **Compose** is a Go reader of the locale's Compose file and `~/.XCompose`,
  at 14 ns per feed with no allocation.
- **The IME, in this order:**
  1. **IBus's D-Bus protocol** wherever IBus or Fcitx 5 answers on the session
     bus or its portal, on X11 and Wayland alike. With
     `IBUS_CAP_PREEDIT_TEXT` off, the IME draws its own preedit, and Fcitx 5's
     fake repeats never happen.
  2. **text-input-v3** on Wayland where nothing answers on the bus: enabled
     in the window it entered while IBus counts as gone there, and its
     `commit_string` applied at `done`.
  3. **Keys and the plugin's own Compose** where nothing commits. A key types
     nothing with Control held, and a control character, as Backspace and
     Enter type, is no text, as in SDL.
- **Finding the IME.** It is looked for each time a field starts being
  edited. IBus is told the focus while the window with the keyboard's focus
  has a field edited, so it is also looked for as such a window gets the
  focus back, where none answered before. The connection and the input
  context are kept while the IME's name keeps its owner, watched through
  `NameOwnerChanged`. The order: IBus's portal, then `$IBUS_ADDRESS`, then
  the address file named after `WAYLAND_DISPLAY` and then `DISPLAY`.
- **Keys while a field is edited:**
  - Each press and release, repeats included, goes out as `ProcessKeyEvent`
    without waiting, and is held, keys keeping their order, until the answer
    says whether the IME consumed it.
  - With no answer within `InputMethodTimeout`, the held keys go through as
    not consumed, and the IME counts as gone until the next field.
  - `ForwardKeyEvent` is reported as the keys it names, with their text.
  - A commit or a forwarded key is reported before the first key still held
    as it arrives, since the IME sends what a key makes before it answers
    the key.
- **Candidates:** on X11 at `SetCursorLocation` in root coordinates, and on
  Wayland at `SetCursorLocationRelative`, or text-input-v3's
  `set_cursor_rectangle`, both in window space: the field from its cursor to
  its right edge, grown to whole points.
- **Dead keys and Compose** are the IME's while it holds the keys, so nothing
  is applied twice.
- **The D-Bus client is cog's own:**
  - SASL EXTERNAL over the session socket, and `Hello`, sent together with
    no wait, so calls can follow at once.
  - A header written once per input context, header fields read in place
    from a reused buffer, and pending calls in a ring keyed by serial.
  - Its socket is polled from the pump.
  - What its user can trip over, written on its calls too:
    - A reply or a signal, and every byte slice read from it, aliases the
      read buffer, valid only while its handler runs.
    - A call is `Begin`, its body, then `Send`, with nothing sent between:
      `Subscribe` and `Unsubscribe` send calls of their own.
    - A handler is fixed when its method is prepared, and is told a tag the
      call was given, so a call allocates nothing. A call given up on, such
      as a key past `InputMethodTimeout`, is `Cancel`led, and its late reply
      is told to no one.
    - A subscription's sender is matched by the connection only where it is
      a unique name or the bus's own, the names a signal carries as its
      sender. A well-known name of another is filtered by the bus alone, so
      two subscriptions differing only in it are told each other's signals.
  - What the IBus layer's user can trip over, written on its calls too:
    - A key `ProcessKeyEvent` does not hold, while no field is edited or the
      IME is gone and nothing is held, is the caller's to report at once.
    - What the IME made of the keys is told from the input context's `Poll`,
      to a handler that may not call it back. A commit's text aliases the
      context's buffer, valid only while the handler runs.
  - About 1,000 to 1,400 lines with the IBus layer. godbus allocates 64 to 155
    times a message.

## Windows (Win32)

([Win32 research](https://github.com/dvoyni/cog/issues/1260))

- **About 50 functions** from `user32`, `imm32`, `shcore`, `kernel32`,
  `shell32` and `ole32`, and `ntdll`'s `RtlGetVersion` once at `Init`,
  through `golang.org/x/sys/windows`, for
  [the operating system](#the-operating-system)'s version, called through `syscall.SyscallN`, never
  `LazyProc.Call`, which allocates.
- **Per-monitor v2 DPI awareness** before the first window. One window class
  and one `WndProc` from `syscall.NewCallback`. The class's icon is the
  executable's icon group numbered 1, which cogship writes into a game it
  ships, Windows taking the small icon from it; a build without one, such
  as `go run`'s or a test's, has Windows' default.
- **The pump:**
  - It runs `PeekMessageW`, `TranslateMessage` and `DispatchMessageW`, with
    one `MSG` per nesting depth.
  - Every pointer handed to Windows is into package storage, since a
    callback can move the goroutine's stack.
  - The `WndProc` finds its window by scanning a short slice.
  - Measured: 36 ns empty, about 1.2 µs a message, 0 allocations.
- **Fullscreen** is borderless, at the monitor's rect.
- **The cursor modes:**
  - **Confined:** `ClipCursor`, set again after every move and resize.
  - **Locked:** raw input (`WM_INPUT`), the cursor clipped to the window's
    centre and hidden.
- **The mouse,** as SDL reads it:
  - The pointer enters a window at its first `WM_MOUSEMOVE`, which has
    `TrackMouseEvent(TME_LEAVE)` tell its `WM_MOUSELEAVE`. A hidden window,
    which the pointer is never over, is not tracked.
  - A button held captures the mouse to its window with `SetCapture` until
    the last release, and a leave meanwhile waits for the capture's end.
  - `WM_MOUSEWHEEL` and `WM_MOUSEHWHEEL` are lines of `WHEEL_DELTA`, and the
    two halves of a diagonal scroll are joined into one scroll.
  - Buttons and wheels carry the modifiers of the thread's key state, as the
    window procedure reads it with each message.
- **SDL's corrections are kept:**
  - drop AltGr's fake left Control;
  - make up Print Screen's press;
  - release a Shift whose key-up was lost;
  - drop the motion a warp queues.
- About 2,000 to 2,400 lines, written anew against SDL's driver.

## macOS (AppKit)

([AppKit research](https://github.com/dvoyni/cog/issues/1261),
[measured on a Mac](https://github.com/dvoyni/cog/issues/1269),
[floats](https://github.com/dvoyni/cog/issues/1270),
[confinement](https://github.com/dvoyni/cog/issues/1272))

- **Libraries:** the system's `libobjc`, Foundation, AppKit, QuartzCore
  for `CAMetalLayer`, CoreGraphics for the warp and the lock, IOKit for the
  display kept awake, and for the
  labels and the layout's notification Carbon, whose HIToolbox holds the
  Text Input Sources, CoreServices for `UCKeyTranslate` and CoreFoundation,
  loaded once per process by `Init`, which fails the spawn where one is
  missing.
- **The application runs without `[NSApp run]`:** `sharedApplication`,
  Regular activation policy, a main menu with Quit and Hide, then
  `finishLaunching`.
- **The pump:**
  - It reads each event with `nextEventMatchingMask:` and `distantPast`,
    decodes keys and mouse itself, and passes to `sendEvent:` only what
    AppKit must see.
  - Keys without ⌘ stay out of `sendEvent:`. ⌘Q and ⌘H still work, and
    nothing beeps ([measured](https://github.com/dvoyni/cog/issues/1269)).
    While a field is edited in its window, such a key going down goes to the
    window's view through `interpretKeyEvents:` instead. A key with ⌘, and
    every change of the modifiers, reaches `sendEvent:`.
  - A ⌘ chord no menu item takes, such as ⌘S, is taken at the end of the
    window's responder chain by the window delegate, an `NSResponder` set as
    the window's `nextResponder`, whose `keyDown:` and `keyUp:` do nothing,
    as SDL's window listener does, so it never reaches `noResponderFor:`,
    which beeps ([cog#1298](https://github.com/dvoyni/cog/issues/1298)). The
    pump has reported its keys already.
  - Measured: 2.2 µs a pump with no events, 0 allocations.
- **Keys** are placed by their `keyCode` through SDL's darwin table, the
  codes of the key left of 1 and the key right of left Shift swapped back on
  an ISO keyboard (`KBGetLayoutType(LMGetKbdType())`), as SDL does.
  - A modifier key is pressed or released by a `flagsChanged`, its side told
    by the device-dependent flags, unless the flag both sides share says
    otherwise, as SDL reads them. Caps Lock, whose `flagsChanged` macOS sends
    once a toggle, is pressed and released at once.
  - A repeat, `isARepeat`, is a press. macOS has no Num Lock.
- **Labels** are `UCKeyTranslate` of the current keyboard layout's
  `kTISPropertyUnicodeKeyLayoutData`, with no modifier and no dead key, for
  the letters, digits, Space and punctuation, read at start and again at
  each `kTISNotifySelectedKeyboardInputSourceChanged`, observed on
  `CFNotificationCenterGetDistributedCenter` and followed after each event
  the pump reads, in order with the keys.
- **Messages** go through `SyscallN` over `objc_msgSend`. Selectors and
  classes are cached in package variables at start, and one argument array
  is reused. `objc.ID.Send` is never on the event path: it makes 5
  allocations a call.
- **Floats:**
  - Every Objective-C message with a float argument or result goes through a
    reused `NSInvocation` per selector: `invokeWithTarget:`, then
    `getReturnValue:`, arguments set with `setArgument:atIndex:`. Measured:
    0 allocations and 322 to 362 ns a read on arm64.
  - C functions taking a `CGPoint`, such as `CGWarpMouseCursorPosition`, use
    a typed `RegisterFunc`.
- **Methods implemented in Go:** the window delegate, the end of its
  window's responder chain, the view's `NSTextInputClient` and cursor
  methods, and the app delegate's termination. They are registered once per process, behind a `sync.Once`,
  and find their Go window through an ivar.
- **The native handle** is a `CAMetalLayer` the plugin makes and owns, hosted
  by the window's content view, its `contentsScale` kept at the window's
  `backingScaleFactor`.
- **Resizes, scale, minimize and focus** come from the window delegate:
  `windowDidResize:`, `windowDidChangeBackingProperties:`, which also sets
  the layer's `contentsScale`, `windowDidMiniaturize:` and
  `windowDidDeminiaturize:`, `windowDidBecomeKey:` and `windowDidResignKey:`.
  Hiding a minimized window closes it, which restores it telling nothing, so
  the hide keeps the resize notice itself. The pump also reads each window's
  `isMiniaturized` once its notices are taken, and reports a minimize or a
  restore that no notice told, or one told before the state it reads.
- **The monitor** is the window's `screen`: its frame times its
  `backingScaleFactor`, the scale windows take there, with no Core Graphics.
  It is read as the window opens, and again at `windowDidChangeScreen:`, at
  a change of scale, and at `NSApplicationDidChangeScreenParametersNotification`,
  which each window's delegate observes.
- **Cursors:**
  - macOS 15's public `+[NSCursor frameResizeCursorFromPosition:inDirections:]`
    where it exists.
  - On macOS 13 and 14, HIServices' cursor files, as SDL loads them.
  - Hidden is an invisible cursor through the view's cursor rect, one per
    shape, so the cursor shown still tells the shape kept while hidden.
  - The cursor shown is the one asked for the window the pointer last
    entered: the view's cursor rect shows it as the pointer enters, and the
    pump shows it at once on the window's crossing and on a change while
    the pointer is in it.
- **Confined** is `NSWindow`'s private `mouseConfinementRect`, set to the
  content rect while Confined and focused, and cleared otherwise. It is
  checked with `respondsToSelector:` at start, and present on macOS 26.
- **Locked** warps the cursor to the middle of the content, detaches it from
  the mouse with `CGAssociateMouseAndMouseCursorPosition(false)` and hides
  it, as SDL's relative mode does; the motion events' deltas carry the
  mouse's motion.
- **The mode in force** follows the focus the plugin last reported, from the
  window delegate's `windowDidBecomeKey:` and `windowDidResignKey:`, held at
  the end of each pump: a mode leaving force is let go before one coming in
  force is taken, so a lock moves from window to window cleanly.
- **Coming forward:** `activateIgnoringOtherApps:YES` and `activate`. From
  Terminal.app the window was active and key within 0.5 s.
- About 3,400 lines.

## Linux: Wayland or X11 at start

([the start order](https://github.com/dvoyni/cog/issues/1275),
[decorations](https://github.com/dvoyni/cog/issues/1265))

- **The order, unless `LinuxWindowSystem` forces one:**
  1. **Wayland** when `WAYLAND_DISPLAY` is set, the compositor offers
     `fifo-v1`, and it either offers `xdg-decoration` or the system's libdecor
     loads.
  2. Otherwise **X11** through `DISPLAY`, XWayland included.
  3. Otherwise whichever of the two exists.

  This is SDL's order, plus the decorations condition. So GNOME before 48,
  Sway, Weston and WSLg run over XWayland, as they did under sdl3, and Wayland
  without `fifo-v1` is never chosen by default.
- **The choice is a pure function** of the globals the compositor offers,
  whether libdecor loads, `WAYLAND_DISPLAY`, `DISPLAY` and
  `LinuxWindowSystem`. It is unit-tested.

## Linux: X11

([X11 research](https://github.com/dvoyni/cog/issues/1262))

- **The connection** is cog's own Go client:
  - a raw non-blocking Unix socket, the abstract name first and then the
    path;
  - `MIT-MAGIC-COOKIE-1` from `$XAUTHORITY`;
  - the extensions XKB, XInput 2, RandR 1.5, XFixes and RENDER, with XTEST
    for the tests and XWAYLAND's presence, their queries sent together and
    then their versions together;
  - atoms interned in a batch, and requests written into a reused buffer;
  - replies matched by sequence number at a later pump, so the pump never
    waits;
  - measured at 113 to 132 ns per event, 0 allocations.
  - What its user can trip over, written on its calls too:
    - A reply, an event or an error aliases the read buffer, valid only
      while its handler runs.
    - A request is `Begin`, its body, then `Send` or `Call`, and is written
      at the next `Poll`. A reply is told to the handler `Call` was given,
      and the error of a request with no reply to the event handler.
    - `Sync` and `InternAtoms` wait, and are made at start alone, and
      `Roundtrip` as a window opens. Neither `Poll` nor `Sync` is called
      from a handler.
- **The surface's `Display*`** is one Xlib connection per process, opened
  through purego with `XInitThreads` and `XOpenDisplay`, for wgpu-native's
  Xlib surface alone. Nothing else calls Xlib, and its queue stays empty.
  `libX11.so.6` is the only library a player needs. It stays open until the
  process exits: a surface uses it until destroyed, and a kernel spawned
  later reuses it.
- **An open waits one round trip,** after the window's requests, so that the
  window exists on the server before its native handle reaches gfx, whose
  surface is made over the other connection, Xlib's. The window is reported
  open at the next pump.
- **The event handler only buffers,** as the other systems' callbacks do: it
  copies each packet into the plugin's buffer, which the pump decodes after
  `Poll`, so that events a `Roundtrip` reads wait for the pump too.
- **Behaviours:**
  - Windows follow EWMH: `_NET_WM_NAME`, `_NET_WM_STATE` for fullscreen and
    for minimize (`_NET_WM_STATE_HIDDEN`), `_NET_ACTIVE_WINDOW`, and
    `WM_DELETE_WINDOW` for the user's close. `_NET_WM_PING` is answered
    back to the root as the pump reads it, and `_NET_WM_PID` is set.
  - A window is classed by the app ID, its `WM_CLASS` instance and class,
    and carries the icon in `_NET_WM_ICON`, as *Linux: the windows' icon*
    says.
  - Fullscreen and a minimize are the window manager's: without one, a
    window asked fullscreen keeps its size, and none is minimized. A
    minimize is read from `WM_STATE` and `_NET_WM_STATE` without waiting,
    so it is reported a pump or two after the window manager makes it.
  - A window's XID is given again only after its `DestroyNotify`, the last
    event of it. A window another client destroys is reported closed, and
    a connection the server breaks reports every window closed.
  - A resize is read from the window's `ConfigureNotify`, its pixels, and
    reported in window space at the scale, only where its sizes or the
    scale changed. A minimized window's resizes are reported at its
    restore.
  - The focus comes from `FocusIn` and `FocusOut`, ignoring a grab's and
    those of details `NotifyInferior` and `NotifyPointer`, as SDL does.
    Input is told each in order with the keys, and platform each change.
  - Scale is the screen's, which every window takes, in SDL's order:
    `Xft.dpi` of the root's `RESOURCE_MANAGER` over 96; else XSETTINGS'
    `Gdk/WindowScalingFactor`, or its `Xft/DPI` over 96; else `GDK_SCALE`;
    else 1. Both are read at start and again as they change, on the
    XSETTINGS owner of start: a settings daemon started after the game
    is not followed. A change of scale reports each window at its pixels in
    window space.
  - Monitors come from RandR's `GetMonitors`, read at start and again at
    RandR's notifies and the root's `ConfigureNotify`; without RandR 1.5
    the screen is the one monitor. A window's monitor is the one holding
    its centre, placed on the root by a window manager's synthetic
    `ConfigureNotify`, or by `TranslateCoordinates` after the server's.
- **Keys:**
  - A key is reported by its keycode, the evdev code plus 8, through the
    table of evdev codes, `evdevkeys_linux.go`, which Wayland's keys can
    share.
  - Its modifiers are those in force after it: the event's state is the
    server's before it, so the key's own modifiers, its modifier map's, are
    set by its press and cleared by its release, and a lock key's are locked
    at the press that finds them off and unlocked at the release that finds
    them on, as XKB does. Alt, Super and Num Lock are the real modifiers the
    modifier map gives the keys typing `Alt_L`, `Super_L` and `Num_Lock`, as
    SDL finds them.
  - The keymap is read with `XkbGetMap` at start, before the first window,
    and again at each `XkbNewKeyboardNotify` or `XkbMapNotify`, at most once
    per pump, its reply decoded in order with the events. The group in force
    is `XkbGetState`'s at start and each `XkbStateNotify`'s after.
  - Detectable autorepeat is set at start. Only where it did not take is a
    release and a press of the same key at the same time folded into a
    press, the press peeked among the events read.
- **The mouse,** as SDL reads it, from XInput 2's events, which each window
  selects for every master pointer as it is made, the core ones of the same
  kinds then stopping:
  - Enters, leaves, motion and buttons carry their position in the window's
    pixels, taken to window space. A crossing a grab makes, as it takes the
    pointer or gives it back, is none, and is dropped.
  - Motion in the window the pointer is locked in is dropped, its raw
    motion moving it instead, and so is the motion a warp makes (see
    *Cursors*).
  - Buttons 1 to 3 are left, middle and right, and 8 and 9 back and
    forward.
  - A scroll is in lines: a scroll valuator's change over its increment,
    each master pointer's read with `XIQueryDevice` at start and from each
    `XI_DeviceChanged` after, as the server switches it to another device.
    Since the valuators may move over other clients' windows, the first
    value after an enter, or after a switch, is only where the next ones
    scroll from. A device with no scroll valuators scrolls a line by each
    press of buttons 4 to 7, up, down, left and right. Of the two, the one
    the server emulated from the other, marked `XIPointerEmulated`, is
    dropped.
  - Buttons and scrolls carry the modifiers the event tells in force.
- **Cursors** ([measured](https://github.com/dvoyni/cog/issues/1308)):
  - Each window's cursor is its own on the server, `ChangeWindowAttributes`'
    cursor, shown while the pointer is in it.
  - Themed cursors are read in Go from the theme's files and uploaded with
    RENDER, with no libXcursor, an animated one with `CreateAnimCursor`, and
    named their CSS name with XFixes, as libXcursor names them. The theme
    and its size are libXcursor's: `XCURSOR_THEME`, `XCURSOR_PATH` and
    `XCURSOR_SIZE`, then `RESOURCE_MANAGER`'s `Xcursor.theme`,
    `Xcursor.size` and `Xft.dpi`, a theme's `Inherits=` followed. A shape a
    theme lacks under its CSS name is looked for under its older name, as
    `xterm` for text, and the core cursor font's glyph is the fallback, as
    SDL's.
  - Hidden is a blank cursor on the window, as SDL's: XFixes' `HideCursor`
    hides the cursor over the whole screen on X.org, not over the window
    alone (measured on Xvfb).
  - Confined is a pointer grab confining it to the window while it has the
    focus, its events reported as without the grab, so that XInput 2's
    still come. The mode in force is the grab's answer: Normal until it
    comes and while it is refused, and a refused grab is asked again at
    each pump.
  - Locked is the same grab, the window's cursor blank and XFixes' hide
    too, by which XWayland locks its pointer, with XInput 2 raw motion,
    selected only while the lock is in force, reported as the window's
    move by the motion alone. As the lock ends, the pointer is put back
    where it was as it came in force.
  - A warp is `WarpPointer` in the window's pixels, with XFixes' hide around
    it on XWayland, as SDL's, and the motion it makes is dropped by its
    position.
- **Ported from the gogpu fork:** authorization, the setup parser,
  constants, property encodings and RandR monitor code. Its core is written
  anew.
- About 3,600 lines, keys and text apart.

## Linux: Wayland

([Wayland research](https://github.com/dvoyni/cog/issues/1263),
[purego#562](https://github.com/dvoyni/cog/issues/1274))

- **libwayland-client through purego, with no cgo and no variadic call:**
  - Requests go through libwayland 1.10's array calls
    (`wl_proxy_marshal_array_constructor_versioned`) from one `wl_argument`
    array, since the Steam Runtime's sniper has 1.18. Measured: 124 to
    148 ns, 0 allocations.
  - Events go through one `wl_proxy_add_dispatcher` callback, which writes
    into the plugin's buffers.
  - The extension protocols' `wl_interface` tables are package variables in
    Go.
- **The protocols are the ones SDL uses:** xdg-shell, xdg-activation,
  fractional-scale with viewporter, xdg-output, cursor-shape,
  pointer-constraints, relative-pointer, pointer-warp, xdg-decoration,
  text-input-v3 and xdg-toplevel-icon. Each has a fallback where it is
  missing.
- **Scale:** fractional with a viewport, `preferred_buffer_scale`, or the
  largest integer scale of the outputs entered.
  - Before the compositor tells any, a window takes the largest scale of
    the outputs: where fractional-scale is offered, an output's mode over
    its `xdg-output` logical size, in 120ths, and otherwise its integer
    scale.
  - The framebuffer is shown at the window's size through the surface's
    `wp_viewport` where `wp_viewporter` is offered, whatever the scale, and
    otherwise through `set_buffer_scale`, whole there.
  - `wl_compositor` and `wl_output` are bound at the lower of the plugin's
    version and libwayland's own table: a newer version's events break an
    older library's connection.
- **Configures:**
  - Each `xdg_surface.configure` is acknowledged as the pump reads it, and
    the toplevel's configure before it applied: the window takes its size,
    each dimension 0 at the window's floating size, the size asked last or
    the user's last resize.
  - A configure taking a window out of fullscreen into no maximized or
    tiled state restores the floating size, whatever it suggests, since
    the compositor never learned a size asked meanwhile.
  - The window geometry and the viewport's destination are set pending.
    The plugin commits none of them itself: gfx's next present, at the
    framebuffer size reported, commits them with its buffer, so no buffer of
    the old size is ever committed under the new scale.
- **The monitor** is the output the window's surface entered last, or
  before it entered any, the one it took its scale from: its current
  mode's size, turned by its transform, at the window's scale.
- **The cursor mode in force is exact:** pointer-constraints reports each
  lock and confinement as it takes and leaves effect.
  - The constraint is persistent, made while the window is shown and its
    mode asks one, so the compositor holds it in force whenever the window
    has the focus. It is lifted as the window hides, and made again as it
    shows.
  - A lock in force hides the cursor. Its moves are relative-pointer's
    unaccelerated motion, with the pointer kept where it was, and any
    `wl_pointer.motion` meanwhile is dropped.
  - Where the compositor offers no pointer-constraints or no pointer, the
    mode reads Normal in force.
- **A warp** uses pointer-warp, or a one-shot lock with a position hint.
  - The hint takes effect at the surface's commit, which gfx's next present
    makes, since the plugin commits nothing itself. The pump after that
    present destroys the lock.
  - A confined window holds the one constraint its surface takes, so it
    moves only through pointer-warp. Elsewhere, with neither protocol or no
    pointer, the warp answers why it cannot.
  - The motion a warp makes is dropped.
- **The mouse,** as SDL reads it, from the seat's `wl_pointer`:
  - Its positions are surface-local, which is window space. A button
    carries none, and is reported where the pointer last entered or moved.
  - A leave releases the buttons held, as the compositor sends their
    releases to no window the pointer left.
  - A scroll is the axes of one `frame`, joined into one scroll. Its lines
    are `axis_value120` over 120 from `wl_pointer` 8, otherwise
    `axis_discrete`'s steps, otherwise the continuous `axis` over 10, a
    touchpad's. A pointer older than 5, which sends no `frame`, scrolls at
    each `axis`.
  - Buttons and scrolls carry the modifiers `wl_keyboard` told last.
  - The seat is bound at no more than libwayland's own `wl_seat`, which
    fails the connection on an event its tables lack, as the Steam
    Runtime's 1.18 lacks `axis_value120`.
- **Cursors:** `cursor-shape-v1` where offered. Otherwise the theme's
  cursors through the system's `libwayland-cursor.so.0`
  ([hidden windows](https://github.com/dvoyni/cog/issues/1277)).
  - Each is set with the serial of the pointer's last enter, as it enters a
    window, and at once where the window it is in asks another.
  - The theme is `XCURSOR_THEME` at `XCURSOR_SIZE`, or the default theme at
    24. Its cursor is read at that size times the window's scale rounded
    up, and shown at that buffer scale on a cursor surface of its own.
  - A shape's cursor is found by its CSS name, then its X cursor font name,
    then as the default cursor's.
  - A hidden cursor is `set_cursor` with no surface.
- **Decorations**
  ([decorations](https://github.com/dvoyni/cog/issues/1265)):
  - Server-side through `xdg-decoration` where the compositor grants it
    (KWin, Sway).
  - Where the protocol is missing (GNOME, Weston, WSLg), the system's
    `libdecor-0.so.0` through purego:
    - It requires only libdecor 0.1's functions. None of 0.2's is needed
      yet, and one needed later is looked up as optional.
    - Its GTK plugin is allowed, for Adwaita on GNOME.
    - `PlainLinuxDecorations` keeps GTK out, by making libdecor's context on
      an OS thread other than the main one, so libdecor falls back to its
      Cairo plugin.
    - Its context is made at connect, two round trips before the first
      window, and a window's libdecor frame is its role, in place of its
      own `xdg_surface` and toplevel: every xdg-shell call has its libdecor
      form, and the window geometry is the frame's commit of its content
      size.
    - The libdecor frame's configure callback reads the content size and the window
      state into the pump's buffer, and acknowledges the configure at once,
      since libdecor frees it as the callback returns: at the size it
      configures, or where it leaves the size to the window, at the frame's
      own, which the window's content size was committed as before its
      first commit. The pump then applies it as a toplevel's, and commits
      the frame at the size it chose.
    - The commit libdecor asks for as it redraws the decorations is left
      to gfx's next present, as is every commit after an acknowledgement.
    - `libdecor_dispatch(ctx, 0)` runs in the pump, in place of the plain
      read, once the pump has dispatched what is queued itself. It is never
      called on a broken connection: every libdecor plugin dispatches what
      is queued until the connection can be read, and libwayland, which
      dispatches the compositor's error before the events beside it,
      leaves those queued for ever, so the plugin loops.
    - A window libdecor makes no frame of, after its error, is bare.
  - The decorations lie outside the window's size, and fullscreen has none.
- **Allocations:** each event's dispatcher callback allocates 3 times with
  purego v0.11, until purego#562 is released. When it is, the dispatcher,
  already a `NewCallback` of plain `uintptr` arguments, takes the fast path
  with no change.
- **Libraries a player needs:** `libwayland-client.so.0`, and optionally
  `libdecor-0.so.0` and `libwayland-cursor.so.0`. None is shipped.
- **Ported from the gogpu fork:** the interface tables and opcodes as data,
  the configure, acknowledge and geometry order, the output tracking, and
  the `axis_value120` handling. Its core is written anew. Its damage and
  commit after each acknowledgement are left to gfx's present, as
  *Configures* says.
- About 3,500 lines, keys, text and decorations apart.

## Linux: the windows' icon

([#1359](https://github.com/dvoyni/cog/issues/1359))

- **The app ID** is the executable's file name, as SDL names an
  application none named: each Wayland toplevel's `app_id` and each X11
  window's `WM_CLASS` instance and class, which the compositor or the
  window manager matches a desktop entry by, `<app ID>.desktop`, as
  cogship writes beside a Linux executable.
- **The icon is cogship's:** at start, before it connects, the plugin reads
  `icons/hicolor/<size>x<size>/apps/<app ID>.png` at 16, 24, 32, 48, 64,
  128, 256 and 512 px through `plugin.Resource`, which in a cogship build
  looks beside the executable, where cogship lays them, a size it finds
  none of or that is no PNG of its size left out. A build cogship did not
  ship, `go run` or `go test`, finds none, and its windows keep the
  system's icon, as a plain `go build` does on Windows.
- **X11:** `_NET_WM_ICON` holds the sizes, smallest first, each its width,
  height and straight ARGB pixels, as many as one `ChangeProperty` holds
  without BIG-REQUESTS: up to 128 px at the server's usual 256 KiB.
  Written as the window is made, with its `WM_CLASS`.
- **Wayland:** `xdg-toplevel-icon-v1` where the compositor offers it, as
  KWin does: one icon made at connect, every size a `wl_buffer` of one
  shared memory pool, premultiplied ARGB8888, added at scale 1 and kept
  for the connection's life, as the protocol asks, and set on each
  toplevel as it is shown, the plugin's own or libdecor's, from its next
  commit. Where it is missing, as on GNOME, the compositor takes
  the icon of the desktop entry the app ID names, once it is installed.
- **Tested:** reading the sizes found and leaving out the others, the
  values of `_NET_WM_ICON` that fit one request, the premultiplied pixels,
  `WM_CLASS` and `_NET_WM_ICON` read back by another client, and on
  Wayland the icon set on a toplevel shown, hidden and shown again without
  a protocol error, which skips where the compositor offers no
  `xdg-toplevel-icon`.

## Android: the entry point and logs

([cog on Android](https://github.com/dvoyni/cog/issues/1348);
[testing](https://github.com/dvoyni/cog/issues/1353))

A game's APK loads its library, built `-buildmode=c-shared` by cogship, in
which the runtime and every `init` run as it loads but not `main.main`. host
starts it, and sends what it prints to logcat. cgo is on for Android alone,
the files `_android`, linking `libandroid`, `liblog` and `libdl`, the
system's own.

- **The entry point** is C, `entrypoint_android.c`:
  `ANativeActivity_onCreate`, not `android_native_app_glue`, which would run
  the game again each time the system makes the activity again. At its
  first call in the process it finds `main.main` with `dlsym`, aborting
  with a fatal log line where the library has none, and hands it to Go's
  `hostStartProgram`, which runs it on a goroutine locked to its thread: the
  kernel's main thread, never Java's. Android never unloads the library,
  so a later call starts nothing.
- **What Android leaves wrong** is set at that first call, before
  `main.main` runs, from what C reads through JNI as UTF-16:
  - **`os.Args`** is the process's first argument, `gojni`, which Go's
    runtime gives a c-shared library on Android, followed by the launch
    intent's string-array extra `cog.args`, so a game's flags work from
    `am start … --esa cog.args -internal,-mcp`. Without the extra it holds
    the first argument alone.
  - **`os.TempDir`** is the activity's cache folder, through `TMPDIR`, where
    Go would answer `/data/local/tmp`, which an app cannot write.
  - **`time.Local`** is the system's zone at launch, where Go sets UTC: a
    fixed zone of the offset and name `localtime_r` gives, as gomobile sets
    it. Go reads Android's tzdata only at paths Android 10 moved it from, so
    the zone is not loaded by name, and a change of offset while the game
    runs, as summer time begins, is not followed.
- **Logs:** fd 1 and 2 go to logcat under the tag `CogLog`, stdout at INFO
  and stderr at WARN, through pipes a thread of the library's reads. A line
  over 4000 bytes, about what one logcat entry carries, is cut into pieces
  of at most 4000, each cut kept off a UTF-8 character's middle. The
  redirect is a C constructor of priority 101, `logcat_android.c`, which
  `.init_array` lists before Go's library entry, so it is in place before the
  runtime starts. It is C in a file with no `//export` beside it: cgo copies
  the preamble of a Go file with `//export` into two C files, and the
  constructor would run twice.
- **Ported from** cog's removed gogpu plugin, `logcat_android.go`, as it
  was, and the gogpu fork's bootstrap, `bootstrap_android.c`; `time.Local`
  and `TMPDIR` as gomobile sets them.

## Android: the window

([cog on Android](https://github.com/dvoyni/cog/issues/1348);
[the surface](https://github.com/dvoyni/cog/issues/1350))

Android gives an activity one window, its `ANativeWindow`, which
wgpunative draws into through Vulkan.

- **The callbacks** are set by `ANativeActivity_onCreate` at every call, for
  the activity the system made, and are Go's (`activitywindow_android.go`):
  `onStart` and `onStop` are `hostRecordActivityStart` and
  `hostRecordActivityStop`, `onNativeWindowCreated` and
  `onNativeWindowDestroyed` `hostNativeWindowCreated` and
  `hostLoseNativeWindow`, and
  `onNativeWindowResized`, `onContentRectChanged` and
  `onConfigurationChanged` reach `hostReadWindowSizes`; `onLowMemory` and
  `onDestroy` are the app's end's, below. They run on Java's
  main thread, which alone keeps `shownWindow`, one for the process, with no
  lock: the native window, which host takes a reference to with
  `ANativeWindow_acquire`, its sizes, and whether the activity is stopped.
- **The records** (`androidrecords_android.go`): each callback pushes what
  it tells, a pointer-free record of a kind and a few numbers, to
  `receivedRecords`, one kernel `container.Queue` for the process, a ring
  under one mutex, the pump draining it into its own slice and decoding it
  outside the lock, as Win32's `Pump` decodes what its window procedure received. The
  pump's slice starts with room for 256 records, more than a beat receives,
  and the ring only grows, so neither side allocates once it has held a
  beat's records. One queue keeps the records in the order they were
  pushed:
  - **The window created** records the native window, then its sizes.
  - **The window destroyed** records zero sizes, then the window's loss,
    numbered, and waits, holding no lock, for the loss's acknowledgement on
    a one-slot channel, at most 2 s, which is under Android's 5 s for a
    callback, and not once `main.main` has returned, leaving no kernel to
    release it. Past it, it logs through the kernel's logger, made the one
    host logs through by `Init`, or to stderr before any host plugin was
    made, that a surface still held the window, and returns; Android may
    then destroy it under the surface. An acknowledgement of an earlier
    loss, come after its wait gave up, is dropped.
  - **A stop** records zero sizes, then the suspend; **a start** after a
    stop records the resume, then the sizes. The first start records
    nothing, as no stop precedes it.
  - **The sizes** are zero, at the scale last read, while the activity is
    stopped or has no native window, so a size read while it is stopped,
    such as a turn's, waits for its start.
  - **A rotation,** from the Java class, records which way the display
    faces: its one flag and `Reversed`, made of Android's `ROTATION_` and
    whether the display is landscape at `ROTATION_0`, its mode's physical
    size telling it. Counted in quarter turns counterclockwise from upright
    portrait, one more on a display natural in landscape, an odd count is
    landscape and two or more reversed: a phone's `ROTATION_90` is
    landscape, its top on the player's left, and `ROTATION_270` reversed
    landscape.
- **The sizes** are read as the window is created, resized, its content
  rect changes and the configuration changes: the framebuffer is the
  window's buffer, `ANativeWindow_getWidth` and `_getHeight`, the scale the
  configuration's density over 160, 160 where it gives none, and the size
  in window space the framebuffer over the scale, rounded.
- **One window,** the activity's (`androidwindows_android.go`). It opens
  with an empty native handle, `WindowSystemAndroid` with `Window` 0, and a
  zero size, whatever its entry asks; a second `Open` while it is open is an
  error. Each `Pump` reports the window open, then the native window
  Android last gave, if any, as its handle and its sizes; then decodes the
  records, allocating nothing, keeping for the process, whichever plugin
  pumps, the native window they tell and its sizes:
  - **A native window created** becomes the window's handle through
    `WindowChangeNativeHandle`, `Window` the `ANativeWindow*` and `Display`
    0, unless the window's last handle waits for its release: then it is
    reported by the `Pump` after `ReleaseNativeHandle`, as platform
    requires.
  - **A native window destroyed** that the window has as its handle
    empties it, through the same change; `ReleaseNativeHandle`, which
    platform calls once the jobs of its `NativeHandleEvent` have finished,
    such as gfx's release of the surface after its last present, lets go of
    host's reference and acknowledges the loss. One the window does not
    have, as none is open, is released and acknowledged by the `Pump` at
    once. `Close`, and the system's stop, release the one waiting, as
    platform calls `ReleaseNativeHandle` for no closed window.
  - **Sizes** that differ from those last reported are a
    `WindowChangeResize`. A turn is no relaunch, as cogship's manifest
    lists every configuration change, so it is a resize.
  - **The orientation** that differs from the one last reported is a
    `WindowChangeOrientation`, before the resize and the safe area of the
    same turn: the Java class tells a quarter turn's before its size, so it
    waits for a framebuffer it fits, landscape no taller than wide and
    portrait no wider than tall, or for the next resize or safe area the
    pump reports, which it goes before; a window with no size, as while
    stopped, fits none. The first comes before the window's first resize.
    A quarter turn gives one orientation, one resize and one safe area from
    one `Pump`; a half turn, which changes no size, the orientation and, from
    the same or the next `Pump`, the safe area.
  - **The suspend and the resume** are `WindowChangeApplicationSuspended`
    and `WindowChangeApplicationResumed`. Going home, Android destroys the
    native window and stops the activity, so the game sees the 0x0 resize,
    the empty handle and the suspend; coming back, the resume, the new
    handle and the sizes, as a lock does on the moto g06. A trip to the
    recent apps only pauses the activity, so it reports nothing.
  - **Insets,** from the Java class, are kept with their window's size in
    pixels, and the pump reports the safe area of the last ones once all
    the records are decoded, where it differs from the last one reported,
    through `WindowChangeSafeArea`: the window less the display cutout and
    the visible system bars, the deeper of the two at each edge, the gesture
    zones and a hidden status bar left out, in window space. Android tells a
    turn's insets before its new size, so insets told for another size wait
    for theirs, and a turn gives one resize and one safe area; at API 29,
    which tells no size, insets fit any. A window with no size, as while
    stopped, reports none. The keyboard's bottom inset is kept as the area
    it covers, a band up from the window's bottom, for platform's on-screen
    keyboard socket.
- **Orientations asked:** `Open`, and `Change` where they differ, ask the
  activity for the entry's orientations through the Java class's
  `requestOrientations`, which posts `setRequestedOrientation` to Java's
  main thread: `userLandscape`, `userPortrait` or `fullUser` for both,
  each within the player's rotation lock; zero asks nothing. C's
  `hostRequestOrientations` (`hostactivity_android.c`) makes the call on
  the kernel's main thread, attached to the VM for it and detached after,
  under the activity's mutex, on the activity alive; the orientations are
  kept, and asked again of an activity Android makes again, as [Android: an
  activity made again](#android-an-activity-made-again) says, so one asked
  while none lives is asked of the next.
- **No counterpart:** the title, the size asked, fullscreen, hiding and the
  cursor; `Change` does nothing beyond the orientations and `SetCursor`
  nothing, `SetCursorPosition` answers `errors.ErrUnsupported`, and
  `MonitorMetrics` answers false.
- **Checked on the moto g06:** portrait's safe area leaves out the 70 px
  cutout at the top and the 42 px navigation bar at the bottom, 40 and 24
  points at a scale of 1.75; landscape's the cutout at the left and the bar
  at the bottom; each turn gives one resize and one safe area. A quarter
  turn through `user_rotation`, rotation lock on, gives the orientation,
  the resize with the sizes swapped and the safe area from one `Pump`, no
  relaunch, and wgpunative draws at the new size unstretched; a half turn
  the orientation with `Reversed` changed and the safe area;
  `SetOrientations(OrientationFlagPortrait)` from landscape turns the
  activity to portrait.

## Android: the Java class

([cog on Android](https://github.com/dvoyni/cog/issues/1348);
[shipping](https://github.com/dvoyni/cog/issues/1352))

What NativeActivity does not tell native code, its Java subclass does:
`com.dvoyni.cog.HostActivity`, the activity cogship's manifest names
whenever the APK holds a dex.

- **The source and its dex** are host's redist tree's,
  `redist/android/lib/HostActivity.java` and the `classes.dex` beside it,
  committed, which cogship stores at the APK's root and which a game's
  machine never compiles. `go generate` in host's folder rebuilds it,
  `internal/generate`: `javac --release 11` against `android.jar` of API 35,
  then d8 of build-tools 37.0.0 at a minimum of API 29, both pinned, as d8
  writes its version into the dex. The JDK is pinned too, at 25, and the
  generator refuses another: JDK 21's javac stores an anonymous class's
  captured local before its outer instance, JDK 25's after, so the two make
  different dexes. CI rebuilds it with JDK 25 and fails where it differs from
  the committed one.
- **What it holds:** `onTrimMemory`, which hands `trimMemory` the level,
  as the app's end and low memory below says; the insets listener, on
  the decor view, which hands
  `insetsChanged` the display cutout's, the visible system bars' and the
  keyboard's insets in pixels, from `WindowInsets.getInsets` from API 30,
  with the window's size from its metrics, since the view still has the
  size from before a turn; at API 29 the cutout's safe insets, the bars
  and the keyboard told apart at the stable bottom inset, and no size; the
  on-screen keyboard's hidden field, with `showKeyboard` and `hideKeyboard`,
  as [Android: the on-screen keyboard and
  typing](#android-the-on-screen-keyboard-and-typing) says;
  the rotation report, which hands `rotationChanged` the default display's
  rotation and whether its mode's physical size, which no turn changes, is
  wider than tall, where the rotation differs from the one it last told:
  at `onCreate`, at `onConfigurationChanged` before NativeActivity reads
  the sizes, in the insets listener before the insets, as a half turn
  changes no configuration, and from a display listener, registered from
  `onCreate` to `onDestroy`, for a half turn that changes no inset either;
  and `requestOrientations`, which posts `setRequestedOrientation` to
  Java's main thread.
- **Opening a URL:** `openURL` starts `Intent.ACTION_VIEW` on the URL and
  answers false on an `ActivityNotFoundException`. The URL opener
  (`urlopener_android.go`) calls it through `hostOpenURL`, on the calling
  goroutine's thread, which C attaches to Java's VM for the call where it is
  not, under the activity's mutex, so the activity's `onDestroy` waits for
  the call. No app taking the URL and another exception, which goes to
  logcat, each answer an error, and an APK with no Java class
  `errors.ErrUnsupported`. A URL opened while no activity lives is held for
  the next, as [Android: an activity made
  again](#android-an-activity-made-again) says.
- **Its natives** are C, `hostactivity_android.c`, registered once in the
  process, at the first `ANativeActivity_onCreate`, on the class loaded
  through the activity's class loader, as `FindClass` on Java's main thread
  looks through the system's; an APK with no such class registers nothing.
  Each copies what Java hands it into C storage and calls one Go export,
  which pushes a record: `insetsChanged`'s fourteen ints reach
  `hostRecordInsets` (`androidinsets_android.go`), `trimMemory`'s level
  `hostRecordTrimMemory` (`activitywindow_android.go`), `textEdited`'s count
  and bytes `hostRecordTextEdit` (`androidonscreenkeyboard_android.go`), and
  `rotationChanged`'s rotation `hostRecordRotation`
  (`androidorientation_android.go`).
- **host's calls into it** are C too, `hostSetKeyboardShown`, `hostOpenURL`
  and `hostRequestOrientations`, from any thread, on host's own global
  reference to the activity alive, which attach the thread to the VM for the
  call where it is not, through the VM and the method IDs kept as the
  natives are registered, for the process; none where the class is not.
- **Ported from** the gogpu fork's `GoGPUActivity.java` and its bootstrap's
  natives, the insets listener as it was, the window's size added.

## Android: the app's end and low memory

([cog on Android](https://github.com/dvoyni/cog/issues/1348);
[the app's end](https://github.com/dvoyni/cog/issues/1362))

An activity ends at its `onDestroy`, which `ANativeActivity_onCreate` sets
to C's `endActivity`, `entrypoint_android.c`: it reads the activity's
`isFinishing()` through JNI and hands it to Go's `hostEndActivity`,
`programend_android.go`. `endingProgram`, one for the process, keeps a
channel closed as `main.main` returns; the activity alive is
`currentActivity`'s, as [Android: an activity made
again](#android-an-activity-made-again) says.

- **The game ending on its own:** as `main.main` returns, on the kernel's
  main thread, host closes the channel and calls `ANativeActivity_finish`
  on the activity alive. Its `onDestroy`, finishing once `main.main`
  returned, publishes nothing and ends the process with exit 0, so the next
  launch starts a new one and runs `main.main` again: Android keeps a
  process whose activity finished, and `main.main` runs once in it.
- **A finishing the game did not ask for,** an `onDestroy` with
  `isFinishing()` before `main.main` returned, as a swipe from the recent
  apps or a task removed, records a
  forced close request, which the `Pump` reports for the window open as
  `WindowChangeCloseRequested` with `Forced`. `onDestroy` then waits, holding
  no lock, until `main.main` returns or `Config.SessionEndTimeout`, zero 5 s,
  has passed, and ends the process with exit 0 either way: a game that
  cancels the request only delays its end, as at a desktop session's end.
  With no window open, the request is dropped and the wait the same. A
  removed task's process is killed by Android itself about 1 s after the
  removal, whatever the wait (measured on the moto g06, Android 15: the
  close request came 0.76 s after the removal and the kill, "remove task",
  0.4 s after it), so the wait reaches `SessionEndTimeout` only where
  Android lets it.
- **An `onDestroy` not finishing,** an activity the system makes again,
  ends nothing.
- **Logs at the end:** before it exits, `hostEndLogs`, `logcat_android.c`,
  points fd 1 and 2 at `/dev/null`, closing the pipes' writing ends, and
  waits, at most 1 s, for the logs' thread to send what it had not read, so
  the game's last lines reach logcat.
- **Low memory:** `onLowMemory`, `hostRecordLowMemory`, records low memory,
  which the `Pump` reports as `WindowChangeLowMemory`, published as
  `platform.LowMemoryEvent`. `onTrimMemory`, which NativeActivity does not
  forward, host's Java class hands, through its `trimMemory` native, to
  `hostRecordTrimMemory`, which records low memory at
  `TRIM_MEMORY_BACKGROUND`, 40, and above; `TRIM_MEMORY_UI_HIDDEN` below it
  is the suspend, and since API 34 only those two come.

## Android: touch, back and keys

([cog on Android](https://github.com/dvoyni/cog/issues/1348); [the hardware keyboard](https://github.com/dvoyni/cog/issues/1363);
the research's
[input queue](https://github.com/dvoyni/cog/blob/research/android/plugins/host/docs/research/android.md#the-input-queue))

Android hands a NativeActivity its input through an `AInputQueue`, and holds
a device's next events until the one before is finished, so host reads it
on a thread of its own, not at the kernel's beat, where a load would hold
Android's input dispatch and lag every touch.

- **The input thread** (`inputthread_android.go`) is a goroutine locked to
  its thread with an `ALooper` of its own, started at the first
  `onInputQueueCreated` in the process and kept for it.
  `onInputQueueCreated` and `onInputQueueDestroyed`, `hostInputQueueCreated`
  and `hostInputQueueDestroyed`, hand it the queue, and nil, through a
  one-slot channel, wake its looper and wait until it attached or detached
  it, as Android may not be told of the queue after; it reads the old queue
  to its end and cancels the touch first. It looks for a queue handed at
  every return of `ALooper_pollOnce`, which may answer input where a wake
  came too.
- **Each event** is offered to the input method,
  `AInputQueue_preDispatchEvent`, which finishes the ones it takes, then
  recorded and finished at once, with the handled answer: every motion and
  every key host reports handled, back among them, so the system never
  finishes the activity on back nor on Escape, and any other key the
  system's, so the volume, media and power keys stay the phone's with no
  list.
- **A motion** is read in one C call, `readMotion`
  (`motionreading_android.c`), into package storage: its action and each of
  its first 16 pointers' ID, tool type and position in pixels, so the thread
  crosses into C a fixed number of times per event. The thread applies the
  first-finger rule, the state it needs its own: `ACTION_DOWN` of a finger
  or stylus, while none drives the pointer, starts the touch; its pointer's
  moves, where it moved, and its lift, by `ACTION_UP` or `ACTION_POINTER_UP`,
  follow it; `ACTION_CANCEL`, as a system gesture takes the touch, cancels
  it. Other fingers, other tools such as a mouse, hovers and the batched
  samples of the event's history are dropped.
- **A key** is read in one C call, `readKey` (`keyreading_android.c`), and
  placed by its scan code, its evdev code, through `evdevkeys_linux.go`'s
  table, so it keeps its place whatever the layout; one with none, as adb's
  `input keyevent` sends, or one the evdev table names no key for, by its
  key code through `androidkeys_android.go`'s table of key codes at their US
  places, `KEYCODE_BACK` as `KeyBrowserBack`. A key neither names is not
  reported. `AKEY_EVENT_ACTION_DOWN` is a press, a repeat as input tells
  from the keys held, and `_UP` a release; `ACTION_MULTIPLE` is the
  system's.
- **Text and labels** come from `KeyCharacterMap`, through JNI on the input
  thread (`keyreading_android.c`), which attaches to the VM once, as it
  starts, for its life, and deletes every local reference it makes, as it
  never returns to Java. At each press it loads the character map of the
  key's device, `KeyCharacterMap.load`, kept as a global reference and
  compared by identity: a new object is another device or a layout changed.
  While a text field is edited, as `SetEdited` sets, and neither Control
  nor Meta is held, the press types `get(keyCode, metaState)` of that map;
  a dead key's accent, `COMBINING_ACCENT` set, is kept until the next
  character, which `getDeadChar` combines with it, or each is typed where
  they do not combine, a key typing nothing, such as Shift, keeping it; a
  control character is not typed. The labels are the unshifted characters,
  a dead key's accent included, in the character map of the last full
  keyboard (`KeyCharacterMap.FULL`, but the virtual keyboard) a key was
  pressed on, or of Android's virtual keyboard, read as the thread starts,
  of the key code that keyboard's layout gives each key's place: from API
  33, `InputDevice.getKeyCodeForKeyLocation` of the place's US key code, so
  that a layout remapping places by scan code, as German gives Y's place
  `KEYCODE_Z` and minus's `KEYCODE_SLASH`, labels them `z` and `ß`; below
  33, where it answers none, and for the virtual keyboard, which moves no
  place, the US key code itself. The thread reads the characters of every key code below 256
  and composes the labels from them in Go (`recordLabels`), into package
  storage. The thread reads them anew where that map
  changes, and as `onConfigurationChanged` wakes it, as a keyboard comes or
  goes, falling back to the virtual keyboard's as `load` does for a device
  gone; where they differ it writes them to a table under a mutex and
  records a layout change, which the pump copies the table at.
- **The focus** is NativeActivity's `onWindowFocusChanged`, recorded on
  Java's thread.
- **The records** are pushed to `receivedRecords`, in order with Java's
  thread's: a touch's down, move, lift and cancel, with its position in
  pixels; a key's press and release, with its meta state; a character
  typed; a layout change; and the focus's gain and loss.
- **The pump** decodes them for the window open, once input asked for its
  changes, into the input source's (`androidinput_android.go`), which its
  next `AppendChanges` reports, allocating nothing once they have room: a
  touch's down as the pointer's `ChangePointerEnter` and `KeyMouseLeft`'s
  press, its moves, its lift as the release and `ChangePointerLeave`, each
  of `PointerKindTouch`, at the position over the scale last recorded; a
  cancel as the leave alone, input making up the release; a key's press
  and release; a character typed as `ChangeText`; a layout change as
  `ChangeLayout`, `Label` answering from the table it copied; and the focus
  as `WindowChangeFocus` and `ChangeFocus`, reported as the window opens
  where the activity has it, a loss releasing the keys held. A key's
  modifiers are those of the modifier keys host saw held, with Caps Lock
  and Num Lock from its meta state; Android's meta state tells what is held
  only at the first key after a focus gain, for modifiers held before it,
  each until a key of it is released, as a key adb sends holds none.
  `SetEditedArea` does nothing.
- **Back stays a key** at a target of 35 and above through cogship's
  manifest, `enableOnBackInvokedCallback="false"`.
- **Ported from** the gogpu fork's `inputthread_android.go`, its loop as it
  was, with the motion read in C and the first-finger rule moved onto the
  thread.

## Android: the on-screen keyboard and typing

([cog on Android](https://github.com/dvoyni/cog/issues/1348); the research's
[typed text](https://github.com/dvoyni/cog/blob/research/android/plugins/host/docs/research/android.md#typed-text-the-keyboard-and-the-insets))

NativeActivity's own `ANativeActivity_showSoftInput` types nothing: its
content view has no input connection. The keyboard types into a field of
the Java class's instead, whose edits host reports, and host binds
platform's on-screen keyboard socket over it
(`androidonscreenkeyboard_android.go`).

- **The hidden field** is an `EditText` of 1×1 pixel, added with
  `addContentView` and never drawn over, as the game draws the whole window:
  text with no suggestions, `IME_ACTION_DONE` with no extract UI and no
  full screen, so a landscape keyboard leaves the window in view. It is
  disabled and unfocusable while the keyboard is hidden, so a physical key
  brings no keyboard back to type into it.
- **`Show`** calls the class's `showKeyboard` through JNI, which posts to
  Java's main thread: the field emptied, enabled and focused, and
  `showSoftInput`. **`Hide`** calls `hideKeyboard`: `hideSoftInputFromWindow`,
  the field disabled, and `restartInput`. Each is made holding the
  activity's mutex, with the activity alive, so its `onDestroy` waits for
  the call; with a framework NativeActivity, whose class has no such method,
  `Show` answers false. Whether it is shown is kept, and an activity Android
  makes again shows it again, as [Android: an activity made
  again](#android-an-activity-made-again) says; with none alive `Show`
  answers true. Neither waits for Java's thread. The window and the field
  are not read: Android has one window, and the keyboard docks at its
  bottom.
- **An edit** is told by a `TextWatcher`, which diffs the field's text
  against what host was last told, in Java, by UTF-16 units stepped back off
  a surrogate pair: the code points after the common start deleted, then the
  rest inserted, as UTF-8, through `textEdited(int deleted, byte[]
  inserted)`, so Go copies bytes and builds no string. Del in the empty
  field, which edits nothing of it, deletes what the game's field held
  before the keyboard was shown: one. The action key does nothing, and
  keeps the keyboard shown, which the field's own action would hide.
- **The records:** `hostRecordTextEdit` pushes, on Java's main thread, a
  `KeyBackspace` press and release for each code point deleted, then a
  typed character for each one inserted, a byte that is no UTF-8 as
  `utf8.RuneError`. The pump decodes them for the window open into the
  input source's changes, `ChangeKey` and `ChangeText`, allocating nothing.
- **The covered area** is the keyboard's bottom inset as the pump last
  decoded it, with the window open then, under a mutex of its own
  (`coveredareastate_android.go`), since platform calls `CoveredArea` on
  any thread: a band up from the window's bottom, empty for a window not
  open, and once the keyboard is hidden.
- **Ported from** the gogpu fork's `GoGPUActivity.java`, its field, show and
  hide as they were, with the diff moved from Go to Java, as SDL does it,
  and the action key no longer reported.

## Android: assets and the data path

([cog on Android](https://github.com/dvoyni/cog/issues/1348);
[assets and data](https://github.com/dvoyni/cog/issues/1351))

host's public Android-only subpackage, `plugins/host/android`, holds the
activity's state for platform's filesystems, whose `_android.go` files call
it, so no Android code is in `libs/plugin` or `filesystems` beyond those
calls.

- **The state** is recorded by `hostAndroidRecordActivity`, the
  subpackage's C, `android/activity_android.c`, which the entry point calls
  at the first `ANativeActivity_onCreate`, before `main.main` starts, and
  which host's blank import of the subpackage links in. It is its own JNI
  global reference to the application context's Java `AssetManager`, not
  the activity's, so it outlives every activity Android makes again, and
  the `AAssetManager` over it; the
  APK's path, `getPackageCodePath`; and a copy of the internal data path,
  `getFilesDir`, which the activity frees as it goes. Every JNI call is C;
  the rest is Go through cgo.
- **`AssetFS`** answers the APK's assets, every file under `assets/` at its
  path there, as an `fs.FS` that also lists and stats: its names, sizes and
  listings read once, at the first call, from the APK's zip directory with
  `archive/zip`, the folders made from the names, as cogship writes no
  folder entries; and a file's bytes through `AAssetManager_open`, read and
  sought with `AAsset_read` and `AAsset_seek64`. Nothing changes the index
  after, so the FS is safe for concurrent use. The index is plain Go, beside
  the Android files, so its tests run on the desktop.
- **`DataPath`** answers the internal data path,
  `/data/user/0/<id>/files`, private to the app and kept across its restarts
  and updates, against which `filesystems.NewWriteFS` resolves a relative
  folder and refuses an absolute one.
- **Where no activity started the program**, as a library loaded otherwise
  than by NativeActivity, both answer an error saying so; neither panics.
- **Checked on the device** with a game that opens no window: uidemo's
  pictures decode from the APK's assets, a nested folder lists and walks,
  `NewWriteFS("saves")` writes under the data path and keeps its files across
  a restart and a reinstall, and an absolute folder is refused.

## Android: an activity made again

([cog on Android](https://github.com/dvoyni/cog/issues/1348);
[recreation](https://github.com/dvoyni/cog/issues/1361))

Android never unloads the game's library, so an activity it destroys and
makes again while the process lives, as at "Don't keep activities", calls
`ANativeActivity_onCreate` again in the same process, which starts nothing.
To the game it is a trip to the background and back: the old activity's
stop and the loss of its native window, the new one's start and its
native window, the window never closed and `main.main` not run again.

- **Kept for the process,** from the first `onCreate` to the process's end:
  the records and the input thread; the VM and the Java class's natives and
  method IDs (`hostactivity_android.c`); the data path and the asset
  manager, taken from the application context
  ([Android: assets and the data path](#android-assets-and-the-data-path)).
  The input queue, the insets and the window come through their own
  callbacks.
- **Swapped per activity** (`currentactivity_android.go`):
  `currentActivity`, one for the process, holds the activity alive under
  its own mutex, as `nativeActivity` (`nativeactivity_android.go`): its
  `ANativeActivity`, which a finish is made on, and host's own global
  reference to its Java object, which the JNI calls are made on.
  `hostKeepActivity` swaps it in at every `ANativeActivity_onCreate`,
  letting go of one still alive, and `hostEndActivity` takes it out at its
  `onDestroy`, if it is still the one alive, deleting the reference.
  Every call into the activity is made under that mutex, so `onDestroy`
  waits for it, and waits for nothing else.
- **A call while none lives** is held and made on the next activity at its
  `onCreate`: `main.main` returning finishes it, as [Android: the app's end
  and low memory](#android-the-apps-end-and-low-memory) says, and each URL
  opened is opened on it, a failure logged; `Open` itself answers nil, as
  the kernel's thread never waits for Java's.
- **The screen kept on** is kept for every activity too, and set on each at
  its `onCreate`, before its window is shown, as [The device kept
  awake](#the-device-kept-awake) says.
- **The requests host made** are kept for every activity: the on-screen
  keyboard shown and the orientations asked. An `onDestroy` not finishing
  records the activity's end, and every `onCreate` the activity made, the
  first asking nothing as the game has not run. The `Pump` decodes the end
  into a covered area of zero, until the next activity's insets, and the
  activity made into the requests made again on it,
  on the kernel's main thread, where `showKeyboard` posts to Java's after
  the activity's `onCreate`, which has made the hidden field by then; it
  reports neither.
- **Checked on the moto g06:** `always_finish_activities` put through
  `settings` does not reach Android 15's activity manager, which reads it
  only as it boots, so the device check turns "Don't keep activities" on
  as the developer option does, by `IActivityManager.setAlwaysFinish`
  through `service call`. Then going home destroys the activity, and
  coming back makes another in the same process: the game sees an
  ordinary trip, its native handle emptied and a new one, and no second
  start. The swap is also checked by records, a destroy and a create fed as
  Java's thread pushes them, against an activity that records host's
  calls.

## The device kept awake

([host on Android: keep the screen on while the game's activity is shown](https://github.com/dvoyni/cog/issues/1404))

host binds platform's `DeviceSleepSocket` on every system with a type of
the system's own, over the plugin, and keeps the device awake from the
first `ProcessEvents`, on the main thread, as SDL keeps it by default,
unless platform's `Config.AllowDeviceSleep` allows its sleep. Its stop lets
the device sleep again.

- **Windows** (`win32devicesleep_windows.go`): the main thread requires the
  display with `SetThreadExecutionState(ES_CONTINUOUS |
  ES_DISPLAY_REQUIRED)`, which keeps the display on and the screensaver
  off for the process, a window shown or not, and `ES_CONTINUOUS` alone
  lets them follow the idle timeout. The state is the thread's, so the
  main thread, which every kernel's plugin shares, requires the display
  while any plugin keeps the device awake, as `awakePlugins` lists them,
  each taken out at its stop. The call resolves the Win32 calls itself,
  since the pump may run before the start task, and starts no window
  system.
- **macOS** (`appkitdevicesleep_darwin.go`): the process holds IOKit's
  `PreventUserIdleDisplaySleep` assertion, made with
  `IOPMAssertionCreateWithName` at `kIOPMAssertionLevelOn`, named for the
  process, as its menu is, by `NSProcessInfo`'s `processName`, and "playing
  a game", and ended with `IOPMAssertionRelease`,
  each plugin its own. IOKit is loaded with AppKit, and the names are
  `NSString`s, toll-free bridged to the `CFStringRef`s IOKit takes.
- **Linux, both window systems** (`linuxscreensaver_linux.go`): the
  session's screensaver is inhibited over D-Bus,
  `org.freedesktop.ScreenSaver.Inhibit(application, "Playing a game")` on
  the session bus, which KDE, GNOME, Xfce and others serve, by the D-Bus
  client's `ScreenSaverInhibition` (`internal/dbus/screensaverinhibition.go`) on a
  connection of its own: the call is sent without waiting, the pump reads
  the cookie it answers, polling the connection until it does, and the inhibition ends with `UnInhibit(cookie)`
  and the connection's close, which also ends one the session has yet to
  answer, and one the process dies holding. A session with no bus, or no
  such service, refuses it, and the window system's own way alone keeps
  the device awake. host asks it beside the window system's way, not
  before it as SDL does, so no answer has to be waited for.
- **Wayland** (`waylanddevicesleep_linux.go`): where the compositor offers
  `idle-inhibit-unstable-v1`, every window's surface gets a
  `zwp_idle_inhibitor_v1` as it opens, or as the device is first kept
  awake, destroyed before the surface, which keeps the screen awake while
  the surface is visible.
- **X11** (`x11devicesleep_linux.go`): the server's screensaver is
  suspended with MIT-SCREEN-SAVER's `Suspend`, from 1.1, for as long as the
  connection lives, and reset with the core `ForceScreenSaver(Reset)` at
  the pump after it is suspended and every 30 s after that, as SDL resets
  it.
  MIT-SCREEN-SAVER is negotiated with the other extensions at 1.1.
- **Android** (`androiddevicesleep_android.go`): the activity's window
  keeps the screen on, `AWINDOW_FLAG_KEEP_SCREEN_ON` through
  `ANativeActivity_setWindowFlags`, which posts `getWindow().setFlags()` to
  Java's main thread from any thread, with no Java class. `currentActivity`
  keeps whether the screen is kept on and sets the flag on the activity
  alive and on each activity made after, at `hostKeepActivity`, before its
  window is shown, as [Android: an activity made
  again](#android-an-activity-made-again) says. The screen stays on while
  the window is shown, and sleeps as usual once the activity is in the
  background or the phone is locked.
- **Tests:** the suite's `TheDeviceIsKeptAwakeUnlessTheGameAllowsItsSleep`
  checks it kept awake with a window open, no longer once the kernel quits,
  and never with `AllowDeviceSleep`. Windows' driver reads the main
  thread's execution state, `SetThreadExecutionState(0)` changing nothing,
  and macOS's `pmset -g assertions` for the process; no client can read
  back a Wayland inhibitor or an X11 suspend, so their drivers answer what
  the plugin asked, and Android's answers `Unsupported`, androidtest reading
  `KEEP_SCREEN_ON` among the game's window's flags in `dumpsys window`, the
  first activity's and one made again. The D-Bus inhibition and the X11
  requests are unit-tested in `internal/dbus` and `internal/x11`.

## The operating system

([the OperatingSystem resource](https://github.com/dvoyni/cog/issues/1355))

host binds platform's `OperatingSystemSocket` in `Init` with
`operatingSystem` (`operatingsystem.go`), which answers the system the
plugin is built for and what `Init` read of its version and device, the
same for the whole run, from any goroutine.

- **The name comes from the build's tags,** one file per system, each with
  the name as a constant and the call that reads the version:

  | File | Built for | `Name()` | `Version()` | `DeviceModel()`, `DeviceManufacturer()` |
  |---|---|---|---|---|
  | `operatingsystem_windows.go` | Windows | `"windows"` | `RtlGetVersion`'s major, minor and build, `10.0.26100`, the true version where `GetVersionEx` answers the manifest's | `""` |
  | `operatingsystem_darwin.go` | macOS, `darwin && !ios` | `"macos"` | the sysctl `kern.osproductversion`, `14.5` | `""` |
  | `operatingsystem_linux.go` | Linux, `linux && !android` | `"linux"` | `uname`'s release, `6.8.0-45-generic`, since distributions share no version of their own | `""` |
  | `operatingsystem_android.go` | Android | `"android"` | the system property `ro.build.version.release`, `15` | `ro.product.model` and `ro.product.manufacturer`, `moto g06` and `motorola`, which `Build.MODEL` and `Build.MANUFACTURER` read too |

- **Two constraints keep a system out of another's file.** Go builds
  `_linux` files for `GOOS=android` and `_darwin` files for `GOOS=ios`;
  without `!android` and `!ios` Android would answer `"linux"`, and iOS
  `"macos"`, with no error to show it. iOS has no file of its own, so an
  iOS build fails on the name missing. `TestEachSystemBuildsItsOwnOperatingSystemNameFileAlone`
  reads the package's files for each system with `go/build`, as `go list` would, and checks it.
- **Read once, at `Init`.** None of them changes while the process runs, and
  each is a call or two, so the binding keeps the strings and answers them
  from any goroutine with no lock. A version that cannot be read is `""`.
- **No cgo on the desktop.** Windows's call goes through
  `golang.org/x/sys/windows`, macOS's sysctl and Linux's `uname` through
  `golang.org/x/sys/unix`; Android's properties through cgo's
  `__system_property_get`, in its `_android` file, as `AGENT-RULES.md`
  asks.
- **A plugin listed after host overrides it** with a `BindSocket` of its
  own, handed host's binding, as steamworkshop overrides the URL opener.

## Changes beside the plugin

- **gfx** ([hidden windows](https://github.com/dvoyni/cog/issues/1277)):
  `presentFramebuffers` presents a framebuffer only if its window is open and
  not hidden as its entry requests, and otherwise discards it. Present takes
  `Read[*WindowManager]` and the pump `Write`, so no present follows an
  applied hide, on every system. gfx's design and its tests say so.
- **platform:**
  - `CloseRequestedEvent`'s doc says a quit the system asks for is a close
    request on every open window
    ([quit](https://github.com/dvoyni/cog/issues/1271)). Its glossary gains
    **Close request** and **Decorations**.
  - The shared suite, `platformtest`
    ([the suite](https://github.com/dvoyni/cog/issues/1267)), described
    under [Testing](#testing).
  - `Config.AllowDeviceSleep` and `DeviceSleepSocket`, which host binds
    on every system, and the suite's test of it with its driver's
    `DeviceKeptAwake`
    ([#1404](https://github.com/dvoyni/cog/issues/1404)), as [The device
    kept awake](#the-device-kept-awake) says.
- **input:** its glossary gains **Input method**, with its candidates and
  preedit.
- **wgpunative:** its window tests list host in place of sdl3.
- **sdl3 was removed** ([removing sdl3](https://github.com/dvoyni/cog/issues/1279))
  in the change where host passed `platformtest` on Windows,
  macOS, X11 and Wayland in CI, with no deprecation, since no release
  carried sdl3. Until then sdl3 ran the suite as the reference. With it went:
  - `sdl3-linux.yml`;
  - `SDL_VIDEO_DRIVER`.
- **Docs:**
  - host gets a guide: listing it, its `Config`, that it ships
    nothing, and the Linux system libraries a player needs.
  - wgpunative's guide and readme are rewritten for shipping wgpu-native
    alone. They keep signing and notarizing, and the `.app` packaging
    carries only wgpu-native's dylib in `Contents/Frameworks`.
  - platform's, input's, steamworkshop's and the root's docs, and
    `libs/desktop/AGENTS.md`, name host where they name sdl3.
  - sdl3's `gogpu-tests.md` became `platformtest`'s
    [coverage doc](../../platform/platformtest/docs/coverage.md).

## Documented limits

- **Inside a Flatpak sandbox the session's screensaver may stay on:** host
  asks `org.freedesktop.ScreenSaver`, not the desktop portal's
  `org.freedesktop.portal.Inhibit`, which SDL asks inside a sandbox, where
  a sandbox lets the portal through alone. Wayland's idle inhibitor still
  keeps a shown window's screen awake, and X11's suspend the server's own
  screensaver alone.
- **Frozen frames:** a Windows modal loop or a macOS live resize freezes the
  frame while a window is dragged or resized
  ([its own task](https://github.com/dvoyni/cog/issues/1218)).
- **Allocations:**
  - Wayland input events allocate 3 times each, until purego#562 is
    released.
  - A Wayland keymap allocates as it is read, at start and as the
    compositor sends another; a switch between its layouts does not.
  - Looking for the IME on Linux allocates, as a field starts being edited,
    or its window gets the keyboard's focus back while no IME answered.
  - macOS window events, the content view's cursor rects as AppKit asks
    for them anew, the keyboard layout's notification, and IME methods
    allocate 1 to 4 times each, and a ⌘ chord no menu item takes once as
    it goes down and once as it goes up, taken by the window delegate's Go
    `keyDown:` and `keyUp:`. A key while a macOS field is edited makes
    about 27 allocations with an input method, and calls one or two of the
    methods, 1 to 4 allocations, with a keyboard layout.
  - A macOS warp allocates once, and so does a lock as it comes in force,
    since it warps the cursor to the middle of the window.
  - An X11 cursor shape allocates the first time it is shown, as its theme
    file is read, and the theme is made again, allocating, as the root's
    `RESOURCE_MANAGER` changes.
- **Wayland tells no minimize,** so a minimized window keeps its size there.
- **A locked cursor on Windows and X11 moves by relative motion alone:** a
  mouse that reports where it is rather than how it moved, as under a remote
  desktop or in some virtual machines, or a tablet, gives a locked window no
  motion. On X11 which pointers report where they are is read as the lock
  comes in force, so a device switched to during a lock is taken as it was.
- **X11 cursor themes** changed while the game runs show for the shapes not
  shown yet: a shape's cursor is made once.
- **X11 and Wayland choice:**
  - Compositors without `fifo-v1` run over XWayland by default: GNOME before
    48 (Ubuntu 24.04), Sway, Weston and WSLg. On GNOME at a fractional scale
    such a window is drawn at 1x and stretched.
  - A forced Wayland without `fifo-v1` may stall a hidden or covered window's
    frames, which is unverified.
- **Bare windows on Wayland:** a compositor that offers `xdg-decoration` but
  answers `client_side` leaves the window without decorations, libdecor
  installed or not, since libdecor runs only where `xdg-decoration` is
  missing; so does a session with neither XWayland nor libdecor.
- **The Linux IME:**
  - Candidates on Wayland sit by the field only under GNOME Shell or Fcitx's
    kimpanel.
  - Over text-input-v3, the preedit goes undrawn.
  - IMEs that speak only XIM, Fcitx 4 among them, are not reached.
  - Under WSLg only a Linux IME commits.
- **macOS:**
  - Where a macOS lacks `mouseConfinementRect`, a Confined request reads
    Normal in force.
  - The HIServices cursors on macOS 13 and 14 are unverified.
  - That press-and-hold's menu calls none of the text input client's
    methods for Escape and the other keys it takes, which are then no keys,
    is checked by hand alone: no test opens the menu.
  - A binary started by a process with no terminal in front may stay behind
    other windows.
- **Wayland repeats** land up to one beat late, since they are counted at
  the pump.
- **The windows' icon on Linux** is the one cogship lays beside the
  executable, read by the executable's name: a build cogship did not ship,
  or an executable renamed, shows the system's. Wayland compositors without
  `xdg-toplevel-icon`, such as GNOME's, show the icon of the desktop
  entry the app ID names only once it is installed, under
  `share/applications`, with the icons under `share/icons`.
- **Wayland's theme cursors** take their theme from `XCURSOR_THEME` and
  `XCURSOR_SIZE`, not the desktop portal's settings, and show an animated
  cursor's first image.
- **Scrolls are in lines,** and **touch and pen drive the mouse,** with no
  pointer kind.
- **A session end is held for at most `SessionEndTimeout`,** and so is
  Android's finishing the game did not ask for, before the process ends.
- **Android kills a removed task about 1 s after its removal:** a swipe
  from the recent apps gives the game well under `SessionEndTimeout`, about
  0.4 s after its forced close request on the moto g06, before Android
  kills the process whatever host holds.
- **Android's `time.Local` is fixed at launch:** a change of the zone's
  offset while the game runs, as summer time begins, is not followed.
- **Android's window takes nothing its entry asks but its orientations:**
  its title, size, fullscreen and hiding have no counterpart, nor has the
  cursor.
- **Android's half turn may give its safe area a `Pump` after its
  orientation:** the Java class tells the rotation and the insets one
  after the other, and a `Pump` between them reports the orientation
  alone.
- **Android opens a URL asked while no activity lives on the next:**
  between an activity's end and the one Android makes again, `Open`
  answers nil and the URL opens as the next is made, a failure then
  logged, as the kernel's thread never waits for Java's.
- **Android takes touch, back and keyboards alone:** its one window draws,
  at the activity's size and density, survives a trip to the background,
  and takes the first finger or stylus as touch, back as `KeyBrowserBack`, a
  keyboard's keys, text and labels, and the on-screen keyboard's edits as
  typed text and `KeyBackspace`; other fingers and a mouse reach no game
  until
  [cog on Android](https://github.com/dvoyni/cog/issues/1348) builds them.
- **Android's on-screen keyboard composes nothing:** its edits reach the
  game as they change the hidden field, so a word a layout composes arrives
  letter by letter and its rewrite as Backspaces and new text, with no
  preedit. The action key does nothing, and a keyboard the player closes,
  with back or its own key, is not told: the field stays edited.
- **Android 10 may tell a turn's safe area twice:** API 29 tells insets
  without their window's size, so one told before the turn's size gives a
  passing safe area of the old size.
- **Android before 13 labels a key moved by scan code by its US place:**
  below API 33, which has no `InputDevice.getKeyCodeForKeyLocation`, a
  key's label is read through its place's US key code, so a layout that
  remaps places by scan code, as German swaps Y and Z and puts ß on minus,
  labels them `y`, `z` and `-` while they type `z`, `y` and `ß`; a key the
  layout keeps by key code, as German's `ö` on semicolon, is labelled
  right.
- **Android's labels follow the last keyboard typed on:** they are read
  from the character map of the last full keyboard a key was pressed on,
  so with one attached they are the virtual keyboard's, US, until its first
  key, and a layout changed in the settings, which no callback NativeActivity
  forwards tells, is read at the keyboard's next key.
- **Android takes the native window back after 2 s:** a surface not
  released 2 s after Android took its window back is logged and left to
  wgpu as the window goes.
- **Android's `os.Exit` ends before the last lines reach logcat:** the
  logs' thread sends what fd 1 and 2 get, and a process ending by
  `os.Exit`, as `log.Fatal` and a test binary end it, may end before the
  thread sent its last lines, as Go gives no hook at it; `main.main`'s
  return and an `onDestroy` send them first. Android may also start an
  activity in front again once its process ended so, as it did for the
  test binary on the moto g06 (measured for
  [#1387](https://github.com/dvoyni/cog/issues/1387)).

## Testing

([the suite](https://github.com/dvoyni/cog/issues/1267),
[CI](https://github.com/dvoyni/cog/issues/1278))

A good test drives the plugin as a game does and checks what platform and
input publish, never the plugin's own state. The seams, highest first:

1. **`platformtest`, the shared suite**, in `plugins/platform/platformtest`:
   - **What it covers:** platform's window, URL, operating system and
     device sleep seams and input's keyboard and mouse socket. It owns what the tests need of the main thread.
   - **How a plugin runs it:** each window plugin's own test runs it through
     a `Driver` it implements. sdl3 ran it as the reference until removed,
     and host runs it since.
   - **Its coverage:** [platformtest's coverage](../../platform/platformtest/docs/coverage.md)
     lists each of the gogpu plugin's behaviour tests with the test of the
     suite, of host or of wgpunative that covers it, or the
     documented limit in its place.
   - **The `Driver`** speaks cog's types (`platform.Window`, `input.Key`,
     window-space points) and has three parts:
     - **start:** the plugin and its `Config`;
     - **making what the system sends:** the user's close, focus, minimize
       and restore, keys with their modifiers and repeats, pointer motion,
       crossings, buttons and the wheel, committed text, and a layout change;
     - **reading what the system shows:** title, shown, the cursor shown,
       whether text input is on and its area, the expected window system,
       and whether the device is kept awake.
   - **Unsupported events:** a "make" method may answer unsupported with a
     reason, and the test then skips saying why.
   - **A plugin built in stages:** its driver, a `StagedDriver`, answers
     for each of the suite's tests why the plugin cannot pass it yet, naming
     the change that builds it, and the suite skips that test saying so, as
     host's does on macOS and Wayland until each system's tickets
     are in.
   - **Allocation-free making:** the driver's "make" methods build events
     into buffers prepared beforehand.
   - **host's driver** makes a real event where the system makes
     one unattended, and otherwise feeds an event shaped as the system's
     into the plugin's own decoder:

     | System | Real events | Events fed to the decoder |
     |---|---|---|
     | Windows | `WM_SYSCOMMAND`/`SC_CLOSE`, `ShowWindow(SW_MINIMIZE)`, `ActivateKeyboardLayout` | messages through the `WndProc` |
     | X11 | `SendEvent` of `WM_DELETE_WINDOW` and of keys, which a hidden window takes from no keyboard, `setxkbmap` and `XkbLatchLockState` for a layout switch, XTEST on Xvfb | wire-format events |
     | Wayland | none, since no client can inject input | the dispatcher's handlers called with made-up arguments |
     | macOS | an `NSEvent` posted with `postEvent:atStart:`, its characters set through its `CGEvent`, `performClose:`, `miniaturize:` and `orderFront:`, `TISSelectInputSource` | the focus, through the window delegate's `windowDidBecomeKey:` and `windowDidResignKey:`; an input method, its `setMarkedText:` and `insertText:`, or nothing for a key it consumes, sent from `interpretKeyEvents:` of a subclass the content view is made of for the test, which leaves the keys it does not take to the text input system |
     | Android | none, since a test cannot drive its own activity | records pushed as Java's main thread and the input thread push them: keys with their meta state, a button as the first finger's touch, motion as its move, a leave as its cancel, the focus, a forced close request and typed text |

     On Android the suite runs on a device, the test binary being the game
     `cogship -test` launches ([#1387](https://github.com/dvoyni/cog/issues/1387)),
     its activity alive. The driver first waits for what the activity's
     launch tells, until it has its native window and the focus and no
     record came for half a second, so a test's pumps decode what it makes
     alone; it gives the focus back at a test's start where the test before
     took it, the activity's focus being the process's. It answers
     unsupported for a minimize, the wheel, a layout switch, the pointer
     entering or moving with no finger down, a modifier in force whose key
     it did not press, which host reads from the keys held, and every read
     of what the system shows but the window system; and it skips, as a
     `StagedDriver`, the tests needing a second window, a size asked, a
     monitor, the cursor or a mouse, limits below. host's own Android tests
     in package `host` run there too, each beginning as though no activity
     had told anything, and leaving the activity as the pump knew it.

     macOS gives the key to no window of an application it does not
     activate, and may not activate a binary started unattended, so the
     focus is fed: the driver posts an application-defined `NSEvent` with
     `postEvent:atStart:`, which a local monitor of the application's events
     turns into the delegate's call as the pump hands the event to
     `sendEvent:`, so it falls after the keys posted before it, as AppKit
     tells a change of the key window while it handles an event. It is not
     performed on the main thread's run loop: `nextEventMatchingMask:` runs
     the run loop before it answers an event posted behind another still
     pending, such as AppKit's own activation, so a focus loss performed
     there was told before the key going down posted ahead of it (cog#1354).
     A switch of the layout returns once the system told the application of
     it, the run loop run meanwhile: the system serves the input sources in
     a process of its own, which tells of a change seconds after the call on
     a busy machine, and selects another layout where it disables the one
     selected, or had not enabled it yet as it was selected, so the switch
     enables German, selects it once that was told, and selects it again
     where the system selected another; switching back selects the layout
     before, and disables German, each once told (cog#1354).

     A restore is `orderFront:`, which restores the window at once, not
     `deminiaturize:`, whose restore waits on the Dock's animation, which
     GitHub's macOS runner never finished for a window minimized while
     hidden. A window restored for real takes the focus
     where the application is active. A key the driver posts without ⌘ types
     nothing, carrying a function key's character no key binding names, and
     committed text is a key going down of a code no key has, typing the
     text, which the text input system commits as the pump hands it the key.

     On Wayland, committed text is text-input-v3's `commit_string` and
     `done`, which a compositor sends only once the plugin found no IME on
     the bus: the driver lets the plugin's lookup settle first, and answers
     unsupported where an IME answers, whose commits no client can make. A
     key made on Wayland types its keymap's character where no IME holds
     it, so the test of typed text, which expects the text made alone, skips
     where the compositor sends a keymap, as WSLg's does, and the test of the
     labels skips where it sends none, as headless weston's and Mutter's do.

   - **The allocation gates:**
     - `testing.AllocsPerRun` gates fail above zero for the idle pump, a pump
       through a burst of keys, pointer events and text, and `ProcessInput`
       over them. Benchmarks report ns/op and allocs/op beside them.
     - The Wayland input gate skips until purego#562 is released, and so
       does the macOS burst, made while a field is edited, where its key and
       its text call the text input client's Go methods.
     - On Android the burst is what the driver makes of it, the keys, the
       touch for the click and the text, its 9 events of input's each pump.
   - **What moved into it:** every sdl3 test that asserted only through
     platform's and input's API. Tests about sdl3 itself went with it.
2. **The Linux start order:** the pure choice function, every case and
   fallback.
3. **`internal/xkb`:** the keymap and Compose readers against the keymaps
   and Compose files the research compared with libxkbcommon.
4. **`internal/dbus`:** the client against a real session bus under
   `dbus-run-session` where CI has one, with its own allocation gate.
5. **gfx's skipped present:** through gfx's own recording-adapter tests.
6. **A quit on macOS,** outside the suite, whose `Driver` makes no quit:
   ⌘Q posted with `postEvent:atStart:` for the main menu to take, and a
   logout's quit Apple event sent with `AESendMessage` to the test binary,
   run again as a game, which AppKit terminates.

7. **Real events on Android,** `plugins/host/androidtest`, run on the PC
   and skipped, saying so, where adb sees no device. It ships its test
   game, `testdata/game`, which prints a line for each event platform and
   input publish and acts on a few keys, with cogship, installs it, drives
   it over adb and reads its lines from logcat, each check launching it
   afresh:
   - a tap's enter, press, release and leave, as touch, where it touched;
   - back as `KeyBrowserBack`, the game kept in front;
   - home and return: the 0x0 resize, the native handle emptied and the
     suspend; the resume, a new handle and the size;
   - `am send-trim-memory` at `BACKGROUND`, in the background, as
     `LowMemoryEvent`;
   - `input text` into the hidden field, the on-screen keyboard shown, as
     typed text;
   - `input keyevent`'s keys, with no scan code, at their US places, and
     the volume keys reporting nothing;
   - a quarter turn through `user_rotation`, auto-rotate off, as one
     orientation, the resize with the sizes swapped and the safe area, and
     a half turn as the orientation reversed and the safe area, no resize;
   - the game's window keeping the screen on, `KEEP_SCREEN_ON` among its
     flags in `dumpsys window`;
   - "Don't keep activities" and a return, as [Android: an activity made
     again](#android-an-activity-made-again) says, the activity made again
     keeping the screen on too, skipped where the device makes no activity
     again;
   - the task removed through `cmd activity stack remove`, as a forced
     close request, the game's end and its process gone;
   - the game closing its window and terminating, its process gone, and a
     launch starting it in a new one.

   It puts back the rotation, "Don't keep activities" and the music volume
   it changes, and uninstalls the game at its end. Its device is the moto
   g06: Android 15, a Mali-G52 MC2, 1640×720 at 60 Hz and a density of
   280.

**What needs a person at the keyboard:** an IME's composition and
candidates, dead keys, Compose, press-and-hold, and ⌘Q and ⌘H. Typing
through them is checked by hand. On Android, by eye on the device: the safe
area's pixels, no black frame after a return, a hardware keyboard's places,
a German layout's labels and text, a dead key, Shift and Ctrl.

**CI** (`.github/workflows/test.yml`):

- **windows-latest and macos-latest:** the whole module. Focus and a real
  minimize run there where the system allows them.
- **ubuntu-latest:**
  - the main run under `xvfb-run`, with X11 picked since `DISPLAY` is set;
  - a step running `host` and `platformtest` under Xvfb with
    openbox, so minimize, fullscreen and focus run on X11;
  - a headless weston step, outside `xvfb-run`, so Wayland is picked
    unforced, with libdecor and its Cairo plugin installed. It runs
    `host`, `platformtest` and wgpunative;
  - a `mutter --headless --wayland --virtual-monitor 1280x720` step running
    `host` and `platformtest`, for libdecor's GTK plugin,
    `cursor-shape`, fractional scale and text-input-v3.
- **arm64:** `ubuntu-24.04-arm` (Xvfb and weston) and `windows-11-arm` jobs
  run `host`, `platformtest` and wgpunative.
- **Builds** are checked at `CGO_ENABLED=0` and `1`.
- **Android:** an ubuntu-latest job builds and vets host, wgpunative,
  platform and its filesystems for android/arm64 with cgo, the runner's NDK's
  clang as `CC` and `CXX`; another rebuilds host's `classes.dex` from its
  Java source, failing where it differs from the committed one. No device
  runs in CI: host's tests, the suite among them, and androidtest's checks
  run on the moto g06 by hand before a change to host's Android code is
  handed over: host's through cogship built for the machine, `go build -o
  cogship.exe ./libs/plugin/cmd/cogship`, then `GOOS=android GOARCH=arm64
  ./cogship.exe -test ./plugins/host`, and the checks with `ANDROID_HOME`
  set, `go test ./plugins/host/androidtest`.

## Research

Each system's calls, measurements and sources:

- [Win32](https://github.com/dvoyni/cog/blob/research/native-windows/plugins/platform/docs/research/native-windows.md)
- [AppKit](https://github.com/dvoyni/cog/blob/research/native-macos/plugins/platform/docs/research/native-macos.md), with its section *Measured on a Mac* and the probes beside it
- [X11](https://github.com/dvoyni/cog/blob/research/native-x11/plugins/platform/docs/research/native-x11.md)
- [Wayland](https://github.com/dvoyni/cog/blob/research/native-wayland/plugins/platform/docs/research/native-wayland.md)
- [The Linux keyboard and the IME](https://github.com/dvoyni/cog/blob/research/native-linux-keyboard/plugins/platform/docs/research/native-linux-keyboard.md)
- SDL3's own drivers, `src/video/windows`, `cocoa`, `x11` and `wayland`, at
  [release-3.4.22](https://github.com/libsdl-org/SDL/tree/release-3.4.22),
  as the reference for each behaviour.

## Out of scope

- **iOS and the browser:** their own maps
  ([iOS](https://github.com/dvoyni/cog/issues/1216),
  [the browser](https://github.com/dvoyni/cog/issues/1217)).
- **On Android:** GLES, API 28 and older, and 32-bit devices; a store
  release, an App Bundle and release signing; gamepad play; IME
  composition, gestures beyond the first finger and ui's long press;
  touch latency, [measured once cog draws
  there](https://github.com/dvoyni/cog/issues/1364); an emulator in CI,
  [its own issue](https://github.com/dvoyni/cog/issues/1360).
- **What cog never took from SDL:** clipboard, dialogs, menus beyond what a
  macOS app must have, drag and drop, printing, gamepads.
- **cgo on the desktop,** GLES and 32-bit targets. **The GPU side:**
  wgpunative stays as it is.
- **Scrolls in points:** input's seam carries lines.
- **Preedit drawn by ui:** it would need input's seam to carry the preedit.
- **Drawing through a modal loop or a live resize:**
  [its own task](https://github.com/dvoyni/cog/issues/1218).
- **Overriding config from the command line:**
  [its own feature](https://github.com/dvoyni/cog/issues/1276).
- **Replacing purego:** possible if
  [golang/go#81450](https://github.com/golang/go/issues/81450), cgo without
  a C toolchain, is accepted and released.
- **Retiring the gogpu plugin:** its own change, which removed it after.
