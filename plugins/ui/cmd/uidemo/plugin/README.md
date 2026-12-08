# uidemo plugin

`cmd/uidemo`'s own plugin, listed after ui. On each update it runs platform's pump and
input's `ProcessInput` before ui, notes what the player did, has ui read the pointer's presses
as by touch while the drags screen asks it to, and declares the screen its
`Config.Screen` names, the first where it names none, over a background root that covers
the whole screen, so on a phone the background reaches past the notch while the screen lies
inside the safe area. It binds the keys that navigate as a
window opens, closes a window when asked to, and quits `Config.Supervisor` once one has
closed. On the inspection screen it asks for an inspection of each frame, and shows what the
last wrote in a tree of its own.

Each screen shows one feature and is a function of `ui.Tree` in a file of its own, listed
in `screen.go`. It is given the demo's own materials and what the player did on it too, which
its `react` notes. The pictures are files in `redist/all/res/pictures`, read through
`filesystems.NewResourceFS`, and a material's shader is embedded from `assets/shaders`.

## Kernel surface

- **Resources it installs:**
  - `Handlers`: `Update`, `React`, `Declare`, `DeclareInspection`, `ReadInspection`,
    `BindKeys`, `CloseWindow` and `Quit`, to order handlers around.
  - a private resource of the screen shown, and one of what the screens are declared with:
    the demo's own 2D materials, the time passed since the last update, what the player did on
    the buttons, drags, hovers, focus, dialogs, settings, scrolling, coasting, scrollbars,
    textfields, passwords and multiline screens, what focus or the pointer rests on on the tooltips and
    settings screens, and the inspection screen's text.
- **Resources it reads from other plugins:** `platform.Tasks`, `input.Tasks` and
  `ui.Handlers`, in its `Init`; `platform.WindowManager`, for write, to close a window;
  `input.KeyboardGamepad` and `ui.FocusKeys`, for write, to bind keys;
  ui's, through `ui.Tree`, and through `ui.Inspector`, to ask for inspections and read them;
  `ui.Interactions`, for read, and for write to have the pointer's presses read as by touch; and canvas's, through `canvas.Assets`, to make its
  materials.
- **Events it publishes:** none.
- **Events it subscribes to:** `metronome.UpdateEvent` (`Handlers.Update`),
  `ui.ReactEvent` (`Handlers.React`), `ui.DeclareEvent` (`Handlers.Declare` and
  `Handlers.DeclareInspection`), `ui.InspectedEvent` (`Handlers.ReadInspection`),
  `platform.WindowOpenedEvent` (`Handlers.BindKeys`), `platform.CloseRequestedEvent`
  (`Handlers.CloseWindow`) and `platform.WindowClosedEvent` (`Handlers.Quit`).
- **Sockets it declares:** none.
- **Sockets it binds:** `platform.ReadMountSocket`, by `AttachSocket`, for its embedded shaders and
  for its resource files, the pictures.
