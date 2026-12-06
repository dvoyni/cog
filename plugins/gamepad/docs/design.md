# gamepad: design

`github.com/dvoyni/cog/plugins/gamepad` fills
[input](../../input/docs/design.md)'s `GamepadSocket` with the machine's
gamepads. An application lists it as any plugin; it depends on input and has no
`Config`. Its words are input's, so it keeps no glossary of its own.

Status: built; what a Sony gamepad's frame allocates on Windows is not yet
measured by hand, as [The device code](#the-device-code) says. Decided in
[platform: gamepads](https://github.com/dvoyni/cog/issues/979).

## The device code

- **Taken from v1's [`_legacy/libs/gamepad`](https://github.com/dvoyni/cog/tree/v1-final/_legacy/libs/gamepad):** Ebitengine's `gamepad` and
  `gamepaddb` packages (Apache-2.0), vendored under the module's `internal/`,
  with the SDL mapping database. Pure Go and cgo-free: XInput, DirectInput and
  Sony HID on Windows, evdev on Linux, GameController and IOKit on macOS, the
  Gamepad API in the browser. On Android it builds and finds no gamepads, so a
  game that lists the plugin on desktop builds unchanged there.
- **Taken as it is, changed only as below.** Every change is listed beside the
  code, in [`internal/README.md`](../internal/README.md), so a refresh from
  upstream can repeat it.
  - **Windows opens a hidden window of its own** to hear devices being plugged
    in. Upstream hooks the first window handle it is given, never restores it,
    stops hearing once that window is destroyed, and reads nothing without one.
    The hidden one is a top-level window, never shown, since Windows tells a
    message-only window nothing. The first poll
    opens it and each poll takes its messages, so no other plugin has to pump
    for it, and it stays for the life of the process: a window may be destroyed
    only on the thread that opened it. A poll on another thread than the one
    before opens another there and looks for devices again.
  - **One gamepad's failure ends nothing else,** as [Polling](#polling) says:
    upstream's update fails with it, and its Windows enumeration for good.
  - **In the browser, another gamepad at an index is another gamepad.** Upstream
    keeps the one before.
  - **A steady frame allocates nothing on Windows and Linux.** Upstream
    allocates twice per XInput gamepad and once per Sony one each frame, once
    more for each full report of a Sony one over Bluetooth, and nothing on
    Linux. A test polls with the read of XInput, DirectInput or evdev faked, and
    reads Sony's reports from a pipe; Sony's own devices are measured by hand.
    - **Measured by hand:** not yet. Steps 22 to 26 of the
      [hand check](handcheck.md) give the number to write here, with the date,
      the gamepad, and whether by cable or Bluetooth.
- **Accepted as upstream has them:**
  - The browser allocates about 100 times per gamepad per frame, and macOS many
    times (read from the code, not measured).
  - Windows rescans on the main thread when any device, a gamepad or not, is
    plugged in or unplugged: 85 to 92 ms, measured.

## Polling

- **Once per `ProcessInput` run,** on the main thread, which every backend
  accepts: the socket polls, compares with the run before and appends what
  changed, with slots for gamepads.
- **Only a device with the standard layout is reported.**
- **A slot that holds another device** is a disconnection and a connection: the
  comparison is of the device's identity beside its slot, since one unplugged
  and another plugged in between two runs may share a slot. XInput tells the
  devices of one of its slots apart by nothing, so there one swapped for another
  between two runs stays the same gamepad.
- **The type** comes from the USB vendor in the device's id, then from its name;
  on a Steam Deck, an Xbox or unknown one is taken for the Deck's own, as in v1.
- **If one gamepad fails,** it is dropped, reported disconnected, and the rest go
  on. **If the device layer fails,** the plugin reports it once, as an error,
  reports every gamepad disconnected, so nothing stays held, and stops polling.
  input makes up the releases of what a disconnected one held, and marks them, so
  the plugin reports none.
- **One kernel of a process lists it at a time:** the device code keeps one state
  for the whole process. `Init` fails while another lists it; one after another
  is allowed.

## Building

- A macOS build without cgo links beside gogpu with no tag: goffi, the FFI
  under gogpu, runs on the fakecgo shim of purego, the one under the device
  code, since our fork's change for cog#1254, so one shim is linked where two
  failed to.

## Testing

- The vendored packages' own tests run without hardware on Windows and Linux. In
  the browser's build under Node, one fails for lack of a global
  `dispatchEvent`.
- The plugin's own tests play a fake device layer, and poll the machine's with
  nothing plugged in.
- The [hand check](handcheck.md) is for what no test without hardware shows.
- A game's tests need no devices: they bind input's headless gamepads instead.

## Out of scope

- **Rumble:** later. The device code can do it.
- **Touchpads, gyro, battery and lights.**
