# Vendored: Ebitengine's gamepad layer

Everything under this directory but the files listed under
[Files added](#files-added) is from
[Ebitengine](https://github.com/hajimehoshi/ebiten) at commit
`16f18b02d4b03ca44a081a502a492c82dde4e00e` (2026-10-15), licensed under
Apache-2.0 ([`LICENSE`](LICENSE)). The mapping database is
[SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB) under the
zlib license, and parts of `gamepaddb` and `gamepad_js.go` are adapted from SDL.
Both notices are in [`THIRD_PARTY_LICENSES.md`](THIRD_PARTY_LICENSES.md).

It is vendored rather than imported because these are internal packages of
Ebitengine.

| here | upstream |
| --- | --- |
| `gamepad/` | `internal/gamepad/` |
| `gamepad/sonyhid/` | `internal/gamepad/sonyhid/` |
| `gamepaddb/` | `internal/gamepaddb/` |
| `cocoa/` | `internal/cocoa/` |
| `mathutil/` | `internal/mathutil/` |

## Changes from upstream

Each change to a file's code but the first two is marked `Modified for cog`
where it is made.

- Import paths are rewritten from `github.com/hajimehoshi/ebiten/v2/internal/`
  to `github.com/dvoyni/cog/plugins/gamepad/internal/`.
- `gamepaddb/gen.go` is not taken, nor its `//go:generate` lines in
  `gamepaddb/gamepaddb.go`: the files it writes are taken as upstream has them.
- The Android, Nintendo SDK, PlayStation 5 and Xbox (Microsoft GDK) backends
  are removed with their files. `gamepad/gamepad_windows.go` is rewritten to
  always pick the desktop DirectInput/XInput backend, and it now declares
  `handleError`, which upstream declares in the removed Xbox file. Android
  builds `gamepad/gamepad_null.go` instead, which the Linux files leave out, and
  finds no gamepads.
- **A hidden window on Windows,** in `gamepad/gamepad_desktop_windows.go`.
  `theHiddenWindow`, of `gamepad/hiddenwindow_windows.go`, hears
  `WM_DEVICECHANGE`: `init` opens it before the devices are enumerated, and
  `update` takes its messages. Upstream replaces the window procedure of the
  window `Update` is given, so its `origWndProc`, `wndProcCallback`,
  `nativeWindow` and `deviceChanged` fields, `wndProc` and `setNativeWindow` are
  gone, and `Update` is given no window. A change heard while the devices are
  enumerated is kept for the next update, which upstream forgets. What
  `gamepad/api_desktop_windows.go` declares for the replacement alone stays there,
  unused.
- **A gamepad that fails is dropped alone:**
  - in `gamepads.update` in `gamepad/gamepad.go`, one whose update fails is
    removed and closed, where upstream ends the update with its error;
  - in `gamepad/gamepad_linux.go`, one whose node cannot be read because it was
    unplugged fails as any other does, where upstream keeps it, with what it
    held, until its node's removal is heard;
  - in `gamepad/gamepad_linux.go`, a node that fails to open is skipped, in
    `init` and `update`, where upstream ends either with its error;
  - in `dinput8EnumDevicesCallback` and `detectConnection` in
    `gamepad/gamepad_desktop_windows.go`, a DirectInput device or an XInput slot
    that fails as it is detected is skipped, where upstream keeps the error in
    its `err` field, which is gone, and fails every update from then on. An
    enumeration that fails as a whole fails its own update. A device is found among those open by the
    path it had when it was opened, so that one which now fails keeps no other
    out.
- **Another gamepad at an index is another `Gamepad`** in the browser, in
  `gamepad/gamepad_js.go`, which hears `gamepaddisconnected`: upstream keeps the
  one there before, with its name and mapping, when both changed between two
  updates.
- **A steady frame allocates nothing on Windows:**
  - in `gamepad/api_desktop_windows.go`, `XInputGetState` is called by its
    address, `addressOfXInputGetState`, where upstream calls a `LazyProc`, which
    puts the arguments and the state they point at in the heap. A test calls its
    own read there;
  - in `nativeGamepadDesktop.update` in `gamepad/gamepad_desktop_windows.go`, the
    XInput state is read in place, where upstream reads it into a local, which
    would now be on the stack, and the test's read, Go code, may move the stack;
  - in `Device.UpdateInput` in `gamepad/sonyhid/device_windows.go`, a read still
    pending is told by its status, where upstream tells it by the error of
    `GetOverlappedResult`, which allocates;
  - in `btCRC` in `gamepad/sonyhid/sonyhid.go`, the CRC of the header is taken from
    the table, where upstream makes a slice of it.

## Files added

- `gamepad/hiddenwindow_windows.go` and `gamepad/hiddenwindow_windows_test.go`
- `gamepad/failinggamepad_test.go`, `gamepad/failinggamepad_linux_test.go` and
  `gamepad/failingdevice_windows_test.go`
- `gamepad/replacedgamepad_js_test.go`
- `gamepad/playedgamepad_test.go`, `gamepad/playedgamepad_windows_test.go`,
  `gamepad/playedgamepad_linux_test.go`, `gamepad/steadyframe_test.go` and
  `gamepad/sonyhid/steadyframe_windows_test.go`

## Refreshing

Copy the same packages from a newer commit, repeat the changes above, and run
the tests here on Windows and Linux (`go test ./plugins/gamepad/...`), and
`go vet` for windows, linux, android, darwin and js/wasm. To refresh the mappings
alone, copy the `gamecontrollerdb*.txt` files.
