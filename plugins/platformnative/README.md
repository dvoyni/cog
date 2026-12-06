# platformnative

`github.com/dvoyni/cog/plugins/platformnative` is the plugin that implements
[platform](../platform)'s window and URL seams and [input](../input)'s
keyboard and mouse seam on Windows, Linux (X11 and Wayland) and macOS, in Go
against each system's own API, beside [wgpunative](../wgpunative), in place of
[sdl3](../sdl3). It calls Win32 through `syscall`, the X11 wire protocol over
its socket, and AppKit and libwayland-client through `ebitengine/purego`, with
no cgo, and ships nothing: every library it loads is the system's.

Status: designed, not built. The design is in [`docs/design.md`](docs/design.md),
and the map is
[cog on the desktop without SDL](https://github.com/dvoyni/cog/issues/1258).
