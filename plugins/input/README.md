# input

`github.com/dvoyni/cog/plugins/input` is what a player does with a keyboard and
a mouse, as levels a game polls and as events it reads in order. It is its own
Go module (Go 1.27), importing [kernel](../../kernel),
[platform](../platform) and the standard library only. It holds no device code:
it declares a socket an implementing plugin binds, [gogpu](../gogpu)'s among
them, and owns the rules that are the same for every one. Its
[`headless`](headless) package holds the keyboard and mouse a test plays.
Gamepads join it later, as its [design](docs/design.md) says.

## Shape

- **`Plugin`**, from `NewPlugin()`, is input. It has no `Config`.
- **`Tasks`** holds **`ProcessInput`**, a task pinned to the main thread that
  the application schedules right after platform's pump.
- **`*State`** holds the input levels as of the last `ProcessInput` run: the
  keys held, read with `IsHeld`, the current layout's key labels, `Label`, each
  window's pointer, `PointerPosition` in window space and `IsPointerInside`,
  and that run's edges, `JustPressed` and `JustReleased`, correct only in the
  update that ran it.
- **`*HiddenPointers`** holds the windows whose pointer the game hides,
  with `SetHidden` and `IsHidden`. A hidden pointer is outside its window and
  publishes no pointer event, while the mouse is still followed.
- **`Key`** names a position on a US keyboard whatever the layout, or a mouse
  button, in one space; it prints as its name (`"KeyW"`) and `ParseKey` reads it
  back. **`Modifiers`** is the bitmask a key event carries.
- **`KeyEvent`**, **`TextEvent`**, **`LayoutChangedEvent`**,
  **`PointerMoveEvent`**, **`ScrollEvent`**, **`PointerEnterEvent`** and
  **`PointerLeaveEvent`** are what a run publishes, in the order the changes
  happened. A run's pointer moves in one window coalesce into one
  `PointerMoveEvent`. Losing the focus, or the focused window going away,
  releases every held key.
- **`KeyboardMouseSocket`** is the seam, with **`Change`** and
  **`ChangeKind`**, what it reports.
- **`headless.NewKeyboardMouse()`**, in the `headless` subpackage, is the
  keyboard and mouse without a device: the test moves the pointer, presses
  keys, types, scrolls and changes the focus.

## Kernel surface

- **Resources it installs:**
  - `Tasks`: `ProcessInput`, for the application to schedule.
  - `*State`: the input levels and the last run's edges, read under its read
    lock and written by `ProcessInput` alone.
  - `*HiddenPointers`: the windows whose pointer is hidden, written by the game
    under its write lock; `ProcessInput` takes out those that closed.
  - a private resource of what `ProcessInput` keeps between runs.
- **Resources it reads from other plugins:** `*platform.WindowManager`, for
  read, in `ProcessInput`: which windows its window state knows, which has the
  focus, each one's effective cursor mode and the cursor position last applied.
- **Events it publishes**, from `ProcessInput`: `KeyEvent`, `TextEvent`,
  `LayoutChangedEvent`, `PointerMoveEvent`, `ScrollEvent`, `PointerEnterEvent`
  and `PointerLeaveEvent`.
- **Events it subscribes to:** none, so it has no `Handlers` resource.
- **Sockets it declares:** `KeyboardMouseSocket`, optional and exclusive, for
  the keyboard and mouse: bound by gogpu, or by a test's plugin with
  `headless.NewKeyboardMouse`.
- **Sockets it binds:** none.

input is listed after platform, and a plugin that reads `Tasks` in its `Init`
after input. Plugins binding its socket go anywhere. gogpu binds it always, so
a kernel that lists gogpu lists input too, whether or not it schedules
`ProcessInput`.

## Wiring

```go
supervisor.Spawn(config, workerCount,
	metronome.NewPlugin(),
	platform.NewPlugin(),
	input.NewPlugin(),
	gfx.NewPlugin(),
	gogpu.NewPlugin(), // binds the window implementation and the keyboard and mouse
	game.NewPlugin(),  // schedules platform's pump and ProcessInput after it
)
```

input schedules `ProcessInput` nowhere. A handler schedules it after the pump
and **returns it in its out dependency**, so the track's in-flight limit sees
both, and the jobs scheduled after it see this run's edges:

```go
platformTasks, _ := configurator.Resource[platform.Tasks]()
inputTasks, _ := configurator.Resource[input.Tasks]()
configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, beat metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
	pump := ex.Schedule(platformTasks.ProcessEvents, kernel.NoArg{}, in)
	input := ex.Schedule(inputTasks.ProcessInput, kernel.NoArg{}, pump.Handle())
	return beat, ex.Schedule(update, beat, input.Handle()).Handle()
})
```

See [docs/README.md](docs/README.md) for the guide with examples,
[docs/design.md](docs/design.md) for the design and why it is this way, and
[CONTEXT.md](CONTEXT.md) for its words.
