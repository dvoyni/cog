# mcpcheck plugin

`cmd/mcpcheck`'s own plugin, the game an agent checks mcp's tools on, listed after
ui, sfx and ecs. It registers the ecs world `Game` with its component `Counter`,
named `counter`, and as a window opens it spawns a counter at zero and has Space
press the keyboard gamepad's North button. On each update it
runs platform's pump and input's `ProcessInput` before ui, and counts every counter
up by one. It declares a line `counter: <value>` for each counter and a button,
`SoundButtonID`, that plays `ClipPath`, a short piano loop, looping, and stops it, as
any gamepad's North button does; it runs sfx's `Flush` on each update. It
handles no close request: platform closes the window when asked to, and
terminates the application once it has closed. It has no `Config`.

ui is made with the plugin's `ElementID`, `ui.NewPlugin[plugin.ElementID]()`, and a
plugin binding sfx's backend, such as otosound, is listed beside sfx.

## Kernel surface

- **Resources it installs:**
  - `Handlers`: `Update`, `React`, `Declare`, `ToggleSound` and `Begin`, to
    order handlers around.
  - a private resource of the sound: the voice playing it, if it plays.
  - through ecs's `RegisterWorld` and `RegisterComponent`, the world `Game`'s
    resources and `Counter`'s store.
- **Resources it reads from other plugins:** `platform.Tasks`, `input.Tasks`,
  `sfx.Tasks` and `ui.Handlers`, in its `Init`; `ui.Interactions`, for read;
  `sfx.Queue` and `input.KeyboardGamepad`, for write; ui's, through `ui.Tree`; and
  ecs's, through `ecs.World` and `ecs.Query1` over `Counter`.
- **Events it publishes:** none.
- **Events it subscribes to:** `metronome.UpdateEvent` (`Handlers.Update`), ordered
  before ui's handler of it, `ui.ReactEvent` (`Handlers.React`), `ui.DeclareEvent`
  (`Handlers.Declare`), `input.KeyEvent` (`Handlers.ToggleSound`) and
  `platform.WindowOpenedEvent` (`Handlers.Begin`); and, through ecs's
  `RegisterWorld`, the world `Game`'s private event, which ecs's tools publish.
- **Sockets it declares:** none.
- **Sockets it binds:** `platform.ReadMountSocket`, by `AttachSocket`, for the sound.
