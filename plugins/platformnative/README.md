# platformnative

`github.com/dvoyni/cog/plugins/platformnative` is the plugin that implements
[platform](../platform)'s window and URL seams and [input](../input)'s
keyboard and mouse seam on Windows, Linux (X11 and Wayland) and macOS, in Go
against each system's own API, beside [wgpunative](../wgpunative), in place of
[sdl3](../sdl3). It calls Win32 through `syscall`, the X11 wire protocol over
its socket, and AppKit and libwayland-client through `ebitengine/purego`, with
no cgo, and ships nothing: every library it loads is the system's.

Status: a skeleton, with the first windows of Windows and macOS. A kernel
spawns with it on every system, its URL opener works, and on Linux it picks
X11 or Wayland at start. On Windows windows open and close, with the HINSTANCE
and HWND as their native handle, and on macOS each with its `CAMetalLayer`;
on both the user's close is reported. On Windows windows also report their
focus, their resizes and scale, 0x0 while minimized, and their monitor. On
macOS windows also take their title, size, fullscreen and visibility, come
forward as they are shown, and report their resizes, scale, 0x0 while
minimized, focus and monitor, each window's cursor takes every shape, hides,
is Confined and Locked, and moves as asked, and the mouse is read: motion,
crossings, buttons and scrolls. The rest of their windows, macOS's keys and
text, Windows' input and the other systems are not built yet. The design is in [`docs/design.md`](docs/design.md),
and the map is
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
- **Sockets it binds:** `platform.WindowsSocket` and
  `input.KeyboardMouseSocket`, each with a window system or an input source
  of the system it runs over, Win32, AppKit, X11 or Wayland, over the plugin,
  never the plugin itself; on Linux its `Init` picks X11 or Wayland by
  `Config.LinuxWindowSystem` or the start order, and a window system forced
  but missing fails the spawn, naming it. `platform.URLSocket`, with a URL
  opener over `libs/desktop`, the system's own command, as sdl3's.

It names platform as its dependency, and needs input listed, whose socket it
binds.
