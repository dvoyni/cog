# input

`github.com/dvoyni/cog/plugins/input` is what a player does with a keyboard, a
mouse and gamepads, as levels a game polls and as events it reads in order. It
imports [kernel](../../kernel), [platform](../platform), mcp's
[capability](../mcp/capability) contract and the standard library only. It holds no device code: it declares sockets that implementing
plugins bind, [platformnative](../platformnative) the keyboard and mouse's and
[gamepad](../gamepad) the gamepads', and owns the rules that are the same for
every one. Its [`headless`](headless) package holds the keyboard, mouse and
gamepads a test plays.

## Shape

- **`Plugin`**, from `NewPlugin()`, is input. It has no `Config`.
- **`Tasks`** holds **`ProcessInput`**, a task pinned to the main thread that
  the application schedules right after platform's pump.
- **`*State`** holds the input levels as of the last `ProcessInput` run: the
  keys held, read with `IsHeld`, the current layout's key labels, `Label`, each
  window's pointer, `PointerPosition` in window space, `IsPointerInside` and
  `PointerKind`, what drove it last, and that run's edges, `JustPressed` and `JustReleased`, correct only in the
  update that ran it. For gamepads it answers `Gamepads`, `IsGamepadConnected`,
  `GamepadName`, `GamepadType`, `IsGamepadHeld`, `GamepadJustPressed`,
  `GamepadJustReleased` and `GamepadAxis`, for one or, given the zero `Gamepad`,
  for any.
- **`*HiddenPointers`** holds the windows whose pointer the game hides,
  with `SetHidden` and `IsHidden`. A hidden pointer is outside its window and
  publishes no pointer event, while the mouse is still followed.
- **`*FingerMice`** holds the windows whose mouse the game makes act as touch,
  a finger mouse each, with `SetFingerMouse` and `IsFingerMouse`. Its pointer is
  in the window only while the left button is held, entering at the press and
  leaving after the release, and its events carry `PointerKindTouch`.
  Touch, the first finger or stylus a source reports, drives its window's
  pointer the same way, and a touch the system cancels ends in a made-up
  release. **`PointerKind`** is `PointerKindMouse` or `PointerKindTouch`,
  carried by `PointerEnterEvent`, `PointerMoveEvent` and a mouse button's
  `KeyEvent`.
- **`KeyboardGamepad`** is the map from keys to the keyboard gamepad's buttons
  and stick directions, read with `Buttons` and `StickDirections`.
  **`ElevateKeyboardGamepad`** answers a **`WriteKeyboardGamepad`** from a write
  handle, with `MapButton`, `MapStick`, `Unmap` and `Clear`. While it maps
  anything, a gamepad of `GamepadTypeKeyboard` is connected, which presses what
  a key is mapped to in the run the key goes down.
- **`EditedTextFields`** is the windows in which a text field is being edited,
  read with `IsEdited`. **`ElevateEditedTextFields`** answers a
  **`WriteEditedTextFields`** from a write handle, with `SetEdited`,
  `SetPressableButtons`, `SetEditingKeys` and `SetArea`, where the field lies
  and its cursor. While it holds the focused window,
  the keyboard's keys press nothing on the keyboard gamepad but its pressable
  buttons, and those that print or edit not even them. `ProcessInput` tells the
  keyboard and mouse source of each window entering and leaving it, and of each
  area set or changed.
- **`Key`** names a position on a US keyboard whatever the layout, Android's
  back key, a mouse button, or a gamepad button by its position, in one space;
  `KeyGamepadOK` and `KeyGamepadCancel` are held along with the button that
  means yes or no on that gamepad. A `Key` prints as its name (`"KeyW"`) and `ParseKey` reads it back;
  `PrintsCharacter` answers whether a keyboard key's position prints a character,
  the same on every system. **`Modifiers`** is the bitmask a
  key event carries.
- **`Gamepad`** is the handle of one connected gamepad, never reused.
  **`GamepadType`** says what is printed on its buttons, and **`GamepadAxis`**
  names its sticks' directions and its triggers, and prints as its name
  (`"GamepadAxisLeftX"`) and parses back, as a `Key` does. **`StickDirection`** is one way
  a stick is pushed, `LeftStickUp` and the rest, for the keyboard gamepad.
- **`KeyEvent`**, **`TextEvent`**, **`LayoutChangedEvent`**,
  **`PointerMoveEvent`**, **`ScrollEvent`**, **`PointerEnterEvent`**,
  **`PointerLeaveEvent`**, **`GamepadConnectedEvent`** and
  **`GamepadDisconnectedEvent`** are what a run publishes, in the order the
  changes happened, the gamepads' last. A run's pointer moves in one window
  coalesce into one `PointerMoveEvent`. A `ScrollEvent` carries where the pointer
  was and the modifiers in force. Losing the focus, or the focused window
  going away, releases every held key of the keyboard and mouse; a gamepad's
  are released when it disconnects and when no window has the focus, but the
  agent's. The
  `KeyEvent` of a release input makes up says so, with `MadeUp`.
- **`StateRequest`** and **`StateResponse`**, with **`HeldKeyEntry`**,
  **`PointerEntry`**, **`GamepadEntry`** and **`GamepadAxisEntry`**, are
  `input_state`'s, the read-only capability through which an agent reads what
  is held: the keys, those it pressed marked, the modifiers, each window's
  pointer by its title, and each gamepad's slot, name, type, buttons held and
  axes.
- **`SendRequest`** and **`SendStep`** are `input_send`'s, the capability
  through which an agent presses and releases keys, moves the pointer, scrolls
  and types as a player would, and presses the buttons and moves the axes of a
  gamepad of its own, "Agent", which connects on its first gamepad step and
  never disconnects: a list of steps, those with no delay between them folded
  in one `ProcessInput` run, after the sources' changes, applied whole or
  refused. A key the agent pressed, and its gamepad's whole state, outlast the
  focus, until the agent releases or moves them. It answers a `StateResponse`,
  as `input_state` does.
- **`KeyboardMouseSocket`** and **`GamepadSocket`** are the seams, with
  **`Change`** and **`ChangeKind`**, what they report.
- **`headless.NewKeyboardMouse()`**, in the `headless` subpackage, is the
  keyboard and mouse without a device: the test moves the pointer, presses
  keys, sets modifiers, types, scrolls and changes the focus, and reads with
  `IsEdited` and `EditedArea` what input told it of the text fields edited.
  **`headless.NewGamepads()`** is gamepads the same way: the test connects them, presses their buttons and moves
  their axes.

## Kernel surface

- **Resources it installs:**
  - `Tasks`: `ProcessInput`, for the application to schedule.
  - `*State`: the input levels and the last run's edges, read under its read
    lock and written by `ProcessInput` alone.
  - `*HiddenPointers`: the windows whose pointer is hidden, written by the game
    under its write lock; `ProcessInput` takes out those that closed.
  - `*FingerMice`: the windows whose mouse is a finger mouse, written by the
    game under its write lock; `ProcessInput` takes out those that closed.
  - `KeyboardGamepad`: the keys mapped to the keyboard gamepad's buttons and
    stick directions, written by the game under its write lock.
  - `EditedTextFields`: the windows in which a text field is being edited, what
    keys still press on the keyboard gamepad there and where the field lies,
    written under its write lock by whoever edits text; `ProcessInput` takes out
    those that closed, and tells the keyboard and mouse source what changed.
  - a private resource of what `ProcessInput` keeps between runs.
  - a private resource of the `input_send` calls queued, which `ProcessInput`
    folds and answers.
- **Resources it reads from other plugins:** `*platform.WindowManager`, for
  read, in `ProcessInput`: which windows its window state knows, which has the
  focus, each one's effective cursor mode and the cursor position last applied,
  and their titles as it answers an `input_send` call; in `input_state`'s task, each window's title, and in the task queueing an
  `input_send` call, each window's title and size.
- **Events it publishes**, from `ProcessInput`: `KeyEvent`, `TextEvent`,
  `LayoutChangedEvent`, `PointerMoveEvent`, `ScrollEvent`, `PointerEnterEvent`,
  `PointerLeaveEvent`, `GamepadConnectedEvent` and `GamepadDisconnectedEvent`;
  and from `input_send`'s body, outside the kernel, its own private event,
  carrying the call's slot.
- **Events it subscribes to:** private ones alone, so it has no `Handlers`
  resource, no other plugin being able to order a handler around them:
  `capability.Task` subscribes `input_state`'s private call event, which
  schedules its task, and input its own private event, which `input_send`
  publishes and whose handler schedules the task queueing the call.
- **Sockets it declares:**
  - `KeyboardMouseSocket`, optional and exclusive, for the keyboard and mouse,
    which is also told where text fields are edited: bound by platformnative,
    or by a test's plugin with `headless.NewKeyboardMouse`.
  - `GamepadSocket`, optional and exclusive, for the gamepads: bound by gamepad,
    or by a test's plugin with `headless.NewGamepads`.
- **Sockets it binds:** mcp's `capability.Socket`, with `input_state` and
  `input_send`, by `BindSocketIfDeclared`, so a kernel that lists no mcp runs
  without them.

input is listed after platform, and a plugin that reads `Tasks` in its `Init`
after input. Plugins binding its sockets go anywhere. platformnative binds it
always, so a kernel that lists platformnative lists input too, whether or not
it schedules `ProcessInput`.

## Wiring

```go
supervisor.Spawn(config, workerCount,
	metronome.NewPlugin(),
	platform.NewPlugin(),
	input.NewPlugin(),
	gfx.NewPlugin(),
	platformnative.NewPlugin(), // binds the window implementation and the keyboard and mouse
	wgpunative.NewPlugin(),
	gamepad.NewPlugin(),        // binds the machine's gamepads
	game.NewPlugin(),           // schedules platform's pump and ProcessInput after it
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
