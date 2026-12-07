# gogpu: design

`github.com/dvoyni/cog/plugins/gogpu` is the plugin that implements
[gfx](../../gfx/docs/design.md), [platform](../../platform/docs/design.md) and
[input](../../input/docs/design.md)'s keyboard and mouse over our
[gogpu fork](https://github.com/dvoyni/gogpu). It binds gfx's backend seam, platform's window seam and
input's keyboard and mouse seam, and drives gogpu through `HostLoop` from the
kernel's own main-thread tick: gogpu's `App.Run`, its render thread and
its `OnDraw` never run. gfx keeps its handle tables, frame chain, surfaces,
capture and recovery; the plugin passes each call through to gogpu's own
windows, surfaces and device.

Status: being built: gfx gets gogpu's adapter and device, with the features
and limits it asks for or the software adapter, windows open and close
through platform, the user's close reported and the main window opened at
start, each window's resizes, scale and focus reported, keys labelled in the
current layout, and its changes reported, the pointer's moves,
enter and leave and buttons, scroll and typed text reported, a locked
cursor's motion as its delta,
each window's cursor shape, mode and position set, each beat acquires and
presents every shown window's framebuffer, encoders record render passes that clear, finish and submit, buffers are
created, written and mapped, textures are created and written, with views
and samplers, shader modules, bind group layouts, bind groups and pipeline
layouts are created, render and compute pipelines draw and dispatch, over
explicit layouts or ones reflected, their vertex buffers checked against
the inputs reflected, a module's bindings are reflected by name, buffers
and textures are copied into buffers, a
captured frame is drawn offscreen, then onto the window, a device lost at acquire,
present or submit answers gfx's `ErrDeviceLost` and is replaced, its windows
kept, with every other device call
or command answering an error naming it, `libs/shader` preprocesses shaders
and `libs/shaderreflection` reflects them. The
decisions come from the
[gogpu map](https://github.com/dvoyni/cog/issues/611); each section links
the ticket that holds its detail. The loop API it rests on, `HostLoop`, was
built on the [loop map](https://github.com/dvoyni/cog/issues/612) and is in
the fork's `main`. The vocabulary is in [`CONTEXT.md`](../CONTEXT.md).

## Constraints

- **One plugin, both halves.** It binds `gfx.BackendSocket`,
  `platform.WindowsSocket` and `input.KeyboardMouseSocket`, because the
  windows it opens are the ones whose surfaces gfx draws to and whose keyboard
  and mouse input reads. It binds all three always, so a kernel that lists it
  lists gfx, platform and input. It binds `platform.URLSocket` too.
- **gfx is not reworked for it.** gfx stays a mirror of wgpu with its own
  frame chain. The plugin adapts gogpu to gfx's seam, not the other way
  round ([where the seam between gfx and gogpu sits](https://github.com/dvoyni/cog/issues/712)).
- **Imports:** kernel, gfx, platform, input, `libs/desktop`, `libs/shader`,
  `libs/shaderreflection`, which imports our naga fork, and our gogpu and wgpu
  forks, at the commits cog's `go.mod` requires. Its own files import the
  fork's `gogpu` package as `host`, for what hosts the windows and the
  device.
- **Targets:** macOS on Metal, Windows on Vulkan and DX12, Linux on Vulkan
  over X11 and Wayland, and Android on Vulkan: arm64, API 29 and later, the
  game built with cgo as the shared library a NativeActivity loads, since
  the fork's bootstrap is C. Never GL: its context is bound to one thread.
- **The application spawns from the main thread,** as the kernel's documented
  `main` does. `HostLoop` requires it, and it is documented, not checked. On
  Android the main thread is the one the fork's bootstrap runs `main.main`
  on, a goroutine locked to a thread of its own, not Android's UI thread.
- **Fork changes go upstream.** Every change the plugin needs in the fork,
  goffi, wgpu or naga is proposed upstream as a PR. Until they merge, the plugin
  builds against the forks.

## Shape

([gogpu plugin: its module, start, backend choice, device recovery and tests](https://github.com/dvoyni/cog/issues/715))

| Type | Kind | What it is |
|---|---|---|
| `Plugin` | plugin, `gogpu.NewPlugin()` | Listed after gfx and platform. Implements `kernel.Plugin` alone, and holds what its sockets share: the `HostLoop`, the windows open, and what the next `Pump` and `AppendChanges` report. Its `Init` binds the four sockets to the types below, each over the plugin, and pins gfx's surface tasks. |
| `instance` | `gfx.BackendSocket` | Starts the `HostLoop` at gfx's adapter request and stops it at its release. |
| `windowSystem` | `platform.WindowsSocket` | Opens, changes and closes the `HostLoop`'s windows, and pumps their events. |
| `inputSource` | `input.KeyboardMouseSocket` | Reports the input and the focus changes the window system's windows report to it. What input tells it of the text fields edited it ignores: the windows keep the system's own text input. |
| `onScreenKeyboard` | `platform.OnScreenKeyboardSocket` | Opens and closes the fork's keyboard of each window, which Android alone has, under the fork's `GoGPUActivity`, and answers the area it covers, from its insets: on Windows, macOS and Linux `Show` answers false, as it always has, and the area is empty. |
| `urlOpener` | `platform.URLSocket` | Opens a URL: with the system's own command, through `libs/desktop`, on Windows, macOS and Linux (`urlopener.go`), and with an `Intent.ACTION_VIEW` through JNI on Android built with cgo (`urlopener_android.go`). It shares nothing with the plugin, so it holds no reference to it. |
| `Config` | config, `*gogpu.Config` | `Backend`, overriding gogpu's choice per OS; `MainWindow`, the window platform opens at start. |
| `shader` | library `libs/shader` | The WGSL preprocessor gfx's backends share: `#include`, `#define`, `#const`, `#if`, and the hoisting of `enable`, `requires` and `diagnostic`. |
| `shaderreflection` | library `libs/shaderreflection` | The reflection over naga gfx's backends share: a module's entry points, the bindings each uses and the layouts WebGPU's "auto" builds of them, a vertex entry point's inputs, and its bindings by name, as the sections below say. |

The package is `plugins/gogpu`. Cog's `go.mod` requires our forks,
`dvoyni/gogpu`, `dvoyni/wgpu` and `dvoyni/goffi`, each at a commit pushed to it.

## Start and the device

([what gogpu's HostLoop needs to start](https://github.com/dvoyni/cog/issues/713),
[the plugin's start](https://github.com/dvoyni/cog/issues/715))

- **`HostLoop.Start` runs lazily,** at the first backend call: gfx's
  `RequestAdapter`, from gfx's `Start`, on the goroutine that called `Spawn`,
  which is main.
- **It starts with no window and no device.** The fork's `Start` brings up
  the platform manager, the instance and the adapter with no surface. gfx's
  `RequestDevice`, right after, calls the fork's `HostLoop.RequestDevice`,
  which requests the device; on Vulkan, DX12 and Metal it needs no surface.
  Windows come later, from platform's `Open`
  ([gogpu plugin: gfx gets gogpu's adapter and device](https://github.com/dvoyni/cog/issues/743)).
- **The adapter's options reach gogpu's `Config`** at `Start`:
  `PowerPreference` by cast, and `ForceFallbackAdapter`, for wgpu's software
  adapter.
- **A machine with no GPU falls back to the software adapter.** Where the
  fork's `Start` answers wgpu's `ErrNoHardwareAdapter` and the fallback was
  not forced, the plugin starts a fresh `App` and `HostLoop` with
  `ForceFallbackAdapter`, unless `Config.HardwareAdapterOnly` is set. Since
  wgpu v0.35 the software backend is offered only to an instance that asks
  for it, where before wgpu fell back to it by itself
  ([CI: no adapter on GPU-less runners](https://github.com/dvoyni/cog/issues/1169)).
  The plugin falls back rather than the tests asking for it or CI installing
  a driver, because a game on a machine with no GPU needs the same: it runs,
  slowly, and can read `DeviceType` `gfx.DeviceTypeCPU` from `AdapterInfo`,
  as it did before wgpu v0.35. The plugin's tests then cover the default
  path on CI's GPU-less runners as they did before.
- **The device's reach `HostLoop.RequestDevice`:**
  - `RequiredFeatures` by cast; gogpu's feature bits are gfx's
    `FeatureFlags`.
  - `RequiredLimits` field by field, the fields gfx's `Limits` lacks taken
    from the adapter's own: ray tracing's, push constants' and the like,
    which gfx never uses, and which Metal reports as zero, below WebGPU's
    defaults. gfx passes WebGPU's defaults explicitly, since wgpu's zero
    means the adapter's full limits.
  - The fork checks the required features and limits against the adapter
    before it requests the device, since Vulkan and Metal ignore them and
    DX12 checks only features.
- **The backend** is gogpu's default on each OS, GL excluded: Metal on macOS
  and Vulkan elsewhere. `Config.Backend` overrides it; there is no
  environment variable, and tests set the field.
- **The adapter answers** gogpu's `Info`, `Features` and `Limits`; the device
  answers what was requested.
- **Objects go straight to the device.** Buffers, textures, pipelines and the
  rest are created on the `*wgpu.Device` gogpu provides, from gfx's workers.
  wgpu's device is safe from many goroutines, and `HostLoop`'s frame calls
  touch only gogpu's own objects.
- **The adapter's queue can present.** A surface-less Vulkan adapter picks
  its graphics queue without checking presentation, so the first surface
  configured confirms it: Vulkan's configure fails with wgpu's
  `ErrSurfaceDeviceMismatch` when the queue cannot present to it.

## The main thread

([how gfx's calls reach the main thread](https://github.com/dvoyni/cog/issues/708),
[which surface calls each OS requires on the main thread](https://github.com/dvoyni/cog/issues/710),
[where the seam sits](https://github.com/dvoyni/cog/issues/712))

gfx pins nothing. The plugin is listed after gfx and platform, reads
`gfx.Tasks` in its `Init`, and pins with `configurator.PinToMainThread` only
what `HostLoop` or the OS requires:

| gfx task | macOS / Metal | Windows / Vulkan | Windows / DX12 | Linux and Android |
|---|---|---|---|---|
| `AcquireFramebuffers` | pinned | pinned | pinned | pinned |
| `PresentFramebuffers` | pinned | pinned | pinned | pinned |
| `ConfigureSurfaces` | — | pinned | pinned | — |
| `ReleaseSurface`, and the release `Stop` schedules | — | pinned | — | — |
| `CreateSurface` | — | — | — | — |
| `RecoverDevice` | pinned | pinned | pinned | pinned |
| `ReleaseDevice` | pinned | pinned | pinned | pinned |

- **Acquire and present are pinned everywhere** because they go through
  `HostLoop.BeginFrame` and `EndFrame`, which run on the thread that called
  `Start` and span a macOS autorelease pool.
- **Windows needs the rest** because Vulkan's swapchain calls and DXGI may
  send messages to the window, and cog's main thread pumps only inside
  platform's `ProcessEvents`. DX12's acquire and release are unclear and stay
  unpinned until a run on Windows shows they send a message.
- **The surfaces of windows still open at shutdown** are released by a task
  gfx schedules as platform stops, a sixth field of `gfx.Tasks`, since `Destroy` runs
  off the main thread
  ([gfx: the surfaces of windows still open are released by a task Stop schedules](https://github.com/dvoyni/cog/issues/711)).
- **Device recovery** is a task in `gfx.Tasks` too, pinned on every OS
  ([gfx: device recovery is a task in gfx.Tasks, for a backend to pin](https://github.com/dvoyni/cog/issues/716)).
- **The device's release** is a task gfx schedules as platform stops, after the
  surfaces', pinned on every OS: it releases the instance, whose `Release`
  stops the `HostLoop`, which must run on the main thread, and macOS crashes
  when it does not. A `Start` that fails at the device is released by gfx's
  `Destroy`, which then runs on `Spawn`'s goroutine, main
  ([gogpu plugin: gfx gets gogpu's adapter and device](https://github.com/dvoyni/cog/issues/743)).

## Windows

([gogpu platform half: what the fork lacks](https://github.com/dvoyni/cog/issues/718),
[which platform gaps are closed now](https://github.com/dvoyni/cog/issues/719))

- **`Open`** creates the window and its surface through the fork's one method
  that opens any window, the first included: hidden until shown, its
  fullscreen applied by the fork itself on macOS and Windows, which ignore it
  at creation. It reports the window open from the next `Pump`. Its
  `NativeHandle` names the window system alone: Windows, macOS, or on Linux
  X11 where `DISPLAY` is set and `WAYLAND_DISPLAY` is not and Wayland
  otherwise, as the fork chooses, which tells no choice of its own.
  `Display` and `Window` stay 0, since gfx's surface is gogpu's own. On
  Android the system is none until platform names Android's
  ([NativeHandle](https://github.com/dvoyni/cog/issues/1195)).
- **`Change`** applies what differs between two entries through the fork's
  per-window setters: title, size, fullscreen and visibility. It shows the
  window first and hides it last, and leaves fullscreen before resizing and
  enters it after, since gogpu ignores a size while the window is fullscreen.
  The size reaches a window only while it is not fullscreen, and again as it
  leaves fullscreen, so a size asked while fullscreen applies then. A zero
  width or height leaves the size as it is
  ([gogpu plugin: window changes: title, size, fullscreen and visibility](https://github.com/dvoyni/cog/issues/755)).
- **The cursor:** `SetCursor`, `SetCursorPosition` and `EffectiveCursorMode`
  through the per-window cursor shape, mode and position, the mode answered
  as the one in force: Normal while the window lacks the focus or the system
  refused the mode, and on Wayland until the pointer is over the window,
  where the compositor puts a lock in force. `SetCursor` sets the mode first
  and the shape after, since X11 gives a window its parent's cursor when a
  lock is released. A shape converts by cast, a hidden cursor is gogpu's
  `CursorNone`, and a mode maps by a table, since gogpu orders Locked before
  Confined.
  `SetCursorPosition` answers gogpu's error where the system refuses, as
  Wayland does unless the cursor is locked
  ([gogpu plugin: the cursor: shape, mode, position and the mode in force](https://github.com/dvoyni/cog/issues/756)).
- **`MonitorMetrics`** answers the size and the monitor's own scale the
  fork's `Window.MonitorMetrics` found, read as the window opens and again
  each time the fork's `Window.SetOnMonitorChange` calls, and kept per
  window, so platform's question after every `Pump` reads a map and no
  system, and allocates nothing. The fork finds the monitor holding most of
  the window on Windows, macOS and X11 with RandR 1.5, and the output the
  window entered last on Wayland, unknown until the compositor tells; X11
  without RandR 1.5 answers the default screen, which spans every monitor of
  a multi-head desktop, and its scale is the process-wide one
  ([platform and gogpu: the size of the monitor a window is on](https://github.com/dvoyni/cog/issues/1122),
  [gogpu fork: correct monitor metrics on every platform](https://github.com/dvoyni/cog/issues/1132)).
- **`Close`** destroys the window at once through the fork's public
  `Window.Destroy`.
- **`Pump`** is `HostLoop.PumpEvents`, on the main thread inside platform's
  `ProcessEvents`. Each window's resize is recorded there and applied at its
  `BeginFrame`, so no surface is reconfigured outside gfx's lock. It reports
  each resize, a scale change included, at the window's sizes and the
  system's scale, as `Open` reports them
  ([gogpu plugin: resizes, scale and focus reported, for several windows](https://github.com/dvoyni/cog/issues/757)).
  On Windows the fork reports a minimized window 0x0, as its `WM_SIZE`
  says, so gfx configures and acquires nothing for it, and canvas draws no
  camera into it, until its restore: before, it kept its last size, and each
  render beat's `BeginFrame` reconfigured its zero-extent Vulkan surface
  twice and failed, which kept a core busy
  ([gfx: a minimized window on Windows still counts as drawable](https://github.com/dvoyni/cog/issues/1139)).
- **The safe area** is reported as the window opens, after each resize and
  each time the fork's `Window.SetOnInsetsChange` calls: the window's size
  less the fork's `Window.Insets`, the larger of the display cutout and the
  system bars shown at each edge. The fork tells no gesture zones and no
  hidden bar, so neither shrinks it, and the keyboard's insets stay out of it,
  so the layout doesn't jump when typing starts. Where the fork tells no
  insets, on Windows, macOS and Linux and under a plain `NativeActivity`, it
  is the whole window, which platform answers anyway, so it publishes no
  `SafeAreaEvent` there. It is reported at every resize, not only when the
  insets change, since platform holds a reported area until the next report
  ([gogpu fork and plugin: Android's insets become the safe area and the keyboard's covered area](https://github.com/dvoyni/cog/issues/1214),
  from [Safe area](https://github.com/dvoyni/cog/issues/1197)).
- **The user's close** is reported and the window kept: closing is the
  application's, and gogpu's quit on the last window closed is off.
- **The main window** is `Config.MainWindow`, opened at start through
  platform's window request like any other window.
- **On Android** the fork has the one window the NativeActivity holds, as
  [the fork's README](https://github.com/dvoyni/gogpu#android) says
  ([gogpu plugin: Android on Vulkan as a target](https://github.com/dvoyni/cog/issues/1149)):
  - a second `Open` while it is open answers the fork's error;
  - it is always fullscreen, so `Change` changes nothing, and it has no
    cursor: `SetCursor` does nothing, the mode in force is Normal, and
    `SetCursorPosition` answers an error;
  - while Android holds no native window for it, in the background or with
    the screen locked, it is 0x0, as a minimized window is on Windows;
  - `Pump` runs on the main thread between the tasks pinned there, so it may
    come while a gfx frame drawn on the window is between its acquire and its
    present, its encoders still to be submitted. When Android takes the
    native window back then, the fork keeps the surface until the frame's
    present ends it, and only then releases it and lets Android go on, so the
    frame's submit still finds its surface
    ([gfx and the gogpu plugin: going to the background never crashes on a frame drawn into the surface Android takes back](https://github.com/dvoyni/cog/issues/1172));
  - `MonitorMetrics` answers its last size other than 0x0, the screen it
    fills;
  - the application's trips to the background and back are reported from the
    fork's `App.OnSuspended` and `OnResumed`, in order with the window's
    changes: on the device the suspend follows the 0x0 resize, and the resume
    comes before the size returns
    ([platform and the gogpu plugin: the application's suspend and resume are published](https://github.com/dvoyni/cog/issues/1152));
  - the user's close is the activity finishing, reported as on the desktop;
    `Close` forgets the window, and the activity finishes once `main`
    returns.

## Input

([gogpu platform half: what the fork lacks](https://github.com/dvoyni/cog/issues/718),
[which platform gaps are closed now](https://github.com/dvoyni/cog/issues/719))

- **Every change is built from the per-window callbacks** on gogpu's
  `Window`: close, key press and release, text, pointer, scroll, resize, a
  scale change included, and the focus report the fork adds. gogpu's input
  queue names no window, so it is not used.
- **Each gain and loss of the focus** is reported twice: from `Pump`, for
  platform's window state and `FocusEvent`, and from `AppendChanges`, in order
  with the keys, so input releases at a loss the keys that went down before it
  ([platform: a key that goes down in the run that loses the focus stays held](https://github.com/dvoyni/cog/issues/993)).
- **Keys** map from gogpu's physical keys by a table, dense on cog's side.
  Modifiers convert by cast, Caps and Num Lock included. Android's back, which
  the fork reports as `KeyBrowserBack` and finishes as handled, is input's
  `KeyBrowserBack`, so the activity keeps running whatever the game does with
  it
  ([input and the gogpu plugin: the Android back key is a Key](https://github.com/dvoyni/cog/issues/1151)).
- **Repeats** arrive as further key-downs on every OS, and are reported as the
  presses they are: input tells a press of a key it holds for a repeat
  ([gogpu plugin: keys, modifiers and repeats](https://github.com/dvoyni/cog/issues/758)).
- **Key labels** come from the fork's label call, and a layout change from its
  layout-change report, on all four systems. Linux learns the layout with
  its first window, so its labels are 0 until then, and their arrival is
  published as a layout change
  ([gogpu plugin: key labels and layout changes](https://github.com/dvoyni/cog/issues/761)).
- **Text** is what the layout, dead keys and Compose type, on every system,
  from the window's text callback, one `ChangeText` per character, in
  order with the keys
  ([gogpu plugin: scroll and text](https://github.com/dvoyni/cog/issues/760)).
  Committed text from the IME, the emoji picker and dictation arrives on
  Windows only.
- **The pointer:** moves, enter and leave, buttons, the implicit capture in a
  drag, and locked motion as `PointerDelta`, from `AppendChanges`. A mouse's
  cancel, and a button no `Key` names, report nothing
  ([gogpu plugin: pointer moves, enter and leave, buttons, and locked motion](https://github.com/dvoyni/cog/issues/759)).
- **Touch,** a finger's or a stylus's, the eraser's included, is the primary
  pointer's alone, the one gogpu marks as down first while no other was: its
  down is the pointer's enter and `KeyMouseLeft`'s press, its moves are moves,
  its up the release and a leave, and its cancel the leave alone, from which
  input makes up the release, each of `PointerKindTouch`. Every other
  pointer's events report nothing, and gogpu's gestures are not read
  ([gogpu plugin and input: the first finger drives its window's pointer, entering as it touches and leaving as it lifts, and the pointer's kind is told](https://github.com/dvoyni/cog/issues/1150)).
- **Until `AppendChanges` is first called,** each `Pump` drops what the one
  before it left, so a kernel that never schedules input's `ProcessInput` keeps
  nothing of what it does not read.
- **Scroll** arrives over the window under the pointer, in lines where gogpu
  counts lines, as a wheel's notches on every system, Wayland's included, and
  in points otherwise, as a touchpad's, with the position and the modifiers of
  gogpu's event. Windows tells of Shift and Control alone there, and Wayland of
  the modifiers only to the window with the keyboard, so that over another they
  are the last that one was told. No system reports pages
  ([gogpu plugin: scroll and text](https://github.com/dvoyni/cog/issues/760)).

## URLs

([platform and the gogpu plugin: a game opens a URL on desktop](https://github.com/dvoyni/cog/issues/1203),
[the gogpu plugin: a game opens a URL on Android](https://github.com/dvoyni/cog/issues/1204),
from [Text input and URLs](https://github.com/dvoyni/cog/issues/1188#issuecomment-7438873635))

- **On Windows, macOS and Linux** the URL opener asks the system to open a
  URL with what it has registered for the scheme, through
  [`libs/desktop`](../../../libs/desktop): `rundll32
  url.dll,FileProtocolHandler` on Windows, `open` on macOS and `xdg-open` on
  Linux. The command is started and reaped on a goroutine of its own, so
  `Open` answers only an error starting it, and it runs on any thread, as
  platform's `URLOpener` calls it from any job. gogpu has no call of its
  own for it, so the plugin needs no fork change.
- **On Android** the URL opener starts an activity on
  `new Intent(Intent.ACTION_VIEW, Uri.parse(url))` from the fork's current
  activity, `gogpu.CurrentAndroidActivity`, through JNI, as a link in any
  other app does: the browser or the app that takes the URL opens over the
  game, which is suspended behind it and resumed on Back. The URL reaches
  Java as UTF-16, so no text of it is lost to JNI's modified UTF-8.
  - **Any thread.** `Open` attaches its thread to the Java VM for the call
    when it is not attached, and detaches it after; the references it makes
    live in a local frame it pops, so none is left behind.
  - **Its errors:** `ActivityNotFoundException`, no app taking the URL, is an
    error naming the URL, as is any other exception `startActivity` throws.
    No activity living, before the first or between a destruction and the
    next creation, is an error of its own, as is a thread the Java VM cannot
    attach. Nothing is thrown into the game: the exception is cleared, and
    the game keeps running.
  - **cgo alone.** The file is built for Android with cgo alone
    (`urlopener_android.go`, `//go:build cgo`), so desktop builds don't
    change. Built for Android without cgo, which runs no activity, the
    desktop opener is bound, and `libs/desktop` answers
    `errors.ErrUnsupported`.
  - The fork already hands hosts the activity and the Java VM, so this
    needs no fork change.

## The on-screen keyboard

([the gogpu plugin: Android's keyboard fills platform's](https://github.com/dvoyni/cog/issues/1211),
from [Text input and URLs](https://github.com/dvoyni/cog/issues/1188))

- **The fork's keyboard of each window:** `Show` finds the window's gogpu
  window and calls the fork's `Window.ShowOnScreenKeyboard`, answering what it
  answers, and `Hide` its `Window.HideOnScreenKeyboard`. A window not open
  answers false and hides nothing.
- **On Android,** under the fork's `org.gogpu.GoGPUActivity`, the call empties
  and focuses the activity's hidden text field, and Android's keyboard opens
  at the bottom of the screen, whatever the field's rect; `Show` answers true.
  What is typed on it arrives through the window's text and key callbacks, so
  the input source reports it as it reports a physical keyboard's: each rune
  as text and each deletion as a `KeyBackspace` press, a word being composed
  as it is typed, and a correction as backspaces and the new text. Its action
  key is a `KeyEnter` press. Back while it shows closes it, and the game gets
  no back. Under a plain `NativeActivity` `Show` answers false, as the fork's
  call does.
- **On Windows, macOS and Linux** the fork's windows have no keyboard, so
  `Show` answers false and `Hide` does nothing, as before the fork had its
  call.
- **The area it covers** is the window's width, up from the bottom by the
  keyboard's bottom inset in the fork's `Window.Insets`, kept per window as
  the safe area is reported and read under the same mutex as the windows. It
  is empty while the keyboard is closed and wherever the fork tells no
  insets. Android tells the keyboard's insets once it has opened, so the area
  is still empty just after `Show`, and ui's edited field moves a few frames
  later ([#1214](https://github.com/dvoyni/cog/issues/1214)).
- **Any thread.** platform calls the keyboard from the job that holds its
  resource. The fork hands the call to Android's UI thread itself, and the
  plugin's map of the open windows is read under a mutex that the window
  system and the instance hold as they change it, so a window opening or
  closing on the main thread never meets the keyboard's read.

## Surfaces and frames

([where the seam sits](https://github.com/dvoyni/cog/issues/712),
[gfx: automatic visual checks from frame captures](https://github.com/dvoyni/cog/issues/717))

- **`CreateSurface`** attaches to the surface gogpu made for the window;
  `ReleaseSurface` lets it go with the window. A frame begun for a window
  that closes after its acquire, which gfx discards rather than present,
  stays begun until the device's `Release` ends it.
- **`SurfaceCapabilities`** are what gogpu configures the window's surface
  with: the format gogpu chose for it, `Window.SurfaceFormat`, the first of
  BGRA8Unorm and RGBA8Unorm the app's first surface offered, so BGRA8Unorm
  on the desktop and RGBA8Unorm on Android, which gfx takes by default; Fifo;
  and Opaque. A window gogpu has made no surface for yet, as Android's before
  its native window comes, offers no format, and is never drawable then.
  gogpu exposes no window's surface, so it cannot be given another format or
  present mode; gfx falls back to these, with a `LogErr`, when asked for
  others. gogpu's vsync picks FifoRelaxed where Vulkan offers it.
  **`ConfigureSurface`** accepts them, and gogpu applies the window's size
  when its frame begins
  ([gfx, canvas and the gogpu plugin: a window's framebuffer format is the one its surface offers](https://github.com/dvoyni/cog/issues/1148)).
- **`AcquireFramebuffer`** is `HostLoop.BeginFrame`: it applies the window's
  latest size, observes Wayland's frame gate, and stores the surface's view
  at gfx's index. The gate opens once a pump has read the compositor's frame
  callback for the window's last present, so a Wayland window is acquired at
  most once per pump, and its frames come no faster than the track that
  pumps. gogpu offers no surface texture, so the texture's index stays
  empty. Nothing to draw to is gfx's `Timeout`, an outdated or lost surface
  its `Outdated` or `Lost`, a device lost gfx's `ErrDeviceLost`, and an
  error is answered, not logged.
- **`Present`** is `HostLoop.EndFrame`. Its outdated surface, which
  `EndFrame` has already reconfigured for the frame it dropped, is gfx's
  `Outdated`, and its lost surface gfx's `Lost`, so gfx configures the
  surface again from its own configuration and the window's size before the
  next acquire, rather than keep one gogpu has replaced; a device lost is
  gfx's `ErrDeviceLost`, and any other error is answered, not logged.
- **`DiscardFramebuffer`** ends the window's frame through `EndFrame`, as
  `Present` does, while gogpu's window is open, its error dropped:
  `HostLoop` ends a frame only by presenting it, and a frame left begun keeps
  it inside that frame while later ones begin. So a gogpu window hidden
  since its acquire is still presented. A window gogpu has closed keeps its
  frame begun until the device's `Release`.
- **A captured frame is drawn offscreen.** When gfx's acquire says the window
  is captured that frame, the plugin still begins it and keeps the surface's
  view, but hands gfx an offscreen texture of the surface's format and size
  instead, which gfx draws into and copies out. At present the plugin draws
  it onto the surface's view, texel for texel, with one triangle covering
  it, submits that after gfx's submit, then calls `EndFrame`, which it calls
  even when that draw fails. The barrier between gfx's copy and that sample
  is wgpu's, from the texture's last use. The texture, its view and its bind
  group are made at each captured acquire, after `BeginFrame`, at the size
  and in the format the surface is configured with, which gfx copies at and
  reads back by, and released at its
  present: captures are one-off requests, never every frame, so keeping a
  window-sized texture between them would hold memory for nothing. The
  pipeline drawing them is made at the first capture, in that format, which
  gogpu gives every window, and released, with its layouts, at the device's
  `Release`. A frame not captured costs nothing extra,
  and every backend can capture, DX12 and the software adapter included
  ([gfx: a capture is taken from the frame acquired after the request](https://github.com/dvoyni/cog/issues/721),
  [gogpu plugin: a captured frame is drawn offscreen, then onto the window](https://github.com/dvoyni/cog/issues/722)).
- **FIFO blocks at acquire,** up to about one refresh, never longer: on Metal
  the longest `BeginFrame` measured 18 to 27 ms at 60 frames a second
  ([run the v0.34.x Metal changes on a Mac](https://github.com/dvoyni/cog/issues/723)).

## Commands

([gogpu plugin: command encoders, render pass clears, finish and submit](https://github.com/dvoyni/cog/issues/746))

- **Encoders are wgpu's.** `CreateCommandEncoder` answers wgpu's encoder as
  gfx's, for a frame's encoders and standalone ones alike. A render pass
  takes the views stored at its attachments' indices, a window's
  framebuffer among them.
- **Errors wait for `Finish`.** A pass's errors, wgpu's or an attachment
  whose view holds nothing, and a command not built yet are kept by the
  encoder, which then begins no pass on wgpu. `Finish` answers the first and
  discards the encoding.
- **Submits go to wgpu's queue.** `Submit` answers the queue's submission
  index, and `Poll` the newest one finished. gogpu's own submits share the
  queue, so the indices rise from one with gaps; gfx needs them only to
  rise.
- **Barriers are wgpu's,** from each resource's last use; the plugin
  records none. A texture one pass draws into reads as drawn when the next
  pass samples it
  ([wgpu fork: a texture sampled after its use as an attachment gets its barrier on Vulkan](https://github.com/dvoyni/cog/issues/764)).

## Buffers

([gogpu plugin: buffers, writes and asynchronous maps](https://github.com/dvoyni/cog/issues/747))

- **Buffers are wgpu's,** stored at gfx's index. A released one is
  released to wgpu, which keeps it until the submits using it finish, and
  its index holds the next buffer gfx creates there.
- **A write lands at the next submit,** as gfx says: wgpu's queue copies
  the data into its pending writes, which its next submit, gogpu's own
  included, carries first.
- **A map waits on the submits made before it,** not on a write still
  pending: a buffer written and then mapped needs a submit in between.
  `Poll` drives wgpu's device poll, so a map resolves at gfx's next poll,
  with or without a submit, and `MapStatus` answers the error that failed
  it.

## Textures

([gogpu plugin: textures, views, samplers and texture writes](https://github.com/dvoyni/cog/issues/748))

- **Textures, views and samplers are wgpu's,** stored at gfx's index as
  buffers are. wgpu keeps a released texture while a view of it lives.
- **A texture write lands at the next submit,** as a buffer's does.
- **A framebuffer's texture holds nothing:** gogpu offers no surface
  texture, so a view of it or a write to it answers an error. gfx draws to
  the framebuffer's view.
- **A zero `LodMaxClamp` clamps nothing:** wgpu takes it as 32, where WebGPU
  samples the base level alone. A view with `MipLevelCount` 1 samples the
  base level alone.

## Modules, layouts and bind groups

([gogpu plugin: shader modules, bind group layouts, bind groups and pipeline layouts](https://github.com/dvoyni/cog/issues/749))

- **Shader modules, bind group layouts, bind groups and pipeline layouts
  are wgpu's,** stored at gfx's index as buffers are. wgpu destroys a
  released one once the submits made before finish; a bind group keeps the
  views and samplers it binds.
- **Invalid WGSL answers naga's error,** which names the problem:
  `parse error: function value body: unresolved identifier: undeclared`.
- **A layout entry's binding of a zero type is none,** and a bind group
  entry's zero handle binds none, as gfx's descriptors say.
- **wgpu checks a bound buffer's usage against its layout entry, not a
  binding's kind:** a sampler bound where the layout holds a buffer answers
  no error at creation, where Rust's wgpu-core answers one.

## Pipelines, draws and dispatches

([gogpu plugin: render and compute pipelines, draws and dispatches](https://github.com/dvoyni/cog/issues/750))

- **Render and compute pipelines are wgpu's,** stored at gfx's index as
  buffers are, over the layout and modules stored at the descriptor's
  indices. A zero depth-stencil format, fragment module, strip index
  format or blend is none, as gfx's descriptors say; wgpu takes WebGPU's
  defaults for a zero stencil face, blend component and sample mask.
- **A pass command takes the objects stored at its handles' indices.** One
  holding nothing is the encoder's error, which `Finish` answers naming
  it; once the encoder has an error, its commands record nothing.

## Copies, clears and pass state

([gogpu plugin: copy and clear commands, and the remaining pass state](https://github.com/dvoyni/cog/issues/751))

- **Copies and clears are wgpu's,** on the buffers and textures stored at
  their handles' indices. Each region of a copy copies from the source
  and into the destination the call names, whatever textures the region
  names.
- **`ClearBuffer` clears nothing on DX12:** wgpu's DX12 command encoder
  records no clear, until
  [wgpu fork: ClearBuffer zeroes its range on DX12](https://github.com/dvoyni/cog/issues/781)
  fixes it. Vulkan and Metal clear.
- **Viewport, scissor, blend constant and stencil reference are set on
  wgpu's pass as gfx gives them.**

## Reflected layouts

([gogpu plugin: pipeline layouts reflected at module creation](https://github.com/dvoyni/cog/issues/752))

- **A module is reflected once, at its creation:** naga parses and
  validates its WGSL a second time, as wgpu keeps its own parse private, with
  every capability allowed, wgpu having checked the device's. The
  reflection keeps each entry point's bindings at the module's index, and
  goes with it.
- **A zero layout is WebGPU's "auto":** a group for each from 0 to the last
  the pipeline's entry points use, one they skip empty, each binding
  visible to the stages that use it. A buffer's minimum size is its type's,
  a runtime-sized array counting one element; a sampler is filtering unless
  it compares; an f32 texture is filterable only when the entry point, or a
  function it calls, samples it with a sampler. wgpu refuses a 32-bit float
  view where a layout says filterable, unless the device has
  Float32Filterable.
- **An empty entry point name is the module's one entry point of the
  stage,** at the pipeline's creation as at its reflection: wgpu is handed
  the name reflected, as it refuses an empty one. None, or several, answer
  an error naming the stage.

## Reflected vertex inputs

([gogpu plugin: vertex inputs reflected at module creation](https://github.com/dvoyni/cog/issues/753))

- **A vertex entry point's inputs are reflected with its bindings:** each
  argument at a location, and each member at a location of a structure
  argument, builtins aside, of its scalar type and component count, an f16
  one as `ScalarTypeFloat16`.
- **gfx's check at pipeline creation is the only one.** wgpu checks no
  vertex buffer against the shader, so an input no attribute feeds, or one
  fed by a format of another type, is gfx's `ErrVertexMismatch`, where it
  would otherwise reach the driver unchecked.

## Named reflection

([gogpu: named reflection from naga's IR](https://github.com/dvoyni/cog/issues/823))

- **A module's bindings are reflected by name with its entry points:** every
  global naga holds a binding for, in the order the module declares it,
  with its name, its kind as the "auto" layout's entry of a sampled one,
  a buffer's type described to its every member and element, and the entry
  points naga's analysis finds using it, their callees included. naga keeps a global no entry point uses, so a
  binding only declared is answered with no entry points.
- **A buffer's type is described recursively from naga's IR**
  ([gfx and gogpu: recursive reflection of a binding's struct and array types](https://github.com/dvoyni/cog/issues/880)),
  which holds every struct and array type, so naga's fork is unchanged:
  each type's size is what naga's layouter gives it, a runtime-sized
  array's counting one element; a struct's members are at the offsets naga
  gives; an array's element is described in turn, with naga's stride and
  its constant count, 0 for a runtime-sized one.
- **An f32 texture is filterable,** as no entry point's use narrows it,
  unless multisampled, as WebGPU refuses a filterable multisampled one.
- **`ReflectBindings` answers a copy** of what the module's reflection
  keeps, its slices the caller's.
- **`ReflectEntryPoints` answers each entry point naga holds,** in the order
  the module declares them, with its name and its stage as gfx's
  `ShaderStageFlags` flag.

## Shaders

([gfx: move shader preprocessor to implementation](https://github.com/dvoyni/cog/issues/709))

- **Preprocessing is the backend's.** `BackendSocket.PreprocessShader(files,
  path, defines)` runs `libs/shader`'s engine over the `fs.FS` it is handed;
  gfx exposes it as `Device.PreprocessShader`. The seam types,
  `ShaderDefine`, `ShaderSourceLocation` and `ErrShaderSource`, stay in gfx. A
  tool with no GPU imports `libs/shader` directly.
- **Reflection happens once, at `CreateShaderModule`,** with naga, through
  `libs/shaderreflection`, which other backends share: the plugin
  keeps the result at the module's index, answers an error for invalid WGSL,
  and answers `ReflectRenderPipelineLayout` and `ReflectComputePipelineLayout`
  with the layouts WebGPU's "auto" builds, `ReflectVertexInputs` with a
  vertex entry point's location inputs, and `ReflectBindings` with every
  binding the module declares, by name
  ([gfx: shader reflection at module creation](https://github.com/dvoyni/cog/issues/694),
  [gfx: checks at pipeline creation](https://github.com/dvoyni/cog/issues/696)).

## Device loss

([what gogpu's HostLoop needs](https://github.com/dvoyni/cog/issues/713),
[the plugin's device recovery](https://github.com/dvoyni/cog/issues/715))

- **Detection:** wgpu's typed `ErrDeviceLost`: on Vulkan at acquire, present
  and fence waits; on DX12 at submit and present, for a removed, hung or reset
  device, a driver error that removed the device included
  ([gogpu/wgpu#462](https://github.com/gogpu/wgpu/pull/462)). At acquire,
  present and submit, both answer gfx's `ErrDeviceLost`, wrapping wgpu's
  error. A loss `vkQueueSubmit` itself
  reports wgpu leaves untyped, and the plugin does not read its text
  ([gogpu plugin: device loss detected on Vulkan and DX12](https://github.com/dvoyni/cog/issues/762)).
- **gogpu's own losses reach the plugin at the frame.** gogpu records a device
  lost at its own submits, at DX12's health check after a submit that
  succeeded, and when a surface fails to recover three times in a row. The
  fork's `BeginFrame` answers that loss, typed as wgpu's `ErrDeviceLost`,
  until `ReplaceDevice` clears it, and `EndFrame` answers one recorded during
  its frame, so the plugin answers each as gfx's `ErrDeviceLost` at acquire
  or present. A loss escalated from a surface's also wraps wgpu's
  `ErrSurfaceLost`, so the plugin checks for a device lost before the
  surface's statuses
  ([gogpu fork: HostLoop learns of the losses upstream's loss handoff records](https://github.com/dvoyni/cog/issues/1166)).
- **Replacement keeps the windows.** The fork releases gogpu's device-level
  objects and the device, requests a device from the same or a fresh adapter
  with the same descriptor, and marks every surface unconfigured. gfx's
  recovery task, pinned to the main thread, calls it under the write lock on
  `gfx.Device`, then recreates its objects on the device gogpu now provides
  ([gogpu plugin: a lost device replaced, windows kept](https://github.com/dvoyni/cog/issues/763)):
  - The lost device's `Release` presents each frame still acquired, which
    gfx skipped, so `HostLoop` is outside a frame, then releases every object
    it holds: gfx releases none on a lost device, and the fork's replacement
    releases only gogpu's own.
  - The adapter's next `RequestDevice` is `HostLoop.ReplaceDevice`, which
    keeps the first request's features and limits.
  - When the replacement fails, gfx releases the adapter and requests another:
    the instance answers the same one, whose `RequestDevice` tries the
    replacement again at once. A recovery that still fails is tried again a
    second later.
  - After a replacement from a fresh adapter, the adapter still answers the
    first one's information, features and limits.
- **Metal never detects a loss,** so a device on Metal is never replaced. It
  is a backend gap, recorded in gfx's design.

## Android's log

([the gogpu plugin: an Android game's stdout and stderr reach logcat](https://github.com/dvoyni/cog/issues/1209),
decided in [Logs](https://github.com/dvoyni/cog/issues/1187#issuecomment-7438486328))

On Android nothing reads fd 1 and fd 2, so the plugin sends them to logcat.
Every cog game on Android lists the plugin, the only window host, so a game
logs with no code of its own, and it has no API: it is always on.

- **What reaches logcat:** everything written to fd 1 and fd 2: Go's `fmt`,
  `log` and `slog`'s default handler, the kernel's `StdLogger`, its warnings
  on stderr and its debug lines on stdout, and C libraries such as the
  Vulkan loader.
- **Where:** `logcat_android.go`, built for Android with cgo alone, so
  desktop builds are unchanged. A C constructor in its preamble, ordered
  before Go's runtime starts, runs when the shared library loads. It points
  fd 1 and fd 2 at pipes, sets C's stdout to line buffering, and starts a C
  thread that reads both, which keeps reading while Go panics. Not in the
  fork, which stays upstreamable, since the tag names cog; not in a package
  of its own, which a game could forget to import; not in platform, which
  stays clean of cgo.
- **Each line is one entry,** under the tag `CogLog`: stdout at INFO and
  stderr at WARN. A line over 4000 bytes, past which logcat drops what it is
  given, is sent in pieces, each cut before a UTF-8 character it would
  split. A last line with no newline is sent when its stream closes.
- **A panic shows twice:** Go's runtime writes it to fd 2, so under
  `CogLog`, and also under its own tag, `Go`.

## The fork changes

([the device changes](https://github.com/dvoyni/cog/issues/713),
[the platform changes](https://github.com/dvoyni/cog/issues/719))

Each is its own upstream PR, stacked on the window-less start, its title and
description approved by the owner before it is opened. Its `CHANGELOG.md`
entry follows gogpu's `CONTRIBUTING.md`, as cog's `AGENT-RULES.md` says.

- **Start with no window**, and one method that opens any window with its
  surface.
- **Device options:** `RequiredLimits` and `ForceFallbackAdapter` in `Config`,
  the features and limits checked against the adapter.
- **The device requested apart:** `Start` brings up the adapter alone, and
  `HostLoop.RequestDevice` the device, with the features and limits gfx asks
  for once it has the adapter.
- **Frame errors:** `BeginFrame` and `EndFrame` answer them.
- **Device replacement** that keeps the windows, and clears the device
  loss gogpu recorded, which `BeginFrame` and `EndFrame` answer until then.
- **Resizes applied at `BeginFrame`** for every window.
- **No live-resize hook under `HostLoop`:** today it draws `App`'s own frame
  from inside `PumpEvents` during a macOS live resize
  ([gogpu fork: HostLoop draws App's own frame from inside PumpEvents during a macOS live resize](https://github.com/dvoyni/cog/issues/714)).
- **Per-window operations:** title, fullscreen, cursor shape, mode and
  position, and scale.
- **Per-window reports:** focus, and scale changes, which Wayland detects at
  the pump.
- **A public `Window.Destroy`** that works on every system.
- **macOS:** `PollEvents` routes each event to its own window; the hidden
  cursor is balanced with unhide; Caps Lock reaches the modifiers.
- **The cursor mode in force,** answered on Windows, X11 and Wayland.
- **Key labels and layout changes** on all four systems.
- **Dead keys and Compose** on X11 and Wayland, through libxkbcommon's compose
  functions.
- **Wayland scrolls in lines.**
- **Android's insets:** `org.gogpu.GoGPUActivity` sets an
  `OnApplyWindowInsetsListener` and hands Go the display cutout, the visible
  system bars and the keyboard whenever they change; `Window.Insets` answers
  them in DIP and `Window.SetOnInsetsChange` tells their change
  ([#1214](https://github.com/dvoyni/cog/issues/1214)).

Beside the gogpu fork:

- **goffi:** cgo builds on Linux call `dlopen` through cgo, so the fork links
  under `-race`
  ([goffi fork: cgo builds on Linux call dlopen through cgo, so gogpu links under -race](https://github.com/dvoyni/cog/issues/725)).
- **wgpu:** Vulkan's surface configure asks whether the device's queue
  family presents to the surface
  ([wgpu fork: Vulkan's surface configure fails when the device's queue cannot present](https://github.com/dvoyni/cog/issues/765)).

## Documented limits

- **Wayland supports one window.** A second fails to open with an error.
- **Android has one window and no cursor,** always fullscreen.
- **A panic's trace is cut on Android:** on the moto g06 only its first
  line reaches logcat, under `Go` and `CogLog` alike, as it did under `Go`
  before the log was redirected.
- **Committed text from the IME, the emoji picker and dictation** works on
  Windows only. On macOS, X11 and Wayland it waits for the IME composition
  effort.
- **Metal never reports a device loss.**
- **A Windows modal loop freezes the frame** while a window is dragged or
  resized, as decided on the loop map.
- **`-race` on Linux needs the goffi fork** until its PR merges.

## Testing

Three seams, no new one:

- **The plugin, through gfx's and platform's public API.** A kernel spawned
  with gfx, platform, input and gogpu on a real GPU and display. The tests assert
  only through gfx's `Device` and events, platform's `WindowManager`,
  input's `State` and their events, and skip when no GPU or display is present.
  - At first they run by hand on the Mac, the Lima VM (Xvfb and headless
    sway) and Windows.
  - On wgpu's software adapter, through `ForceFallbackAdapter`, they draw a
    known scene, capture it with `RequestCapture` and check `ReadCapture`'s
    `image.NRGBA`. Neither gfx nor the plugin compares frames: the test does.
- **The fork, at `HostLoop` and `Window`.** Each fork change carries its own
  tests in the fork, since each goes upstream as a PR.
- **gfx, through its harness on the recording adapter,** for the gfx-side
  changes: the surface release `Stop` schedules, the recovery task, shader
  preprocessing through the socket, and the capture from the frame acquired
  after the request.

The suites pass under `-race`. Builds are checked with `CGO_ENABLED=0` and
`1`, as in [the WSL run](https://github.com/dvoyni/cog/issues/724). A test
builds the plugin for android/arm64 without cgo, so it needs no NDK; the
cgo build and an example run on a phone, its log in logcat, a URL opened in
the browser and one no app takes answering an error among them, are checked
by hand
([gogpu plugin: Android on Vulkan as a target](https://github.com/dvoyni/cog/issues/1149)).

## Out of scope

- **GLES and the web**, deferred on gfx.
- **Device-loss detection on Metal,** which needs a wgpu change.
- **Wayland with many windows:** one shared connection, per-window
  operations, hiding by attaching no buffer.
- **IME, emoji and dictation commits on macOS, X11 and Wayland,** and IME
  composition everywhere: they return with the IME composition effort.
