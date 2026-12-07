# gamepad

`github.com/dvoyni/cog/plugins/gamepad` is the plugin that fills
[input](../input)'s `GamepadSocket` with the machine's gamepads. A game lists
it and reads gamepads through input alone. It imports [kernel](../../kernel),
input, `golang.org/x/sys` and, on macOS, `ebitengine/purego`; its command also
imports [metronome](../metronome) and [platform](../platform). Its words are
input's, in [CONTEXT.md](../input/CONTEXT.md).

## Features

- **Real gamepads, cgo-free:** XInput, DirectInput and Sony HID on Windows, evdev
  on Linux, GameController and IOKit on macOS, the Gamepad API in the browser.
- **Builds for Android,** where it finds no gamepads, so a game that lists it on
  desktop builds unchanged for Android.
- **One layout.** Only a device with the standard layout is reported, by the
  system's own mapping or the SDL mapping database's, each with its
  `input.GamepadType`.
- **Plugging in and out at any time,** and with no window of the game's: on
  Windows through a hidden window of the plugin's own.
- **A failing gamepad is dropped alone.** It is reported disconnected, and the
  rest go on.

## Shape

- **`Plugin`**, from `NewPlugin()`, is gamepad, named **`PluginName`**. It has no
  `Config`.
- **`ErrDevicesFailed`** is logged once when the device code fails as a whole:
  every gamepad is then reported disconnected, and none is read again.
- **`ErrListedTwice`** is what `Init`, and so `Spawn`, fails with while another
  kernel of the process lists the plugin, since the device code keeps one state
  for the whole process. Once that kernel is gone, the next may list it.
- **`cmd/printgamepads`** prints what the machine's gamepads do, with no window,
  for the [hand check](docs/handcheck.md).

## Kernel surface

- **Resources it installs:** none.
- **Resources it reads from other plugins:** none.
- **Tasks it offers:** none, so it has no `Tasks` resource.
- **Events it publishes:** none.
- **Events it subscribes to:** none, so it has no `Handlers` resource.
- **Sockets it declares:** none.
- **Sockets it binds:** `input.GamepadSocket`, by `BindSocket` with
  `kernel.Fill`, refusing one bound before, with a private device source over the
  plugin: `ProcessInput` asks it on the main thread, and each time it reads the
  devices and reports what changed.

gamepad is listed beside input, before it or after, and names no dependencies.

## Wiring

```go
supervisor.Spawn(config, workerCount,
	metronome.NewPlugin(),
	platform.NewPlugin(),
	input.NewPlugin(),
	gamepad.NewPlugin(), // binds the machine's gamepads
	gfx.NewPlugin(),
	host.NewPlugin(),
	wgpunative.NewPlugin(),
	game.NewPlugin(),
)
```

A test lists none of it, and lists
[input's headless plugin](../input/headless/README.md) instead.

## Building

A macOS build without cgo needs no tag: the device code calls the system
through purego, as host and wgpunative do, so one fakecgo shim is
linked.

`go vet` for macOS reports possible misuses of `unsafe.Pointer` in the vendored
code, as it does upstream.

See [docs/design.md](docs/design.md) for the design and why it is this way,
[docs/handcheck.md](docs/handcheck.md) for what to check by hand, and
[internal/README.md](internal/README.md) for the vendored code and what was
changed in it.
