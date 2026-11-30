# uidemo plugin

`cmd/uidemo`'s own plugin, listed after ui. On each update it runs platform's pump and
input's `ProcessInput` before ui, and declares the screen its `Config.Screen` names, the
first where it names none. It closes a window when asked to, and quits
`Config.Supervisor` once one has closed.

Each screen shows one feature and is a function of `ui.Tree` in a file of its own, listed
in `screen.go`.

## Kernel surface

- **Resources it installs:**
  - `Handlers`: `Update`, `Declare`, `CloseWindow` and `Quit`, to order handlers around.
  - a private resource of the screen shown.
- **Resources it reads from other plugins:** `platform.Tasks`, `input.Tasks` and
  `ui.Handlers`, in its `Init`; `platform.WindowManager`, for write, to close a window;
  and ui's, through `ui.Tree`.
- **Events it publishes:** none.
- **Events it subscribes to:** `metronome.UpdateEvent` (`Handlers.Update`),
  `ui.DeclareEvent` (`Handlers.Declare`), `platform.CloseRequestedEvent`
  (`Handlers.CloseWindow`) and `platform.WindowClosedEvent` (`Handlers.Quit`).
- **Sockets it declares:** none.
- **Sockets it binds:** none.
