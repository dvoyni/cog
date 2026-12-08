# input/headless

`github.com/dvoyni/cog/plugins/input/headless` is the plugin that binds
[input](../README.md)'s `KeyboardMouseSocket` and `GamepadSocket` without a
device, for tests: a keyboard and mouse and gamepads that the test plays, each
call queued for the next `ProcessInput` run. A test lists it in place of host
and gamepad, and takes the devices through its `Config`. How to play them is
input's guide, [Testing](../docs/README.md#testing).

## Shape

- **`Plugin`**, from `NewPlugin()`, is the plugin, named **`PluginName`**,
  `input/headless`.
- **`Config`**, its part of the kernel's config:
  - **`TakeKeyboardMouse`** is handed the `*KeyboardMouse` the plugin binds,
    from `Init`; nil hands it to no one.
  - **`TakeGamepads`** is handed the `*Gamepads` the plugin binds, from
    `Init`; nil hands them to no one.
- **`KeyboardMouse`** is the keyboard and mouse: the test moves the pointer,
  presses keys, sets modifiers, types, scrolls and changes the focus, and reads
  with `IsEdited` and `EditedArea` what input told it of the text fields
  edited.
- **`Gamepads`** are the gamepads: the test connects them, presses their
  buttons and moves their axes.

Only the plugin makes them, a pair for each kernel it is listed in.

```go
config := map[kernel.PluginName]any{
	headless.PluginName: &headless.Config{
		TakeKeyboardMouse: func(taken *headless.KeyboardMouse) { keyboardMouse = taken },
		TakeGamepads:      func(taken *headless.Gamepads) { gamepads = taken },
	},
}
supervisor.Spawn(config, workerCount, platform.NewPlugin(), input.NewPlugin(), headless.NewPlugin(), test)
```

## Kernel surface

- **Resources it installs:** none.
- **Resources it reads from other plugins:** none.
- **Tasks it offers:** none, so it has no `Tasks` resource.
- **Events it publishes:** none.
- **Events it subscribes to:** none, so it has no `Handlers` resource.
- **Sockets it declares:** none.
- **Sockets it binds:** `input.KeyboardMouseSocket` and `input.GamepadSocket`,
  each by `BindSocket` with `kernel.Fill`, refusing one bound before: listed
  beside host or gamepad, it fails the spawn naming both.

It is listed beside input, before it or after, and names no dependencies.
