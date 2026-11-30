# printgamepads plugin

`cmd/printgamepads`' own plugin, listed after input. On each
`metronome.UpdateEvent` it runs platform's pump and input's `ProcessInput`, and
then prints each gamepad that connected or disconnected, each button pressed or
released, and each axis that moved. It has no `Config`.

## Kernel surface

- **Resources it installs:**
  - `Handlers`: `Update`, to order handlers around.
  - a private resource of what was printed of each gamepad.
- **Resources it reads from other plugins:** `platform.Tasks` and `input.Tasks`,
  in its `Init`, and `*input.State`, for read.
- **Events it publishes:** none.
- **Events it subscribes to:** `metronome.UpdateEvent` (`Handlers.Update`).
- **Sockets it declares:** none.
- **Sockets it binds:** none.
