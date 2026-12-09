# host: guide

How a game runs on the host plugin, beside
[wgpunative](../../wgpunative/docs/README.md), on Windows, Linux (X11 and
Wayland) and macOS, and what a player's system needs for it. The design
behind it is in [`design.md`](design.md). It assumes the
[platform](../../platform/docs/README.md) and
[input](../../input/docs/README.md) guides. How a game ships, with each
command, is in [wgpunative's guide](../../wgpunative/docs/README.md#shipping).

- [Listing the plugins](#listing-the-plugins)
- [Configuring](#configuring)
- [Nothing shipped](#nothing-shipped)
- [What a player's system needs](#what-a-players-system-needs)
- [X11 or Wayland](#x11-or-wayland)
- [The windows' icon on Linux](#the-windows-icon-on-linux)
- [Text fields and the input method](#text-fields-and-the-input-method)
- [Quitting](#quitting)
- [Opening a URL](#opening-a-url)
- [The operating system](#the-operating-system)
- [On Android](#on-android)
- [Limits](#limits)

## Listing the plugins

A game lists `host` for its windows, keys and mouse, and
`wgpunative` for the GPU, and spawns its kernel from the main thread. A
complete program, opening one window, with the game's own plugins left to
follow wgpunative:

```go
package main

import (
	"fmt"
	"os"
	"runtime"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/host"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/wgpunative"
)

// Every window and input call is made on the main thread, which
// LockOSThread keeps for main.
func init() { runtime.LockOSThread() }

func main() {
	s := kernel.NewSupervisor(nil)
	config := map[kernel.PluginName]any{
		metronome.PluginName: &metronome.Config{Tracks: []metronome.Track{
			metronome.NewTrack[gfx.RenderEvent]("render", metronome.Variable()),
		}},
		host.PluginName: &host.Config{
			MainWindow: platform.WindowEntry{Title: "My game", Size: platform.Size{Width: 1280, Height: 720}},
		},
	}
	if _, err := s.Spawn(config, runtime.GOMAXPROCS(0),
		platform.NewPlugin(),
		metronome.NewPlugin(),
		input.NewPlugin(),
		gfx.NewPlugin(),
		host.NewPlugin(),
		wgpunative.NewPlugin(),
		// the game's own plugins
	); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	for s.WaitMainThread() {
		s.TickMainThread()
	}
}
```

[cog's README](../../../README.md#hello-world) gives a game's own plugin,
which draws and quits once its window is closed.

- **Order.** host comes after platform, whose `WindowManager` its
  `Init` opens the main window in, and input is listed too, before or after
  it, since host binds input's keyboard and mouse. wgpunative comes
  after gfx, whose `Tasks` its `Init` pins.
- **Main thread.** Every window, input and input method call is made on the
  main thread, on every system: macOS requires it. host starts and
  stops the system from tasks of its own pinned there, and makes every other
  call from platform's `ProcessEvents` and input's `ProcessInput`, which
  their plugins pin. Spawning from another goroutine is not checked.
- **From gogpu.** A game that listed the gogpu plugin, since removed, keeps
  its code as it is; its plugin list and config change:

  | gogpu's | host's and wgpunative's |
  |---|---|
  | `gogpu.NewPlugin()` | `host.NewPlugin()`, `wgpunative.NewPlugin()` |
  | `gogpu.Config.MainWindow` | `host.Config.MainWindow` |
  | `gogpu.Config.Backend`, `HardwareAdapterOnly` | `wgpunative.Config.Backend`, `HardwareAdapterOnly` |

## Configuring

The plugin's part of the kernel's config is a `*host.Config`. No
environment variable overrides any of it.

- **`MainWindow`:** the window opened at start, as a `platform.WindowEntry`.
  Zero opens none; the game opens its windows through `platform.WindowManager`.
- **`LinuxWindowSystem`:** `LinuxWindowSystemX11` or
  `LinuxWindowSystemWayland` forces that window system on Linux, to test
  either or to work around a broken compositor. The zero value,
  `LinuxWindowSystemAuto`, picks by the start order, as
  [X11 or Wayland](#x11-or-wayland) says. Windows, macOS and Android ignore it.
- **`PlainLinuxDecorations`:** where a Wayland compositor draws no
  decorations, as GNOME's does, libdecor draws the title bar, borders and
  close button, with its GTK plugin by default, in the desktop's own style.
  Set it to keep GTK out of the game's process: libdecor then draws them
  with its Cairo plugin, plainer.
- **`InputMethodTimeout`:** on Linux, how long a key is held for an input
  method's answer before it goes through as though the input method never
  saw it, and the input method counts as gone until the next text field.
  Zero is 200 ms.
- **`SessionEndTimeout`:** on Windows and macOS, how long a logout, restart
  or shutdown is held for the game to end, as [Quitting](#quitting) says,
  and on Android how long a swipe from the recent apps is, as
  [On Android](#on-android) says. Zero is 5 s.

wgpunative's `Config` is its own:
[wgpunative's guide](../../wgpunative/docs/README.md#configuring).

## Nothing shipped

host is written in Go against each system's own API, with no cgo on the
desktop, and every library it loads is the system's:

| System | What it calls | Through |
|---|---|---|
| Windows | Win32: `user32`, `imm32`, `shcore`, `kernel32`, `shell32`, `ole32` | `syscall` |
| macOS | AppKit, Foundation, QuartzCore, CoreGraphics, Carbon, CoreServices, CoreFoundation and `libobjc` | purego |
| Linux, X11 | the X11 wire protocol over its socket, and `libX11.so.6` for wgpu-native's surface alone | Go, and purego |
| Linux, Wayland | `libwayland-client.so.0`, optionally `libdecor-0.so.0` and `libwayland-cursor.so.0` | purego |
| Android | `libandroid`, `liblog` and `libdl`, and Java through JNI | cgo |

Keymaps, Compose and the D-Bus client of the Linux input methods are Go
too. So `go run`, `go test` and CI find nothing for it, and a shipped game
carries nothing for it: its folder or `.app` holds the executable and
wgpu-native alone, as
[wgpunative's guide](../../wgpunative/docs/README.md#shipping) lays out. A
build at `CGO_ENABLED=0` for Windows, Linux or macOS, on amd64 or arm64,
cross-compiles from any of them. On Android alone host carries a file of
its own, its Java class compiled, `classes.dex`, which cogship packs into
the APK: the game's machine needs no Java compiler for it.

## What a player's system needs

- **Windows:** Windows 10 or later, Go's floor, with nothing installed.
- **macOS:** macOS 13 or later, Go's floor, with nothing installed.
- **Android:** Android 10, API 29, or later on arm64, with nothing
  installed.
- **Linux:** an X11 or a Wayland session, and the libraries below, which a
  desktop distribution installs with its session. The Debian and Ubuntu
  packages are named; other distributions name theirs alike.

  | Library | Package | Needed |
  |---|---|---|
  | `libX11.so.6` | `libx11-6` | under X11, XWayland included: the one Xlib `Display*` wgpu-native makes its surface on. Nothing else calls Xlib |
  | `libwayland-client.so.0` | `libwayland-client0` | under Wayland |
  | `libdecor-0.so.0`, with a plugin | `libdecor-0-0`, `libdecor-0-plugin-1-gtk` or `libdecor-0-plugin-1-cairo` | under Wayland where the compositor draws no decorations: GNOME, Weston and WSLg. Without it a game picks X11 there, or runs bare where it is forced onto Wayland |
  | `libwayland-cursor.so.0` | `libwayland-cursor0` | under Wayland where the compositor lacks `cursor-shape-v1`, for the theme's cursors |

  libxkbcommon is not needed: the keymaps are read in Go. An input method,
  IBus or Fcitx 5, and the screensaver host keeps off, are reached over the
  session's D-Bus where they run, with no library of their own. wgpu-native's own needs, glibc and a Vulkan driver,
  are in [wgpunative's guide](../../wgpunative/docs/README.md#shipping).

## X11 or Wayland

On Linux the plugin's `Init` picks the window system it runs over, unless
`Config.LinuxWindowSystem` forces one:

1. **Wayland** when `WAYLAND_DISPLAY` is set and a compositor answers there,
   offering `fifo-v1`, and either offering `xdg-decoration` or the system's
   libdecor loads;
2. otherwise **X11** through `DISPLAY`, XWayland included;
3. otherwise Wayland, where a compositor answers.

So GNOME before 48, Sway, Weston and WSLg run over XWayland unless Wayland
is forced. A window system forced but missing fails the spawn, naming it, and
so does a session with neither:

```
kernel: plugin "host" failed to init: host: Config.LinuxWindowSystem forces Wayland, which is missing: WAYLAND_DISPLAY is not set
kernel: plugin "host" failed to init: host: no window system: WAYLAND_DISPLAY is not set, and DISPLAY is not set
```

gfx gets each window's native handle with the window system it names, so
wgpunative builds the surface that system needs. Windows keep their
decorations on both: the compositor's through `xdg-decoration` where it
grants them, libdecor's where it draws none, and the window manager's on X11.

## The windows' icon on Linux

A game shipped by [cogship](../../../libs/plugin/cmd/cogship/README.md)
for Linux carries its icon beside the executable, under `icons/hicolor/`,
with a desktop entry named after the executable, `<executable>.desktop`.
host reads the icon at start and gives it to every window: on X11 in
`_NET_WM_ICON`, and on Wayland through `xdg-toplevel-icon-v1` where the
compositor offers it, as KWin does. Each window is known by the
executable's file name, its app ID on Wayland and its `WM_CLASS` on X11,
which the desktop matches the desktop entry by. A Wayland compositor
without `xdg-toplevel-icon`, as GNOME's, shows the entry's icon once the
entry and the icons are installed, as a package or a launcher installs
them, under `share/applications` and `share/icons`. A game run with
`go run`, or renamed, has the system's icon.

## Text fields and the input method

Text input is on in a window only while a text field is edited there, which
[ui](../../ui/docs/README.md) tells input, and input tells host. So
an input method never catches gameplay keys: W moves the player rather than
start a composition. While a field is edited, its area places the input
method's candidates beside it, and the input method draws the letters being
composed itself. Committed text arrives as input's text, a character at a
time, from an input method, dead keys or Compose alike. Key hints follow the
layout: input's labels change as soon as the player switches layout, on
every system.

- **Windows:** the system's input methods, through IMM.
- **macOS:** the system's input methods, and press-and-hold's accented
  letters. A key the input method takes, into a composition or as
  press-and-hold's menu takes it, the Return committing a composition and
  the Escape closing the menu included, reaches the game as no key, as on
  Windows, so a field does not take that Return for its submit or that
  Escape for its cancel.
- **Linux:** IBus or Fcitx 5 wherever one answers on the session's D-Bus or
  its portal, on X11 and Wayland alike; otherwise, on Wayland, the
  compositor's `text-input-v3`; otherwise the keymap's dead keys and the
  locale's Compose file with `~/.XCompose`, read in Go. An input method
  that does not answer within `InputMethodTimeout` lets the keys it holds
  through.

## Quitting

A quit the system asks for reaches the game as platform's
`CloseRequestedEvent`, once on each open window, so the code written for
the close box handles it. A request no handler cancels closes its window,
and the last window's close terminates the application, so a game that
handles none quits.

- **A player's quit can be refused.** On macOS, ⌘Q and the Dock's Quit ask
  to close every window, unforced, and quit nothing themselves: the game
  quits as the windows close, or refuses by setting the requests' `Cancel`.
- **A session end cannot be refused.** On a logout, restart or shutdown, on
  Windows and macOS, the plugin asks to close every window, the requests
  `Forced`, and holds the session until the windows have closed, as they do
  when the game terminates, or `Config.SessionEndTimeout` has passed, so a
  game gets a moment to save: a cancel only delays it. Then the session
  proceeds; on macOS the process ends there.
- **X11 and Wayland send no quit:** a session end closes each window, which
  is the user's close of it.
- Signals are left to Go and the game.

## Opening a URL

A game opens a URL through platform's `URLOpener`, as
[platform's guide](../../platform/docs/README.md#opening-a-url) shows,
host opening it with the system's own command, `rundll32`, `open`
or `xdg-open`, and on Android through `Intent.ACTION_VIEW`, answering an
error where no app on the phone takes the URL, as
[Limits](#limits) says of one opened while Android makes the activity again.

## The operating system

A game reads the system it runs on through platform's `OperatingSystem`, as
[platform's guide](../../platform/docs/README.md#the-operating-system)
shows. host answers it from how the game was built, and the version and the
device as the system told them when the plugin started:

| System | `Name()` | `Version()`, for example | `DeviceModel()`, `DeviceManufacturer()` |
|---|---|---|---|
| Windows | `"windows"` | `10.0.26100` | `""` |
| macOS | `"macos"` | `14.5` | `""` |
| Linux | `"linux"` | the kernel's release, `6.8.0-45-generic` | `""` |
| Android | `"android"` | `15` | `moto g06`, `motorola` |

A plugin listed after host may answer otherwise, handed host's answers.

## The device kept awake

host keeps the device awake while the game runs, from platform's first
pump until the plugin stops, so a player reading or watching an AI's turn
without touching anything sees no display sleep, no screensaver and, on a
phone, no suspend. A game that would rather leave the system's idle timeout
as for any app sets platform's `Config.AllowDeviceSleep`, as
[platform's guide](../../platform/docs/README.md#the-device-kept-awake)
shows. host does it as SDL does:

| System | How |
|---|---|
| Windows | `SetThreadExecutionState` with `ES_DISPLAY_REQUIRED`, kept with `ES_CONTINUOUS` on the main thread, a window shown or not |
| macOS | IOKit's `PreventUserIdleDisplaySleep` assertion, which `pmset -g assertions` lists as the process's name and "playing a game" |
| Linux | `org.freedesktop.ScreenSaver`'s `Inhibit` on the session's D-Bus, which KDE, GNOME, Xfce and others serve, as the executable's name and "Playing a game"; under Wayland also an `idle-inhibit-unstable-v1` inhibitor on every window, which keeps the screen awake while the window is visible, where the compositor offers it; under X11 also the server's screensaver suspended with MIT-SCREEN-SAVER and reset every 30 s |
| Android | `FLAG_KEEP_SCREEN_ON` on the activity's window, so the screen stays on while the game is shown and sleeps as usual once it goes home or the phone is locked |

## On Android

A game built into an APK by
[cogship](../../../libs/plugin/cmd/cogship/README.md#building-an-android-apk)
starts with host, which runs its `main.main` on a thread of its own, its
main thread, as the activity is first made, and once only in the process.

- **Logs:** what the game prints reaches logcat under the tag `CogLog`,
  stdout at INFO and stderr at WARN, Go's panics and the `log` package
  included. A line over 4000 bytes is cut into pieces of at most 4000:

  ```sh
  adb logcat -s CogLog
  ```

- **Launch arguments:** the launch intent's string-array extra `cog.args`
  follows the process's first argument, `gojni`, in `os.Args`, so the
  game's own flags work from `am start`, separated by commas:

  ```sh
  adb shell am start -n com.example.mygame/com.dvoyni.cog.HostActivity --esa cog.args -internal,-mcp
  ```

- **The window:** a game has one window, the activity's, full screen. It
  opens with an empty native handle and a zero size; its handle and its
  size come as Android gives the activity its window, and every turn of the
  phone is a resize. Its scale is the phone's density over 160, 1.75 at
  280 dpi.

- **Turns:** a turn of the phone is no relaunch. `platform.OrientationEvent`
  says which way the display faces, once as the window opens and on every
  turn, before the turn's `platform.ResizeEvent` and
  `platform.SafeAreaEvent`: a quarter turn gives the three, the sizes
  swapped, and a half turn, such as landscape to reversed landscape, the
  orientation with `Reversed` changed and the safe area. The APK's
  manifest gives the orientations at launch, as cogship's
  `-android-orientation` sets them, and `SetOrientations` changes them,
  within the player's rotation lock:

  ```go
  manager.Get().SetOrientations(window, platform.OrientationFlagLandscape)
  ```

- **The safe area:** `platform.SafeAreaEvent` gives the part of the window
  clear of the display cutout and the visible system bars, such as a
  phone's notch and its navigation bar, once as the window opens and again
  as it changes, such as on a turn, which gives one resize and one safe
  area.

- **The background:** going home or locking the phone, the game sees its
  window resized to 0x0, its native handle emptied, as gfx releases its
  surface, and `platform.ApplicationSuspendedEvent`; coming back,
  `platform.ApplicationResumedEvent`, a new handle and the window's size. A
  trip to the recent apps only pauses the game, which keeps its window and
  is told nothing.

- **An activity made again:** where Android destroys the activity and makes
  another while the process lives, as "Don't keep activities" may, the game
  sees the same trip to the background and back, its `main.main` not run
  again: the on-screen keyboard it showed and the orientations it asked are
  asked again of the new activity, which keeps the screen on as the first
  did, and a URL opened while none lives opens on it.

- **The end:** when the game's `main.main` returns, as it does once the
  game terminates, host finishes the activity and the process ends, so the
  next launch starts the game afresh. A swipe from the recent apps is a
  `platform.CloseRequestedEvent` with `Forced` set: the game saves then,
  and the process ends once `main.main` returns or
  `Config.SessionEndTimeout` has passed, whatever the game does, or sooner,
  as [Limits](#limits) says. A process Android kills in the background is
  told nothing: a game saves at its suspend.

- **Low memory:** `platform.LowMemoryEvent` comes as Android warns that it
  is short of memory: at `onLowMemory`, and at `onTrimMemory` from
  `TRIM_MEMORY_BACKGROUND`, as `adb shell am send-trim-memory
  com.example.mygame BACKGROUND` sends it to a game in the background,
  Android refusing that level for one in front.

- **Touch and back:** the first finger or stylus on the screen drives the
  window's pointer as touch, its `input.PointerKindTouch`: it enters and
  presses `KeyMouseLeft` where it touches, moves, and releases and leaves
  where it lifts, so a button made for a mouse takes a tap; a system
  gesture taking it leaves, the press released. Other fingers are dropped.
  Back is `input.KeyBrowserBack`, and leaves the app open: the game decides
  what it does. The volume keys and every key cog names none for stay the
  phone's.

- **A keyboard:** a USB or Bluetooth keyboard's keys reach the game by
  their place, as on the desktop, whatever the layout, with Shift, Control,
  Alt and Meta as modifiers, and its typed text, dead keys included, while
  a text field is edited; keys `adb shell input keyevent` sends, which have
  no place, are taken at their US places. Labels are the layout's of the
  last keyboard typed on, or Android's virtual keyboard's before any, and
  `input.LayoutChangedEvent` comes as they change. Pulling down the
  notifications takes the window's focus, which releases the keys held.

- **The on-screen keyboard:** platform's `OnScreenKeyboard.Show` shows the
  phone's keyboard, docked at the window's bottom whatever the field, and
  answers true; `Hide` hides it. What the player types arrives as
  `input.TextEvent`s, and a deletion as `input.KeyBackspace`'s press and
  release, each character deleted one, however the keyboard made the edit,
  so a field reads it as it reads a desktop keyboard. `CoveredArea` answers
  the band the keyboard covers at the window's bottom, which ui keeps the
  edited field clear of. The keyboard proposes no words, and its action key,
  ✓ or Done, does nothing.

- **The temporary folder and the zone:** `os.TempDir` is the app's cache
  folder, and `time.Local` the phone's time zone at launch, which Go alone
  leaves at `/data/local/tmp`, which an app cannot write, and UTC.
- **Files:** platform's `filesystems.NewResourceFS` reads the APK's assets,
  every plugin's resource files, and `filesystems.NewWriteFS` keeps a
  relative folder under the app's private data, both through host's
  subpackage `plugins/host/android`, as
  [platform's guide](../../platform/docs/README.md#on-android) says.

## Limits

What host does not do, or does otherwise, on the desktop.
wgpunative's are in [its guide](../../wgpunative/docs/README.md#limits).

- **A Windows modal loop or a macOS live resize freezes the frame** while a
  window is moved or resized, or its window menu is open on Windows: the
  kernel's beats stop until the drag ends, and keys held as it begins are
  released. Drawing through it is
  [its own task](https://github.com/dvoyni/cog/issues/1218). Linux has no
  such loop.
- **Some input allocates.** The pump and the input path allocate nothing,
  but for these:
  - Wayland input events, 3 times each, until
    [purego#562](https://github.com/dvoyni/cog/issues/1274) is released.
  - A Wayland keymap as it is read, at start and as the compositor sends
    another; a switch between its layouts does not.
  - Looking for the input method on Linux, as a field starts being edited,
    or as its window gets the keyboard's focus back while no input method
    answered.
  - macOS window events, the cursor rects AppKit asks for anew, the
    keyboard layout's notification and the input method's calls, 1 to 4
    times each. A key while a macOS field is edited makes about 27 with an
    input method, and 1 to 4 with a keyboard layout. A ⌘ chord no menu item
    takes, such as ⌘S, makes 1 as it goes down and 1 as it goes up.
  - A macOS warp, once, and so a lock as it comes in force, since it warps
    the cursor to the middle of the window.
  - An X11 cursor shape the first time it is shown, as its theme file is
    read, and the theme again as the root's `RESOURCE_MANAGER` changes.
- **Wayland tells no minimize,** so a minimized window keeps its size there.
- **A locked cursor on Windows and X11 moves by relative motion alone:** a
  mouse that reports where it is rather than how it moved, as under a remote
  desktop or in some virtual machines, or a tablet, gives a locked window no
  motion. On X11 which pointers report where they are is read as the lock
  comes in force, so a device switched to during a lock is taken as it was.
- **X11 with no window manager,** such as a bare Xvfb, applies no
  fullscreen and minimizes nothing.
- **An X11 cursor theme changed while the game runs** shows only for the
  shapes not shown yet: a shape's cursor is made once.
- **X11 or Wayland:**
  - Compositors without `fifo-v1` run over XWayland by default: GNOME before
    48, as on Ubuntu 24.04, Sway, Weston and WSLg. On GNOME at a fractional
    scale such a window is drawn at 1x and stretched.
  - A Wayland forced where the compositor lacks `fifo-v1` may stall a hidden
    or covered window's frames, which is unverified.
- **Bare windows on Wayland:** a compositor that offers `xdg-decoration` but
  answers `client_side` leaves the window without decorations, libdecor
  installed or not, since libdecor runs only where `xdg-decoration` is
  missing; so does a session with neither XWayland nor libdecor.
- **The Linux input method:**
  - Its candidates sit by the field on Wayland only under GNOME Shell or
    Fcitx's kimpanel.
  - Over `text-input-v3`, the letters being composed go undrawn.
  - Input methods that speak only XIM, Fcitx 4 among them, are not reached.
  - Under WSLg only a Linux input method commits.
- **Inside a Flatpak sandbox the session's screensaver may stay on:** host
  asks `org.freedesktop.ScreenSaver`, not the desktop portal's `Inhibit`,
  which a sandbox lets through in its place. Wayland's idle inhibitor still
  keeps a shown window's screen awake, and X11's suspend the server's own
  screensaver alone.
- **The windows' icon on Linux** is cogship's, read by the executable's
  name: `go run` or an executable renamed shows the system's, and GNOME on
  Wayland shows it only once the desktop entry and the icons are
  installed.
- **Wayland repeats** land up to one beat late, since they are counted at
  the pump.
- **macOS:**
  - A Confined request reads Normal in force where macOS lacks
    `mouseConfinementRect`; macOS 26 has it.
  - The resize cursors on macOS 13 and 14 are unverified.
  - Escape closing press-and-hold's menu of accents reaches the game as no
    key as far as a hand check shows: no test opens the menu.
  - A binary started by a process with no terminal in front may stay behind
    other windows, and while covered Metal answers its frames Occluded,
    which gfx skips, until it is brought forward. A shipped game runs as an
    `.app`, which comes forward, and a run from a terminal comes forward too.
- **Scrolls are in lines,** and **touch and pen drive the mouse,** with no
  pointer kind.
- **A session end is held for at most `SessionEndTimeout`,** and so is
  Android's swipe from the recent apps, before the process ends.
- **Android kills a swiped-away game about 1 s after the swipe:** the
  game's forced close request leaves it well under `SessionEndTimeout`,
  about 0.4 s on a moto g06, before Android kills the process: a game saves
  at its suspend, and at the request only what it can at once.
- **No desktop suspends or resumes a game,** and there is no on-screen
  keyboard on the desktop: platform's `OnScreenKeyboard.Show` answers false
  there.
- **Android's `time.Local` is fixed at launch:** its offset is the phone's
  as the game started, so a game running as summer time begins keeps the
  old offset.
- **Android's window takes nothing its entry asks but its orientations:**
  the game's one window is the activity's, full screen at the phone's size
  and density, whatever its title, size, fullscreen and hiding; there is no
  cursor.
- **Android's half turn may give its safe area a beat after its
  orientation:** the `platform.OrientationEvent` comes first, and the
  `platform.SafeAreaEvent` from the same pump or the next.
- **Android opens a URL asked while it remakes the activity on the next
  one:** an `Open` between an activity's end and the next answers nil and
  opens the URL as the next one is made, logging where no app takes it.
- **Android takes touch, back and keyboards alone:** host on Android opens
  the one window, draws in it, survives a trip to the background and takes
  the first finger, back, a keyboard and the on-screen keyboard's typing, as
  [On Android](#on-android) says, but other fingers and a mouse reach no
  game, until
  [cog on Android](https://github.com/dvoyni/cog/issues/1348) builds them.
- **Android's on-screen keyboard composes nothing:** a word the keyboard
  composes, as some layouts do, arrives letter by letter as it is typed, and
  a rewrite of it as Backspaces and the new text; there is no preedit. Its
  action key does nothing, and a keyboard the player closes leaves the field
  edited until the game ends the edit.
- **Android 10 may tell a turn's safe area twice:** on API 29 a turn can
  give a passing `platform.SafeAreaEvent` for the old size before the one
  for the new size.
- **Android before 13 labels some keys by their US place:** on Android 12
  and older, a key a layout moves, as German swaps Y and Z and puts ß on
  minus, is labelled as on a US keyboard, `y`, `z` and `-`, though it types
  the layout's character; a key the layout only prints another character
  on, as German's `ö`, is labelled right.
- **Android's labels follow the last keyboard typed on:** with a keyboard
  attached, the labels are the virtual keyboard's, US, until a key of it is
  pressed, and a change of its layout in the settings shows at its next
  key.
- **Android takes the native window back after 2 s:** a surface the game
  has not released 2 s after Android took its window back, such as one a
  frame longer than that still draws into, is logged and lost as the window
  goes.
- **Android may lose the last lines before `os.Exit`:** what the game
  prints just before `os.Exit`, as `log.Fatal` calls it, may not reach
  logcat, and Android may start the game again where it was in front. A
  game that ends by returning from `main` loses nothing.
- **iOS and the browser are not this plugin's:** they are their own maps,
  [iOS](https://github.com/dvoyni/cog/issues/1216) and
  [the browser](https://github.com/dvoyni/cog/issues/1217). cog runs on
  neither until those are built.
