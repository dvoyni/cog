# host

`github.com/dvoyni/cog/plugins/host` is the plugin that implements
[platform](../platform)'s window, URL and operating system seams and [input](../input)'s
keyboard and mouse seam on Windows, Linux (X11 and Wayland) and macOS, in Go
against each system's own API, beside [wgpunative](../wgpunative). It calls
Win32 through `syscall`, the X11 wire protocol over its socket, and AppKit and
libwayland-client through `ebitengine/purego`, with no cgo, and ships nothing:
every library it loads is the system's.

Status: built on Windows, macOS, X11 and Wayland, and the window plugin of
cog's desktop since sdl3's removal. On each system windows open, close,
take their title, size, fullscreen and visibility, and report the user's
close, focus, resizes, scale, minimize and monitor; each window's cursor
takes every shape, hides, is Confined and Locked, and warps; keys, mouse and
text are read, with the layout's labels and changes, and an input method's
text is committed by the edited field. It passes the shared suite,
`platformtest`, in CI on every system. What it does not do is in the
guide's [limits](docs/README.md#limits); the design is in
[`docs/design.md`](docs/design.md), and the map is
[cog on the desktop without SDL](https://github.com/dvoyni/cog/issues/1258).

## Kernel surface

- **Resources it installs:** `Handlers`, its subscription to
  `platform.StopWindowSystemEvent`.
- **Resources it reads from other plugins:** `*platform.WindowManager`, in
  its `Init`, to open `Config.MainWindow`.
- **Tasks it offers:** none, so it has no `Tasks` resource. It registers two
  of its own, pinned to the main thread: one starting the system, which its
  `Start` schedules, and one stopping it, which `Handlers.StopSystem`
  schedules.
- **Events it publishes:** none others see; its `Start` publishes one of
  its own, which schedules the first task.
- **Events it subscribes to:** its own start event, and
  `platform.StopWindowSystemEvent`, through `Handlers.StopSystem`, so the
  system stops after gfx has released its surfaces on
  `platform.ReleaseNativeHandlesEvent`.
- **Sockets it declares:** none.
- **Sockets it binds,** each by `BindSocket` with `kernel.Fill`, refusing one
  bound before: `platform.WindowsSocket` and
  `input.KeyboardMouseSocket`, each with a window system or an input source
  of the system it runs over, Win32, AppKit, X11 or Wayland, over the plugin,
  never the plugin itself; on Linux its `Init` picks X11 or Wayland by
  `Config.LinuxWindowSystem` or the start order, and a window system forced
  but missing fails the spawn, naming it. `platform.URLSocket`, with a URL
  opener that runs the system's own command, or on Android hands the URL to
  its Java class's `Intent.ACTION_VIEW`. `platform.OperatingSystemSocket`,
  with the system the plugin is built for, `"windows"`, `"macos"`,
  `"linux"` or `"android"`, its version, and on Android the phone's model
  and maker. `platform.DeviceSleepSocket`, with the system's own way of
  keeping the device awake, as SDL keeps it. On Android,
  `platform.OnScreenKeyboardSocket` too, with the system's on-screen
  keyboard over its Java class's hidden field.

It names platform as its dependency, and needs input listed, whose socket it
binds.

## Shipping

Nothing: a shipped game carries wgpu-native alone, as
[wgpunative's guide](../wgpunative/docs/README.md#shipping) shows. On Linux a
player's session needs `libX11.so.6` under X11 and `libwayland-client.so.0`
under Wayland, with `libdecor-0.so.0` and `libwayland-cursor.so.0` where the
compositor lacks what they stand in for, which a desktop distribution
installs; [the guide](docs/README.md#what-a-players-system-needs) names them.

## Limits

- **A Windows modal loop or a macOS live resize freezes the frame** while a
  window is dragged or resized ([cog#1218](https://github.com/dvoyni/cog/issues/1218)).
- **Wayland input events allocate** until purego#562 is released, and
  **Wayland tells no minimize.**
- **Compositors without `fifo-v1`** run over XWayland by default.
- **Android, iOS and the browser are their own maps.**

[The guide's Limits](docs/README.md#limits) lists every one.

## Runs on

Windows and Linux on amd64 and arm64, and macOS on Apple silicon, arm64, at
`CGO_ENABLED=0` and `1`. Its files build for those three systems on amd64 and
arm64 alone.

See [docs/README.md](docs/README.md) for the guide, and
[docs/design.md](docs/design.md) for the design and why it is this way.
