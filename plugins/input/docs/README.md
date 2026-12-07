# input guide

How to use `github.com/dvoyni/cog/plugins/input`, with examples. For the reasons
behind each choice, see [design.md](design.md). It assumes the
[kernel guide](../../../kernel/docs/README.md), and its windows are
[platform](../../platform/docs/README.md)'s.

- [Running](#running)
- [Levels](#levels)
- [Events](#events)
- [The pointer](#the-pointer)
- [Hiding the pointer](#hiding-the-pointer)
- [Gamepads](#gamepads)
- [OK and cancel](#ok-and-cancel)
- [The keyboard gamepad](#the-keyboard-gamepad)
- [Implementing the keyboard and mouse seam](#implementing-the-keyboard-and-mouse-seam)
- [Implementing the gamepad seam](#implementing-the-gamepad-seam)
- [Testing](#testing)
- [Rules](#rules)

## Running

`ProcessInput` is a task pinned to the main thread, which input schedules
nowhere. The application schedules it, from `input.Tasks`, right after
platform's pump in the same handler, and what reads input after it:

```go
platformTasks, _ := configurator.Resource[platform.Tasks]()
inputTasks, _ := configurator.Resource[input.Tasks]()
update := configurator.RegisterTask2(movePlayer)
configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, beat metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
	pump := ex.Schedule(platformTasks.ProcessEvents, kernel.NoArg{}, in)
	input := ex.Schedule(inputTasks.ProcessInput, kernel.NoArg{}, pump.Handle())
	return beat, ex.Schedule(update, beat, input.Handle()).Handle()
})
```

Each run collects what the keyboard and mouse did since the last, and then what
the gamepads did, brings the `*State` in step with platform's window state, folds the changes into it under
its write lock, and publishes every event in the order the changes happened.

A kernel that binds no `KeyboardMouseSocket` reads no keyboard and mouse, and one
that binds no `GamepadSocket` no gamepad. One that lists host, which binds it, lists input too, and may leave `ProcessInput` out.

## Levels

```go
func movePlayer(k *kernel.Kernel, beat metronome.UpdateEvent, state kernel.Read[*input.State], player kernel.Write[Player]) kernel.NoResult {
	moved := player.Get()
	if state.Get().IsHeld(input.KeyW) {
		moved.Y -= float32(beat.Delta.Seconds()) * 100
	}
	if state.Get().JustPressed(input.KeySpace) {
		moved.Jump()
	}
	player.Set(moved)
	return kernel.NoResult{}
}
```

| Reads | For |
|---|---|
| `IsHeld(key)` | Gameplay: is the key down now. |
| `JustPressed(key)`, `JustReleased(key)` | The edges of the last `ProcessInput` run. |
| `Label(key)` | What the layout prints on a key, for a bindings screen. |
| `PointerPosition(window)`, `IsPointerInside(window)`, `PointerKind(window)` | Each window's pointer, and whether a mouse or touch drove it last. |
| `Gamepads()` and the rest of [Gamepads](#gamepads) | The gamepads connected, with their buttons and axes. |

**The edges are correct only in the update that ran `ProcessInput`**: for the
jobs a handler schedules after it in the same publication, as above. A job of
another track, or of a later beat that ran none, sees the last run's edges
again, and every step of a fixed-step catch-up sees the same ones. Such a
reader folds `KeyEvent`s in its own handler instead.

The zero `Window` reads the only window in the pointer getters, as in
platform's window state, so a game of one window needs no handle. They panic
unless exactly one window was known at the last run.

## Events

`KeyEvent`, `TextEvent`, `LayoutChangedEvent`, `PointerMoveEvent`,
`ScrollEvent`, `PointerEnterEvent` and `PointerLeaveEvent`, in the order the
changes happened:

```go
configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event input.KeyEvent) (input.KeyEvent, kernel.JobHandle) {
	if event.Key != input.KeyF5 || !event.Pressed {
		return event, in
	}
	return event, ex.Schedule(reload, kernel.NoArg{}, in).Handle()
})
```

- **Keys are positions.** A `Key` names a position on a US keyboard whatever
  the layout, so `KeyW` is the key above `KeyS` on an AZERTY keyboard too, a
  mouse button (`KeyMouseLeft`), or a gamepad button by its position
  (`KeyGamepadSouth`), in one space. It prints as its name, which
  `ParseKey` reads back, for saved bindings. `KeyEvent` carries the
  `Modifiers` and the key's `Label`.
- **Back is a key.** Android's back is `KeyBrowserBack`, as is a keyboard's
  or a mouse's back where the platform reports it so; elsewhere a mouse's
  back is `KeyMouse4`. It does nothing on its own: the game reads it as any
  key, and decides what backing out means.
- **Text is not keys.** A text field reads `TextEvent`, one per character
  typed, after the layout, dead keys and the input method, while a text field
  is edited: host's source turns the system's text input on only
  then, so a game reading text with no ui writes `EditedTextFields` itself.
  Gameplay and shortcuts read keys.
- **Labels follow the layout.** `Label(KeyQ)` is `'a'` on a French layout.
  The table is filled on the first run and rebuilt on `LayoutChangedEvent`.
- **Losing the focus releases every held key** of the keyboard and mouse, each
  with its `KeyEvent`, so nothing stays held while the window is in the
  background, and so does the focused window going away. The releases follow
  platform's `FocusEvent` or `WindowClosedEvent`, and name that window. A
  gamepad's keys are released when no window has the focus.
- **A release input makes up is marked,** with `KeyEvent.MadeUp`: each of those, a
  gamepad's as it disconnects, the keyboard gamepad's as its key is mapped to
  something else or typing holds it off, and a touch's as the system takes it. The player may still hold the key, so a
  game that acts as a key is released does not act on that: one that fires the
  bow drawn lowers it.

  ```go
  if event.Key == input.KeyMouseLeft && !event.Pressed {
  	release := fireBow
  	if event.MadeUp {
  		release = lowerBow
  	}
  	return event, ex.Schedule(release, kernel.NoArg{}, in).Handle()
  }
  ```

  `JustReleased` answers for both kinds.

## The pointer

- **Positions are in window space**, a window's logical points from its top
  left, whatever the screen's scale.
- **Pointer moves coalesce.** A run's moves in one window are one
  `PointerMoveEvent`, at the last position, its `Delta` the moves summed.
- **While platform's cursor is locked** in a window, its pointer position stays
  put and `PointerMoveEvent`'s `Delta` carries the motion, for a mouse-look
  camera.
- **A cursor moved with `SetCursorPosition`** moves the pointer without a
  `PointerMoveEvent`, ahead of the run's own moves, even when it is moved to the
  same position in every frame.
- **Scrolls** say whether `Delta` counts lines, a wheel's notches, or points,
  a touchpad's, where the pointer was, `Position`, and the `Modifiers` in force,
  as the system tells them, over a window without the focus too. A zoom by
  Control and the wheel reads those, not `State`'s keys:

  ```go
  if event.Modifiers&input.ModifierControl != 0 {
  	return event, ex.Schedule(zoom, event, in).Handle()
  }
  ```

## Hiding the pointer

A game takes a window's pointer out of play, as it does while a gamepad is
played, so nothing stays hovered under a pointer the player cannot see:

```go
func hidePointer(k *kernel.Kernel, window platform.Window, hiddenPointers kernel.Write[*input.HiddenPointers]) kernel.NoResult {
	hiddenPointers.Get().SetHidden(window, true)
	return kernel.NoResult{}
}
```

The next run applies it, and takes a window that closes out of it. A hidden
pointer is outside its window:
`IsPointerInside` answers false, hiding it inside publishes
`PointerLeaveEvent`, and no move, enter or leave is published until it is shown,
which publishes `PointerEnterEvent` when the mouse is then inside.
`PointerPosition` still answers where the mouse is, and buttons and scrolls are
published as before, so whoever hit-tests them asks `IsPointerInside` first.
Hiding it leaves the cursor, what is drawn at it, as it is: that is platform's
`SetCursorHidden`.

## Touch

A finger or a stylus drives its window's pointer as the left button: the first
finger down publishes `PointerEnterEvent` where it touches and then
`KeyMouseLeft`'s `KeyEvent`, its moves `PointerMoveEvent`, and its lift the
release and then `PointerLeaveEvent`, so nothing is hovered between touches.
Other fingers are ignored, and one still down as the first lifts drives nothing
until a new touch. A touch the system takes, as a swipe from the screen's edge
does, ends in a made-up release and then the leave, so it is no click. Its
events carry `PointerKindTouch`, and `PointerKind` answers it; a mouse's carry
`PointerKindMouse`.

## A finger mouse

A game makes a window's mouse act as touch, to build and judge a touch mode on
the desktop and through an agent before it runs on a phone:

```go
func playByTouch(k *kernel.Kernel, window platform.Window, fingerMice kernel.Write[*input.FingerMice]) kernel.NoResult {
	fingerMice.Get().SetFingerMouse(window, true)
	return kernel.NoResult{}
}
```

The next run applies it, and takes a window that closes out of it. The pointer
is then in the window only while the left button is held, as a finger's is while
it is down: the press publishes `PointerEnterEvent` and then its `KeyEvent`, and
the release, a made-up one included, its `KeyEvent` and then
`PointerLeaveEvent`. Moves with the button up publish nothing, so nothing is
hovered, and `IsPointerInside` answers false, while `PointerPosition` follows the
mouse, as for a hidden pointer. The right and middle buttons and the wheel are
as a mouse's. The window's events carry `PointerKindTouch`, and `PointerKind`
answers it. Turning it on with the button up makes the pointer leave; turning
it off puts it back at the mouse, publishing `PointerEnterEvent` when the mouse
is over the window. An agent's `move`, `key_down` and `key_up` of `KeyMouseLeft`
there are a tap.

## Gamepads

A gamepad's buttons are keys, so `IsHeld(input.KeyGamepadSouth)` and a binding
hold for them as for any key, answering for every gamepad at once. A game that
tells its players apart asks for one:

```go
func movePlayers(k *kernel.Kernel, beat metronome.UpdateEvent, state kernel.Read[*input.State], players kernel.Write[*Players]) kernel.NoResult {
	input := state.Get()
	for gamepad := range input.Gamepads() {
		player := players.Get().OfGamepad(gamepad)
		player.X += withDeadZone(input.GamepadAxis(gamepad, input.GamepadAxisLeftX))
		if input.GamepadJustPressed(gamepad, input.KeyGamepadSouth) {
			player.Jump()
		}
	}
	return kernel.NoResult{}
}
```

| Reads | For |
|---|---|
| `Gamepads()` | Every gamepad connected, in the order they connected. |
| `IsGamepadConnected(gamepad)` | Whether it still is. |
| `GamepadName(gamepad)`, `GamepadType(gamepad)` | What it calls itself, and what is printed on its buttons. |
| `IsGamepadHeld(gamepad, key)` | Whether it holds the button down now. |
| `GamepadJustPressed(gamepad, key)`, `GamepadJustReleased(gamepad, key)` | Its edges of the last run. |
| `GamepadAxis(gamepad, axis)` | Where a stick or trigger is. |

- **Each connection is a new `Gamepad`,** so one unplugged and plugged back in is
  another, and the game decides whose it is. `GamepadConnectedEvent` and
  `GamepadDisconnectedEvent` tell of both; gamepads already plugged in connect
  on the first run.
- **The zero `Gamepad` means any:** held and the edges are of any, an axis is the
  value furthest from rest, and the name and type are empty and unknown.
- **Buttons are named by position.** `KeyGamepadSouth` is A on an Xbox gamepad,
  Cross on a PlayStation one and B on a Nintendo one. A gamepad's `KeyEvent`
  carries its `Gamepad`, and no label, modifiers or position; no gamepad button
  repeats.
- **Axes are state only,** with no event. Sticks run from -1 to 1, left and up
  negative, triggers from 0 to 1. Values are raw: the dead zone is the game's.
- **A disconnection releases what the gamepad held,** each button with its
  `KeyEvent`, made up, before its `GamepadDisconnectedEvent`. Its edges still answer in
  that run.
- **While there are windows and none has the focus,** buttons are released and
  axes read 0. When the focus returns the axes show their positions at once, and
  a button still down stays released until it is pressed again.

## OK and cancel

`KeyGamepadOK` and `KeyGamepadCancel` are keys of their own, held along with the
button that means yes or no on that gamepad: East and South on a Switch gamepad,
South and East on every other. Bind them where a button means yes or no, and a
positional key where it means a place:

```go
if state.Get().JustPressed(input.KeyGamepadOK) {
	menu.Accept()
}
```

One press of such a button is two keys, so it publishes two `KeyEvent`s, the
positional one's first, and a screen that shows every key pressed shows both.

## The keyboard gamepad

A game binds gamepad buttons alone and maps keys to them, and a keyboard plays as
a gamepad does:

```go
func mapKeys(k *kernel.Kernel, _ kernel.NoArg, keyboardGamepad kernel.Write[input.KeyboardGamepad]) kernel.NoResult {
	keys := input.ElevateKeyboardGamepad(keyboardGamepad)
	keys.Clear()
	keys.MapButton(input.KeySpace, input.KeyGamepadSouth) // OK too
	keys.MapButton(input.KeyEscape, input.KeyGamepadEast) // cancel too
	keys.MapStick(input.KeyW, input.LeftStickUp)
	keys.MapStick(input.KeyA, input.LeftStickLeft)
	return kernel.NoResult{}
}
```

- **The next run applies what is written.** While anything is mapped, a gamepad
  of `GamepadTypeKeyboard`, named "Keyboard", is connected, with its events and
  its place in `Gamepads`.
- **A key presses its button in the run it goes down,** and still publishes its
  own `KeyEvent`, before its button's. Its OK is South.
- **A key is mapped to one thing,** a button or a stick direction; mapping it
  again replaces that. Several keys may share one, and hold it until the last is
  released. A mouse button may be mapped as a keyboard key is.
- **Sticks:** two directions at once put both axes at their ends, and opposite
  ones cancel out. A mapped trigger moves its axis to 1.
- **Rebinding** releases what is no longer mapped. A key held as it is mapped
  presses nothing until it is pressed again, so binding the key a player just
  pressed does not press it.
- **OK and cancel cannot be mapped,** and panic: map South and East.
- **The focus:** its buttons and axes follow its keys, which a loss of the focus
  releases.
- **Hints:** `Buttons` and `StickDirections` answer what each key is mapped to.

While the player types, `EditedTextFields` holds it off:

```go
func startEditing(k *kernel.Kernel, window platform.Window, editedTextFields kernel.Write[input.EditedTextFields]) kernel.NoResult {
	edited := input.ElevateEditedTextFields(editedTextFields)
	edited.SetEdited(window, true)
	edited.SetPressableButtons(window, input.KeyGamepadCancel)
	edited.SetEditingKeys(window, input.KeyBackspace, input.KeyLeft, input.KeyRight, input.KeyEnter)
	return kernel.NoResult{}
}
```

While it holds the focused window, the keyboard's keys press nothing on the
keyboard gamepad, and what one held is released, but for the buttons
`SetPressableButtons` names, such as the one that ends the editing. A key that
prints a character, as its `PrintsCharacter` answers by its position, and one that
`SetEditingKeys` names press nothing even where they are mapped to those. A key
down while it is held off presses nothing until it is released and pressed again,
so the Enter that submits a field presses no button. The keys' own events and
levels, and mapped mouse buttons, are as ever. A window that closes is taken out of
it. With nothing but `SetEdited` called, no key presses anything. A game with ui
writes none of it: ui does, from its bindings.

`SetArea` says where the field lies in window space, and how far its cursor is
from its left edge, so that the system can place an input method's candidates
beside it. It is the window's, as the pressable buttons are, and forgotten
as the window is edited no more. A game with ui sets none of it either.

## Implementing the keyboard and mouse seam

A plugin reporting a keyboard and mouse binds a `KeyboardMouseSocket` in its
`Init`, anywhere in `Spawn`. Only `ProcessInput` calls it, on the main thread:

- **`AppendChanges`** appends every `Change` since its last call, in order. A
  `Change` is pointer-free and names a window, but for a layout change. One
  naming a window platform's window state does not know is dropped, so a window
  may close between the two tasks. A key change naming no `Key` panics. A
  repeat is reported as a press: input tells it from the keys held.
- **The focus changes are among them**, in order with the keys, so a loss
  releases the keys that went down before it, beside the ones `WindowsSocket`
  reports from its `Pump` for platform's window state. Their `ChangeFocus`
  publishes nothing but the releases. A focus loss of a window platform no
  longer knows still releases the keys.
- **A scroll** carries where the pointer is in `Position`, and the modifiers as the
  system tells them in `Modifiers`, whichever window has the focus.
- **A release** is reported where the system reports one. input makes up the
  others, and marks them.
- **Touch** is reported with `PointerKindTouch` in `Change.PointerKind`, for the
  first finger alone: its down as `ChangePointerEnter` and then `KeyMouseLeft`'s
  press, its moves, and its lift as the release and then `ChangePointerLeave`.
  A touch the system cancels is its leave alone, from which input makes up the
  release.
- **`Label`** answers what the current layout prints on a key.
- **`SetEdited`** says whether a text field is edited in a window, once as one
  starts being edited there and once as editing stops or the window closes, so
  the source may follow it with the system's text input. A window that closed
  may be one the source knows no more.
- **`SetEditedArea`** says where the field edited lies in its window and how
  far its cursor is from the field's left edge, after `SetEdited`'s true where
  an area was set, and again each time it changes, so the source may place an
  input method's candidates beside it.

input folds the changes into the state and the events, so an implementation
reports raw changes and owns no logic of its own.

## Implementing the gamepad seam

A plugin reporting gamepads binds a `GamepadSocket` in its `Init`, anywhere in
`Spawn`. Only `ProcessInput` calls it, on the main thread, so it may poll its
devices as it is asked:

- **It speaks in slots,** a number of its choosing for each gamepad connected.
  input gives each connection its `Gamepad`, so a slot may be used again.
- **`AppendChanges`** appends every change since its last call, in order:
  `ChangeGamepadConnected` with the type, `ChangeGamepadDisconnected`,
  `ChangeGamepadButton` and `ChangeGamepadAxis`. Its first call connects the
  gamepads already plugged in. A gamepad connects with no button held and every
  axis at 0, and what is already down or away from rest is reported after it.
- **A slot holding another device** than at the call before is a disconnection
  and a connection, so the source compares devices and not slots alone.
- **`Name`** answers what the gamepad in a slot calls itself, asked as its
  connection is folded.
- **A source that fails reports every gamepad disconnected,** which releases what
  they held.

A change naming a slot with no gamepad is dropped. One naming a key that is no
gamepad button, or no axis or type, panics, as do `KeyGamepadOK`,
`KeyGamepadCancel` and `GamepadTypeKeyboard`, which are input's own, and so does a gamepad's change from
the keyboard and mouse or theirs from a gamepad.

## Testing

A test lists the `input/headless` plugin, which binds a headless keyboard, mouse
and gamepads and hands them over through its `Config`, binds the headless windows
from a plugin of its own, and plays them:

```go
config := map[kernel.PluginName]any{
	headless.PluginName: &headless.Config{ // plugins/input/headless
		TakeKeyboardMouse: func(taken *headless.KeyboardMouse) { keyboardMouse = taken },
		TakeGamepads:      func(taken *headless.Gamepads) { gamepads = taken },
	},
}
supervisor.Spawn(config, workerCount, platform.NewPlugin(), input.NewPlugin(), headless.NewPlugin(), &test{})

func (p *test) Init(c *kernel.Configurator, _ any) error {
	c.BindSocket(kernel.Fill[platform.WindowsSocket](headlesswindows.NewWindows(headlesswindows.WindowsOptions{}))) // plugins/platform/headless
	// ... schedules ProcessEvents, then ProcessInput
	return nil
}
```

```go
keyboardMouse.MovePointer(window, platform.Point{X: 40, Y: 30}) // enters the window first
keyboardMouse.PressKey(window, input.KeyMouseLeft)              // at the pointer
keyboardMouse.ReleaseKey(window, input.KeyMouseLeft)
keyboardMouse.PressKey(window, input.KeyLeftShift)              // held: ModifierShift from here
keyboardMouse.Type(window, "Hello")                             // a TextEvent a character
keyboardMouse.Scroll(window, platform.Point{Y: 1}, true)        // a notch down, at the pointer, with Shift
keyboardMouse.SetModifiers(input.ModifierControl)               // held with no key reported
keyboardMouse.SetFocused(window, false)                         // releases the keys held, in order with them
windows.SetFocused(window, false)                               // platform's window state and FocusEvent

slot := gamepads.Connect(input.GamepadTypeXbox, "Xbox Controller")
gamepads.PressButton(slot, input.KeyGamepadSouth)
gamepads.MoveAxis(slot, input.GamepadAxisLeftX, -0.5)
gamepads.Disconnect(slot) // releases South
```

Each call queues; the next `ProcessInput` run reports all of them, in order. The
window is one the pump before that run has opened, which has the focus from its
opening. A test that moves the focus tells both fakes, since platform learns of
it from the windows and input, among the keys, from the keyboard. A gamepad
follows the windows' focus alone. The test reads its `Gamepad` from
`GamepadConnectedEvent` or `State.Gamepads`.

The headless keyboard and mouse keeps what input told it of the text fields
edited, as of the last run:

```go
edited := keyboardMouse.IsEdited(window)         // as SetEdited last said
area, cursor := keyboardMouse.EditedArea(window) // as SetEditedArea last said, zero for none
```

## Rules

- **The application schedules `ProcessInput`**, right after platform's pump, and
  returns it in the out dependency.
- **Edges are the last run's.** Read them from a job scheduled after it.
- **A hidden pointer's buttons and scrolls are published,** and so are a
  finger mouse's with its finger up. Ask `IsPointerInside` before hit-testing
  them.
- **A `Gamepad` is one connection.** Plugged back in, it is a new one.
- **Composition errors panic** at `Spawn`: two bindings of the
  `KeyboardMouseSocket` or of the `GamepadSocket`, or host listed without input. Hiding the pointer of
  the zero `Window`, making its mouse a finger mouse, and setting its text field
  edited, panic too.
- **Mapping wrongly panics:** a key that is not the keyboard's or mouse's, OK or
  cancel, or a button or stick direction that is none.
