# gamepad: design

`github.com/dvoyni/cog/plugins/gamepad` fills
[input](../../input/docs/design.md)'s `GamepadSocket` with the machine's
gamepads. An application lists it as any plugin; it depends on input and has no
`Config`. Its words are input's, so it keeps no glossary of its own.

Status: decided in [platform: gamepads](https://github.com/dvoyni/cog/issues/979),
not built.

## The device code

- **Taken from v1's `_legacy/libs/gamepad`:** Ebitengine's `gamepad` and
  `gamepaddb` packages (Apache-2.0), vendored under the module's `internal/`,
  with the SDL mapping database. Pure Go and cgo-free: XInput, DirectInput and
  Sony HID on Windows, evdev on Linux, GameController and IOKit on macOS, the
  Gamepad API in the browser.
- **Taken as it is, changed only as below.** Every change is listed beside the
  code, so a refresh from upstream can repeat it.
  - **Windows opens a hidden window of its own** to hear devices being plugged
    in. Upstream hooks the first window handle it is given, never restores it,
    stops hearing once that window is destroyed, and reads nothing without one.
    The build proves that the hidden window hears the message.
  - **A steady frame allocates nothing on Windows and Linux.** Upstream
    allocates twice per XInput gamepad and once per Sony one each frame, and
    nothing on Linux.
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
- **The type** comes from the USB vendor in the device's id, then from its name;
  on a Steam Deck, an Xbox or unknown one is taken for the Deck's own, as in v1.
- **If the device layer fails,** the plugin reports it once and stops polling,
  as v1 did.
- **One kernel of a process lists it:** the device code keeps one state for the
  whole process.

## Building

- A macOS build without cgo that also links gogpu needs `-tags nofakecgo`: the
  FFI under gogpu and the one under the device code each carry a fakecgo shim,
  and two fail to link.

## Testing

- The vendored packages' own tests run without hardware on Windows and Linux. In
  the browser's build under Node, one fails for lack of a global
  `dispatchEvent`.
- A game's tests need no devices: they bind input's headless gamepads instead.

## Out of scope

- **Rumble:** later. The device code can do it.
- **Touchpads, gyro, battery and lights.**
