# uidemo plugin

`cmd/uidemo`'s own plugin, listed after ui. On each update it runs platform's pump and
input's `ProcessInput` before ui, and declares the screen its `Config.Screen` names, the
first where it names none. It closes a window when asked to, and quits
`Config.Supervisor` once one has closed. On the inspection screen it asks for an inspection
of each frame, and shows what the last wrote in a tree of its own.

Each screen shows one feature and is a function of `ui.Tree` in a file of its own, listed
in `screen.go`. It is given the demo's own materials too. The pictures are painted in
`pictures.go`, and a material's shader is in `assets/shaders`, its binding declaration
beside it made with `go generate`.

## Kernel surface

- **Resources it installs:**
  - `Handlers`: `Update`, `Declare`, `DeclareInspection`, `ReadInspection`, `CloseWindow`
    and `Quit`, to order handlers around.
  - a private resource of the screen shown, one of the demo's own 2D materials, and one of
    the inspection screen's text.
- **Resources it reads from other plugins:** `platform.Tasks`, `input.Tasks` and
  `ui.Handlers`, in its `Init`; `platform.WindowManager`, for write, to close a window;
  `ui.Inspector`, for read, to ask for inspections and read them; and ui's, through
  `ui.Tree`; and canvas's, through `canvas.Assets`, to make its
  materials.
- **Events it publishes:** none.
- **Events it subscribes to:** `metronome.UpdateEvent` (`Handlers.Update`),
  `ui.DeclareEvent` (`Handlers.Declare` and `Handlers.DeclareInspection`),
  `ui.InspectedEvent` (`Handlers.ReadInspection`), `platform.CloseRequestedEvent`
  (`Handlers.CloseWindow`) and `platform.WindowClosedEvent` (`Handlers.Quit`).
- **Sockets it declares:** none.
- **Sockets it binds:** `platform.ReadMountSocket`, for its shaders and its pictures.
