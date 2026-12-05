# gogpu

`github.com/dvoyni/cog/plugins/gogpu` is the plugin that gives a Cog kernel a real
GPU and real windows, with their keyboard and mouse. It implements [gfx](../gfx),
[platform](../platform) and [input](../input)'s keyboard and mouse over our [gogpu fork](https://github.com/dvoyni/gogpu), driving it through `HostLoop` from
the kernel's main-thread tick. Its `shader` package is the WGSL preprocessor.

Status: being built: gfx gets gogpu's adapter and device, windows open and
close through platform, their title, size, fullscreen and visibility
change, their resizes, scale, focus and monitor, keys with their modifiers, repeats
and labels in the current layout, Android's back as `KeyBrowserBack`, the layout's changes, typed text, the
pointer's moves, enter and leave and buttons, and scroll are reported,
a locked cursor's motion as its delta, the first finger's touch as the
pointer's, each window's cursor shape, mode and
position are set, each beat acquires and presents every shown
window's framebuffer, a surface outdated or lost at either answering gfx's
status,
encoders record render passes that clear, finish and submit, buffers are
created, written and mapped, textures are created and written,
with views and samplers, shader modules, bind group layouts, bind groups and
pipeline layouts are created, render and compute pipelines draw and
dispatch, over explicit layouts or ones reflected, their vertex buffers
checked against the inputs reflected, a module's bindings are reflected by
name, buffers and textures are copied into
buffers, a captured frame is drawn offscreen, then onto the window, a device
lost at acquire, present or submit answers gfx's `ErrDeviceLost` and is
replaced, its windows kept, with every
other device call or command answering an error naming it, an Android
game's stdout and stderr reach logcat under `CogLog`,
`libs/shader` preprocesses shaders and `libs/shaderreflection` reflects
them, a URL opens with the
system's own command on Windows, macOS and Linux and with an
`Intent.ACTION_VIEW` on Android, Android's on-screen keyboard opens and
closes through platform, its typing reported as text and backspaces and the
area it covers as its covered area, and an Android window's safe area leaves
out the display cutout and the visible system bars. The
design is in
[`docs/design.md`](docs/design.md), the guide in
[`docs/README.md`](docs/README.md), and the build on the
[gogpu map](https://github.com/dvoyni/cog/issues/611).

## Shape

- **`gogpu.NewPlugin()`**, listed after gfx and platform. It binds
  `gfx.BackendSocket`, `platform.WindowsSocket`,
  `input.KeyboardMouseSocket`, `platform.OnScreenKeyboardSocket` and
  `platform.URLSocket`, and pins the gfx tasks its OS needs on the
  main thread.
- **`gogpu.Config`:** `Backend`, overriding gogpu's choice on each OS,
  `MainWindow`, the window platform opens at start, and
  `HardwareAdapterOnly`, which fails the adapter's request on a machine with
  no GPU instead of falling back to wgpu's software adapter.
- **`libs/shader`:** `Preprocess` over an `fs.FS`, with `#include`,
  `#define`, `#const` and `#if`, the preprocessor gfx's backends share. gfx
  reaches it through `Device.PreprocessShader`; a tool with no GPU imports it
  directly.
- **`libs/shaderreflection`:** `Reflect`, naga's reflection of a module, its
  entry points, their bindings and inputs and the layouts WebGPU's "auto"
  builds, which the plugin makes at `CreateShaderModule` and keeps for the
  pipelines made from it.

## Kernel surface

- **Resources it installs:** none.
- **Resources it reads from other plugins:** `gfx.Tasks`, in its `Init`, to
  pin to the main thread the tasks the `HostLoop` or the OS requires there,
  as the design's table says; and
  `*platform.WindowManager`, in its `Init`, to open `Config.MainWindow`.
- **Events it publishes:** none.
- **Events it subscribes to:** none.
- **Sockets it declares:** none.
- **Sockets it binds:** each with a private type of its own over the plugin,
  never the plugin itself. `gfx.BackendSocket`, with its instance: its
  `RequestAdapter` starts the `HostLoop`, and its `Release` stops it; its
  device's acquire and present begin and end each window's frame through
  the `HostLoop`.
  `platform.WindowsSocket`, with its window system: its `Open` opens a gogpu
  window with its surface, its `Close` destroys it, and its `Pump` pumps the
  `HostLoop` and reports a window opened, resized, focused or not, closed by
  gogpu, or asked to close by the user, which keeps it open, its safe area,
  and the application's suspend and resume, which gogpu tells on Android
  alone. An opened window's native handle names its window system alone,
  since gfx's surface is gogpu's own.
  The safe area is the window less the fork's `Window.Insets`' display
  cutout and system bars shown, reported as the window opens, at each resize
  and at each change of the insets: on Android, the notch's side and the
  navigation bar stay out of it, while a hidden status bar and the gesture
  zones don't shrink it. On Windows, macOS and Linux it is the whole window. Its
  `Change` applies a window's new title, size, fullscreen and visibility. Its cursor
  calls set a window's cursor shape, visibility and mode, answer the mode in
  force, and move the cursor, answering why not where the system refuses.
  Its `MonitorMetrics` answers the size and own scale of the monitor a
  window is on as the fork last told them: the monitor holding most of the
  window on Windows, macOS and X11 with RandR 1.5, the default screen on X11
  without it, and on Wayland the output the window entered last.
  `input.KeyboardMouseSocket`, with its input source, which reports the
  focus, keys, text, pointer and scroll of each window, the focus changes a
  second time beside `Pump`'s, in order with the keys, and the primary finger
  or stylus as touch, the others not at all.
  `platform.OnScreenKeyboardSocket`, with the fork's keyboard of each window,
  from any thread. On Android, under the fork's `org.gogpu.GoGPUActivity`,
  its `Show` opens the system's keyboard at the bottom of the screen and
  answers true, and its `Hide` closes it; what is typed on it arrives as the
  window's text, and its deletions as `KeyBackspace` presses. Its
  `CoveredArea` is the window's width up from the bottom to the keyboard's
  top, from the keyboard's insets, while it shows. Windows, macOS
  and Linux have none, so there `Show` answers false, as it always has, and
  `CoveredArea` is empty.
  `platform.URLSocket`, with its URL opener, which opens a URL with the
  system's own command on Windows, macOS and Linux, through
  [`libs/desktop`](../../libs/desktop): `rundll32`, `open` or `xdg-open`.
  On Android, built with cgo, it starts the browser or the app that takes
  the URL with an `Intent.ACTION_VIEW` from the fork's activity, through JNI,
  and answers an error when no app takes it or no activity lives.

The plugin is listed after gfx and platform, and checks them with
`Dependencies`: it reads their resources in its `Init`. input is listed too,
anywhere, or `Spawn` panics over the socket it declares; a kernel that schedules
no `ProcessInput` reads no input, and gogpu keeps none for it.

## Runs on

macOS on Metal, Windows on Vulkan and DX12, Linux on Vulkan over X11 and
Wayland, Android on Vulkan (arm64, API 29 and later, built with cgo), and
wgpu's software adapter anywhere, which a machine with no GPU falls back to.
Wayland supports one window, and committed IME text works on Windows only.
Android has one window, always fullscreen and with no cursor. Metal never
detects a lost device, so a device on Metal is never replaced.
