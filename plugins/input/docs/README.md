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
- [Implementing the keyboard and mouse seam](#implementing-the-keyboard-and-mouse-seam)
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

Each run collects what the keyboard and mouse did since the last, brings the
`*State` in step with platform's window state, folds the changes into it under
its write lock, and publishes every event in the order the changes happened.

A kernel that binds no `KeyboardMouseSocket` reads no input. One that lists
gogpu, which binds it, lists input too, and may leave `ProcessInput` out.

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
| `PointerPosition(window)`, `IsPointerInside(window)` | Each window's pointer. |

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
  the layout, so `KeyW` is the key above `KeyS` on an AZERTY keyboard too, or a
  mouse button (`KeyMouseLeft`), in one space. It prints as its name, which
  `ParseKey` reads back, for saved bindings. `KeyEvent` carries the
  `Modifiers` and the key's `Label`.
- **Text is not keys.** A text field reads `TextEvent`, one per character
  typed, after the layout, dead keys and the input method. Gameplay and
  shortcuts read keys.
- **Labels follow the layout.** `Label(KeyQ)` is `'a'` on a French layout.
  The table is filled on the first run and rebuilt on `LayoutChangedEvent`.
- **Losing the focus releases every held key**, each with its `KeyEvent`, so
  nothing stays held while the window is in the background, and so does the
  focused window going away. The releases follow platform's `FocusEvent` or
  `WindowClosedEvent`, and name that window.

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
  a touchpad's.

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
- **`Label`** answers what the current layout prints on a key.

input folds the changes into the state and the events, so an implementation
reports raw changes and owns no logic of its own.

## Testing

A test binds the headless windows and the headless keyboard and mouse from a
plugin of its own, and plays them:

```go
func (p *test) Init(c *kernel.Configurator, _ any) error {
	p.keyboardMouse = headless.NewKeyboardMouse() // plugins/input/headless
	c.BindSocket[platform.WindowsSocket](headlesswindows.NewWindows()) // plugins/platform/headless
	c.BindSocket[input.KeyboardMouseSocket](p.keyboardMouse)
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
keyboardMouse.Scroll(window, platform.Point{Y: 1}, true)        // a notch down
keyboardMouse.SetFocused(window, false)                         // releases the keys held, in order with them
windows.SetFocused(window, false)                               // platform's window state and FocusEvent
```

Each call queues; the next `ProcessInput` run reports all of them, in order. The
window is one the pump before that run has opened, which has the focus from its
opening. A test that moves the focus tells both fakes, since platform learns of
it from the windows and input, among the keys, from the keyboard.

## Rules

- **The application schedules `ProcessInput`**, right after platform's pump, and
  returns it in the out dependency.
- **Edges are the last run's.** Read them from a job scheduled after it.
- **A hidden pointer's buttons and scrolls are published.** Ask
  `IsPointerInside` before hit-testing them.
- **Composition errors panic** at `Spawn`: two bindings of the
  `KeyboardMouseSocket`, or gogpu listed without input. Hiding the pointer of
  the zero `Window` panics too.
